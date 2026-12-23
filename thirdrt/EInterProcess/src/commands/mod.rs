//! 支持库命令表（按原库 0..N-1 顺序注册）。

pub mod class_mailslot_client_fn_close_mailslot_client;
pub mod class_mailslot_client_fn_constructor_client;
pub mod class_mailslot_client_fn_create_mailslot_client;
pub mod class_mailslot_client_fn_destructor_client;
pub mod class_mailslot_client_fnw_data_to_client;
pub mod class_mailslot_server_fn_close_mailslot_server;
pub mod class_mailslot_server_fn_constructor_server;
pub mod class_mailslot_server_fn_create_mailslot_server;
pub mod class_mailslot_server_fn_destructor_server;
pub mod class_mailslot_server_fnr_data_from_server;
pub mod class_map_file_fn_close_map_file;
pub mod class_map_file_fn_create_map_file;
pub mod class_map_file_fn_map_constructor;
pub mod class_map_file_fn_map_destructor;
pub mod class_map_file_fn_map_to_memory;
pub mod class_map_file_fn_open_map_file;
pub mod class_map_file_fn_read_map_file_data;
pub mod class_map_file_fn_un_map_to_memory;
pub mod class_map_file_fn_write_map_file_data;
pub mod fn_connect_named_pipe;
pub mod fn_create_named_pipe;
pub mod fn_dis_connect_named_pipe;
pub mod fn_listen_named_pipe;
pub mod fn_read_named_pipe;
pub mod fn_release_named_pipe;
pub mod fn_write_named_pipe;

pub const COMMANDS: [edk::CmdEntry; 26] = [
    fn_create_named_pipe::CMD,
    fn_listen_named_pipe::CMD,
    fn_connect_named_pipe::CMD,
    fn_read_named_pipe::CMD,
    fn_write_named_pipe::CMD,
    fn_dis_connect_named_pipe::CMD,
    fn_release_named_pipe::CMD,
    class_mailslot_server_fn_constructor_server::CMD,
    class_mailslot_server_fn_destructor_server::CMD,
    class_mailslot_server_fn_create_mailslot_server::CMD,
    class_mailslot_server_fnr_data_from_server::CMD,
    class_mailslot_server_fn_close_mailslot_server::CMD,
    class_mailslot_client_fn_constructor_client::CMD,
    class_mailslot_client_fn_destructor_client::CMD,
    class_mailslot_client_fn_create_mailslot_client::CMD,
    class_mailslot_client_fnw_data_to_client::CMD,
    class_mailslot_client_fn_close_mailslot_client::CMD,
    class_map_file_fn_map_constructor::CMD,
    class_map_file_fn_map_destructor::CMD,
    class_map_file_fn_create_map_file::CMD,
    class_map_file_fn_open_map_file::CMD,
    class_map_file_fn_map_to_memory::CMD,
    class_map_file_fn_read_map_file_data::CMD,
    class_map_file_fn_write_map_file_data::CMD,
    class_map_file_fn_un_map_to_memory::CMD,
    class_map_file_fn_close_map_file::CMD,
];
