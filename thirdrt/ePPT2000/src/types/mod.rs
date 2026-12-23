//! 支持库自定义数据类型表（按原库 0..N-1 顺序注册）。

pub mod ppt_app;
pub mod ppt_presentations;
pub mod ppt_play;
pub mod ppt_file_format;
pub mod slide_layout;
pub mod text_orientation;
pub mod text_horizontal_anchor;
pub mod text_vertical_anchor;
pub mod gradient_style;
pub mod view_type;
pub mod alignment;
pub mod base_line_alignment;
pub mod print_orientation;
pub mod sound_effect_type;
pub mod advance_mode;
pub mod after_effect;
pub mod animate_by;
pub mod text_level_effect;
pub mod text_unit_effect;
pub mod play_mode;
pub mod show_type;
pub mod pointer_type;

#[allow(dead_code)]
pub static TYPES: [edk::abi::LibDataTypeInfo; 22] = [
    ppt_app::TYPE_INFO,
    ppt_presentations::TYPE_INFO,
    ppt_play::TYPE_INFO,
    ppt_file_format::TYPE_INFO,
    slide_layout::TYPE_INFO,
    text_orientation::TYPE_INFO,
    text_horizontal_anchor::TYPE_INFO,
    text_vertical_anchor::TYPE_INFO,
    gradient_style::TYPE_INFO,
    view_type::TYPE_INFO,
    alignment::TYPE_INFO,
    base_line_alignment::TYPE_INFO,
    print_orientation::TYPE_INFO,
    sound_effect_type::TYPE_INFO,
    advance_mode::TYPE_INFO,
    after_effect::TYPE_INFO,
    animate_by::TYPE_INFO,
    text_level_effect::TYPE_INFO,
    text_unit_effect::TYPE_INFO,
    play_mode::TYPE_INFO,
    show_type::TYPE_INFO,
    pointer_type::TYPE_INFO,
];
