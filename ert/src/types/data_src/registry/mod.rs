//! `DataSourceCore`, thread-safe cross-unit binding registry, and Win32 `RecordBinding`.

#[cfg(windows)]
mod binding;
mod ds_core;
mod hub;

#[cfg(windows)]
pub(crate) use binding::*;
pub(crate) use ds_core::*;
pub(crate) use hub::*;
