//! EDK `NotifySys` host callback implementation and support library binder.
//!
//! Provides `mini_ert_notify_sys` compatible with OpenEasy's `edk-abi`
//! protocol (`NRS_MALLOC`, `NRS_MFREE`, `NRS_MREALLOC`, `NRS_FREE_ARY`,
//! `NRS_RUNTIME_ERR`, `NAS_GET_LANG_ID`, `NAS_GET_VER`, `NRS_GET_PRG_TYPE`)
//! plus `miniert_bind_support_lib` so platform-agnostic EDK `.so` libraries
//! bind cleanly to MiniERT.

use core::ffi::c_char;
use core::mem::size_of;
use core::ptr;
use std::ffi::CStr;
use std::sync::atomic::{AtomicU64, Ordering};
use std::sync::{Mutex, OnceLock};

use crate::abi::{
    MiniErtPlatformInfo, NotifyParam, NotifyRet, PfnNotifyLib, PfnNotifySys, DT_IS_ARY,
    ERT_MAJOR_VER, LANG_UTF8, NAS_GET_LANG_ID, NAS_GET_VER, NL_SYS_NOTIFY_FUNCTION, NR_OK,
    NRS_FREE_ARY, NRS_GET_DATA_TYPE_KIND, NRS_GET_PRG_TYPE, NRS_MALLOC, NRS_MFREE, NRS_MREALLOC,
    NRS_RUNTIME_ERR, PT_RELEASE_RUN_VER, SDT_BIN, SDT_TEXT,
};
use crate::allocator::{alloc_stats, mini_block_size, mini_malloc, mini_mfree, mini_mrealloc};
use crate::crypto_algo::sha256_hex;
use crate::ffi_guard::catch_ffi_or;

static LAST_RUNTIME_ERROR: OnceLock<Mutex<Option<String>>> = OnceLock::new();
static RUNTIME_ERR_COUNT: AtomicU64 = AtomicU64::new(0);
static BOUND_SUPPORT_LIBS: AtomicU64 = AtomicU64::new(0);

fn runtime_err_store() -> &'static Mutex<Option<String>> {
    LAST_RUNTIME_ERROR.get_or_init(|| Mutex::new(None))
}

/// Returns the most recent message reported via `NRS_RUNTIME_ERR`, if any.
pub fn last_runtime_error() -> Option<String> {
    runtime_err_store()
        .lock()
        .unwrap_or_else(|e| e.into_inner())
        .clone()
}

/// Clears the stored `NRS_RUNTIME_ERR` message.
pub fn clear_last_runtime_error() {
    *runtime_err_store()
        .lock()
        .unwrap_or_else(|e| e.into_inner()) = None;
}

/// Returns total number of `NRS_RUNTIME_ERR` notifications observed.
pub fn runtime_error_count() -> u64 {
    RUNTIME_ERR_COUNT.load(Ordering::Relaxed)
}

/// Returns total number of EDK support libraries bound via `miniert_bind_support_lib`.
pub fn bound_support_lib_count() -> u64 {
    BOUND_SUPPORT_LIBS.load(Ordering::Relaxed)
}

