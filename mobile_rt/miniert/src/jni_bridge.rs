//! Zero-dependency raw JNI 1.6 bridge for `com.openeasy.mobile.core.MiniErtNative`.
//!
//! All `JNINativeInterface` vtable slot offsets are verified at compile time
//! against Android NDK r27d `sysroot/usr/include/jni.h`:
//! - `GetVersion`                = index 4
//! - `NewStringUTF`              = index 167
//! - `GetStringUTFLength`        = index 168
//! - `GetStringUTFChars`         = index 169
//! - `ReleaseStringUTFChars`     = index 170
//! - `GetArrayLength`            = index 171
//! - `GetByteArrayElements`      = index 184
//! - `ReleaseByteArrayElements`  = index 192
//! - Total entries               = 233

use core::any::Any;
use core::ffi::{c_char, c_void, CStr};
use core::mem::{offset_of, size_of};
use core::ptr;
use std::ffi::CString;

use crate::allocator::alloc_stats;
use crate::c_api::version_banner;
use crate::crypto_algo::{eval_posture_score_json, sha256_hex};
use crate::edk_loader::{
    format_error_json, invoke_edk_text_command_json, load_edk_library_json, loaded_edk_count,
    parse_edk_args_spec, unload_edk_library,
};
use crate::ffi_guard::{
    catch_ffi_else, catch_ffi_or, catch_ffi_unit, format_edk_load_panic_json,
    format_panic_error_json, format_self_check_panic_json,
};
use crate::notify::run_abi_self_check;

// ============================================================================
// Primitive JNI Types & Constants (matching NDK jni.h)
// ============================================================================

pub type JBoolean = u8;
pub type JByte = i8;
pub type JInt = i32;
pub type JLong = i64;
pub type JSize = JInt;
pub type JFloat = f32;
pub type JDouble = f64;

pub type JObject = *mut c_void;
pub type JClass = JObject;
pub type JString = JObject;
pub type JArray = JObject;
pub type JByteArray = JArray;

pub const JNI_FALSE: JBoolean = 0;
pub const JNI_TRUE: JBoolean = 1;
pub const JNI_VERSION_1_6: JInt = 0x0001_0006;
/// Release array elements without copying back changes (read-only access).
pub const JNI_ABORT: JInt = 2;

pub const JNI_IDX_GET_VERSION: usize = 4;
pub const JNI_IDX_NEW_STRING_UTF: usize = 167;
pub const JNI_IDX_GET_STRING_UTF_LENGTH: usize = 168;
pub const JNI_IDX_GET_STRING_UTF_CHARS: usize = 169;
pub const JNI_IDX_RELEASE_STRING_UTF_CHARS: usize = 170;
pub const JNI_IDX_GET_ARRAY_LENGTH: usize = 171;
pub const JNI_IDX_GET_BYTE_ARRAY_ELEMENTS: usize = 184;
pub const JNI_IDX_RELEASE_BYTE_ARRAY_ELEMENTS: usize = 192;
pub const JNI_NATIVE_INTERFACE_ENTRIES: usize = 233;

/// In C (`jni.h`): `typedef const struct JNINativeInterface* JNIEnv;`
/// Therefore `JNIEnv*` passed into every JNI native function is `*mut JNIEnv`
/// (i.e. `*mut *const JNINativeInterface`).
pub type JNIEnv = *const JNINativeInterface;

pub type PfnGetVersion = unsafe extern "system" fn(env: *mut JNIEnv) -> JInt;
pub type PfnNewStringUtf =
    unsafe extern "system" fn(env: *mut JNIEnv, utf: *const c_char) -> JString;
pub type PfnGetStringUtfLength =
    unsafe extern "system" fn(env: *mut JNIEnv, string: JString) -> JSize;
pub type PfnGetStringUtfChars = unsafe extern "system" fn(
    env: *mut JNIEnv,
    string: JString,
    is_copy: *mut JBoolean,
) -> *const c_char;
pub type PfnReleaseStringUtfChars = unsafe extern "system" fn(
    env: *mut JNIEnv,
    string: JString,
    utf: *const c_char,
);
pub type PfnGetArrayLength =
    unsafe extern "system" fn(env: *mut JNIEnv, array: JArray) -> JSize;
