//! 命令注册表（0..=324，槽位 0..=24 对齐原版 internet.fne，25..=293 为 v3.0 扩展类，92 为路由桥接，294..=320 为 v3.1 原生 HTTP/2 gRPC 扩展与自动挂载钩子，321..=324 为 v3.2 OpenAPI 与 Redis 分布式 Session/限流）。

#[macro_export]
macro_rules! define_arc_lifecycle {
    (
        ty: $inner:ty,
        init: $init:expr,
        ctor: ($c_name:literal, $c_eg:literal, $c_exp:literal, $c_sym:literal),
        dtor: ($d_name:literal, $d_eg:literal, $d_exp:literal, $d_sym:literal),
        copy: ($k_name:literal, $k_eg:literal, $k_exp:literal, $k_sym:literal, [$($k_args:tt)*]) $(,)?
    ) => {
        pub mod ctor {
            use std::sync::Arc;
            use edk::abi::*;
            use $crate::runtime::set_arc_slot;
            edk::edk_raw_cmd! {
                name: $c_name, eg: $c_eg, explain: $c_exp, category: -1,
                state: CommandState(CommandState::OBJECT_CONSTRUCT.raw() | CommandState::HIDDEN.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
                ret: SDT_NULL, symbol: $c_sym, args: [], fn: implement,
            }
            fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
                if let Some(s) = args.first() {
                    unsafe { set_arc_slot(s, Arc::new($init)) };
                }
            }
        }
        pub mod dtor {
            use edk::abi::*;
            use $crate::runtime::drop_arc_slot;
            edk::edk_raw_cmd! {
                name: $d_name, eg: $d_eg, explain: $d_exp, category: -1,
                state: CommandState(CommandState::OBJECT_FREE.raw() | CommandState::HIDDEN.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
                ret: SDT_NULL, symbol: $d_sym, args: [], fn: implement,
            }
            fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
                if let Some(s) = args.first() {
                    unsafe { drop_arc_slot::<$inner>(s) };
                }
            }
        }
        pub mod copy {
            use edk::abi::*;
            use $crate::runtime::copy_arc_slot;
            edk::edk_raw_cmd! {
                name: $k_name, eg: $k_eg, explain: $k_exp, category: -1,
                state: CommandState(CommandState::OBJECT_COPY.raw() | CommandState::HIDDEN.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
                ret: SDT_NULL, symbol: $k_sym, args: [$($k_args)*], fn: implement,
            }
            fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
                if args.len() >= 2 {
                    unsafe { copy_arc_slot::<$inner>(&args[0], &args[1]) };
                }
            }
        }
    };
}

// ---- 原版 internet.fne 兼容区（槽位 0..=24）----
pub mod fn_connect_smtp_server;
pub mod fn_disconnect_smtp_server;
pub mod fn_attach_file;
pub mod fn_attach_data;
pub mod fn_empty_attachment;
pub mod fn_send_mail;
pub mod fn_set_proxy_name;
pub mod fn_get_http_file;
pub mod fn_connect_ftp_server;
pub mod fn_disconnect_ftp_server;
pub mod fn_get_ftp_file;
pub mod fn_put_ftp_file;
pub mod fn_delete_ftp_file;
pub mod fn_rename_ftp_file;
pub mod fn_create_ftp_dir;
pub mod fn_remove_ftp_dir;
pub mod fn_set_current_ftp_dir;
pub mod fn_get_current_ftp_dir;
pub mod fn_list_ftp_dir;
pub mod fn_get_entries_count;
pub mod fn_get_entry_name;
pub mod fn_get_user_name;
pub mod fn_ras_dial;
pub mod fn_is_online;
pub mod fn_ras_hang_up;