/// Frees an Easy Language runtime array allocated via `NRS_MALLOC` (`NRS_FREE_ARY`).
///
/// Layout of an Easy Language array buffer:
/// - `[0..4)`: `dims: i32` (number of dimensions, `1..=64`)
/// - `[4 .. 4 + 4*dims)`: `extent[i]: i32` for each dimension
/// - `[4 + 4*dims ..)`: contiguous elements; for `SDT_TEXT` and `SDT_BIN`, each
///   element is a pointer-sized heap address previously allocated via `NRS_MALLOC`.
unsafe fn free_easy_array(data_type: u32, arr_ptr: *mut u8) {
    if arr_ptr.is_null() {
        return;
    }
    let Some(buf_bytes) = mini_block_size(arr_ptr) else {
        return;
    };

    let base_ty = data_type & !DT_IS_ARY;
    if (base_ty == SDT_TEXT || base_ty == SDT_BIN) && buf_bytes >= size_of::<i32>() {
        let dims = ptr::read_unaligned(arr_ptr as *const i32);
        if dims > 0 && dims <= 64 {
            let dims_usize = dims as usize;
            let header_bytes = size_of::<i32>()
                .checked_add(dims_usize.saturating_mul(size_of::<i32>()));
            if let Some(hdr_len) = header_bytes {
                if hdr_len <= buf_bytes {
                    let mut count: usize = 1;
                    let mut valid = true;
                    for i in 0..dims_usize {
                        let d = ptr::read_unaligned((arr_ptr as *const i32).add(1 + i));
                        if d <= 0 {
                            valid = false;
                            break;
                        }
                        match count.checked_mul(d as usize) {
                            Some(next) => count = next,
                            None => {
                                valid = false;
                                break;
                            }
                        }
                    }

                    let total_needed = count
                        .checked_mul(size_of::<*mut u8>())
                        .and_then(|bytes| hdr_len.checked_add(bytes));
                    if valid && total_needed.is_some_and(|n| n <= buf_bytes) {
                        let items_base = arr_ptr.add(hdr_len);
                        for i in 0..count {
                            let elem_ptr = ptr::read_unaligned(
                                items_base.add(i * size_of::<*mut u8>()) as *const *mut u8,
                            );
                            if !elem_ptr.is_null() {
                                mini_mfree(elem_ptr);
                            }
                        }
                    }
                }
            }
        }
    }

    mini_mfree(arr_ptr);
}

/// Primary EDK host notification callback exported by MiniERT.
///
/// # Safety
/// Pointer parameters (`param1` / `param2`) must satisfy the EDK ABI contract
/// for the specified `msg` notification code.
#[no_mangle]
pub unsafe extern "C" fn mini_ert_notify_sys(
    msg: i32,
    param1: NotifyParam,
    param2: NotifyParam,
) -> NotifyRet {
    catch_ffi_or(0, || match msg {
        NRS_MALLOC => mini_malloc(param1) as NotifyRet,
        NRS_MFREE => {
            mini_mfree(param1 as *mut u8);
            NR_OK
        }
        NRS_MREALLOC => mini_mrealloc(param1 as *mut u8, param2) as NotifyRet,
        NRS_FREE_ARY => {
            free_easy_array(param1 as u32, param2 as *mut u8);
            NR_OK
        }
        NAS_GET_LANG_ID => LANG_UTF8 as NotifyRet,
        NAS_GET_VER => ERT_MAJOR_VER as NotifyRet,
        NRS_GET_PRG_TYPE => PT_RELEASE_RUN_VER as NotifyRet,
        NRS_GET_DATA_TYPE_KIND => 0,
        NRS_RUNTIME_ERR => {
            let text = if param1 != 0 {
                CStr::from_ptr(param1 as *const c_char)
                    .to_string_lossy()
                    .into_owned()
            } else {
                String::new()
            };
            RUNTIME_ERR_COUNT.fetch_add(1, Ordering::Relaxed);
            *runtime_err_store()
                .lock()
                .unwrap_or_else(|e| e.into_inner()) = Some(text);
            NR_OK
        }
        _ => 0,
    })
}

/// Binds an EDK support library to MiniERT by sending `NL_SYS_NOTIFY_FUNCTION`
/// with `mini_ert_notify_sys` as `param1`.
///
/// Any platform-agnostic EDK `.so` compiled against `edk-abi` stores this
/// function pointer and transparently routes its `MAlloc` / `MFree` / `MRealloc`
/// / `NAS_GET_LANG_ID` calls into MiniERT's tracked mobile runtime.
///
/// # Safety
/// `notify_lib_fn` must be a valid EDK `PfnNotifyLib` entry point.
pub unsafe fn miniert_bind_support_lib(notify_lib_fn: PfnNotifyLib) -> NotifyRet {
    let ret = notify_lib_fn(
        NL_SYS_NOTIFY_FUNCTION,
        mini_ert_notify_sys as *const () as usize,
        0,
    );
    if ret == NR_OK {
        BOUND_SUPPORT_LIBS.fetch_add(1, Ordering::Relaxed);
    }
    ret
}

