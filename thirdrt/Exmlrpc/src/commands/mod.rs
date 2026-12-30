//! 支持库命令表（按原库 0..28 顺序注册，并在 29..33 追加 ERPC 2.0 扩展方法）。

pub mod class_erpc_server_fn_create_server;
pub mod class_erpc_server_fn_start_server;
pub mod class_erpc_server_fn_stop_server;
pub mod class_erpc_server_fn_set_pool_thread_num;
pub mod class_erpc_server_fn_get_request_text;
pub mod class_erpc_server_fn_get_request_bin;
pub mod class_erpc_server_fn_send_result_text;
pub mod class_erpc_server_fn_send_result_bin;
pub mod class_erpc_server_fn_get_client_handle;
pub mod class_erpc_server_fn_get_client_ip_addr;
pub mod class_erpc_server_fn_get_client_count;
pub mod class_erpc_server_fn_get_all_client;
pub mod class_erpc_server_fn_disconnect;
pub mod class_erpc_server_fn_server_release;
pub mod class_erpc_client_fn_create_client;
pub mod class_erpc_client_fn_client_connect;
pub mod class_erpc_client_fn_clientdis_connect;
pub mod class_erpc_client_fn_send_syn_request_text;
pub mod class_erpc_client_fn_send_syn_request_bin;
pub mod class_erpc_client_fn_send_asyn_request_text;
pub mod class_erpc_client_fn_send_asyn_request_bin;
pub mod class_erpc_client_fn_get_result_text;
pub mod class_erpc_client_fn_get_result_bin;
pub mod class_erpc_client_fn_release_client;
pub mod class_erpc_client_fn_client_get_msg_kind;
pub mod class_erpc_client_fn_client_demo2;
pub mod class_erpc_client_fn_client_demo3;
pub mod class_erpc_server_fn_get_msg_kind;
pub mod class_erpc_server_fn_client_demo4;
pub mod class_erpc_client_fn_set_protocol_version;
pub mod class_erpc_client_fn_is_connected;
pub mod class_erpc_server_fn_get_client_proto_ver;
pub mod class_erpc_server_fn_broadcast_bin;
pub mod class_erpc_server_fn_broadcast_text;
pub mod erpc_v2_ext;
pub mod erpc_context_cmds;
pub mod rpc_op;

pub const COMMANDS: [edk::CmdEntry; 55] = [
    class_erpc_server_fn_create_server::CMD,
    class_erpc_server_fn_start_server::CMD,
    class_erpc_server_fn_stop_server::CMD,
    class_erpc_server_fn_set_pool_thread_num::CMD,
    class_erpc_server_fn_get_request_text::CMD,
    class_erpc_server_fn_get_request_bin::CMD,
    class_erpc_server_fn_send_result_text::CMD,
    class_erpc_server_fn_send_result_bin::CMD,
    class_erpc_server_fn_get_client_handle::CMD,
    class_erpc_server_fn_get_client_ip_addr::CMD,
    class_erpc_server_fn_get_client_count::CMD,
    class_erpc_server_fn_get_all_client::CMD,
    class_erpc_server_fn_disconnect::CMD,
    class_erpc_server_fn_server_release::CMD,
    class_erpc_client_fn_create_client::CMD,
    class_erpc_client_fn_client_connect::CMD,
    class_erpc_client_fn_clientdis_connect::CMD,
    class_erpc_client_fn_send_syn_request_text::CMD,
    class_erpc_client_fn_send_syn_request_bin::CMD,
    class_erpc_client_fn_send_asyn_request_text::CMD,
    class_erpc_client_fn_send_asyn_request_bin::CMD,
    class_erpc_client_fn_get_result_text::CMD,
    class_erpc_client_fn_get_result_bin::CMD,
    class_erpc_client_fn_release_client::CMD,
    class_erpc_client_fn_client_get_msg_kind::CMD,
    class_erpc_client_fn_client_demo2::CMD,
    class_erpc_client_fn_client_demo3::CMD,
    class_erpc_server_fn_get_msg_kind::CMD,
    class_erpc_server_fn_client_demo4::CMD,
    class_erpc_client_fn_set_protocol_version::CMD,
    class_erpc_client_fn_is_connected::CMD,
    class_erpc_server_fn_get_client_proto_ver::CMD,
    class_erpc_server_fn_broadcast_bin::CMD,
    class_erpc_server_fn_broadcast_text::CMD,
    // 34..=39: ERPC v2.1 服务端/客户端协程与声明式调用扩展
    erpc_v2_ext::server_get_bound_port::CMD,
    erpc_v2_ext::client_async_send_text::CMD,
    erpc_v2_ext::client_async_send_bin::CMD,
    erpc_v2_ext::client_rpc_call::CMD,
    erpc_v2_ext::client_get_last_error::CMD,
    erpc_v2_ext::client_get_last_err_code::CMD,
    // 40..=50: RPC上下文 (ERPCContext) 构造/复制/析构与成员方法
    erpc_context_cmds::ctor::CMD,
    erpc_context_cmds::copy::CMD,
    erpc_context_cmds::dtor::CMD,
    erpc_context_cmds::get_client_handle::CMD,
    erpc_context_cmds::get_client_ip::CMD,
    erpc_context_cmds::get_proto_ver::CMD,
    erpc_context_cmds::get_method::CMD,
    erpc_context_cmds::get_raw_text::CMD,
    erpc_context_cmds::get_raw_bin::CMD,
    erpc_context_cmds::set_attr::CMD,
    erpc_context_cmds::get_attr::CMD,
    // 51: 编译器声明式 RPC 运行桥接槽位（HIDDEN）
    rpc_op::CMD,
    erpc_v2_ext::client_async_connect::CMD,
    // 53..=54: ERPC v2.2 TLS 1.3 / mTLS 安全传输扩展
    erpc_v2_ext::server_start_tls::CMD,
    erpc_v2_ext::client_configure_tls::CMD,
];
