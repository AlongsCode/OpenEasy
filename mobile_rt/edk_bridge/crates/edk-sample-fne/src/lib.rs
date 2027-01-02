//! Standalone OpenEasy EDK-ABI Sample Support Library (`edk_sample_mobile`).
//!
//! Architecture proof:
//! - Has **ZERO dependency on `openeasy-miniert`** or any third-party crate.
//! - Speaks ONLY the standard OpenEasy EDK C-ABI (`NotifyLib`, `GetNewInf`,
//!   `PfnNotifySys`, packed `MDataInf`, `SDT_TEXT`, `SDT_BIN`, `SDT_INT`,
//!   `SDT_DOUBLE`, `NRS_MALLOC`, `NRS_MFREE`, `NRS_MREALLOC`,
//!   `NAS_GET_LANG_ID`, `NRS_RUNTIME_ERR`).
//! - Compiles both as a standalone Android/desktop `.so` (`cdylib`) and as an
//!   `rlib` for direct static/host linking.

pub mod commands;
pub mod edk_abi;

use core::ffi::{c_char, c_void};
use core::ptr;
use core::sync::atomic::{AtomicPtr, AtomicU64, Ordering};

pub use commands::{
    edk_cmd_join_grow_text, edk_cmd_pack_record_bin, edk_cmd_reverse_utf8, parse_packed_record,
    PackedRecord, RECORD_HEADER_BYTES, RECORD_MAGIC,
};
pub use edk_abi::{
    EdkCmdDescriptor, EdkLibDescriptor, MDataInf, MDataValue, NotifyParam, NotifyRet,
    PfnExecuteCmd, PfnNotifyLib, PfnNotifySys, ARGS_VARIADIC, LANG_UTF8, LIB_FORMAT_VER,
    NAS_GET_LANG_ID, NL_FREE_LIB_DATA, NL_SYS_NOTIFY_FUNCTION, NRS_MALLOC, NRS_MFREE,
    NRS_MREALLOC, NRS_RUNTIME_ERR, NR_ERR, NR_OK, OS_ALL, SDT_BIN, SDT_BIN_HEADER_BYTES,
    SDT_BIN_HEADER_MAGIC, SDT_DOUBLE, SDT_INT, SDT_NULL, SDT_TEXT,
};

// ============================================================================
// Host `PfnNotifySys` Slot & Lifecycle Counters
// ============================================================================

static HOST_NOTIFY_SYS: AtomicPtr<c_void> = AtomicPtr::new(ptr::null_mut());
static LIB_BIND_COUNT: AtomicU64 = AtomicU64::new(0);
static LIB_FREE_COUNT: AtomicU64 = AtomicU64::new(0);

/// Returns `true` when a host `PfnNotifySys` callback is currently bound.
#[inline]
pub fn is_host_bound() -> bool {
    !HOST_NOTIFY_SYS.load(Ordering::Acquire).is_null()
}

/// Returns total successful `NL_SYS_NOTIFY_FUNCTION` bindings received.
#[inline]
pub fn lib_bind_count() -> u64 {
    LIB_BIND_COUNT.load(Ordering::Relaxed)
}

/// Returns total `NL_FREE_LIB_DATA` cleanups received.
#[inline]
pub fn lib_free_count() -> u64 {
    LIB_FREE_COUNT.load(Ordering::Relaxed)
}

#[inline]
fn get_notify_sys() -> Option<PfnNotifySys> {
    let raw = HOST_NOTIFY_SYS.load(Ordering::Acquire);
    if raw.is_null() {
        None
    } else {
        // SAFETY: `HOST_NOTIFY_SYS` is only ever populated from a valid
        // `PfnNotifySys` function pointer delivered via `NL_SYS_NOTIFY_FUNCTION`.
        Some(unsafe { core::mem::transmute::<*mut c_void, PfnNotifySys>(raw) })
    }
}

#[inline]
pub(crate) fn notify_sys(msg: i32, param1: NotifyParam, param2: NotifyParam) -> NotifyRet {
    match get_notify_sys() {
        Some(func) => unsafe { func(msg, param1, param2) },
        None => 0,
    }
}

#[inline]
pub(crate) fn host_malloc(size: usize) -> *mut u8 {
    notify_sys(NRS_MALLOC, size, 0) as *mut u8
}

#[inline]
pub(crate) fn host_mfree(ptr: *mut u8) {
    if !ptr.is_null() {
        let _ = notify_sys(NRS_MFREE, ptr as usize, 0);
    }
}