pub type PfnGetByteArrayElements = unsafe extern "system" fn(
    env: *mut JNIEnv,
    array: JByteArray,
    is_copy: *mut JBoolean,
) -> *mut JByte;
pub type PfnReleaseByteArrayElements = unsafe extern "system" fn(
    env: *mut JNIEnv,
    array: JByteArray,
    elems: *mut JByte,
    mode: JInt,
);

/// Minimal layout-exact `JNINativeInterface` vtable matching JNI 1.6 (`jni.h`).
#[repr(C)]
pub struct JNINativeInterface {
    pub _pad0: [*const c_void; 4], // 0..4 (reserved0..3)
    pub get_version: PfnGetVersion, // 4
    pub _pad1: [*const c_void; 162], // 5..167
    pub new_string_utf: PfnNewStringUtf, // 167
    pub get_string_utf_length: PfnGetStringUtfLength, // 168
    pub get_string_utf_chars: PfnGetStringUtfChars, // 169
    pub release_string_utf_chars: PfnReleaseStringUtfChars, // 170
    pub get_array_length: PfnGetArrayLength, // 171
    pub _pad3: [*const c_void; 12], // 172..184
    pub get_byte_array_elements: PfnGetByteArrayElements, // 184
    pub _pad4: [*const c_void; 7], // 185..192
    pub release_byte_array_elements: PfnReleaseByteArrayElements, // 192
    pub _pad5: [*const c_void; 40], // 193..233
}

// Compile-time vtable index verification against Android NDK r27d jni.h
const _: () = {
    let ptr_sz = size_of::<*const c_void>();
    assert!(offset_of!(JNINativeInterface, get_version) == JNI_IDX_GET_VERSION * ptr_sz);
    assert!(offset_of!(JNINativeInterface, new_string_utf) == JNI_IDX_NEW_STRING_UTF * ptr_sz);
    assert!(
        offset_of!(JNINativeInterface, get_string_utf_length)
            == JNI_IDX_GET_STRING_UTF_LENGTH * ptr_sz
    );
    assert!(
        offset_of!(JNINativeInterface, get_string_utf_chars)
            == JNI_IDX_GET_STRING_UTF_CHARS * ptr_sz
    );
    assert!(
        offset_of!(JNINativeInterface, release_string_utf_chars)
            == JNI_IDX_RELEASE_STRING_UTF_CHARS * ptr_sz
    );
    assert!(offset_of!(JNINativeInterface, get_array_length) == JNI_IDX_GET_ARRAY_LENGTH * ptr_sz);
    assert!(
        offset_of!(JNINativeInterface, get_byte_array_elements)
            == JNI_IDX_GET_BYTE_ARRAY_ELEMENTS * ptr_sz
    );
    assert!(
        offset_of!(JNINativeInterface, release_byte_array_elements)
            == JNI_IDX_RELEASE_BYTE_ARRAY_ELEMENTS * ptr_sz
    );
    assert!(size_of::<JNINativeInterface>() == JNI_NATIVE_INTERFACE_ENTRIES * ptr_sz);
};

