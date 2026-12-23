//! 支持库命令表（按原库 0..N-1 顺序注册）。

pub mod set_mysql_path;
pub mod elib_mysql_connect;
pub mod elib_mysql_close;
pub mod elib_mysql_query;
pub mod elib_mysql_store_result;
pub mod elib_mysql_free_result;
pub mod elib_mysql_fetch_text;
pub mod elib_mysql_num_rows;
pub mod elib_mysql_row_tell;
pub mod elib_mysql_row_up;
pub mod elib_mysql_row_next;
pub mod elib_mysql_row_seek;
pub mod elib_mysql_row_head;
pub mod elib_mysql_row_cauda;
pub mod elib_mysql_num_fields;
pub mod elib_mysql_field_name;
pub mod elib_mysql_field_index;
pub mod elib_mysql_select;
pub mod elib_mysql_insert;
pub mod elib_mysql_update;
pub mod elib_mysql_delete;
pub mod elib_mysql_fetch_field_len;
pub mod elib_mysql_fetch_field_type;
pub mod elib_mysql_get_server_info;
pub mod elib_mysql_get_client_info;
pub mod elib_mysql_create_db;
pub mod elib_mysql_delete_db;
pub mod elib_mysql_search_db;
pub mod elib_mysql_show_databases;
pub mod elib_mysql_create_table;
pub mod elib_mysql_change_table;
pub mod elib_mysql_drop_table;
pub mod elib_mysql_search_table;
pub mod elib_mysql_show_table;
pub mod elib_mysql_create_user;
pub mod elib_mysql_delete_user;
pub mod elib_mysql_search_user;
pub mod elib_mysql_show_user;
pub mod elib_mysql_change_user;
pub mod elib_mysql_create_index;
pub mod elib_mysql_drop_index;
pub mod elib_mysql_error;
pub mod elib_mysql_begin;
pub mod elib_mysql_commit;
pub mod elib_mysql_rollback;
pub mod elib_mysql_type;
pub mod elib_mysql_write_bin;
pub mod elib_mysql_field_is_null;
pub mod elib_mysql_select_database;
pub mod elib_mysql_shut_down;
pub mod elib_mysql_status;
pub mod elib_mysql_affected_rows;
pub mod elib_mysql_debug;

pub const COMMANDS: [edk::CmdEntry; 53] = [
    set_mysql_path::CMD,
    elib_mysql_connect::CMD,
    elib_mysql_close::CMD,
    elib_mysql_query::CMD,
    elib_mysql_store_result::CMD,
    elib_mysql_free_result::CMD,
    elib_mysql_fetch_text::CMD,
    elib_mysql_num_rows::CMD,
    elib_mysql_row_tell::CMD,
    elib_mysql_row_up::CMD,
    elib_mysql_row_next::CMD,
    elib_mysql_row_seek::CMD,
    elib_mysql_row_head::CMD,
    elib_mysql_row_cauda::CMD,
    elib_mysql_num_fields::CMD,
    elib_mysql_field_name::CMD,
    elib_mysql_field_index::CMD,
    elib_mysql_select::CMD,
    elib_mysql_insert::CMD,
    elib_mysql_update::CMD,
    elib_mysql_delete::CMD,
    elib_mysql_fetch_field_len::CMD,
    elib_mysql_fetch_field_type::CMD,
    elib_mysql_get_server_info::CMD,
    elib_mysql_get_client_info::CMD,
    elib_mysql_create_db::CMD,
    elib_mysql_delete_db::CMD,
    elib_mysql_search_db::CMD,
    elib_mysql_show_databases::CMD,
    elib_mysql_create_table::CMD,
    elib_mysql_change_table::CMD,
    elib_mysql_drop_table::CMD,
    elib_mysql_search_table::CMD,
    elib_mysql_show_table::CMD,
    elib_mysql_create_user::CMD,
    elib_mysql_delete_user::CMD,
    elib_mysql_search_user::CMD,
    elib_mysql_show_user::CMD,
    elib_mysql_change_user::CMD,
    elib_mysql_create_index::CMD,
    elib_mysql_drop_index::CMD,
    elib_mysql_error::CMD,
    elib_mysql_begin::CMD,
    elib_mysql_commit::CMD,
    elib_mysql_rollback::CMD,
    elib_mysql_type::CMD,
    elib_mysql_write_bin::CMD,
    elib_mysql_field_is_null::CMD,
    elib_mysql_select_database::CMD,
    elib_mysql_shut_down::CMD,
    elib_mysql_status::CMD,
    elib_mysql_affected_rows::CMD,
    elib_mysql_debug::CMD,
];
