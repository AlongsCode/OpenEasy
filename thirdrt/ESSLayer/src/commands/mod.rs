//! 支持库命令表（按原库 0..N-1 顺序注册）。

pub mod class_security_server_fn_create_server;
pub mod class_security_server_fn_start_server;
pub mod class_security_server_fn_stop_server;
pub mod class_security_server_fn_set_link_private_key;
pub mod class_security_server_fn_server_send_data;
pub mod class_security_server_fn_server_get_msg_code;
pub mod class_security_server_fn_get_client_handle;
pub mod class_security_server_fn_get_client_ip_addr;
pub mod class_security_server_fn_server_get_msg_data;
pub mod class_security_server_fn_close_client;
pub mod class_security_server_fn_release_server;
pub mod class_security_server_fn_reserve1;
pub mod class_security_server_fn_reserve2;
pub mod class_security_server_fn_reserve3;
pub mod class_security_client_fn_create_client;
pub mod class_security_client_fn_set_link_public_key;
pub mod class_security_client_fn_set_encrypt_style;
pub mod class_security_client_fn_client_connect;
pub mod class_security_client_fn_disconnect_client;
pub mod class_security_client_fn_client_get_msg_code;
pub mod class_security_client_fnrecv_client;
pub mod class_security_client_fnsend_client;
pub mod class_security_client_fn_release_client;
pub mod class_security_client_fn_reserve4;
pub mod class_security_client_fn_reserve5;
pub mod class_security_client_fn_reserve6;

pub const COMMANDS: [edk::CmdEntry; 27] = [
    class_security_server_fn_create_server::CMD,
    class_security_server_fn_start_server::CMD,
    class_security_server_fn_stop_server::CMD,
    class_security_server_fn_set_link_private_key::CMD,
    class_security_server_fn_server_send_data::CMD,
    class_security_server_fn_server_get_msg_code::CMD,
    class_security_server_fn_get_client_handle::CMD,
    class_security_server_fn_get_client_ip_addr::CMD,
    class_security_server_fn_server_get_msg_data::CMD,
    class_security_server_fn_close_client::CMD,
    class_security_server_fn_release_server::CMD,
    class_security_server_fn_reserve1::CMD,
    class_security_server_fn_reserve2::CMD,
    class_security_server_fn_reserve3::CMD,
    class_security_client_fn_create_client::CMD,
    class_security_client_fn_set_link_public_key::CMD,
    class_security_client_fn_set_encrypt_style::CMD,
    class_security_client_fn_client_connect::CMD,
    class_security_client_fn_disconnect_client::CMD,
    class_security_client_fn_client_get_msg_code::CMD,
    class_security_client_fnrecv_client::CMD,
    class_security_client_fnsend_client::CMD,
    class_security_client_fn_release_client::CMD,
    class_security_client_fn_reserve4::CMD,
    class_security_client_fn_reserve5::CMD,
    class_security_client_fn_reserve6::CMD,
    class_security_client_fn_client_connect::asynchronous::CMD,
];