/// Decodes standard UTF-8 or JNI Modified UTF-8 (CESU-8 surrogate pairs + `C0 80`) into a `String`.
pub(crate) fn decode_mutf8(bytes: &[u8]) -> String {
    if let Ok(s) = core::str::from_utf8(bytes) {
        return s.to_owned();
    }

    let mut out = String::with_capacity(bytes.len());
    let mut i = 0usize;
    while i < bytes.len() {
        let b0 = bytes[i];
        if b0 < 0x80 {
            out.push(b0 as char);
            i += 1;
        } else if b0 == 0xC0 && i + 1 < bytes.len() && bytes[i + 1] == 0x80 {
            // Modified UTF-8 NUL encoding.
            out.push('\0');
            i += 2;
        } else if (b0 & 0xE0) == 0xC0 && i + 1 < bytes.len() {
            let b1 = bytes[i + 1];
            let cp = (((b0 & 0x1F) as u32) << 6) | ((b1 & 0x3F) as u32);
            out.push(char::from_u32(cp).unwrap_or(char::REPLACEMENT_CHARACTER));
            i += 2;
        } else if (b0 & 0xF0) == 0xE0 && i + 2 < bytes.len() {
            let b1 = bytes[i + 1];
            let b2 = bytes[i + 2];
            let u1 = (((b0 & 0x0F) as u32) << 12)
                | (((b1 & 0x3F) as u32) << 6)
                | ((b2 & 0x3F) as u32);
            if (0xD800..=0xDBFF).contains(&u1)
                && i + 5 < bytes.len()
                && (bytes[i + 3] & 0xF0) == 0xE0
            {
                let u2 = (((bytes[i + 3] & 0x0F) as u32) << 12)
                    | (((bytes[i + 4] & 0x3F) as u32) << 6)
                    | ((bytes[i + 5] & 0x3F) as u32);
                if (0xDC00..=0xDFFF).contains(&u2) {
                    let cp = 0x10000 + (((u1 - 0xD800) << 10) | (u2 - 0xDC00));
                    out.push(char::from_u32(cp).unwrap_or(char::REPLACEMENT_CHARACTER));
                    i += 6;
                    continue;
                }
            }
            out.push(char::from_u32(u1).unwrap_or(char::REPLACEMENT_CHARACTER));
            i += 3;
        } else {
            out.push(char::REPLACEMENT_CHARACTER);
            i += 1;
        }
    }
    out
}

#[inline]
unsafe fn has_valid_jni_env(env: *mut JNIEnv) -> bool {
    !env.is_null() && !(*env).is_null()
}

/// RAII guard for JNI `GetStringUTFChars` / `ReleaseStringUTFChars`.
/// Ensures the JVM string buffer is always released on normal return or panic unwind.
struct JniStringCharsGuard {
    env: *mut JNIEnv,
    vtable: *const JNINativeInterface,
    jstr: JString,
    chars: *const c_char,
}

impl JniStringCharsGuard {
    #[inline]
    unsafe fn acquire(env: *mut JNIEnv, jstr: JString) -> Option<Self> {
        if !has_valid_jni_env(env) || jstr.is_null() {
            return None;
        }
        let vtable = *env;
        let chars = ((*vtable).get_string_utf_chars)(env, jstr, ptr::null_mut());
        if chars.is_null() {
            return None;
        }
        Some(Self {
            env,
            vtable,
            jstr,
            chars,
        })
    }

    #[inline]
    fn as_ptr(&self) -> *const c_char {
        self.chars
    }
}

impl Drop for JniStringCharsGuard {
    fn drop(&mut self) {
        let env = self.env;
        let vtable = self.vtable;
        let jstr = self.jstr;
        let chars = self.chars;
        catch_ffi_unit(|| unsafe {
            ((*vtable).release_string_utf_chars)(env, jstr, chars);
        });
    }
}

/// RAII guard for JNI `GetByteArrayElements` / `ReleaseByteArrayElements(..., JNI_ABORT)`.
/// Ensures the JVM byte array buffer is always released on normal return or panic unwind.
struct JniByteArrayElementsGuard {
    env: *mut JNIEnv,
    vtable: *const JNINativeInterface,
    array: JByteArray,
    elems: *mut JByte,
}

impl JniByteArrayElementsGuard {
    #[inline]
    unsafe fn acquire(env: *mut JNIEnv, array: JByteArray) -> Option<Self> {
        if !has_valid_jni_env(env) || array.is_null() {
            return None;
        }
        let vtable = *env;
        let elems = ((*vtable).get_byte_array_elements)(env, array, ptr::null_mut());
        if elems.is_null() {
            return None;
        }
        Some(Self {
            env,
            vtable,
            array,
            elems,
        })
    }

