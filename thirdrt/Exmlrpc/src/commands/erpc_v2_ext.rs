//! ERPC v2.1/v2.2 扩展方法（槽位 34..=39、52..=54）：
//! - 34: 远程服务.取监听端口
//! - 35: 请求客户端.协程发送文本 (CommandState::ASYNC)
//! - 36: 请求客户端.协程发送字节集 (CommandState::ASYNC)
//! - 37: 请求客户端.调用 (CommandState::ASYNC | CommandState::FALLIBLE -> JSON)
//! - 38: 请求客户端.取最后错误
//! - 39: 请求客户端.取最后错误码
//! - 52: 请求客户端.协程连接
//! - 53: 远程服务.启动TLS（支持 TLS 1.3 与可选 mTLS 双向认证）
//! - 54: 请求客户端.配置TLS（支持自定义 CA、跳过校验、mTLS 客户证书与 SNI 覆盖）

pub mod server_get_bound_port {
    use edk::abi::*;

    edk::edk_raw_cmd! {
        name: "取监听端口",
        eg: "GetBoundPort",
        explain: "返回远程服务当前实际监听的 TCP 端口号（配合 启动(0) 自动分配端口时尤为实用）；未启动返回 0。",
        owner_type: 0,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_INT,
        symbol: "exmlrpc_fnServerGetBoundPort",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let port = unsafe {
            crate::server::borrow_server_or_init(args)
                .map(|srv| srv.bound_port() as i32)
                .unwrap_or(0)
        };
        crate::runtime::write_i32(ret, port);
    }
}

pub mod client_async_send_text {
    use edk::abi::*;

