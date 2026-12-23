//! 支持库命令表（按原库 0..N-1 顺序注册）。

pub mod class_ppt_app_fn_app_create;
pub mod class_ppt_app_fn_app_clear;
pub mod class_ppt_app_fn_app_get_app;
pub mod class_ppt_app_fn_app_quit;
pub mod class_ppt_app_fn_app_activate_window;
pub mod class_ppt_presentations_fn_pre_set_app;
pub mod class_ppt_presentations_fn_pre_clear;
pub mod class_ppt_presentations_fn_pre_run_marco;
pub mod class_ppt_presentations_fn_pre_get_presentations;
pub mod class_ppt_presentations_fn_pre_get_presentation;
pub mod class_ppt_presentations_fn_pre_get_slides;
pub mod class_ppt_presentations_fn_pre_get_slide;
pub mod class_ppt_presentations_fn_pre_get_shapes;
pub mod class_ppt_presentations_fn_pre_get_shape;
pub mod class_ppt_presentations_fn_pre_open;
pub mod class_ppt_presentations_fn_pre_save_as;
pub mod class_ppt_presentations_fn_pre_close;
pub mod class_ppt_presentations_fn_pre_print_out;
pub mod class_ppt_presentations_fn_pre_apply_template;
pub mod class_ppt_presentations_fn_pre_insert_new_slide;
pub mod class_ppt_presentations_fn_pre_delete_slide;
pub mod class_ppt_presentations_fn_pre_delete_all_slide;
pub mod class_ppt_presentations_fn_pre_add_media_object;
pub mod class_ppt_presentations_fn_pre_add_picture;
pub mod class_ppt_presentations_fn_pre_add_shape;
pub mod class_ppt_presentations_fn_pre_add_text_effect;
pub mod class_ppt_presentations_fn_pre_add_textbox;
pub mod class_ppt_presentations_fn_pre_add_solid_bkg;
pub mod class_ppt_presentations_fn_pre_add_two_color_gradient_bkg;
pub mod class_ppt_presentations_fn_pre_add_preset_gradient_bkg;
pub mod class_ppt_presentations_fn_pre_add_patterned_bkg;
pub mod class_ppt_presentations_fn_pre_add_preset_textured_bkg;
pub mod class_ppt_presentations_fn_pre_add_picture_bkg;
pub mod class_ppt_play_fn_play_set_presentation;
pub mod class_ppt_play_fn_play_clear;
pub mod class_ppt_play_fn_play_get_slide_show_settings;
pub mod class_ppt_play_fn_play_get_slide_show_view;
pub mod class_ppt_play_fn_play_get_slide_show_window;
pub mod class_ppt_play_fn_play_play;
pub mod class_ppt_play_fn_play_quit;
pub mod class_ppt_play_fn_play_go_to_slide;
pub mod class_ppt_play_fn_play_first;
pub mod class_ppt_play_fn_play_last;
pub mod class_ppt_play_fn_play_next;
pub mod class_ppt_play_fn_play_previous;
pub mod class_ppt_play_fn_play_set_pointer;
pub mod class_ppt_play_fn_play_erase_drawing;
pub mod class_ppt_play_fn_play_draw_line;

pub const COMMANDS: [edk::CmdEntry; 48] = [
    class_ppt_app_fn_app_create::CMD,
    class_ppt_app_fn_app_clear::CMD,
    class_ppt_app_fn_app_get_app::CMD,
    class_ppt_app_fn_app_quit::CMD,
    class_ppt_app_fn_app_activate_window::CMD,
    class_ppt_presentations_fn_pre_set_app::CMD,
    class_ppt_presentations_fn_pre_clear::CMD,
    class_ppt_presentations_fn_pre_run_marco::CMD,
    class_ppt_presentations_fn_pre_get_presentations::CMD,
    class_ppt_presentations_fn_pre_get_presentation::CMD,
    class_ppt_presentations_fn_pre_get_slides::CMD,
    class_ppt_presentations_fn_pre_get_slide::CMD,
    class_ppt_presentations_fn_pre_get_shapes::CMD,
    class_ppt_presentations_fn_pre_get_shape::CMD,
    class_ppt_presentations_fn_pre_open::CMD,
    class_ppt_presentations_fn_pre_save_as::CMD,
    class_ppt_presentations_fn_pre_close::CMD,
    class_ppt_presentations_fn_pre_print_out::CMD,
    class_ppt_presentations_fn_pre_apply_template::CMD,
    class_ppt_presentations_fn_pre_insert_new_slide::CMD,
    class_ppt_presentations_fn_pre_delete_slide::CMD,
    class_ppt_presentations_fn_pre_delete_all_slide::CMD,
    class_ppt_presentations_fn_pre_add_media_object::CMD,
    class_ppt_presentations_fn_pre_add_picture::CMD,
    class_ppt_presentations_fn_pre_add_shape::CMD,
    class_ppt_presentations_fn_pre_add_text_effect::CMD,
    class_ppt_presentations_fn_pre_add_textbox::CMD,
    class_ppt_presentations_fn_pre_add_solid_bkg::CMD,
    class_ppt_presentations_fn_pre_add_two_color_gradient_bkg::CMD,
    class_ppt_presentations_fn_pre_add_preset_gradient_bkg::CMD,
    class_ppt_presentations_fn_pre_add_patterned_bkg::CMD,
    class_ppt_presentations_fn_pre_add_preset_textured_bkg::CMD,
    class_ppt_presentations_fn_pre_add_picture_bkg::CMD,
    class_ppt_play_fn_play_set_presentation::CMD,
    class_ppt_play_fn_play_clear::CMD,
    class_ppt_play_fn_play_get_slide_show_settings::CMD,
    class_ppt_play_fn_play_get_slide_show_view::CMD,
    class_ppt_play_fn_play_get_slide_show_window::CMD,
    class_ppt_play_fn_play_play::CMD,
    class_ppt_play_fn_play_quit::CMD,
    class_ppt_play_fn_play_go_to_slide::CMD,
    class_ppt_play_fn_play_first::CMD,
    class_ppt_play_fn_play_last::CMD,
    class_ppt_play_fn_play_next::CMD,
    class_ppt_play_fn_play_previous::CMD,
    class_ppt_play_fn_play_set_pointer::CMD,
    class_ppt_play_fn_play_erase_drawing::CMD,
    class_ppt_play_fn_play_draw_line::CMD,
];

pub fn init_text_defaults(table: &mut [edk::abi::CmdInfo]) {
    class_ppt_presentations_fn_pre_print_out::init_text_defaults(&mut table[17]);
    class_ppt_presentations_fn_pre_add_text_effect::init_text_defaults(&mut table[25]);
}
