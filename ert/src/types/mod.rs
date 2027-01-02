//! 支持库自定义数据类型表（按原库 0..N-1 顺序注册）。

pub mod type_ids;
pub use type_ids::*;

pub mod window;
pub mod rpt;
pub mod menu;
pub mod font;
pub mod edit_box;
pub mod pic_box;
pub mod shape_box;
pub mod draw_panel;
pub mod group_box;
pub mod label;
pub mod button;
pub mod check_box;
pub mod radio_box;
pub mod combo_box;
pub mod list_box;
pub mod chk_list_box;
pub mod h_scroll_bar;
pub mod v_scroll_bar;
pub mod process_bar;
pub mod slider_bar;
pub mod tab;
pub mod animate_box;
pub mod date_picker;
pub mod month_calendar;
pub mod driver_box;
pub mod dir_box;
pub mod file_box;
pub mod color_picker;
pub mod hyper_linker;
pub mod spin;
pub mod common_dlg;
pub mod timer;
pub mod printer;
#[cfg(not(feature = "win32-provider"))]
pub mod field_inf;
pub mod udp2;
pub mod udp;
pub mod client;
pub mod server;
pub mod serial_port;
pub mod print_inf;
pub mod grid;
pub mod data_src;
pub mod n_provider;
pub mod db_provider;
pub mod pic_btn;
pub mod odbcdb;
pub mod odbc_provider;
pub mod com_object;
pub mod variant;
pub mod variant_type;
pub mod error_control;
#[cfg(not(feature = "win32-provider"))]
pub mod json;
#[cfg(not(feature = "win32-provider"))]
pub mod error_info;
#[cfg(not(feature = "win32-provider"))]
pub mod timer_obj;
pub mod dlg_template;

#[allow(dead_code)]
pub static TYPES: edk::SyncTable<[edk::abi::LibDataTypeInfo; 55]> = edk::SyncTable::new([
    window::TYPE_INFO,
    rpt::TYPE_INFO,
    menu::TYPE_INFO,
    font::TYPE_INFO,
    edit_box::TYPE_INFO,
    pic_box::TYPE_INFO,
    shape_box::TYPE_INFO,
    draw_panel::TYPE_INFO,
    group_box::TYPE_INFO,
    label::TYPE_INFO,
    button::TYPE_INFO,
    check_box::TYPE_INFO,
    radio_box::TYPE_INFO,
    combo_box::TYPE_INFO,
    list_box::TYPE_INFO,
    chk_list_box::TYPE_INFO,
    h_scroll_bar::TYPE_INFO,
    v_scroll_bar::TYPE_INFO,
    process_bar::TYPE_INFO,
    slider_bar::TYPE_INFO,
    tab::TYPE_INFO,
    animate_box::TYPE_INFO,
    date_picker::TYPE_INFO,
    month_calendar::TYPE_INFO,
    driver_box::TYPE_INFO,
    dir_box::TYPE_INFO,
    file_box::TYPE_INFO,
    color_picker::TYPE_INFO,
    hyper_linker::TYPE_INFO,
    spin::TYPE_INFO,
    common_dlg::TYPE_INFO,
    timer::TYPE_INFO,
    printer::TYPE_INFO,
    #[cfg(not(feature = "win32-provider"))]
    field_inf::TYPE_INFO,
    #[cfg(feature = "win32-provider")]
    crate::reserved::RESERVED_TYPE,
    udp2::TYPE_INFO,
    udp::TYPE_INFO,
    client::TYPE_INFO,
    server::TYPE_INFO,
    serial_port::TYPE_INFO,
    print_inf::TYPE_INFO,
    grid::TYPE_INFO,
    data_src::TYPE_INFO,
    n_provider::TYPE_INFO,
    db_provider::TYPE_INFO,
    pic_btn::TYPE_INFO,
    odbcdb::TYPE_INFO,
    odbc_provider::TYPE_INFO,
    com_object::TYPE_INFO,
    variant::TYPE_INFO,
    variant_type::TYPE_INFO,
    error_control::TYPE_INFO,
    #[cfg(not(feature = "win32-provider"))]
    json::TYPE_INFO,
    #[cfg(feature = "win32-provider")]
    crate::reserved::RESERVED_TYPE,
    #[cfg(not(feature = "win32-provider"))]
    error_info::TYPE_INFO,
    #[cfg(feature = "win32-provider")]
    crate::reserved::RESERVED_TYPE,
    #[cfg(not(feature = "win32-provider"))]
    timer_obj::TYPE_INFO,
    #[cfg(feature = "win32-provider")]
    crate::reserved::RESERVED_TYPE,
    dlg_template::TYPE_INFO,
]);

pub fn init_text_defaults() {
    unsafe {
        let table = &mut *TYPES.get();
        font::init_text_defaults(&mut table[OWNER_FONT as usize]);
    }
}

/// 捕获组件 FFI 回调中的意外 panic，避免跨 `extern` 边界展开；发生 panic 时返回给定默认值。
#[cfg(windows)]
#[inline]
pub(crate) fn catch_ffi_panic<R, F: FnOnce() -> R>(default: R, f: F) -> R {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(f)).unwrap_or(default)
}

/// 捕获组件 FFI 回调中的意外 panic，发生 panic 时惰性执行 `fallback`（适用于需调用默认窗口过程等场景）。
#[cfg(windows)]
#[inline]
pub(crate) fn catch_ffi_panic_or_else<R, D: FnOnce() -> R, F: FnOnce() -> R>(
    fallback: D,
    f: F,
) -> R {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(f)).unwrap_or_else(|_| fallback())
}

#[cfg(all(test, windows))]
mod ffi_guard_tests {
    use super::{catch_ffi_panic, catch_ffi_panic_or_else};

    #[test]
    fn catch_ffi_panic_returns_value_or_default() {
        assert_eq!(catch_ffi_panic(0, || 42), 42);
        assert_eq!(
            catch_ffi_panic(-1, || -> i32 {
                panic!("simulated component callback panic");
            }),
            -1
        );
    }

    #[test]
    fn catch_ffi_panic_or_else_is_lazy_and_catches_unwind() {
        let mut called = false;
        let ok = catch_ffi_panic_or_else(
            || {
                called = true;
                -1
            },
            || 7,
        );
        assert_eq!(ok, 7);
        assert!(!called);

        let caught = catch_ffi_panic_or_else(
            || 99,
            || -> i32 {
                panic!("simulated wndproc panic");
            },
        );
        assert_eq!(caught, 99);
    }
}