// ============================================================================
// End-to-End ABI & Runtime Self-Check
// ============================================================================

/// Structured outcome of MiniERT's runtime ABI self-check.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct AbiSelfCheckReport {
    pub passed: bool,
    pub mdata_layout_ok: bool,
    pub notify_meta_ok: bool,
    pub alloc_lifecycle_ok: bool,
    pub free_ary_ok: bool,
    pub support_lib_bind_ok: bool,
    pub sha256_ok: bool,
    pub platform: MiniErtPlatformInfo,
}

impl AbiSelfCheckReport {
    pub fn to_json(&self) -> String {
        format!(
            "{{\"passed\":{},\"mdata_layout_ok\":{},\"notify_meta_ok\":{},\"alloc_lifecycle_ok\":{},\"free_ary_ok\":{},\"support_lib_bind_ok\":{},\"sha256_ok\":{},\"lib_format_ver\":{},\"pointer_bits\":{},\"mdata_inf_size\":{},\"mdata_inf_dt_offset\":{},\"lang_id\":{},\"prg_type\":{}}}",
            self.passed,
            self.mdata_layout_ok,
            self.notify_meta_ok,
            self.alloc_lifecycle_ok,
            self.free_ary_ok,
            self.support_lib_bind_ok,
            self.sha256_ok,
            self.platform.lib_format_ver,
            self.platform.pointer_bits,
            self.platform.mdata_inf_size,
            self.platform.mdata_inf_dt_offset,
            self.platform.lang_id,
            self.platform.prg_type,
        )
    }
}

