//! 支持库命令表（按原库 0..N-1 顺序注册）。

pub mod class_excel_app_fn_app_create;
pub mod class_excel_app_fn_app_clear;
pub mod class_excel_app_fn_app_get_app;
pub mod class_excel_app_fn_app_quit;
pub mod class_excel_app_fn_app_activate;
pub mod class_excel_app_fn_app_send_keys;
pub mod class_excel_workbooks_fn_workbook_set_excel_app;
pub mod class_excel_workbooks_release;
pub mod class_excel_workbooks_fn_workbook_run_marco;
pub mod class_excel_workbooks_fn_workbook_get_books;
pub mod class_excel_workbooks_fn_workbook_get_book;
pub mod class_excel_workbooks_fn_workbook_get_sheets;
pub mod class_excel_workbooks_fn_workbook_get_sheet;
pub mod class_excel_workbooks_fn_workbook_get_range;
pub mod class_excel_workbooks_fn_workbook_open;
pub mod class_excel_workbooks_fn_workbook_close;
pub mod class_excel_workbooks_fn_workbook_save_as;
pub mod class_excel_workbooks_fn_workbook_print_preview;
pub mod class_excel_workbooks_fn_workbook_print_out;
pub mod class_excel_workbooks_fn_workbook_activate_sheet;
pub mod class_excel_workbooks_fn_workbook_activate_book;
pub mod class_excel_workbooks_fn_workbook_add_sheet;
pub mod class_excel_workbooks_fn_workbook_delete_sheet;
pub mod class_excel_workbooks_fn_workbook_move_sheet;
pub mod class_excel_workbooks_fn_workbook_add_picture;
pub mod class_excel_workbooks_fn_workbook_clear_range;
pub mod class_excel_workbooks_fn_workbook_merge;
pub mod class_excel_workbooks_fn_workbook_un_merge;
pub mod class_excel_workbooks_fn_workbook_select;
pub mod class_excel_workbooks_fn_workbook_auto_fit;
pub mod class_excel_workbooks_fn_workbook_border_around;
pub mod class_excel_charts_fn_charts_set_sheet;
pub mod class_excel_charts_fn_charts_clear;
pub mod class_excel_charts_fn_charts_get_chart;
pub mod class_excel_charts_fn_charts_set_series;
pub mod class_excel_charts_fn_charts_add;

pub const COMMANDS: [edk::CmdEntry; 36] = [
    class_excel_app_fn_app_create::CMD,
    class_excel_app_fn_app_clear::CMD,
    class_excel_app_fn_app_get_app::CMD,
    class_excel_app_fn_app_quit::CMD,
    class_excel_app_fn_app_activate::CMD,
    class_excel_app_fn_app_send_keys::CMD,
    class_excel_workbooks_fn_workbook_set_excel_app::CMD,
    class_excel_workbooks_release::CMD,
    class_excel_workbooks_fn_workbook_run_marco::CMD,
    class_excel_workbooks_fn_workbook_get_books::CMD,
    class_excel_workbooks_fn_workbook_get_book::CMD,
    class_excel_workbooks_fn_workbook_get_sheets::CMD,
    class_excel_workbooks_fn_workbook_get_sheet::CMD,
    class_excel_workbooks_fn_workbook_get_range::CMD,
    class_excel_workbooks_fn_workbook_open::CMD,
    class_excel_workbooks_fn_workbook_close::CMD,
    class_excel_workbooks_fn_workbook_save_as::CMD,
    class_excel_workbooks_fn_workbook_print_preview::CMD,
    class_excel_workbooks_fn_workbook_print_out::CMD,
    class_excel_workbooks_fn_workbook_activate_sheet::CMD,
    class_excel_workbooks_fn_workbook_activate_book::CMD,
    class_excel_workbooks_fn_workbook_add_sheet::CMD,
    class_excel_workbooks_fn_workbook_delete_sheet::CMD,
    class_excel_workbooks_fn_workbook_move_sheet::CMD,
    class_excel_workbooks_fn_workbook_add_picture::CMD,
    class_excel_workbooks_fn_workbook_clear_range::CMD,
    class_excel_workbooks_fn_workbook_merge::CMD,
    class_excel_workbooks_fn_workbook_un_merge::CMD,
    class_excel_workbooks_fn_workbook_select::CMD,
    class_excel_workbooks_fn_workbook_auto_fit::CMD,
    class_excel_workbooks_fn_workbook_border_around::CMD,
    class_excel_charts_fn_charts_set_sheet::CMD,
    class_excel_charts_fn_charts_clear::CMD,
    class_excel_charts_fn_charts_get_chart::CMD,
    class_excel_charts_fn_charts_set_series::CMD,
    class_excel_charts_fn_charts_add::CMD,
];

pub fn init_text_defaults(table: &mut [edk::abi::CmdInfo]) {
    class_excel_workbooks_fn_workbook_print_out::init_text_defaults(&mut table[18]);
}