    #[inline]
    fn as_ptr(&self) -> *const u8 {
        self.elems as *const u8
    }
}

impl Drop for JniByteArrayElementsGuard {
    fn drop(&mut self) {
        let env = self.env;
        let vtable = self.vtable;
        let array = self.array;
        let elems = self.elems;
        catch_ffi_unit(|| unsafe {
            ((*vtable).release_byte_array_elements)(env, array, elems, JNI_ABORT);
        });
    }
}

/// Borrows the Modified UTF-8 bytes of a `JString` under an RAII release guard.
#[inline]
pub(crate) unsafe fn with_jni_string_chars<R, F>(
    env: *mut JNIEnv,
    jstr: JString,
    f: F,
) -> Option<R>
where
    F: FnOnce(&[u8]) -> R,
{
    let guard = JniStringCharsGuard::acquire(env, jstr)?;
    let bytes = CStr::from_ptr(guard.as_ptr()).to_bytes();
    let result = f(bytes);
    drop(guard);
    Some(result)
}

/// Borrows the elements of a `JByteArray` under an RAII release guard.
/// Returns `None` if `env` or `array` is null, length is negative, or element acquisition fails.
#[inline]
pub(crate) unsafe fn with_jni_byte_array<R, F>(
    env: *mut JNIEnv,
    array: JByteArray,
    f: F,
) -> Option<R>
where
    F: FnOnce(&[u8]) -> R,
{
    if !has_valid_jni_env(env) || array.is_null() {
        return None;
    }
    let vtable = *env;
    let len = ((*vtable).get_array_length)(env, array);
    if len < 0 {
        return None;
    }
    if len == 0 {
        return Some(f(&[]));
    }
    let guard = JniByteArrayElementsGuard::acquire(env, array)?;
    let slice = core::slice::from_raw_parts(guard.as_ptr(), len as usize);
    let result = f(slice);
    drop(guard);
    Some(result)
}

#[inline]
unsafe fn read_jni_string(env: *mut JNIEnv, jstr: JString) -> Option<String> {
    with_jni_string_chars(env, jstr, decode_mutf8)
}

#[inline]
unsafe fn new_jni_string(env: *mut JNIEnv, text: &str) -> JString {
    if !has_valid_jni_env(env) {
        return ptr::null_mut();
    }
    let vtable = *env;
    let cstr = match CString::new(text) {
        Ok(c) => c,
        Err(_) => {
            let cleaned: Vec<u8> = text.bytes().filter(|&b| b != 0).collect();
            CString::new(cleaned).unwrap_or_default()
        }
    };
    ((*vtable).new_string_utf)(env, cstr.as_ptr())
}

#[inline]
unsafe fn catch_jni_json_with<F, E>(env: *mut JNIEnv, f: F, on_panic: E) -> JString
where
    F: FnOnce() -> JString,
    E: FnOnce(&(dyn Any + Send)) -> String,
{
    catch_ffi_else(ptr::null_mut(), f, |payload| {
        let json = on_panic(payload);
        new_jni_string(env, &json)
    })
}

#[inline]
pub(crate) unsafe fn catch_jni_error_json<F>(env: *mut JNIEnv, entry: &str, f: F) -> JString
where
    F: FnOnce() -> JString,
{
    catch_jni_json_with(env, f, |payload| format_panic_error_json(entry, payload))
}

#[inline]
pub(crate) unsafe fn catch_jni_edk_load_json<F>(env: *mut JNIEnv, entry: &str, f: F) -> JString
where
    F: FnOnce() -> JString,
{
    catch_jni_json_with(env, f, |payload| format_edk_load_panic_json(entry, payload))
}

#[inline]
pub(crate) unsafe fn catch_jni_self_check_json<F>(env: *mut JNIEnv, entry: &str, f: F) -> JString
where
    F: FnOnce() -> JString,
{
    catch_jni_json_with(env, f, |payload| {
        format_self_check_panic_json(entry, payload)
    })
}

// ============================================================================
// JNI Lifecycle Hook
// ============================================================================