// ---- v3.0 现代互联网扩展区（槽位 25..=293）----
pub mod cache;
pub mod cron_sched;
pub mod crypto;
pub mod ftp_client;
pub mod ftp_server;
pub mod grpc_client;
pub mod grpc_hook;
pub mod grpc_server;
pub mod html_parser;
pub mod http_client;
pub mod http_client_response;
pub mod http_request;
pub mod http_response;
pub mod http_server;
pub mod route_op;
pub mod smtp_client;
pub mod ws_client;
pub mod ws_server;

/// `_gRPC钩子注册` 命令在 `COMMANDS` 表中的固定槽位号（供 `attr_schema.rs` 的 `@gRPC方法` `hook_cmd_slot` 引用）。
pub const GRPC_HOOK_CMD_SLOT: i32 = 320;

pub const COMMANDS: [edk::CmdEntry; 341] = [
    // ---- 原版 internet.fne 兼容区：槽位 0..=24（严禁移动顺序）----
    fn_connect_smtp_server::CMD,
    fn_disconnect_smtp_server::CMD,
    fn_attach_file::CMD,
    fn_attach_data::CMD,
    fn_empty_attachment::CMD,
    fn_send_mail::CMD,
    fn_set_proxy_name::CMD,
    fn_get_http_file::CMD,
    fn_connect_ftp_server::CMD,
    fn_disconnect_ftp_server::CMD,
    fn_get_ftp_file::CMD,
    fn_put_ftp_file::CMD,
    fn_delete_ftp_file::CMD,
    fn_rename_ftp_file::CMD,
    fn_create_ftp_dir::CMD,
    fn_remove_ftp_dir::CMD,
    fn_set_current_ftp_dir::CMD,
    fn_get_current_ftp_dir::CMD,
    fn_list_ftp_dir::CMD,
    fn_get_entries_count::CMD,
    fn_get_entry_name::CMD,
    fn_get_user_name::CMD,
    fn_ras_dial::CMD,
    fn_is_online::CMD,
    fn_ras_hang_up::CMD,
    // ---- v3.0 现代互联网扩展区：槽位 25..=242（槽位 92 为 _路由运行 桥接槽位）----
    http_server::ctor::CMD,
    http_server::dtor::CMD,
    http_server::copy::CMD,
    http_server::start::CMD,
    http_server::stop::CMD,
    http_server::is_running::CMD,
    http_server::get_port::CMD,
    http_server::register_route::CMD,
    http_server::register_middleware::CMD,
    http_server::mount_auto_routes::CMD,
    http_server::set_feedback_keys::CMD,
    http_server::route_count::CMD,
    http_request::ctor::CMD,
    http_request::dtor::CMD,
    http_request::copy::CMD,
    http_request::get_method::CMD,
    http_request::get_path::CMD,
    http_request::get_raw_query::CMD,
    http_request::get_path_param::CMD,
    http_request::get_query_param::CMD,
    http_request::get_param::CMD,
    http_request::get_int_param::CMD,
    http_request::get_header::CMD,
    http_request::get_cookie::CMD,
    http_request::get_body_text::CMD,
    http_request::get_body_bin::CMD,
    http_request::get_remote_addr::CMD,
    http_request::set_attr::CMD,
    http_request::get_attr::CMD,
    http_response::ctor::CMD,
    http_response::dtor::CMD,
    http_response::copy::CMD,
    http_response::set_status::CMD,
    http_response::set_header::CMD,
    http_response::set_cookie::CMD,
    http_response::write_text_cmd::CMD,
    http_response::write_bin_cmd::CMD,
    http_response::write_json_cmd::CMD,
    http_response::write_ok_cmd::CMD,
    http_response::write_err_cmd::CMD,
    http_response::redirect_cmd::CMD,
    http_client::ctor::CMD,
    http_client::dtor::CMD,
    http_client::copy::CMD,
    http_client::set_timeout::CMD,
    http_client::set_default_header::CMD,
    http_client::request_sync::CMD,
    http_client::get_sync::CMD,
    http_client::post_sync::CMD,
    http_client::request_async::CMD,
    http_client::get_async::CMD,
    http_client::post_async::CMD,
    http_client::get_last_status::CMD,
    http_client::get_last_header::CMD,
    ws_server::ctor::CMD,
    ws_server::dtor::CMD,
    ws_server::copy::CMD,
    ws_server::start::CMD,
    ws_server::stop::CMD,
    ws_server::get_port::CMD,
    ws_server::send_text::CMD,
    ws_server::join_channel::CMD,
    ws_server::leave_channel::CMD,
    ws_server::broadcast_channel::CMD,
    ws_server::set_client_attr::CMD,
    ws_server::get_client_attr::CMD,
    ws_server::disconnect_client::CMD,
    route_op::CMD,
    http_server::start_https::CMD,
    http_server::mount_auto_routes_by_tag::CMD,
    http_server::mount_static_dir::CMD,
    http_server::enable_cors::CMD,
    http_server::enable_session::CMD,
    http_server::enable_gzip::CMD,
    http_server::enable_rate_limit::CMD,
    http_server::set_max_body_size::CMD,
    http_server::graceful_stop::CMD,
    http_server::generate_self_signed_cert::CMD,
    http_request::get_form_param::CMD,
    http_request::get_double_param::CMD,
    http_request::get_all_params_json::CMD,
    http_request::get_all_headers_json::CMD,
    http_request::get_body_json::CMD,
    http_request::get_protocol_version::CMD,
    http_request::get_client_ip::CMD,
    http_request::get_upload_file_count::CMD,
    http_request::get_upload_file_name::CMD,
    http_request::get_upload_file_content_type::CMD,
    http_request::get_upload_file_data::CMD,
    http_request::save_upload_file::CMD,
    http_request::get_session_id::CMD,
    http_request::get_session::CMD,
    http_request::set_session::CMD,
    http_request::remove_session::CMD,
    http_request::destroy_session::CMD,
    http_response::write_file_cmd::CMD,
    http_response::set_content_type_by_ext::CMD,
    http_response::get_status::CMD,
    http_response::clear_cmd::CMD,
    http_response::write_html_cmd::CMD,
    http_response::write_json_val_cmd::CMD,
    http_response::start_sse::CMD,
    http_response::send_sse_event::CMD,
    http_response::end_sse::CMD,
    http_client::set_proxy::CMD,
    http_client::set_follow_redirects::CMD,
    http_client::set_insecure_tls::CMD,
    http_client::enable_cookies::CMD,
    http_client::clear_cookies::CMD,
    http_client::set_user_agent::CMD,
    http_client::put_sync::CMD,
    http_client::put_async::CMD,
    http_client::delete_sync::CMD,
    http_client::delete_async::CMD,
    http_client::patch_sync::CMD,
    http_client::patch_async::CMD,
    http_client::head_sync::CMD,
    http_client::request_bin_sync::CMD,
    http_client::request_bin_async::CMD,
    http_client::upload_file_sync::CMD,
    http_client::upload_file_async::CMD,
    http_client::download_file_sync::CMD,
    http_client::download_file_async::CMD,
    http_client::get_last_headers_json::CMD,
    http_client::get_last_url::CMD,
    http_client::get_last_error::CMD,
    http_client::get_last_protocol::CMD,
    ws_server::send_bin::CMD,
    ws_server::broadcast_all::CMD,
    ws_server::get_client_count::CMD,
    ws_server::get_channel_count::CMD,
    ws_server::broadcast_channel_bin::CMD,
    ws_client::ctor::CMD,
    ws_client::dtor::CMD,
    ws_client::copy::CMD,
    ws_client::connect::CMD,
    ws_client::connect_async::CMD,
    ws_client::send_text::CMD,
    ws_client::send_bin::CMD,
    ws_client::recv_text::CMD,
    ws_client::recv_text_async::CMD,
    ws_client::recv_bin::CMD,
    ws_client::recv_bin_async::CMD,
    ws_client::send_ping::CMD,
    ws_client::close::CMD,
    ws_client::is_connected::CMD,
    ws_client::get_last_error::CMD,
    ws_client::set_insecure_tls::CMD,
    cache::ctor::CMD,
    cache::dtor::CMD,
    cache::copy::CMD,
    cache::set_max_capacity::CMD,
    cache::set_text::CMD,
    cache::get_text::CMD,
    cache::set_bin::CMD,
    cache::get_bin::CMD,
    cache::set_json::CMD,
    cache::get_json::CMD,
    cache::incr::CMD,
    cache::exists::CMD,
    cache::ttl::CMD,
    cache::delete::CMD,
    cache::clear::CMD,
    cache::count::CMD,
    cache::purge_expired::CMD,
    cron_sched::ctor::CMD,
    cron_sched::dtor::CMD,
    cron_sched::copy::CMD,
    cron_sched::add_cron_job::CMD,
    cron_sched::add_interval_job::CMD,
    cron_sched::start::CMD,
    cron_sched::stop::CMD,
    cron_sched::remove_job::CMD,
    cron_sched::clear::CMD,
    cron_sched::is_running::CMD,
    cron_sched::job_count::CMD,
    cron_sched::get_last_error::CMD,
    crypto::ctor::CMD,
    crypto::dtor::CMD,
    crypto::copy::CMD,
    crypto::md5::CMD,
    crypto::sha1::CMD,
    crypto::sha256::CMD,
    crypto::sha512::CMD,
    crypto::hmac_sha256::CMD,
    crypto::hmac_sha512::CMD,
    crypto::aes_gcm_encrypt::CMD,
    crypto::aes_gcm_decrypt::CMD,
    crypto::aes_cbc_encrypt::CMD,
    crypto::aes_cbc_decrypt::CMD,
    crypto::generate_rsa_keypair::CMD,
    crypto::rsa_encrypt::CMD,
    crypto::rsa_decrypt::CMD,
    crypto::rsa_sign::CMD,
    crypto::rsa_verify::CMD,
    crypto::jwt_sign::CMD,
    crypto::jwt_verify::CMD,
    crypto::base64_encode::CMD,
    crypto::base64_decode::CMD,
    crypto::base64url_encode::CMD,
    crypto::base64url_decode::CMD,
    crypto::url_encode::CMD,
    crypto::url_decode::CMD,
    crypto::uuid_v4::CMD,
    crypto::random_bytes::CMD,
    crypto::get_last_error::CMD,
    html_parser::ctor::CMD,
    html_parser::dtor::CMD,
    html_parser::copy::CMD,
    html_parser::parse::CMD,
    html_parser::select_text::CMD,
    html_parser::select_all_text_json::CMD,
    html_parser::select_attr::CMD,
    html_parser::select_all_attr_json::CMD,
    html_parser::select_html::CMD,
    html_parser::select_inner_html::CMD,
    html_parser::select_count::CMD,
    html_parser::regex_extract_json::CMD,
    // ---- 邮件客户端 (243..=256) ----
    smtp_client::ctor::CMD,
    smtp_client::dtor::CMD,
    smtp_client::copy::CMD,
    smtp_client::set_timeout::CMD,
    smtp_client::set_tls_mode::CMD,
    smtp_client::set_insecure_tls::CMD,
    smtp_client::connect::CMD,
    smtp_client::disconnect::CMD,
    smtp_client::is_connected::CMD,
    smtp_client::add_attachment_file::CMD,
    smtp_client::add_attachment_data::CMD,
    smtp_client::clear_attachments::CMD,
    smtp_client::send::CMD,
    smtp_client::get_last_error::CMD,
    // ---- FTP客户端 (257..=279) ----
    ftp_client::ctor::CMD,
    ftp_client::dtor::CMD,
    ftp_client::copy::CMD,
    ftp_client::set_timeout::CMD,
    ftp_client::set_passive::CMD,
    ftp_client::set_proxy::CMD,
    ftp_client::set_tls_mode::CMD,
    ftp_client::connect::CMD,
    ftp_client::disconnect::CMD,
    ftp_client::is_connected::CMD,
    ftp_client::download_file::CMD,
    ftp_client::upload_file::CMD,
    ftp_client::download_bytes::CMD,
    ftp_client::upload_bytes::CMD,
    ftp_client::delete_file::CMD,
    ftp_client::rename::CMD,
    ftp_client::create_dir::CMD,
    ftp_client::remove_dir::CMD,
    ftp_client::set_cwd::CMD,
    ftp_client::get_cwd::CMD,
    ftp_client::list_json::CMD,
    ftp_client::get_size::CMD,
    ftp_client::get_last_error::CMD,
    // ---- FTP服务器 (280..=293) ----
    ftp_server::ctor::CMD,
    ftp_server::dtor::CMD,
    ftp_server::copy::CMD,
    ftp_server::set_root_dir::CMD,
    ftp_server::add_user::CMD,
    ftp_server::remove_user::CMD,
    ftp_server::set_allow_anonymous::CMD,
    ftp_server::set_passive_ip::CMD,
    ftp_server::start::CMD,
    ftp_server::stop::CMD,
    ftp_server::is_running::CMD,
    ftp_server::get_port::CMD,
    ftp_server::get_online_count::CMD,
    ftp_server::get_last_error::CMD,
    // ---- v3.1 原生 HTTP/2 gRPC 服务器 (294..=303) ----
    grpc_server::ctor::CMD,
    grpc_server::dtor::CMD,
    grpc_server::copy::CMD,
    grpc_server::start::CMD,
    grpc_server::stop::CMD,
    grpc_server::is_running::CMD,
    grpc_server::get_port::CMD,
    grpc_server::get_method_count::CMD,
    grpc_server::get_methods_json::CMD,
    grpc_server::get_last_error::CMD,
    // ---- v3.1 原生 HTTP/2 gRPC 客户端 (304..=319) ----
    grpc_client::ctor::CMD,
    grpc_client::dtor::CMD,
    grpc_client::copy::CMD,
    grpc_client::connect::CMD,
    grpc_client::set_header::CMD,
    grpc_client::clear_headers::CMD,
    grpc_client::set_timeout::CMD,
    grpc_client::set_insecure_tls::CMD,
    grpc_client::call_bytes::CMD,
    grpc_client::async_call_bytes::CMD,
    grpc_client::call_struct::CMD,
    grpc_client::get_last_status::CMD,
    grpc_client::get_last_message::CMD,
    grpc_client::get_response_metadata_json::CMD,
    grpc_client::get_last_error::CMD,
    grpc_client::close::CMD,
    // ---- v3.1 声明式 @gRPC方法 启动期自动注册钩子槽位 (320) ----
    grpc_hook::CMD,
    // ---- v3.2 生产后端增强：OpenAPI 3.0.3 与 Redis 分布式 Session / 限流 (321..=324) ----
    http_server::generate_openapi_json::CMD,
    http_server::mount_openapi_docs::CMD,
    http_server::enable_redis_session::CMD,
    http_server::enable_redis_rate_limit::CMD,
    // ---- v3.2.1 高并发客户端增强：强类型 HTTP客户端响应（@异步+@可错误）& WSS 原生定时心跳 (325..=340) ----
    http_client::request_response_async::CMD,
    ws_client::set_auto_heartbeat::CMD,
    http_client_response::ctor::CMD,
    http_client_response::dtor::CMD,
    http_client_response::copy::CMD,
    http_client_response::is_ok::CMD,
    http_client_response::get_status::CMD,
    http_client_response::get_text::CMD,
    http_client_response::get_bytes::CMD,
    http_client_response::get_json::CMD,
    http_client_response::get_header::CMD,
    http_client_response::get_headers_json::CMD,
    http_client_response::get_url::CMD,
    http_client_response::get_protocol::CMD,
    http_client_response::get_error::CMD,
    http_client::request_response_sync::CMD,
];
