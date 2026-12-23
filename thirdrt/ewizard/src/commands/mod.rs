//! 支持库命令表（按原库 0..N-1 顺序注册）。

pub mod fn_copy_program;
pub mod fn_copy_code;
pub mod fn_remove_program;
pub mod fn_remove_code;
pub mod fn_remove_marked_item;
pub mod fn_modi_program;
pub mod fn_set_ctrl_property;
pub mod fn_set_statment_remark;
pub mod fn_set_program_info;
pub mod fn_set_author_info;
pub mod set_template_var;
pub mod fn_remove_template_var;
pub mod fn_clear_modi_rec;
pub mod fn_write_prg;
pub mod fn_add_e_com_ref;
pub mod fn_remove_e_com_ref;

pub const COMMANDS: [edk::CmdEntry; 16] = [
    fn_copy_program::CMD,
    fn_copy_code::CMD,
    fn_remove_program::CMD,
    fn_remove_code::CMD,
    fn_remove_marked_item::CMD,
    fn_modi_program::CMD,
    fn_set_ctrl_property::CMD,
    fn_set_statment_remark::CMD,
    fn_set_program_info::CMD,
    fn_set_author_info::CMD,
    set_template_var::CMD,
    fn_remove_template_var::CMD,
    fn_clear_modi_rec::CMD,
    fn_write_prg::CMD,
    fn_add_e_com_ref::CMD,
    fn_remove_e_com_ref::CMD,
];