#[no_mangle]
pub unsafe extern "system" fn JNI_OnLoad(_vm: *mut c_void, _reserved: *mut c_void) -> JInt {
    catch_ffi_or(0, || JNI_VERSION_1_6)
}

// ============================================================================
// JNI Exports for `com.openeasy.mobile.core.MiniErtNative`
// ============================================================================

/// Kotlin: `external fun nativeVersion(): String`
#[no_mangle]
pub unsafe extern "system" fn Java_com_openeasy_mobile_core_MiniErtNative_nativeVersion(
    env: *mut JNIEnv,
    _clazz: JClass,
) -> JString {
    catch_ffi_or(ptr::null_mut(), || {
        if !has_valid_jni_env(env) {
            return ptr::null_mut();
        }
        let banner = version_banner();
        new_jni_string(env, &banner)
    })
}

/// Kotlin: `external fun nativeAbiSelfCheck(): String`
///
/// Runs MiniERT's live EDK ABI layout, `mini_ert_notify_sys`, tracked allocator,
/// `NRS_FREE_ARY`, support-lib handshake, and SHA-256 self-check, returning a
/// structured JSON report string.
#[no_mangle]
pub unsafe extern "system" fn Java_com_openeasy_mobile_core_MiniErtNative_nativeAbiSelfCheck(
    env: *mut JNIEnv,
    _clazz: JClass,
) -> JString {
    catch_jni_self_check_json(env, "nativeAbiSelfCheck", || {
        if !has_valid_jni_env(env) {
            return ptr::null_mut();
        }
        let json = run_abi_self_check().to_json();
        new_jni_string(env, &json)
    })
}

/// Kotlin: `external fun nativeAllocStatsJson(): String`
#[no_mangle]
pub unsafe extern "system" fn Java_com_openeasy_mobile_core_MiniErtNative_nativeAllocStatsJson(
    env: *mut JNIEnv,
    _clazz: JClass,
) -> JString {
    catch_jni_error_json(env, "nativeAllocStatsJson", || {
        if !has_valid_jni_env(env) {
            return ptr::null_mut();
        }
        let json = alloc_stats().to_json();
        new_jni_string(env, &json)
    })
}

/// Kotlin: `external fun nativeSha256Hex(data: ByteArray): String`
#[no_mangle]
pub unsafe extern "system" fn Java_com_openeasy_mobile_core_MiniErtNative_nativeSha256Hex(
    env: *mut JNIEnv,
    _clazz: JClass,
    data: JByteArray,
) -> JString {
    catch_ffi_or(ptr::null_mut(), || {
        if !has_valid_jni_env(env) {
            return ptr::null_mut();
        }
        if data.is_null() {
            let hex = sha256_hex(&[]);
            return new_jni_string(env, &hex);
        }

        let Some(hex) = with_jni_byte_array(env, data, sha256_hex) else {
            return ptr::null_mut();
        };
        new_jni_string(env, &hex)
    })
}

/// Kotlin:
/// `external fun nativeEvalPostureScore(headTiltDeg: Float, shoulderDiffPct: Float, cvaDeg: Float, kyphosisDeg: Float, pelvicDeg: Float): String`
#[no_mangle]
pub unsafe extern "system" fn Java_com_openeasy_mobile_core_MiniErtNative_nativeEvalPostureScore(
    env: *mut JNIEnv,
    _clazz: JClass,
    head_tilt_deg: JFloat,
    shoulder_diff_pct: JFloat,
    cva_deg: JFloat,
    kyphosis_deg: JFloat,
    pelvic_deg: JFloat,
) -> JString {
    catch_jni_error_json(env, "nativeEvalPostureScore", || {
        if !has_valid_jni_env(env) {
            return ptr::null_mut();
        }
        let json = eval_posture_score_json(
            head_tilt_deg as f64,
            shoulder_diff_pct as f64,
            cva_deg as f64,
            kyphosis_deg as f64,
            pelvic_deg as f64,
        );
        new_jni_string(env, &json)
    })
}

