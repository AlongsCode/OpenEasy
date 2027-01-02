//! Win32 COM Automation 封装（动态加载 ole32/oleaut32，兼容 PowerPoint 与 WPP）。

#![allow(non_snake_case, non_camel_case_types, dead_code)]

mod dispatch;
mod events;
mod ffi;
mod mdata;
mod ole;
mod variant;

pub use dispatch::*;
pub use events::*;
pub use ffi::*;
pub use mdata::*;
pub use ole::*;
pub use variant::*;
