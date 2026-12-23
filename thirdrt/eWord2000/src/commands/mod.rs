//! 支持库命令表（按原库 0..N-1 顺序注册）。

pub mod class_word_app_fn_app_create;
pub mod class_word_app_fn_app_clear;
pub mod class_word_app_fn_app_get_app;
pub mod class_word_app_fn_app_quit;
pub mod class_word_app_fn_app_activate;
pub mod class_word_documents_fn_doc_set_word_app;
pub mod class_word_documents_fn_doc_clear;
pub mod class_word_documents_fn_doc_run_marco;
pub mod class_word_documents_fn_doc_get_documents;
pub mod class_word_documents_fn_doc_get_document;
pub mod class_word_documents_fn_doc_get_selection;
pub mod class_word_documents_fn_doc_add;
pub mod class_word_documents_fn_doc_open;
pub mod class_word_documents_fn_doc_save_as;
pub mod class_word_documents_fn_doc_print_preview;
pub mod class_word_documents_fn_doc_close_print_preview;
pub mod class_word_documents_fn_doc_print_out;
pub mod class_word_documents_fn_doc_activate_doc;
pub mod class_word_documents_fn_doc_keyboard_input;
pub mod class_word_documents_fn_doc_select_all;
pub mod class_word_documents_fn_doc_go_to;
pub mod class_word_documents_fn_doc_move_left;
pub mod class_word_documents_fn_doc_move_right;
pub mod class_word_documents_fn_doc_move_up;
pub mod class_word_documents_fn_doc_move_down;
pub mod class_word_shapes_fn_shapes_set_word_document;
pub mod class_word_shapes_fn_shapes_clear;
pub mod class_word_shapes_fn_shapes_get_shapes;
pub mod class_word_shapes_fn_shapes_add_picture;
pub mod class_word_shapes_fn_shapes_add_shapes;
pub mod class_word_shapes_fn_shapes_add_textbox;
pub mod class_word_shapes_fn_shapes_add_text_effect;
pub mod class_word_documents_fn_doc_close;

pub const COMMANDS: [edk::CmdEntry; 33] = [
    class_word_app_fn_app_create::CMD,
    class_word_app_fn_app_clear::CMD,
    class_word_app_fn_app_get_app::CMD,
    class_word_app_fn_app_quit::CMD,
    class_word_app_fn_app_activate::CMD,
    class_word_documents_fn_doc_set_word_app::CMD,
    class_word_documents_fn_doc_clear::CMD,
    class_word_documents_fn_doc_run_marco::CMD,
    class_word_documents_fn_doc_get_documents::CMD,
    class_word_documents_fn_doc_get_document::CMD,
    class_word_documents_fn_doc_get_selection::CMD,
    class_word_documents_fn_doc_add::CMD,
    class_word_documents_fn_doc_open::CMD,
    class_word_documents_fn_doc_save_as::CMD,
    class_word_documents_fn_doc_print_preview::CMD,
    class_word_documents_fn_doc_close_print_preview::CMD,
    class_word_documents_fn_doc_print_out::CMD,
    class_word_documents_fn_doc_activate_doc::CMD,
    class_word_documents_fn_doc_keyboard_input::CMD,
    class_word_documents_fn_doc_select_all::CMD,
    class_word_documents_fn_doc_go_to::CMD,
    class_word_documents_fn_doc_move_left::CMD,
    class_word_documents_fn_doc_move_right::CMD,
    class_word_documents_fn_doc_move_up::CMD,
    class_word_documents_fn_doc_move_down::CMD,
    class_word_shapes_fn_shapes_set_word_document::CMD,
    class_word_shapes_fn_shapes_clear::CMD,
    class_word_shapes_fn_shapes_get_shapes::CMD,
    class_word_shapes_fn_shapes_add_picture::CMD,
    class_word_shapes_fn_shapes_add_shapes::CMD,
    class_word_shapes_fn_shapes_add_textbox::CMD,
    class_word_shapes_fn_shapes_add_text_effect::CMD,
    class_word_documents_fn_doc_close::CMD,
];

pub fn init_text_defaults(table: &mut [edk::abi::CmdInfo]) {
    class_word_documents_fn_doc_print_out::init_text_defaults(&mut table[16]);
    class_word_documents_fn_doc_keyboard_input::init_text_defaults(&mut table[18]);
    class_word_documents_fn_doc_go_to::init_text_defaults(&mut table[20]);
    class_word_shapes_fn_shapes_add_text_effect::init_text_defaults(&mut table[31]);
}