/// Runs a zero-leak self-check exercising EDK ABI layout, `mini_ert_notify_sys`,
/// `TrackedAllocator`, `NRS_FREE_ARY`, support-library binding, and SHA-256.
pub fn run_abi_self_check() -> AbiSelfCheckReport {
    let platform = MiniErtPlatformInfo::current();
    let expected_mdata_size = if cfg!(target_pointer_width = "64") {
        20
    } else {
        12
    };
    let expected_dt_offset = if cfg!(target_pointer_width = "64") {
        16
    } else {
        8
    };
    let mdata_layout_ok = platform.mdata_inf_size == expected_mdata_size
        && platform.mdata_inf_dt_offset == expected_dt_offset;

    // 1. Metadata notifications
    let notify_meta_ok = unsafe {
        mini_ert_notify_sys(NAS_GET_LANG_ID, 0, 0) == LANG_UTF8 as usize
            && mini_ert_notify_sys(NAS_GET_VER, 0, 0) == ERT_MAJOR_VER as usize
            && mini_ert_notify_sys(NRS_GET_PRG_TYPE, 0, 0) == PT_RELEASE_RUN_VER as usize
    };

    // 2. Alloc / zero-init / realloc / tail-zero / free lifecycle
    let baseline = alloc_stats();
    let alloc_lifecycle_ok = unsafe {
        let p = mini_ert_notify_sys(NRS_MALLOC, 64, 0) as *mut u8;
        if p.is_null() {
            false
        } else {
            let zeroed_ok = core::slice::from_raw_parts(p, 64).iter().all(|&b| b == 0);
            ptr::write_bytes(p, 0xA5, 64);
            let q = mini_ert_notify_sys(NRS_MREALLOC, p as usize, 192) as *mut u8;
            if q.is_null() {
                mini_ert_notify_sys(NRS_MFREE, p as usize, 0);
                false
            } else {
                let s = core::slice::from_raw_parts(q, 192);
                let head_ok = s[..64].iter().all(|&b| b == 0xA5);
                let tail_ok = s[64..].iter().all(|&b| b == 0);
                mini_ert_notify_sys(NRS_MFREE, q as usize, 0);
                let after = alloc_stats();
                zeroed_ok
                    && head_ok
                    && tail_ok
                    && after.active_blocks == baseline.active_blocks
                    && after.active_bytes == baseline.active_bytes
            }
        }
    };

    // 3. NRS_FREE_ARY on a 1D SDT_TEXT array with 2 heap-allocated strings
    let ary_baseline = alloc_stats();
    let free_ary_ok = unsafe {
        let header_bytes = 4 + 4 + 2 * size_of::<*mut u8>();
        let arr = mini_ert_notify_sys(NRS_MALLOC, header_bytes, 0) as *mut u8;
        let s0 = mini_ert_notify_sys(NRS_MALLOC, 16, 0) as *mut u8;
        let s1 = mini_ert_notify_sys(NRS_MALLOC, 24, 0) as *mut u8;
        if arr.is_null() || s0.is_null() || s1.is_null() {
            if !s0.is_null() {
                mini_ert_notify_sys(NRS_MFREE, s0 as usize, 0);
            }
            if !s1.is_null() {
                mini_ert_notify_sys(NRS_MFREE, s1 as usize, 0);
            }
            if !arr.is_null() {
                mini_ert_notify_sys(NRS_MFREE, arr as usize, 0);
            }
            false
        } else {
            ptr::write_unaligned(arr as *mut i32, 1); // 1 dimension
            ptr::write_unaligned((arr as *mut i32).add(1), 2); // 2 elements
            let items = arr.add(8);
            ptr::write_unaligned(items as *mut *mut u8, s0);
            ptr::write_unaligned(items.add(size_of::<*mut u8>()) as *mut *mut u8, s1);
            mini_ert_notify_sys(NRS_FREE_ARY, (SDT_TEXT | DT_IS_ARY) as usize, arr as usize);
            let after = alloc_stats();
            after.active_blocks == ary_baseline.active_blocks
                && after.active_bytes == ary_baseline.active_bytes
        }
    };

    // 4. Support library binding handshake (NL_SYS_NOTIFY_FUNCTION -> callback uses NRS_MALLOC/MFREE)
    unsafe extern "C" fn mock_edk_lib_notify(
        msg: i32,
        param1: NotifyParam,
        _param2: NotifyParam,
    ) -> NotifyRet {
        catch_ffi_or(crate::abi::NR_ERR, || {
            if msg != NL_SYS_NOTIFY_FUNCTION || param1 == 0 {
                return crate::abi::NR_ERR;
            }
            let sys_fn: PfnNotifySys = core::mem::transmute(param1);
            let lang = sys_fn(NAS_GET_LANG_ID, 0, 0);
            if lang != LANG_UTF8 as usize {
                return crate::abi::NR_ERR;
            }
            let buf = sys_fn(NRS_MALLOC, 32, 0) as *mut u8;
            if buf.is_null() {
                return crate::abi::NR_ERR;
            }
            ptr::write(buf, 0x7F);
            let ok = ptr::read(buf) == 0x7F;
            sys_fn(NRS_MFREE, buf as usize, 0);
            if ok {
                NR_OK
            } else {
                crate::abi::NR_ERR
            }
        })
    }

    let bind_baseline = alloc_stats();
    let support_lib_bind_ok = unsafe {
        let ret = miniert_bind_support_lib(mock_edk_lib_notify);
        let after = alloc_stats();
        ret == NR_OK
            && after.active_blocks == bind_baseline.active_blocks
            && after.active_bytes == bind_baseline.active_bytes
    };

    // 5. SHA-256 NIST vector sanity check ("abc")
    let sha256_ok = sha256_hex(b"abc")
        == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";

    let passed = mdata_layout_ok
        && notify_meta_ok
        && alloc_lifecycle_ok
        && free_ary_ok
        && support_lib_bind_ok
        && sha256_ok;

    AbiSelfCheckReport {
        passed,
        mdata_layout_ok,
        notify_meta_ok,
        alloc_lifecycle_ok,
        free_ary_ok,
        support_lib_bind_ok,
        sha256_ok,
        platform,
    }
}
