//! OpenEasy Mobile — Standalone Zero-Dependency EDK C-ABI Native Plugin Starter.
//!
//! Exports standard OpenEasy EDK entry points (`GetNewInf`, `NotifyLib`) and a
//! sample `PfnExecuteCmd` (`edk_cmd_echo_upper`) that:
//! - Has **ZERO external crate dependencies** (no dependency on `openeasy-miniert`).
//! - Matches the OpenEasy EDK C-ABI byte-for-byte (`edk/include/edk/abi.hpp`,
//!   `edk/rust/crates/edk-abi`, and `mobile_rt/miniert/src/edk_loader.rs`).
//! - Routes all returned heap memory strictly through the host runtime's
//!   `PfnNotifySys` callback (`NRS_MALLOC(2024)` / `NRS_MFREE(2025)`).
//! - Loads dynamically at runtime on Android (JNI) & HarmonyOS (N-API) via
//!   `MiniErtNative.加载EDK支持库(...)` and `MiniErtNative.调用EDK文本命令(...)`.

use core::ffi::{c_char, c_void, CStr};
use core::mem::{offset_of, size_of};
use core::ptr;
use core::slice;
use core::sync::atomic::{AtomicPtr, Ordering};

// ============================================================================
// Minimal Self-Contained OpenEasy EDK C-ABI Definitions
// ============================================================================

pub type DataType = u32;
pub type Dword = u32;
pub type Byte = u8;
pub type Bool = i32;
pub type NotifyRet = usize;
pub type NotifyParam = usize;

/// OpenEasy modern support library format version (`2026_0101`).
pub const LIB_FORMAT_VER: Dword = 2026_0101;
/// UTF-8 string encoding ID (`LANG_UTF8 == 5`).
pub const LANG_UTF8: i32 = 5;
/// Cross-platform OS bitmask (`OS_ALL`).
pub const OS_ALL: Dword = 0xF000_0000;

#[inline]
pub const fn make_sdt(lo: Byte, hi: Byte) -> DataType {
    (0x8000u32 << 16) | ((hi as u32) << 8) | (lo as u32)
}

pub const SDT_NULL: DataType = 0;
pub const SDT_TEXT: DataType = make_sdt(4, 0);

/// Host -> Library: inject `PfnNotifySys` callback in `param1`.
pub const NL_SYS_NOTIFY_FUNCTION: i32 = 1;
/// Host -> Library: release library-owned resources before unload.
pub const NL_FREE_LIB_DATA: i32 = 6;

/// Library -> Host: allocate zero-initialized host heap memory.
pub const NRS_MALLOC: i32 = 2024;
/// Library -> Host: free host heap memory allocated via `NRS_MALLOC`.
pub const NRS_MFREE: i32 = 2025;
/// Library -> Host: report a UTF-8 NUL-terminated runtime error message.
pub const NRS_RUNTIME_ERR: i32 = 2027;

pub const NR_OK: NotifyRet = 0;
pub const NR_ERR: NotifyRet = !0usize;

pub type PfnNotifySys =
    unsafe extern "C" fn(msg: i32, param1: NotifyParam, param2: NotifyParam) -> NotifyRet;
pub type PfnNotifyLib =
    unsafe extern "C" fn(msg: i32, param1: NotifyParam, param2: NotifyParam) -> NotifyRet;
pub type PfnExecuteCmd =
    unsafe extern "C" fn(ret_data: *mut MDataInf, arg_count: i32, arg_inf: *mut MDataInf);

#[repr(C)]
#[derive(Copy, Clone, Debug, Default, PartialEq, Eq)]
pub struct UnitRef {
    pub form_id: Dword,
    pub unit_id: Dword,
}

#[repr(C)]
#[derive(Copy, Clone, Debug, Default, PartialEq, Eq)]
pub struct StatementCallData {
    pub sub_code_adr: usize,
    pub sub_ebp: usize,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub union MDataValue {
    pub int_val: i32,
    pub int64_val: i64,
    pub double_val: f64,
    pub bool_val: Bool,
    pub text_ptr: *mut c_char,
    pub bin_ptr: *mut Byte,
    pub statement: StatementCallData,
    pub unit: UnitRef,
    pub compound_data: *mut c_void,
}

impl MDataValue {
    #[inline]
    pub const fn zeroed() -> Self {
        Self {
            statement: StatementCallData {
                sub_code_adr: 0,
                sub_ebp: 0,
            },
        }
    }
}

/// Easy Language runtime parameter / return value slot (`MDATA_INF`).
///
/// Packed to 1-byte alignment to match `edk/include/edk/abi.hpp`:
/// - 32-bit: 12 bytes (`dt_data_type` at `+8`)
/// - 64-bit: 20 bytes (`dt_data_type` at `+16`)
#[repr(C, packed(1))]
#[derive(Copy, Clone)]
pub struct MDataInf {
    pub value: MDataValue,
    pub dt_data_type: DataType,
}

impl MDataInf {
    #[inline]
    pub const fn zeroed() -> Self {
        Self {
            value: MDataValue::zeroed(),
            dt_data_type: SDT_NULL,
        }
    }