#[inline]
pub(crate) fn host_mrealloc(ptr: *mut u8, new_size: usize) -> *mut u8 {
    notify_sys(NRS_MREALLOC, ptr as usize, new_size) as *mut u8
}

#[inline]
pub(crate) fn host_lang_id() -> i32 {
    notify_sys(NAS_GET_LANG_ID, 0, 0) as i32
}

#[inline]
pub(crate) fn host_report_err_cstr(nul_terminated_utf8: &'static [u8]) {
    debug_assert!(
        nul_terminated_utf8.last() == Some(&0),
        "error message slice must be NUL-terminated"
    );
    let _ = notify_sys(NRS_RUNTIME_ERR, nul_terminated_utf8.as_ptr() as usize, 0);
}

#[inline]
pub(crate) fn catch_ffi_or<T, F>(fallback: T, f: F) -> T
where
    F: FnOnce() -> T,
{
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(f)).unwrap_or(fallback)
}

#[inline]
pub(crate) unsafe fn catch_edk_cmd<F>(
    ret_data: *mut MDataInf,
    panic_msg: &'static [u8],
    f: F,
) where
    F: FnOnce(),
{
    if std::panic::catch_unwind(std::panic::AssertUnwindSafe(f)).is_err() {
        let _ = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
            if !ret_data.is_null() {
                ptr::write_unaligned(ret_data, MDataInf::zeroed());
            }
            if is_host_bound() {
                host_report_err_cstr(panic_msg);
            }
        }));
    }
}

// ============================================================================
// Static Library Metadata & Command Table
// ============================================================================

const LIB_NAME_CSTR: &[u8] = b"edk_sample_mobile\0";
const LIB_GUID_CSTR: &[u8] = b"e7f4a2019c834d2eb5a1f078c9324e11\0";

const CMD0_NAME: &[u8] = b"reverse_utf8\0";
const CMD0_DISPLAY: &[u8] = b"\xE7\xBF\xBB\xE8\xBD\xAC\xE6\x96\x87\xE6\x9C\xAC\0"; // 翻转文本
const CMD0_EXPLAIN: &[u8] = b"Reverses UTF-8 scalar values into a host-allocated SDT_TEXT buffer\0";

const CMD1_NAME: &[u8] = b"join_grow_text\0";
const CMD1_DISPLAY: &[u8] = b"\xE6\x8B\xBC\xE6\x8E\xA5\xE6\x96\x87\xE6\x9C\xAC\0"; // 拼接文本
const CMD1_EXPLAIN: &[u8] =
    b"Joins 2+ SDT_TEXT args using dynamic NRS_MREALLOC growth with zero-tail checks\0";

const CMD2_NAME: &[u8] = b"pack_record_bin\0";
const CMD2_DISPLAY: &[u8] = b"\xE6\x89\x93\xE5\x8C\x85\xE8\xAE\xB0\xE5\xBD\x95\0"; // 打包记录
const CMD2_EXPLAIN: &[u8] =
    b"Packs (tag: SDT_TEXT, score: SDT_INT) into an OpenEasy SDT_BIN record buffer\0";

static SAMPLE_COMMANDS: [EdkCmdDescriptor; 3] = [
    EdkCmdDescriptor {
        name: CMD0_NAME.as_ptr() as *const c_char,
        display_name: CMD0_DISPLAY.as_ptr() as *const c_char,
        explain: CMD0_EXPLAIN.as_ptr() as *const c_char,
        ret_type: SDT_TEXT,
        min_args: 1,
        max_args: 1,
        func: edk_cmd_reverse_utf8,
    },
    EdkCmdDescriptor {
        name: CMD1_NAME.as_ptr() as *const c_char,
        display_name: CMD1_DISPLAY.as_ptr() as *const c_char,
        explain: CMD1_EXPLAIN.as_ptr() as *const c_char,
        ret_type: SDT_TEXT,
        min_args: 2,
        max_args: ARGS_VARIADIC,
        func: edk_cmd_join_grow_text,
    },
    EdkCmdDescriptor {
        name: CMD2_NAME.as_ptr() as *const c_char,
        display_name: CMD2_DISPLAY.as_ptr() as *const c_char,
        explain: CMD2_EXPLAIN.as_ptr() as *const c_char,
        ret_type: SDT_BIN,
        min_args: 2,
        max_args: 2,
        func: edk_cmd_pack_record_bin,
    },
];

