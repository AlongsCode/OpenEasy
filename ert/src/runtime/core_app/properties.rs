//! 窗口组件属性读写、类型转换、组件重建与事件分发（仅非 `ert` 桌面宿主模式编译）。

#[cfg(windows)]
mod convert;
mod events;
mod read;
mod write;

#[cfg(all(test, windows))]
pub(super) use convert::{
    default_logfont_a, process_read_property_value, read_cstr_from_fixed, write_cstr_to_fixed,
};
pub use events::{process_event1, process_event2};
#[cfg(windows)]
pub use read::{descendant_units, register_live_copy, unit_name};
pub use read::{forward_events, read_property, tagged_child};
pub use write::write_property;
