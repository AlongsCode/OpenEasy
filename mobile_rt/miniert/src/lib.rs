//! OpenEasy MiniERT — Lightweight Native Mobile Runtime.
//!
//! Provides an EDK-ABI-aligned, zero-dependency mobile runtime compiled as
//! `libopeneasy_miniert.so` (`cdylib` + `rlib`):
//! - `abi`: EDK notification codes, `MDataInf` C-ABI layout, platform info
//! - `allocator`: Thread-safe tracked allocator backing `NRS_MALLOC` / `NRS_MFREE` / `NRS_MREALLOC`
//! - `notify`: `mini_ert_notify_sys` host callback & `miniert_bind_support_lib` binder
//! - `edk_loader`: Real dynamic EDK `.so`/`.dll` host (`dlopen` / `LoadLibraryA`) & command dispatcher
//! - `crypto_algo`: Pure-Rust RFC 6234 SHA-256 & native posture evaluator
//! - `c_api`: Clean `extern "C"` FFI exports for HarmonyOS NAPI / C / Swift
//! - `jni_bridge`: Zero-dependency JNI 1.6 bridge for `com.openeasy.mobile.core.MiniErtNative`

pub mod abi;
pub mod allocator;
pub mod c_api;
pub mod crypto_algo;
pub mod edk_loader;
pub(crate) mod ffi_guard;
pub mod jni_bridge;
pub mod notify;

#[cfg(test)]
mod tests;