    #[inline]
    pub const fn from_text(ptr: *mut c_char) -> Self {
        Self {
            value: MDataValue { text_ptr: ptr },
            dt_data_type: SDT_TEXT,
        }
    }
}

/// Compact C-ABI descriptor for an exported EDK command.
#[repr(C)]
#[derive(Copy, Clone)]
pub struct EdkCmdDescriptor {
    pub name: *const c_char,
    pub display_name: *const c_char,
    pub explain: *const c_char,
    pub ret_type: DataType,
    pub min_args: u16,
    pub max_args: u16,
    pub func: PfnExecuteCmd,
}

// SAFETY: `EdkCmdDescriptor` holds only static C-string pointers and stateless C function pointers.
unsafe impl Sync for EdkCmdDescriptor {}

/// Compact C-ABI support library descriptor returned by `GetNewInf()`.
#[repr(C)]
#[derive(Copy, Clone)]
pub struct EdkLibDescriptor {
    pub format_ver: Dword,
    pub name: *const c_char,
    pub guid: *const c_char,
    pub major_ver: u16,
    pub minor_ver: u16,
    pub os_flags: Dword,
    pub lang_id: i32,
    pub notify_lib: PfnNotifyLib,
    pub cmd_count: u32,
    pub cmds: *const EdkCmdDescriptor,
}

// SAFETY: `EdkLibDescriptor` references immutable static metadata and C function pointers.
unsafe impl Sync for EdkLibDescriptor {}

// Compile-time ABI layout assertions matching `mobile_rt/miniert/src/edk_loader.rs`.
const _: () = {
    assert!(size_of::<NotifyRet>() == size_of::<*const c_void>());
    assert!(size_of::<NotifyParam>() == size_of::<*const c_void>());
    assert!(size_of::<UnitRef>() == 8);
    assert!(LIB_FORMAT_VER == 2026_0101);
    assert!(LANG_UTF8 == 5);
    assert!(NL_SYS_NOTIFY_FUNCTION == 1);
    assert!(NL_FREE_LIB_DATA == 6);
    assert!(NRS_MALLOC == 2024);
    assert!(NRS_MFREE == 2025);
    assert!(NRS_RUNTIME_ERR == 2027);
    assert!(SDT_TEXT == 0x8000_0004);
    assert!(offset_of!(EdkCmdDescriptor, name) == 0);
    assert!(offset_of!(EdkLibDescriptor, format_ver) == 0);
};

#[cfg(target_pointer_width = "32")]
const _: () = {
    assert!(size_of::<MDataValue>() == 8);
    assert!(size_of::<MDataInf>() == 12);
    assert!(offset_of!(MDataInf, dt_data_type) == 8);
};

#[cfg(target_pointer_width = "64")]
const _: () = {
    assert!(size_of::<MDataValue>() == 16);
    assert!(size_of::<MDataInf>() == 20);
    assert!(offset_of!(MDataInf, dt_data_type) == 16);
};

// ============================================================================
// Host `PfnNotifySys` Binding & Memory Routing (`NRS_MALLOC` / `NRS_MFREE`)
// ============================================================================

static HOST_NOTIFY_SYS: AtomicPtr<c_void> = AtomicPtr::new(ptr::null_mut());

#[inline]
fn get_notify_sys() -> Option<PfnNotifySys> {
    let raw = HOST_NOTIFY_SYS.load(Ordering::Acquire);
    if raw.is_null() {
        None
    } else {
        // SAFETY: `HOST_NOTIFY_SYS` is only populated by a valid `PfnNotifySys`
        // supplied by the MiniERT host via `NL_SYS_NOTIFY_FUNCTION`.
        Some(unsafe { core::mem::transmute::<*mut c_void, PfnNotifySys>(raw) })
    }
}

#[inline]
fn notify_sys(msg: i32, param1: NotifyParam, param2: NotifyParam) -> NotifyRet {
    match get_notify_sys() {
        Some(func) => unsafe { func(msg, param1, param2) },
        None => 0,
    }
}

/// Allocates zero-initialized memory owned by the host runtime (`NRS_MALLOC = 2024`).
#[inline]
pub fn host_malloc(size: usize) -> *mut u8 {
    notify_sys(NRS_MALLOC, size, 0) as *mut u8
}

/// Frees memory previously allocated via `host_malloc` (`NRS_MFREE = 2025`).
#[inline]
pub fn host_mfree(ptr: *mut u8) {
    if !ptr.is_null() {
        let _ = notify_sys(NRS_MFREE, ptr as usize, 0);
    }
}

#[inline]
fn host_report_err(nul_terminated_utf8: &'static [u8]) {
    debug_assert_eq!(nul_terminated_utf8.last(), Some(&0));
    let _ = notify_sys(NRS_RUNTIME_ERR, nul_terminated_utf8.as_ptr() as usize, 0);
}

// ============================================================================
// Sample EDK Command: `edk_cmd_echo_upper`
// ============================================================================

/// Sample EDK command `echo_upper(text: SDT_TEXT) -> SDT_TEXT`.
///
/// Converts ASCII letters (`a`..`z`) in the input UTF-8 string to uppercase while
/// preserving all multi-byte Unicode / Chinese characters verbatim. Output memory
/// is allocated exclusively via host `NRS_MALLOC(2024)` (and released via
/// `NRS_MFREE(2025)` on any internal error path or by the host after decoding).
///
/// # Safety
/// - `ret_data` must be null or point to a valid writable `MDataInf` slot.
/// - When `arg_count > 0`, `arg_inf` must point to `arg_count` valid `MDataInf` slots.
#[no_mangle]
pub unsafe extern "C" fn edk_cmd_echo_upper(
    ret_data: *mut MDataInf,
    arg_count: i32,
    arg_inf: *mut MDataInf,
) {
    if ret_data.is_null() {
        return;
    }
    ptr::write_unaligned(ret_data, MDataInf::zeroed());

    if get_notify_sys().is_none() {
        return;
    }

    if arg_count != 1 || arg_inf.is_null() {
        host_report_err(b"edk_cmd_echo_upper: expected exactly 1 SDT_TEXT argument\0");
        return;
    }

    let arg0 = ptr::read_unaligned(arg_inf);
    let dt0 = { arg0.dt_data_type };
    if dt0 != SDT_TEXT {
        host_report_err(b"edk_cmd_echo_upper: argument 0 must be SDT_TEXT\0");
        return;
    }

    let text_ptr = { arg0.value.text_ptr };
    let input = if text_ptr.is_null() {
        ""
    } else {
        match CStr::from_ptr(text_ptr).to_str() {
            Ok(s) => s,
            Err(_) => {
                host_report_err(b"edk_cmd_echo_upper: invalid UTF-8 input\0");
                return;
            }
        }
    };

    let bytes = input.as_bytes();
    let Some(alloc_len) = bytes.len().checked_add(1) else {
        host_report_err(b"edk_cmd_echo_upper: buffer length overflow\0");
        return;
    };

    let out_buf = host_malloc(alloc_len);
    if out_buf.is_null() {
        host_report_err(b"edk_cmd_echo_upper: NRS_MALLOC returned null\0");
        return;
    }

    // Verify the MiniERT `NRS_MALLOC` zero-initialization guarantee; clean up via `NRS_MFREE` if violated.
    if slice::from_raw_parts(out_buf, alloc_len)
        .iter()
        .any(|&b| b != 0)
    {
        host_mfree(out_buf);
        host_report_err(b"edk_cmd_echo_upper: NRS_MALLOC buffer was not zero-initialized\0");
        return;
    }

    for (i, &b) in bytes.iter().enumerate() {
        *out_buf.add(i) = b.to_ascii_uppercase();
    }
    *out_buf.add(bytes.len()) = 0;

    ptr::write_unaligned(ret_data, MDataInf::from_text(out_buf as *mut c_char));
}

// ============================================================================
// Static Library Descriptor & Standard Exports (`GetNewInf` & `NotifyLib`)
// ============================================================================

const LIB_NAME_CSTR: &[u8] = b"edk_plugin_starter\0";
const LIB_GUID_CSTR: &[u8] = b"9c3e5a7104b24f88a6d1c052e7b91401\0";

const CMD0_NAME: &[u8] = b"echo_upper\0";
const CMD0_DISPLAY: &[u8] = "\u{56DE}\u{663E}\u{5927}\u{5199}\0".as_bytes(); // 回显大写
const CMD0_EXPLAIN: &[u8] =
    b"Echoes UTF-8 text with ASCII letters uppercased via host NRS_MALLOC(2024)\0";

static PLUGIN_COMMANDS: [EdkCmdDescriptor; 1] = [EdkCmdDescriptor {
    name: CMD0_NAME.as_ptr() as *const c_char,
    display_name: CMD0_DISPLAY.as_ptr() as *const c_char,
    explain: CMD0_EXPLAIN.as_ptr() as *const c_char,
    ret_type: SDT_TEXT,
    min_args: 1,
    max_args: 1,
    func: edk_cmd_echo_upper,
}];

static PLUGIN_DESCRIPTOR: EdkLibDescriptor = EdkLibDescriptor {
    format_ver: LIB_FORMAT_VER,
    name: LIB_NAME_CSTR.as_ptr() as *const c_char,
    guid: LIB_GUID_CSTR.as_ptr() as *const c_char,
    major_ver: 1,
    minor_ver: 0,
    os_flags: OS_ALL,
    lang_id: LANG_UTF8,
    notify_lib: NotifyLib,
    cmd_count: PLUGIN_COMMANDS.len() as u32,
    cmds: PLUGIN_COMMANDS.as_ptr(),
};

/// Standard OpenEasy EDK entry point returning the static library descriptor.
#[no_mangle]
#[allow(non_snake_case)]
pub extern "C" fn GetNewInf() -> *const EdkLibDescriptor {
    &PLUGIN_DESCRIPTOR as *const EdkLibDescriptor
}

/// Standard OpenEasy EDK host-to-library lifecycle notification entry point.
///
/// # Safety
/// When `msg == NL_SYS_NOTIFY_FUNCTION`, `param1` must be a valid `PfnNotifySys` pointer.
#[no_mangle]
#[allow(non_snake_case)]
pub unsafe extern "C" fn NotifyLib(msg: i32, param1: usize, _param2: usize) -> usize {
    match msg {
        NL_SYS_NOTIFY_FUNCTION => {
            if param1 == 0 {
                return NR_ERR;
            }
            HOST_NOTIFY_SYS.store(param1 as *mut c_void, Ordering::Release);
            NR_OK
        }
        NL_FREE_LIB_DATA => {
            HOST_NOTIFY_SYS.store(ptr::null_mut(), Ordering::Release);
            NR_OK
        }
        _ => NR_OK,
    }
}

// ============================================================================
// Unit Tests (Simulated MiniERT Host Tracking `NRS_MALLOC` / `NRS_MFREE`)
// ============================================================================

#[cfg(test)]
mod tests {
    use super::*;
    use std::alloc::{alloc_zeroed, dealloc, Layout};
    use std::collections::HashMap;
    use std::ffi::CString;
    use std::sync::{Mutex, OnceLock};

