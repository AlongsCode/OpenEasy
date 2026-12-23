//! 支持库命令表（按原库 0..N-1 顺序注册）。

pub mod fn_browse_for_folder;
pub mod fn_create_short_cut;
pub mod fn_delete_into_recycle_bin;
pub mod fn_exit_windows;
pub mod fn_get_short_cut;
pub mod fn_get_special_folder_path;
pub mod fn_shell_copy_file;
pub mod fn_shell_execute;
pub mod fn_shell_move_file;

pub const COMMANDS: [edk::CmdEntry; 9] = [
    fn_create_short_cut::CMD,
    fn_get_short_cut::CMD,
    fn_browse_for_folder::CMD,
    fn_delete_into_recycle_bin::CMD,
    fn_shell_copy_file::CMD,
    fn_shell_move_file::CMD,
    fn_shell_execute::CMD,
    fn_get_special_folder_path::CMD,
    fn_exit_windows::CMD,
];
