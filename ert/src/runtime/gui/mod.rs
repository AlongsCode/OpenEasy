//! The native GUI service is currently available only on Windows.
#[cfg(windows)]
use edk::abi as edk_abi;
#[cfg(windows)]
#[path = "win32.rs"]
mod platform;
#[cfg(windows)]
mod service;

#[cfg(windows)]
pub fn query() -> usize {
    edk::abi::notify_ptr(&service::API)
}

#[cfg(not(windows))]
pub fn query() -> usize {
    0
}