    edk::edk_raw_cmd! {
        name: "协程发送文本",
        eg: "AsyncSendText",
        explain: "无阻塞协程发送原始 ERPC 文本请求并自动等待回复文本（可在同步、@异步及 .并发 块中直接调用，支持单连接并发多路复用）；失败返回空文本并写入最后错误。",
        owner_type: 1,
        state: CommandState(CommandState::ASYNC.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "exmlrpc_fnClientAsyncSendText",
        args: [
            edk::edk_arg!("请求文本", SDT_TEXT, ArgState::NONE, "欲发送的文本载荷"),
            edk::edk_arg!("超时毫秒", SDT_INT, ArgState::OPTIONAL, "超时时间（毫秒），省略或 <=0 默认 30000"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let payload = crate::runtime::arg_text_bytes(args, 1);
        let timeout_ms = crate::runtime::arg_i32(args, 2, 30_000);
        let tid = unsafe {
            crate::client::borrow_client_or_init(args)
                .map(|cli| cli.send_coro(payload, timeout_ms, true))
                .unwrap_or(0)
        };
        crate::runtime::write_i64(ret, tid);
    }
}

pub mod client_async_send_bin {
    use edk::abi::*;

    edk::edk_raw_cmd! {
        name: "协程发送字节集",
        eg: "AsyncSendBin",
        explain: "无阻塞协程发送原始 ERPC 字节集请求并自动等待回复字节集（支持在 .并发 中单连接多路复用）；失败返回空字节集并写入最后错误。",
        owner_type: 1,
        state: CommandState(CommandState::ASYNC.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BIN,
        symbol: "exmlrpc_fnClientAsyncSendBin",
        args: [
            edk::edk_arg!("请求字节集", SDT_BIN, ArgState::NONE, "欲发送的字节集载荷"),
            edk::edk_arg!("超时毫秒", SDT_INT, ArgState::OPTIONAL, "超时时间（毫秒），省略或 <=0 默认 30000"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let payload = crate::runtime::arg_bin_bytes(args, 1);
        let timeout_ms = crate::runtime::arg_i32(args, 2, 30_000);
        let tid = unsafe {
            crate::client::borrow_client_or_init(args)
                .map(|cli| cli.send_coro(payload, timeout_ms, false))
                .unwrap_or(0)
        };
        crate::runtime::write_i64(ret, tid);
    }
}

pub mod client_rpc_call {
    use edk::abi::*;

    edk::edk_raw_cmd! {
        name: "调用",
        eg: "Call",
        explain: "无阻塞协程调用远端声明式 @eRPC方法（如 \"user.get\"），返回原生 JSON 结果；远端返回错误、超时或断线将自动作为 @可错误 异常传播给 .尝试/.出错。",
        owner_type: 1,
        state: CommandState(
            CommandState::ASYNC.raw()
                | CommandState::FALLIBLE.raw()
                | CommandState::OS_WIN.raw()
                | CommandState::OS_LINUX.raw()
        ),
        ret: JSON_DATA_TYPE,
        symbol: "exmlrpc_fnClientRpcCall",
        args: [
            edk::edk_arg!("方法名", SDT_TEXT, ArgState::NONE, "远端 RPC 方法全名（如 \"user.get\"）"),
            edk::edk_arg!("参数", SDT_ALL, ArgState::OPTIONAL, "可选：请求参数 JSON 或 JSON 文本（如 { \"uid\": 42 }），省略视为空对象 {}"),
            edk::edk_arg!("超时毫秒", SDT_INT, ArgState::OPTIONAL, "超时时间（毫秒），省略或 <=0 默认 30000"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let method = crate::runtime::arg_text_lossy(args, 1);
        let params = crate::runtime::arg_json_value(args, 2);
        let timeout_ms = crate::runtime::arg_i32(args, 3, 30_000);
        let tid = unsafe {
            crate::client::borrow_client_or_init(args)
                .map(|cli| cli.call_rpc_coro(method, params, timeout_ms))
                .unwrap_or(0)
        };
        crate::runtime::write_i64(ret, tid);
    }
}

pub mod client_get_last_error {
    use edk::abi::*;

    edk::edk_raw_cmd! {
        name: "取最后错误",
        eg: "GetLastError",
        explain: "返回最近一次协程发送或 RPC 调用的错误描述（成功时为空文本）。",
        owner_type: 1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "exmlrpc_fnClientGetLastError",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let msg = unsafe {
            crate::client::borrow_client_or_init(args)
                .map(|cli| cli.last_error())
                .unwrap_or_default()
        };
        crate::runtime::write_text_str(ret, &msg);
    }
}

pub mod client_get_last_err_code {
    use edk::abi::*;

    edk::edk_raw_cmd! {
        name: "取最后错误码",
        eg: "GetLastErrorCode",
        explain: "返回最近一次协程发送或 RPC 调用的错误代码（成功时为 0，超时为 408，连接断开为 503，或服务端返回的业务错误码）。",
        owner_type: 1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_INT,
        symbol: "exmlrpc_fnClientGetLastErrCode",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let code = unsafe {
            crate::client::borrow_client_or_init(args)
                .map(|cli| cli.last_err_code())
                .unwrap_or(0)
        };
        crate::runtime::write_i32(ret, code);
    }
}

pub mod client_async_connect {
    use edk::abi::*;

    edk::edk_raw_cmd! {
        name: "协程连接",
        eg: "AsyncConnect",
        explain: "等待连接建立后返回真。可在 @异步 子程序中挂起等待，失败交由 .尝试 或 @可错误 处理。连接期间调用断开可取消本次连接。",
        owner_type: 1,
        state: CommandState(CommandState::ASYNC.raw() | CommandState::FALLIBLE.raw()
            | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "exmlrpc_fnClientAsyncConnect",
        args: [
            edk::edk_arg!("端口号", SDT_INT, ArgState::NONE, "服务器端口，取值 1 到 65535"),
            edk::edk_arg!("服务器地址", SDT_TEXT, ArgState::NONE, "服务器 IP 地址或域名"),
            edk::edk_arg!("请求方式", SDT_BOOL, ArgState::OPTIONAL, "默认为真，使用同步或协程请求。假表示使用传统异步回调"),
            edk::edk_arg!("处理函数", SDT_SUB_PTR, ArgState::OPTIONAL, "请求方式为假时必填。收到数据或意外断开时调用，参数为消息地址"),
            edk::edk_arg!("超时毫秒", SDT_INT, ArgState::OPTIONAL, "等待连接的最长时间，省略或不大于零时为 10000 毫秒"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        use crate::runtime::*;
        let Some(task) = edk::host::AsyncTask::new("请求客户端.协程连接") else {
            return write_i64(ret, 0);
        };
        write_i64(ret, task.id());
        let Some(client) = (unsafe { crate::client::borrow_client_or_init(args) }) else {
            return task.fail(400, "请求客户端无效");
        };
        client.connect_coro(
            arg_i32(args, 1, 0),
            &arg_text_lossy(args, 2),
            arg_bool(args, 3, true),
            arg_sub_ptr(args, 4),
            arg_i32(args, 5, 0),
            task,
        );
    }
}

pub mod server_start_tls {
    use edk::abi::*;

    edk::edk_raw_cmd! {
        name: "启动TLS",
        eg: "StartServerTls",
        explain: "以 TLS 1.3 / mTLS 加密模式启动远程服务（支持 PEM 证书链与私钥；提供客户端 CA 证书路径时自动启用 mTLS 双向认证，拒绝未持有受信任证书的客户端）；成功返回真，失败返回假。",
        owner_type: 0,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "exmlrpc_fnServerStartTls",
        args: [
            edk::edk_arg!("端口", SDT_INT, ArgState::NONE, "服务监听端口号（填 0 表示由系统自动分配可用端口，可通过 取监听端口 获取）"),
            edk::edk_arg!("证书文件路径", SDT_TEXT, ArgState::NONE, "服务端 PEM 格式证书链文件路径"),
            edk::edk_arg!("私钥文件路径", SDT_TEXT, ArgState::NONE, "服务端 PEM 格式私钥文件路径"),
            edk::edk_arg!("客户端CA证书路径", SDT_TEXT, ArgState::OPTIONAL, "可选：客户端 CA 根证书 PEM 文件路径；提供时开启 mTLS 强制校验证书"),
            edk::edk_arg!("回调函数", SDT_SUB_PTR, ArgState::OPTIONAL, "可选：传统消息回调函数指针；使用声明式 @eRPC方法 / @eRPC事件 时可省略"),
            edk::edk_arg!("监听地址", SDT_TEXT, ArgState::OPTIONAL, "可选：绑定监听地址（省略默认 0.0.0.0，如 127.0.0.1 或 ::）"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let port = crate::runtime::arg_i32(args, 1, 0);
        let cert_path = crate::runtime::arg_text_lossy(args, 2);
        let key_path = crate::runtime::arg_text_lossy(args, 3);
        let client_ca = crate::runtime::arg_text_lossy(args, 4);
        let cb = crate::runtime::arg_sub_ptr(args, 5);
        let listen_host = crate::runtime::arg_text_lossy(args, 6);
        let client_ca_opt = if client_ca.trim().is_empty() {
            None
        } else {
            Some(client_ca.as_str())
        };
        let ok = unsafe {
            crate::server::borrow_server_or_init(args)
                .map(|srv| srv.start_tls(port, &cert_path, &key_path, client_ca_opt, cb, &listen_host))
                .unwrap_or(false)
        };
        crate::runtime::write_bool(ret, ok);
    }
}

pub mod client_configure_tls {
    use edk::abi::*;

    edk::edk_raw_cmd! {
        name: "配置TLS",
        eg: "ConfigureTls",
        explain: "为后续 连接 / 协程连接 启用并配置 TLS 1.3 / mTLS 客户端安全参数（支持自定义 CA 根证书、开发期跳过证书校验、mTLS 客户端证书与私钥以及 SNI 主机名覆盖）；成功返回真，失败返回假并写入最后错误。",
        owner_type: 1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "exmlrpc_fnClientConfigureTls",
        args: [
            edk::edk_arg!("CA证书路径", SDT_TEXT, ArgState::OPTIONAL, "可选：自定义受信任 CA 根证书 PEM 文件路径；省略时使用内置 WebPKI 公共根证书"),
            edk::edk_arg!("跳过证书校验", SDT_BOOL, ArgState::OPTIONAL, "可选：为真时跳过服务端证书校验（仅建议用于本地自签名调试证书），默认假"),
            edk::edk_arg!("客户端证书路径", SDT_TEXT, ArgState::OPTIONAL, "可选：mTLS 双向认证客户端 PEM 证书链文件路径（需与客户端私钥成对提供）"),
            edk::edk_arg!("客户端私钥路径", SDT_TEXT, ArgState::OPTIONAL, "可选：mTLS 双向认证客户端 PEM 私钥文件路径（需与客户端证书成对提供）"),
            edk::edk_arg!("SNI主机名", SDT_TEXT, ArgState::OPTIONAL, "可选：覆盖 TLS 握手使用的 SNI 主机名或 IP；省略时使用连接时的服务器地址"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ca_path = crate::runtime::arg_text_lossy(args, 1);
        let skip_verify = crate::runtime::arg_bool(args, 2, false);
        let cli_cert = crate::runtime::arg_text_lossy(args, 3);
        let cli_key = crate::runtime::arg_text_lossy(args, 4);
        let sni = crate::runtime::arg_text_lossy(args, 5);
        fn opt(s: &str) -> Option<&str> {
            if s.trim().is_empty() {
                None
            } else {
                Some(s)
            }
        }
        let ok = unsafe {
            crate::client::borrow_client_or_init(args)
                .map(|cli| {
                    cli.configure_tls(
                        opt(&ca_path),
                        skip_verify,
                        opt(&cli_cert),
                        opt(&cli_key),
                        opt(&sni),
                    )
                })
                .unwrap_or(false)
        };
        crate::runtime::write_bool(ret, ok);
    }
}
