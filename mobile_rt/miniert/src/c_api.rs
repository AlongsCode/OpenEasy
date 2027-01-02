//! C-ABI FFI surface for HarmonyOS NAPI, iOS/Swift, C/C++, and generic native callers.
//!
//! Ownership contract:
//! - `miniert_version()` returns a static NUL-terminated UTF-8 string (do NOT free).
//! - All functions returning `*mut c_char` allocate a NUL-terminated UTF-8 C string
//!   whose ownership transfers to the caller; release via `miniert_free_cstr()`.

use core::ffi::{c_char, CStr};
use core::ptr;
use std::ffi::CString;

use crate::abi::{target_arch_name, target_os_name, MiniErtPlatformInfo, LIB_FORMAT_VER, MINIERT_VERSION_STR};
use crate::allocator::alloc_stats;
use crate::crypto_algo::{eval_posture_score_json, sha256_hex};
use crate::edk_loader::{
    format_error_json, invoke_edk_text_command_json, load_edk_library_json, loaded_edk_count,
    parse_edk_args_spec, unload_edk_library,
};
use crate::ffi_guard::{
    catch_cstr_edk_load_json, catch_cstr_error_json, catch_cstr_self_check_json, catch_ffi_or,
    catch_ffi_unit,
};
use crate::notify::run_abi_self_check;

const STATIC_VERSION_CSTR: &[u8] = b"openeasy-miniert 0.1.0\0";

#[inline]
pub(crate) fn string_to_c_ptr(s: String) -> *mut c_char {
    match CString::new(s) {
        Ok(cstr) => cstr.into_raw(),
        Err(nul_err) => {
            // Strip any interior NUL bytes defensively so callers never receive null unexpectedly.
            let cleaned: Vec<u8> = nul_err
                .into_vec()
                .into_iter()
                .filter(|&b| b != 0)
                .collect();
            CString::new(cleaned)
                .map(CString::into_raw)
                .unwrap_or(ptr::null_mut())
        }
    }
}

/// Returns the formatted runtime version string (e.g. for JNI / diagnostic display).
pub fn version_banner() -> String {
    format!(
        "openeasy-miniert/{} ({}/{}, edk-abi={})",
        MINIERT_VERSION_STR,
        target_os_name(),
        target_arch_name(),
        LIB_FORMAT_VER
    )
}

/// Returns a static NUL-terminated version string (`"openeasy-miniert 0.1.0"`).
/// Do NOT pass this pointer to `miniert_free_cstr`.
#[no_mangle]
pub extern "C" fn miniert_version() -> *const c_char {
    catch_ffi_or(STATIC_VERSION_CSTR.as_ptr() as *const c_char, || {
        STATIC_VERSION_CSTR.as_ptr() as *const c_char
    })
}

/// Returns the current MiniERT platform & EDK ABI descriptor by value.
#[no_mangle]
pub extern "C" fn miniert_platform_info() -> MiniErtPlatformInfo {
    catch_ffi_or(MiniErtPlatformInfo::current(), MiniErtPlatformInfo::current)
}

/// Runs MiniERT's end-to-end EDK ABI, allocator, array-free, support-lib bind,
/// and SHA-256 self-check. Returns `1` on pass, `0` on failure.
#[no_mangle]
pub extern "C" fn miniert_abi_self_check() -> i32 {
    catch_ffi_or(0, || {
        if run_abi_self_check().passed {
            1
        } else {
            0
        }
    })
}

/// Runs MiniERT's ABI self-check and returns a heap-allocated JSON report.
/// Caller must release the returned pointer with `miniert_free_cstr`.
#[no_mangle]
pub extern "C" fn miniert_abi_self_check_json() -> *mut c_char {
    catch_cstr_self_check_json("miniert_abi_self_check_json", || {
        string_to_c_ptr(run_abi_self_check().to_json())
    })
}

/// Returns a heap-allocated JSON snapshot of MiniERT's tracked allocator metrics.
/// Caller must release the returned pointer with `miniert_free_cstr`.
#[no_mangle]
pub extern "C" fn miniert_alloc_stats_json() -> *mut c_char {
    catch_cstr_error_json("miniert_alloc_stats_json", || {
        string_to_c_ptr(alloc_stats().to_json())
    })
}

/// Computes the lowercase 64-character SHA-256 hex digest of `data[..len]`.
/// Passing `data == null` with `len == 0` hashes the empty byte slice.
/// Returns null if `len > 0` with `data == null` or if `len > isize::MAX as usize`.
/// Caller must release the returned pointer with `miniert_free_cstr`.
///
/// # Safety
/// If `len > 0`, `data` must be valid for reads of `len` bytes.
#[no_mangle]
pub unsafe extern "C" fn miniert_sha256_hex(data: *const u8, len: usize) -> *mut c_char {
    catch_ffi_or(ptr::null_mut(), || {
        if len == 0 {
            return string_to_c_ptr(sha256_hex(&[]));
        }
        if data.is_null() || len > isize::MAX as usize {
            return ptr::null_mut();
        }
        let slice = core::slice::from_raw_parts(data, len);
        string_to_c_ptr(sha256_hex(slice))
    })
}

