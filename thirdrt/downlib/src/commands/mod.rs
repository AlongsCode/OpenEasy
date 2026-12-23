//! 支持库命令表（按原库 0..N-1 顺序注册）。

pub mod elib_init_down_lib;
pub mod elib_set_tautology_time;
pub mod elib_get_all_rate;
pub mod elib_standby_fun;
pub mod g_down_lib_standby_fun;
pub mod g_down_lib_standby_fun_5;
pub mod g_down_lib_standby_fun_6;
pub mod g_down_lib_standby_fun_7;
pub mod g_down_lib_standby_fun_8;
pub mod g_down_lib_standby_fun_9;
pub mod g_down_lib_standby_fun_10;
pub mod g_down_lib_standby_fun_11;
pub mod g_down_lib_standby_fun_12;
pub mod g_down_lib_standby_fun_13;
pub mod g_down_lib_standby_fun_14;
pub mod g_down_lib_standby_fun_15;
pub mod g_down_lib_standby_fun_16;
pub mod g_down_lib_standby_fun_17;
pub mod g_down_lib_standby_fun_18;
pub mod class_download_elib_add_down_file;
pub mod class_download_elib_stop_down_file;
pub mod class_download_elib_continue_down_file;
pub mod class_download_elib_add_down_thread;
pub mod class_download_elib_dec_down_thread;
pub mod class_download_elib_set_down_rate;
pub mod class_download_elib_get_down_rate;
pub mod class_download_elib_get_down_file_size;
pub mod class_download_elib_get_thread_size;
pub mod class_download_elib_get_tautology_count;
pub mod class_download_elib_get_obj_info;
pub mod class_download_elib_get_thread_info;
pub mod class_download_elib_get_stop_down_obj_info;
pub mod class_download_elib_get_file_path;
pub mod class_download_elib_set_new_file_name;
pub mod g_down_lib_standby_fun_34;
pub mod g_down_lib_standby_fun_35;
pub mod g_down_lib_standby_fun_36;
pub mod g_down_lib_standby_fun_37;
pub mod g_down_lib_standby_fun_38;
pub mod class_download_elib_down_free_cmd;
pub mod class_ftp_upload_elib_up_data_file;
pub mod class_ftp_upload_elib_stop_up_data;
pub mod class_ftp_upload_elib_set_rate;
pub mod class_ftp_upload_elib_get_rate;
pub mod class_ftp_upload_elib_get_up_data_size;
pub mod class_ftp_upload_elib_get_up_data_tautology_count;
pub mod class_ftp_upload_elib_set_re_name;
pub mod class_ftp_upload_elib_get_ftp_obj_info;
pub mod g_down_lib_standby_fun_48;
pub mod g_down_lib_standby_fun_49;
pub mod g_down_lib_standby_fun_50;
pub mod g_down_lib_standby_fun_51;
pub mod g_down_lib_standby_fun_52;
pub mod g_down_lib_standby_fun_53;
pub mod class_ftp_assistant_elib_ftp_login;
pub mod class_ftp_assistant_elib_ftp_quit;
pub mod class_ftp_assistant_elib_ftp_del_file;
pub mod class_ftp_assistant_elib_ftp_re_file_name;
pub mod class_ftp_assistant_elib_ftp_create_dir;
pub mod class_ftp_assistant_elib_ftp_del_dir;
pub mod class_ftp_assistant_elib_ftp_set_current_dir;
pub mod class_ftp_assistant_elib_ftp_get_current_dir;
pub mod class_ftp_assistant_elib_ftp_get_dir_list;
pub mod class_ftp_assistant_elib_ftp_move_file;
pub mod class_ftp_assistant_elib_ftp_run_cmd;
pub mod class_ftp_assistant_elib_ftp_get_connect_handle;

pub mod transfer;

