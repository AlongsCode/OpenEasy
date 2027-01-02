//! Internal FFI panic boundary helpers for MiniERT.
//!
//! Catches unexpected Rust panics before they cross `extern "C"` or
//! `extern "system"` boundaries, converting them into structured error JSON
//! strings or safe default values.

use core::any::Any;
use core::ffi::c_char;
use core::ptr;
use std::panic::{catch_unwind, AssertUnwindSafe};

use crate::c_api::string_to_c_ptr;
use crate::edk_loader::{format_error_json, json_escape};

/// Extracts a readable diagnostic message from a caught panic payload.
pub(crate) fn panic_payload_message(payload: &(dyn Any + Send)) -> String {
    if let Some(msg) = payload.downcast_ref::<&str>() {
        (*msg).to_owned()
    } else if let Some(msg) = payload.downcast_ref::<String>() {
        msg.clone()
    } else {
        "unexpected internal panic".to_owned()
    }
}

/// Formats a generic FFI panic envelope: `{"ok":false,"error":"..."}`.
pub(crate) fn format_panic_error_json(entry: &str, payload: &(dyn Any + Send)) -> String {
    let detail = panic_payload_message(payload);
    format_error_json(&format!("internal panic in {entry}: {detail}"))
}

/// Formats an EDK library load panic envelope:
/// `{"ok":false,"handle":0,"error":"..."}`.
pub(crate) fn format_edk_load_panic_json(entry: &str, payload: &(dyn Any + Send)) -> String {
    let detail = panic_payload_message(payload);
    let msg = format!("internal panic in {entry}: {detail}");
    format!("{{\"ok\":false,\"handle\":0,\"error\":\"{}\"}}", json_escape(&msg))
}

/// Formats an ABI self-check panic envelope:
/// `{"passed":false,"ok":false,"error":"..."}`.
pub(crate) fn format_self_check_panic_json(entry: &str, payload: &(dyn Any + Send)) -> String {
    let detail = panic_payload_message(payload);
    let msg = format!("internal panic in {entry}: {detail}");
    format!(
        "{{\"passed\":false,\"ok\":false,\"error\":\"{}\"}}",
        json_escape(&msg)
    )
}

/// Runs `f` inside a `catch_unwind` boundary and returns `fallback` on panic.
#[inline]
pub(crate) fn catch_ffi_or<T, F>(fallback: T, f: F) -> T
where
    F: FnOnce() -> T,
{
    match catch_unwind(AssertUnwindSafe(f)) {
        Ok(value) => value,
        Err(_) => fallback,
    }
}

/// Runs `f` inside a `catch_unwind` boundary, swallowing any panic for `()` FFI exports.
#[inline]
pub(crate) fn catch_ffi_unit<F>(f: F)
where
    F: FnOnce(),
{
    let _ = catch_unwind(AssertUnwindSafe(f));
}

/// Runs `f` inside a `catch_unwind` boundary. If `f` panics, computes a fallback
/// value via `on_panic` inside a nested `catch_unwind`, falling back to `fallback`
/// if the error handler itself panics.
#[inline]
pub(crate) fn catch_ffi_else<T, F, E>(fallback: T, f: F, on_panic: E) -> T
where
    F: FnOnce() -> T,
    E: FnOnce(&(dyn Any + Send)) -> T,
{
    match catch_unwind(AssertUnwindSafe(f)) {
        Ok(value) => value,
        Err(payload) => catch_ffi_or(fallback, || on_panic(&*payload)),
    }
}

/// Runs a C-ABI function returning an owned `*mut c_char`, converting any caught
/// panic into a heap-allocated C string built by `on_panic` (or `null` if that fails).
#[inline]
pub(crate) fn catch_cstr_with<F, E>(f: F, on_panic: E) -> *mut c_char
where
    F: FnOnce() -> *mut c_char,
    E: FnOnce(&(dyn Any + Send)) -> String,
{
    catch_ffi_else(ptr::null_mut(), f, |payload| {
        string_to_c_ptr(on_panic(payload))
    })
}

/// C-ABI panic guard returning `{"ok":false,"error":"..."}` on panic.
#[inline]
pub(crate) fn catch_cstr_error_json<F>(entry: &str, f: F) -> *mut c_char
where
    F: FnOnce() -> *mut c_char,
{
    catch_cstr_with(f, |payload| format_panic_error_json(entry, payload))
}

/// C-ABI panic guard returning `{"ok":false,"handle":0,"error":"..."}` on panic.
#[inline]
pub(crate) fn catch_cstr_edk_load_json<F>(entry: &str, f: F) -> *mut c_char
where
    F: FnOnce() -> *mut c_char,
{
    catch_cstr_with(f, |payload| format_edk_load_panic_json(entry, payload))
}

/// C-ABI panic guard returning `{"passed":false,"ok":false,"error":"..."}` on panic.
#[inline]
pub(crate) fn catch_cstr_self_check_json<F>(entry: &str, f: F) -> *mut c_char
where
    F: FnOnce() -> *mut c_char,
{
    catch_cstr_with(f, |payload| format_self_check_panic_json(entry, payload))
}