/// Evaluates posture biomechanics metrics and returns a heap-allocated JSON string:
/// `{"overall":..,"front":..,"side":..,"grade":"..","engine":"MiniERT-Rust-Native"}`.
/// Caller must release the returned pointer with `miniert_free_cstr`.
#[no_mangle]
pub extern "C" fn miniert_eval_posture_score(
    head_tilt_deg: f64,
    shoulder_diff_pct: f64,
    cva_deg: f64,
    kyphosis_deg: f64,
    pelvic_deg: f64,
) -> *mut c_char {
    catch_cstr_error_json("miniert_eval_posture_score", || {
        let json = eval_posture_score_json(
            head_tilt_deg,
            shoulder_diff_pct,
            cva_deg,
            kyphosis_deg,
            pelvic_deg,
        );
        string_to_c_ptr(json)
    })
}

/// Dynamically loads an EDK support library (`.so` / `.dylib` / `.dll`), binds it
/// to MiniERT via `NL_SYS_NOTIFY_FUNCTION`, and returns a heap-allocated JSON summary.
/// Caller must release the returned pointer with `miniert_free_cstr`.
///
/// # Safety
/// If non-null, `path` must point to a valid NUL-terminated UTF-8 C string.
#[no_mangle]
pub unsafe extern "C" fn miniert_load_edk_lib_json(path: *const c_char) -> *mut c_char {
    catch_cstr_edk_load_json("miniert_load_edk_lib_json", || {
        if path.is_null() {
            return string_to_c_ptr(
                r#"{"ok":false,"handle":0,"error":"EDK library path is null"}"#.to_owned(),
            );
        }
        let path_str = match CStr::from_ptr(path).to_str() {
            Ok(s) => s,
            Err(_) => {
                return string_to_c_ptr(
                    r#"{"ok":false,"handle":0,"error":"EDK library path is not valid UTF-8"}"#
                        .to_owned(),
                );
            }
        };
        string_to_c_ptr(load_edk_library_json(path_str))
    })
}

/// Invokes a text-argument command on a dynamically loaded EDK support library.
///
/// `args_spec` may be null/empty (0 args), a JSON string array (`["a","b"]`), or
/// a `\u{001F}`-separated string. Returns a heap-allocated JSON outcome; release
/// with `miniert_free_cstr`.
///
/// # Safety
/// If non-null, `cmd_name` and `args_spec` must point to valid NUL-terminated UTF-8 strings.
#[no_mangle]
pub unsafe extern "C" fn miniert_invoke_edk_text_cmd_json(
    handle: u64,
    cmd_name: *const c_char,
    args_spec: *const c_char,
) -> *mut c_char {
    catch_cstr_error_json("miniert_invoke_edk_text_cmd_json", || {
        if cmd_name.is_null() {
            return string_to_c_ptr(format_error_json("EDK command name is null"));
        }
        let cmd_str = match CStr::from_ptr(cmd_name).to_str() {
            Ok(s) => s,
            Err(_) => {
                return string_to_c_ptr(format_error_json("EDK command name is not valid UTF-8"));
            }
        };

        let args = if args_spec.is_null() {
            Vec::new()
        } else {
            let raw_args = match CStr::from_ptr(args_spec).to_str() {
                Ok(s) => s,
                Err(_) => {
                    return string_to_c_ptr(format_error_json(
                        "EDK args_spec is not valid UTF-8",
                    ));
                }
            };
            match parse_edk_args_spec(raw_args) {
                Ok(v) => v,
                Err(err) => return string_to_c_ptr(format_error_json(&err)),
            }
        };

        string_to_c_ptr(invoke_edk_text_command_json(handle, cmd_str, &args))
    })
}

/// Unloads a dynamically loaded EDK support library (`NL_FREE_LIB_DATA` + `dlclose`/`FreeLibrary`).
/// Returns `1` on success, `0` if the handle was invalid or unload failed.
#[no_mangle]
pub extern "C" fn miniert_unload_edk_lib(handle: u64) -> i32 {
    catch_ffi_or(0, || {
        if unload_edk_library(handle).is_ok() {
            1
        } else {
            0
        }
    })
}

/// Returns the number of currently loaded EDK support libraries.
#[no_mangle]
pub extern "C" fn miniert_loaded_edk_count() -> i32 {
    catch_ffi_or(0, || loaded_edk_count().min(i32::MAX as usize) as i32)
}

/// Frees a heap-allocated C string previously returned by a `miniert_*` API.
/// Passing a null pointer is a safe no-op.
///
/// # Safety
/// `ptr` must either be null or have been returned by an owning `miniert_*`
/// function and not previously freed.
#[no_mangle]
pub unsafe extern "C" fn miniert_free_cstr(ptr: *mut c_char) {
    catch_ffi_unit(|| {
        if !ptr.is_null() {
            drop(CString::from_raw(ptr));
        }
    });
}