pub const COMMANDS: [edk::CmdEntry; 71] = [
    elib_init_down_lib::CMD,
    elib_set_tautology_time::CMD,
    elib_get_all_rate::CMD,
    elib_standby_fun::CMD,
    g_down_lib_standby_fun::CMD,
    g_down_lib_standby_fun_5::CMD,
    g_down_lib_standby_fun_6::CMD,
    g_down_lib_standby_fun_7::CMD,
    g_down_lib_standby_fun_8::CMD,
    g_down_lib_standby_fun_9::CMD,
    g_down_lib_standby_fun_10::CMD,
    g_down_lib_standby_fun_11::CMD,
    g_down_lib_standby_fun_12::CMD,
    g_down_lib_standby_fun_13::CMD,
    g_down_lib_standby_fun_14::CMD,
    g_down_lib_standby_fun_15::CMD,
    g_down_lib_standby_fun_16::CMD,
    g_down_lib_standby_fun_17::CMD,
    g_down_lib_standby_fun_18::CMD,
    class_download_elib_add_down_file::CMD,
    class_download_elib_stop_down_file::CMD,
    class_download_elib_continue_down_file::CMD,
    class_download_elib_add_down_thread::CMD,
    class_download_elib_dec_down_thread::CMD,
    class_download_elib_set_down_rate::CMD,
    class_download_elib_get_down_rate::CMD,
    class_download_elib_get_down_file_size::CMD,
    class_download_elib_get_thread_size::CMD,
    class_download_elib_get_tautology_count::CMD,
    class_download_elib_get_obj_info::CMD,
    class_download_elib_get_thread_info::CMD,
    class_download_elib_get_stop_down_obj_info::CMD,
    class_download_elib_get_file_path::CMD,
    class_download_elib_set_new_file_name::CMD,
    g_down_lib_standby_fun_34::CMD,
    g_down_lib_standby_fun_35::CMD,
    g_down_lib_standby_fun_36::CMD,
    g_down_lib_standby_fun_37::CMD,
    g_down_lib_standby_fun_38::CMD,
    class_download_elib_down_free_cmd::CMD,
    class_ftp_upload_elib_up_data_file::CMD,
    class_ftp_upload_elib_stop_up_data::CMD,
    class_ftp_upload_elib_set_rate::CMD,
    class_ftp_upload_elib_get_rate::CMD,
    class_ftp_upload_elib_get_up_data_size::CMD,
    class_ftp_upload_elib_get_up_data_tautology_count::CMD,
    class_ftp_upload_elib_set_re_name::CMD,
    class_ftp_upload_elib_get_ftp_obj_info::CMD,
    g_down_lib_standby_fun_48::CMD,
    g_down_lib_standby_fun_49::CMD,
    g_down_lib_standby_fun_50::CMD,
    g_down_lib_standby_fun_51::CMD,
    g_down_lib_standby_fun_52::CMD,
    g_down_lib_standby_fun_53::CMD,
    class_ftp_assistant_elib_ftp_login::CMD,
    class_ftp_assistant_elib_ftp_quit::CMD,
    class_ftp_assistant_elib_ftp_del_file::CMD,
    class_ftp_assistant_elib_ftp_re_file_name::CMD,
    class_ftp_assistant_elib_ftp_create_dir::CMD,
    class_ftp_assistant_elib_ftp_del_dir::CMD,
    class_ftp_assistant_elib_ftp_set_current_dir::CMD,
    class_ftp_assistant_elib_ftp_get_current_dir::CMD,
    class_ftp_assistant_elib_ftp_get_dir_list::CMD,
    class_ftp_assistant_elib_ftp_move_file::CMD,
    class_ftp_assistant_elib_ftp_run_cmd::CMD,
    class_ftp_assistant_elib_ftp_get_connect_handle::CMD,
    transfer::wait_download::CMD,
    transfer::wait_upload::CMD,
    transfer::free_upload::CMD,
    transfer::copy_download::CMD,
    transfer::copy_upload::CMD,
];

pub fn init_text_defaults(table: &mut [edk::abi::CmdInfo]) {
    class_ftp_upload_elib_set_re_name::init_text_defaults(&mut table[46]);
    class_ftp_assistant_elib_ftp_login::init_text_defaults(&mut table[54]);
}