/// Kotlin: `external fun nativeLoadEdkLib(path: String): String`
///
/// Dynamically loads an EDK `.so` support library via `dlopen`, resolves `GetNewInf`
/// (with `NotifyLib` fallback), binds it to MiniERT, and returns a JSON summary.
#[no_mangle]
pub unsafe extern "system" fn Java_com_openeasy_mobile_core_MiniErtNative_nativeLoadEdkLib(
    env: *mut JNIEnv,
    _clazz: JClass,
    path: JString,
) -> JString {
    catch_jni_edk_load_json(env, "nativeLoadEdkLib", || {
        if !has_valid_jni_env(env) {
            return ptr::null_mut();
        }
        if path.is_null() {
            return new_jni_string(
                env,
                r#"{"ok":false,"handle":0,"error":"EDK library path is null"}"#,
            );
        }
        let Some(path_str) = read_jni_string(env, path) else {
            return new_jni_string(
                env,
                r#"{"ok":false,"handle":0,"error":"failed to read EDK library path from JNI"}"#,
            );
        };
        let json = load_edk_library_json(&path_str);
        new_jni_string(env, &json)
    })
}

/// Kotlin: `external fun nativeInvokeEdkTextCmd(handle: Long, cmdName: String, argsPipeSeparated: String): String`
///
/// Accepts either a JSON string array (`["a","b"]`), `\u{001F}`-separated text args,
/// or an empty/null string for zero-argument commands.
#[no_mangle]
pub unsafe extern "system" fn Java_com_openeasy_mobile_core_MiniErtNative_nativeInvokeEdkTextCmd(
    env: *mut JNIEnv,
    _clazz: JClass,
    handle: JLong,
    cmd_name: JString,
    args_pipe_separated: JString,
) -> JString {
    catch_jni_error_json(env, "nativeInvokeEdkTextCmd", || {
        if !has_valid_jni_env(env) {
            return ptr::null_mut();
        }
        if handle <= 0 {
            let json = format_error_json(&format!("invalid EDK library handle: {handle}"));
            return new_jni_string(env, &json);
        }
        if cmd_name.is_null() {
            let json = format_error_json("EDK command name is null");
            return new_jni_string(env, &json);
        }
        let Some(cmd_str) = read_jni_string(env, cmd_name) else {
            let json = format_error_json("failed to read EDK command name from JNI");
            return new_jni_string(env, &json);
        };
        let args = if args_pipe_separated.is_null() {
            Vec::new()
        } else {
            let Some(raw) = read_jni_string(env, args_pipe_separated) else {
                let json = format_error_json("failed to read EDK args string from JNI");
                return new_jni_string(env, &json);
            };
            match parse_edk_args_spec(&raw) {
                Ok(v) => v,
                Err(err) => {
                    let json = format_error_json(&err);
                    return new_jni_string(env, &json);
                }
            }
        };
        let json = invoke_edk_text_command_json(handle as u64, &cmd_str, &args);
        new_jni_string(env, &json)
    })
}

/// Kotlin: `external fun nativeUnloadEdkLib(handle: Long): Boolean`
#[no_mangle]
pub unsafe extern "system" fn Java_com_openeasy_mobile_core_MiniErtNative_nativeUnloadEdkLib(
    _env: *mut JNIEnv,
    _clazz: JClass,
    handle: JLong,
) -> JBoolean {
    catch_ffi_or(JNI_FALSE, || {
        if handle <= 0 {
            return JNI_FALSE;
        }
        if unload_edk_library(handle as u64).is_ok() {
            JNI_TRUE
        } else {
            JNI_FALSE
        }
    })
}

/// Kotlin: `external fun nativeLoadedEdkCount(): Int`
#[no_mangle]
pub unsafe extern "system" fn Java_com_openeasy_mobile_core_MiniErtNative_nativeLoadedEdkCount(
    _env: *mut JNIEnv,
    _clazz: JClass,
) -> JInt {
    catch_ffi_or(0, || loaded_edk_count().min(JInt::MAX as usize) as JInt)
}