static SAMPLE_LIB_DESCRIPTOR: EdkLibDescriptor = EdkLibDescriptor {
    format_ver: LIB_FORMAT_VER,
    name: LIB_NAME_CSTR.as_ptr() as *const c_char,
    guid: LIB_GUID_CSTR.as_ptr() as *const c_char,
    major_ver: 1,
    minor_ver: 0,
    os_flags: OS_ALL,
    lang_id: LANG_UTF8,
    notify_lib: NotifyLib,
    cmd_count: SAMPLE_COMMANDS.len() as u32,
    cmds: SAMPLE_COMMANDS.as_ptr(),
};

/// Safe Rust accessor for the static library descriptor (for static/host linking).
#[inline]
pub fn descriptor() -> &'static EdkLibDescriptor {
    &SAMPLE_LIB_DESCRIPTOR
}

// ============================================================================
// Standard EDK C-ABI Exports (`NotifyLib` & `GetNewInf`)
// ============================================================================

/// Standard EDK host-to-library notification entry point.
///
/// - `NL_SYS_NOTIFY_FUNCTION (1)`: Stores the host's `PfnNotifySys` callback
///   from `param1` (rejecting null with `NR_ERR`).
/// - `NL_FREE_LIB_DATA (6)`: Clears the stored host callback and increments
///   the cleanup counter.
///
/// # Safety
/// When `msg == NL_SYS_NOTIFY_FUNCTION`, `param1` must be a valid `PfnNotifySys`
/// function pointer matching the EDK C-ABI.
#[no_mangle]
#[allow(non_snake_case)]
pub unsafe extern "C" fn NotifyLib(msg: i32, param1: usize, _param2: usize) -> usize {
    catch_ffi_or(NR_ERR, || match msg {
        NL_SYS_NOTIFY_FUNCTION => {
            if param1 == 0 {
                return NR_ERR;
            }
            HOST_NOTIFY_SYS.store(param1 as *mut c_void, Ordering::Release);
            LIB_BIND_COUNT.fetch_add(1, Ordering::Relaxed);
            NR_OK
        }
        NL_FREE_LIB_DATA => {
            HOST_NOTIFY_SYS.store(ptr::null_mut(), Ordering::Release);
            LIB_FREE_COUNT.fetch_add(1, Ordering::Relaxed);
            NR_OK
        }
        _ => NR_OK,
    })
}

/// Standard EDK entry point returning the library's compact C-ABI descriptor.
#[no_mangle]
#[allow(non_snake_case)]
pub extern "C" fn GetNewInf() -> *const EdkLibDescriptor {
    catch_ffi_or(ptr::null(), || {
        &SAMPLE_LIB_DESCRIPTOR as *const EdkLibDescriptor
    })
}

#[cfg(test)]
pub(crate) mod tests {
    use super::*;
    use core::ffi::CStr;
    use std::ffi::CString;
    use std::sync::atomic::AtomicBool;
    use std::sync::Mutex;

    pub(crate) static SAMPLE_TEST_LOCK: Mutex<()> = Mutex::new(());
    static MOCK_ERR_RECORDED: AtomicBool = AtomicBool::new(false);

    unsafe extern "C" fn mock_non_utf8_host(
        msg: i32,
        param1: NotifyParam,
        _param2: NotifyParam,
    ) -> NotifyRet {
        match msg {
            NAS_GET_LANG_ID => 1, // LANG_GBK (not LANG_UTF8 == 5)
            NRS_RUNTIME_ERR => {
                if param1 != 0 {
                    let s = CStr::from_ptr(param1 as *const c_char)
                        .to_string_lossy();
                    if s.contains("NAS_GET_LANG_ID") {
                        MOCK_ERR_RECORDED.store(true, Ordering::SeqCst);
                    }
                }
                NR_OK
            }
            _ => 0,
        }
    }

    #[test]
    fn test_descriptor_metadata_is_valid() {
        let ptr = GetNewInf();
        assert!(!ptr.is_null());
        unsafe {
            let desc = &*ptr;
            assert_eq!(desc.format_ver, LIB_FORMAT_VER);
            assert_eq!(CStr::from_ptr(desc.name).to_str().unwrap(), "edk_sample_mobile");
            assert_eq!(CStr::from_ptr(desc.guid).to_str().unwrap().len(), 32);
            assert_eq!(desc.major_ver, 1);
            assert_eq!(desc.minor_ver, 0);
            assert_eq!(desc.lang_id, LANG_UTF8);
            assert_eq!(desc.cmd_count, 3);
            assert!(!desc.cmds.is_null());

            let cmds = core::slice::from_raw_parts(desc.cmds, desc.cmd_count as usize);
            assert_eq!(CStr::from_ptr(cmds[0].name).to_str().unwrap(), "reverse_utf8");
            assert_eq!(cmds[0].ret_type, SDT_TEXT);
            assert_eq!(CStr::from_ptr(cmds[1].name).to_str().unwrap(), "join_grow_text");
            assert_eq!(cmds[1].ret_type, SDT_TEXT);
            assert_eq!(CStr::from_ptr(cmds[2].name).to_str().unwrap(), "pack_record_bin");
            assert_eq!(cmds[2].ret_type, SDT_BIN);
        }
    }