    static TEST_LOCK: Mutex<()> = Mutex::new(());
    static ALLOC_MAP: OnceLock<Mutex<HashMap<usize, Layout>>> = OnceLock::new();
    static LAST_ERR: OnceLock<Mutex<Option<String>>> = OnceLock::new();

    fn alloc_map() -> &'static Mutex<HashMap<usize, Layout>> {
        ALLOC_MAP.get_or_init(|| Mutex::new(HashMap::new()))
    }

    fn last_err() -> &'static Mutex<Option<String>> {
        LAST_ERR.get_or_init(|| Mutex::new(None))
    }

    fn active_alloc_count() -> usize {
        alloc_map().lock().unwrap_or_else(|e| e.into_inner()).len()
    }

    unsafe extern "C" fn mock_miniert_notify_sys(
        msg: i32,
        param1: NotifyParam,
        _param2: NotifyParam,
    ) -> NotifyRet {
        match msg {
            NRS_MALLOC => {
                let size = param1.max(1);
                let Ok(layout) = Layout::from_size_align(size, 8) else {
                    return 0;
                };
                let ptr = alloc_zeroed(layout);
                if !ptr.is_null() {
                    alloc_map()
                        .lock()
                        .unwrap_or_else(|e| e.into_inner())
                        .insert(ptr as usize, layout);
                }
                ptr as usize
            }
            NRS_MFREE => {
                if param1 != 0 {
                    let removed = alloc_map()
                        .lock()
                        .unwrap_or_else(|e| e.into_inner())
                        .remove(&param1);
                    if let Some(layout) = removed {
                        dealloc(param1 as *mut u8, layout);
                    }
                }
                NR_OK
            }
            NRS_RUNTIME_ERR => {
                let text = if param1 == 0 {
                    String::new()
                } else {
                    CStr::from_ptr(param1 as *const c_char)
                        .to_string_lossy()
                        .into_owned()
                };
                *last_err().lock().unwrap_or_else(|e| e.into_inner()) = Some(text);
                NR_OK
            }
            _ => 0,
        }
    }

    #[test]
    fn test_get_new_inf_descriptor_metadata() {
        let ptr = GetNewInf();
        assert!(!ptr.is_null());
        unsafe {
            let desc = &*ptr;
            assert_eq!(desc.format_ver, LIB_FORMAT_VER);
            assert_eq!(
                CStr::from_ptr(desc.name).to_str().unwrap(),
                "edk_plugin_starter"
            );
            assert_eq!(CStr::from_ptr(desc.guid).to_str().unwrap().len(), 32);
            assert_eq!(desc.major_ver, 1);
            assert_eq!(desc.minor_ver, 0);
            assert_eq!(desc.lang_id, LANG_UTF8);
            assert_eq!(desc.cmd_count, 1);
            assert!(!desc.cmds.is_null());

            let cmds = slice::from_raw_parts(desc.cmds, desc.cmd_count as usize);
            assert_eq!(CStr::from_ptr(cmds[0].name).to_str().unwrap(), "echo_upper");
            assert_eq!(
                CStr::from_ptr(cmds[0].display_name).to_str().unwrap(),
                "\u{56DE}\u{663E}\u{5927}\u{5199}"
            );
            assert_eq!(cmds[0].ret_type, SDT_TEXT);
            assert_eq!(cmds[0].min_args, 1);
            assert_eq!(cmds[0].max_args, 1);
        }
    }

    #[test]
    fn test_notify_lib_rejects_null_and_cleans_up() {
        let _guard = TEST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
        unsafe {
            assert_eq!(NotifyLib(NL_SYS_NOTIFY_FUNCTION, 0, 0), NR_ERR);
            assert_eq!(
                NotifyLib(
                    NL_SYS_NOTIFY_FUNCTION,
                    mock_miniert_notify_sys as *const () as usize,
                    0
                ),
                NR_OK
            );
            assert!(get_notify_sys().is_some());
            assert_eq!(NotifyLib(NL_FREE_LIB_DATA, 0, 0), NR_OK);
            assert!(get_notify_sys().is_none());
        }
    }

    #[test]
    fn test_edk_cmd_echo_upper_routes_host_malloc_and_mfree_without_leaks() {
        let _guard = TEST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
        *last_err().lock().unwrap_or_else(|e| e.into_inner()) = None;
        let baseline = active_alloc_count();

        unsafe {
            assert_eq!(
                NotifyLib(
                    NL_SYS_NOTIFY_FUNCTION,
                    mock_miniert_notify_sys as *const () as usize,
                    0
                ),
                NR_OK
            );

            let input = CString::new("Hello \u{6613}\u{955C} mobile-rt 2026!").unwrap();
            let mut arg = MDataInf::from_text(input.as_ptr() as *mut c_char);
            let mut ret = MDataInf::zeroed();

            edk_cmd_echo_upper(&mut ret, 1, &mut arg);

            assert_eq!({ ret.dt_data_type }, SDT_TEXT);
            let out_ptr = { ret.value.text_ptr };
            assert!(!out_ptr.is_null());
            assert_eq!(active_alloc_count(), baseline + 1);

            let result = CStr::from_ptr(out_ptr).to_str().unwrap().to_owned();
            assert_eq!(result, "HELLO \u{6613}\u{955C} MOBILE-RT 2026!");

            // Simulate MiniERT host releasing returned SDT_TEXT via NRS_MFREE(2025).
            host_mfree(out_ptr as *mut u8);
            assert_eq!(active_alloc_count(), baseline);

            assert_eq!(NotifyLib(NL_FREE_LIB_DATA, 0, 0), NR_OK);
        }
    }

    #[test]
    fn test_edk_cmd_echo_upper_reports_invalid_args_with_zero_leaks() {
        let _guard = TEST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
        *last_err().lock().unwrap_or_else(|e| e.into_inner()) = None;
        let baseline = active_alloc_count();

        unsafe {
            assert_eq!(
                NotifyLib(
                    NL_SYS_NOTIFY_FUNCTION,
                    mock_miniert_notify_sys as *const () as usize,
                    0
                ),
                NR_OK
            );

            let mut ret = MDataInf::zeroed();
            edk_cmd_echo_upper(&mut ret, 0, ptr::null_mut());

            assert_eq!({ ret.dt_data_type }, SDT_NULL);
            assert_eq!(active_alloc_count(), baseline);
            let err_msg = last_err()
                .lock()
                .unwrap_or_else(|e| e.into_inner())
                .clone()
                .unwrap_or_default();
            assert!(err_msg.contains("expected exactly 1 SDT_TEXT argument"));

            assert_eq!(NotifyLib(NL_FREE_LIB_DATA, 0, 0), NR_OK);
        }
    }
}
