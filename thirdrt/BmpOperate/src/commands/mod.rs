//! 支持库命令表（按原库 0..N-1 顺序注册）。

pub mod class_dib_fn_dib_constructor;
pub mod class_dib_fn_dib_destructor;
pub mod class_dib_fn_dib_copy_constructor;
pub mod class_dib_fn_dib_get_error_text;
pub mod class_dib_fn_dib_load_file;
pub mod class_dib_fn_dib_load_bin;
pub mod class_dib_fn_dib_get_bin;
pub mod class_dib_fn_dib_get_width;
pub mod class_dib_fn_dib_get_height;
pub mod class_dib_fn_dib_get_bit_count;
pub mod class_dib_fn_dib_create;
pub mod class_dib_fn_dib_get_color_table;
pub mod class_dib_fn_dib_get_bits;
pub mod class_dib_fn_dib_get_pixel_color;
pub mod class_dib_fn_dib_get_pixel_color_index;
pub mod class_dib_fn_dib_has_color_table;
pub mod class_dib_fn_dib_is_empty;
pub mod class_dib_fn_dib_set_pixel_color;
pub mod class_dib_fn_dib_set_pixel_color_index;
pub mod class_dib_fn_dib_set_color_table;
pub mod class_dib_fn_dib_set_bits;
pub mod class_dib_fn_dib_convert_bit_count;
pub mod class_dib_fn_dib_copy_to;
pub mod class_dib_fn_dib_get_pointers;
pub mod class_dib_fn_dib_rotate90;
pub mod class_dib_fn_dib_mirror;
pub mod class_dib_fn_dib_create_compitable_bitmap;
pub mod class_dib_fn_dib_from_handle;
pub mod class_dib_fn_dib_rotate;
pub mod class_dib_fn_dib_get_horz_resolution;
pub mod class_dib_fn_dib_get_vert_resolution;
pub mod class_dib_fn_dib_set_horz_resolution;
pub mod class_dib_fn_dib_set_vert_resolution;
pub mod class_dib_fn_dib_map_file;
pub mod fn_bitmap_convert_bit_count;

pub const COMMANDS: [edk::CmdEntry; 35] = [
    class_dib_fn_dib_constructor::CMD,
    class_dib_fn_dib_destructor::CMD,
    class_dib_fn_dib_copy_constructor::CMD,
    class_dib_fn_dib_get_error_text::CMD,
    class_dib_fn_dib_load_file::CMD,
    class_dib_fn_dib_load_bin::CMD,
    class_dib_fn_dib_get_bin::CMD,
    class_dib_fn_dib_get_width::CMD,
    class_dib_fn_dib_get_height::CMD,
    class_dib_fn_dib_get_bit_count::CMD,
    class_dib_fn_dib_create::CMD,
    class_dib_fn_dib_get_color_table::CMD,
    class_dib_fn_dib_get_bits::CMD,
    class_dib_fn_dib_get_pixel_color::CMD,
    class_dib_fn_dib_get_pixel_color_index::CMD,
    class_dib_fn_dib_has_color_table::CMD,
    class_dib_fn_dib_is_empty::CMD,
    class_dib_fn_dib_set_pixel_color::CMD,
    class_dib_fn_dib_set_pixel_color_index::CMD,
    class_dib_fn_dib_set_color_table::CMD,
    class_dib_fn_dib_set_bits::CMD,
    class_dib_fn_dib_convert_bit_count::CMD,
    class_dib_fn_dib_copy_to::CMD,
    class_dib_fn_dib_get_pointers::CMD,
    class_dib_fn_dib_rotate90::CMD,
    class_dib_fn_dib_mirror::CMD,
    class_dib_fn_dib_create_compitable_bitmap::CMD,
    class_dib_fn_dib_from_handle::CMD,
    class_dib_fn_dib_rotate::CMD,
    class_dib_fn_dib_get_horz_resolution::CMD,
    class_dib_fn_dib_get_vert_resolution::CMD,
    class_dib_fn_dib_set_horz_resolution::CMD,
    class_dib_fn_dib_set_vert_resolution::CMD,
    class_dib_fn_dib_map_file::CMD,
    fn_bitmap_convert_bit_count::CMD,
];