    #[test]
    fn test_notify_lib_rejects_null_callback() {
        let _guard = SAMPLE_TEST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
        unsafe {
            assert_eq!(NotifyLib(NL_SYS_NOTIFY_FUNCTION, 0, 0), NR_ERR);
        }
    }

    #[test]
    fn test_pack_record_bin_enforces_lang_utf8() {
        let _guard = SAMPLE_TEST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
        MOCK_ERR_RECORDED.store(false, Ordering::SeqCst);

        unsafe {
            assert_eq!(
                NotifyLib(
                    NL_SYS_NOTIFY_FUNCTION,
                    mock_non_utf8_host as *const () as usize,
                    0
                ),
                NR_OK
            );
            let tag = CString::new("probe").unwrap();
            let mut args = [
                MDataInf::from_text(tag.as_ptr() as *mut c_char),
                MDataInf::from_int(7),
            ];
            let mut ret = MDataInf::zeroed();
            edk_cmd_pack_record_bin(&mut ret, 2, args.as_mut_ptr());
            assert_eq!({ ret.dt_data_type }, SDT_NULL);
            assert!(MOCK_ERR_RECORDED.load(Ordering::SeqCst));
            assert_eq!(NotifyLib(NL_FREE_LIB_DATA, 0, 0), NR_OK);
        }
    }

    #[test]
    fn test_edk_sample_ffi_boundary_guards_and_panic_isolation() {
        let _guard = SAMPLE_TEST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
        MOCK_ERR_RECORDED.store(false, Ordering::SeqCst);

        // 1. catch_ffi_or isolates panics and returns fallback
        assert_eq!(catch_ffi_or(NR_ERR, || panic!("notify panic")), NR_ERR);
        assert!(catch_ffi_or(ptr::null::<EdkLibDescriptor>(), || {
            panic!("get_new_inf panic")
        })
        .is_null());

        unsafe {
            // 2. Null ret_data / null arg_inf / negative arg_count are safe no-ops
            edk_cmd_reverse_utf8(ptr::null_mut(), 0, ptr::null_mut());
            edk_cmd_join_grow_text(ptr::null_mut(), -1, ptr::null_mut());
            edk_cmd_pack_record_bin(ptr::null_mut(), i32::MIN, ptr::null_mut());

            let mut ret = MDataInf::from_int(123);
            edk_cmd_reverse_utf8(&mut ret, -5, ptr::null_mut());
            assert_eq!({ ret.dt_data_type }, SDT_NULL);

            // 3. catch_edk_cmd resets ret_data to SDT_NULL and reports error on panic
            assert_eq!(
                NotifyLib(
                    NL_SYS_NOTIFY_FUNCTION,
                    mock_non_utf8_host as *const () as usize,
                    0
                ),
                NR_OK
            );
            let mut panic_ret = MDataInf::from_int(999);
            catch_edk_cmd(
                &mut panic_ret,
                b"NAS_GET_LANG_ID: simulated panic in command\0",
                || panic!("simulated command panic"),
            );
            assert_eq!({ panic_ret.dt_data_type }, SDT_NULL);
            assert!(MOCK_ERR_RECORDED.load(Ordering::SeqCst));

            // 4. Invalid UTF-8 in SDT_TEXT argument fails gracefully without panicking
            let bad_utf8: [u8; 3] = [0xFF, 0xFE, 0x00];
            let mut bad_arg = [MDataInf::from_text(bad_utf8.as_ptr() as *mut c_char)];
            let mut utf8_ret = MDataInf::from_int(1);
            edk_cmd_reverse_utf8(&mut utf8_ret, 1, bad_arg.as_mut_ptr());
            assert_eq!({ utf8_ret.dt_data_type }, SDT_NULL);

            assert_eq!(NotifyLib(NL_FREE_LIB_DATA, 0, 0), NR_OK);
        }
    }
}
