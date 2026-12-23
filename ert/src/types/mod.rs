//! 支持库自定义数据类型表（按原库 0..N-1 顺序注册）。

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
        font::init_text_defaults(&mut table[3]);
    }
}
