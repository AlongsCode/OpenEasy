//! `gRPC客户端` (`GrpcClient`) 类方法（槽位 304..=319，共 16 个命令）。

fn ensure_cli(self_arg: &edk::abi::MDataInf) -> std::sync::Arc<crate::grpc::GrpcClientInner> {
    crate::runtime::ensure_arc_slot(self_arg, crate::grpc::GrpcClientInner::new)
}

crate::define_arc_lifecycle! {
    ty: crate::grpc::GrpcClientInner,
    init: crate::grpc::GrpcClientInner::new(),
    ctor: ("_gRPC客户端构造", "GrpcClientCtor", "构造 gRPC客户端 对象。", "internet_fnGrpcClientCtor"),
    dtor: ("_gRPC客户端析构", "GrpcClientDtor", "析构 gRPC客户端 对象。", "internet_fnGrpcClientDtor"),
    copy: ("_gRPC客户端复制", "GrpcClientCopy", "复制 gRPC客户端 对象引用。", "internet_fnGrpcClientCopy", []),
}

pub mod connect {
    use edk::abi::*;
    use super::ensure_cli;
    use crate::runtime::{read_i32, read_text, slot_from_arg, write_bool};

    edk::edk_raw_cmd! {
        name: "连接",
        eg: "Connect",
        explain: "连接到目标 HTTP/2 gRPC 服务端（支持 http:// 明文 h2c 与 https:// TLS h2 ALPN）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnGrpcClientConnect",
        args: [
            edk::edk_arg!("地址URL", SDT_TEXT, ArgState::NONE, "服务端地址，如 http://127.0.0.1:50051 或 https://api.example.com:443"),
            edk::edk_arg!("超时毫秒", SDT_INT, ArgState::OPTIONAL, "可选连接与调用超时毫秒数（默认沿用当前超时设置）"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_bool(ret, false);
            return;
        };
        let timeout_opt = slot_from_arg(args, 2).and_then(|a| {
            let base = a.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
            if base == SDT_NULL {
                None
            } else {
                Some(read_i32(args, 2, 15_000))
            }
        });
        let ok = ensure_cli(s).connect_sync(&read_text(args, 1), timeout_opt);
        write_bool(ret, ok);
    }
}

pub mod set_header {
    use edk::abi::*;
    use super::ensure_cli;
    use crate::runtime::read_text;

    edk::edk_raw_cmd! {
        name: "置请求头",
        eg: "SetHeader",
        explain: "添加或覆盖 gRPC 客户端默认请求 Metadata 头（如 authorization、x-trace-id）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_NULL,
        symbol: "internet_fnGrpcClientSetHeader",
        args: [
            edk::edk_arg!("键", SDT_TEXT, ArgState::NONE, "Metadata 键名（自动转小写）"),
            edk::edk_arg!("值", SDT_TEXT, ArgState::NONE, "Metadata 值"),
        ],
        fn: implement,
    }

    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            ensure_cli(s).set_header(&read_text(args, 1), &read_text(args, 2));
        }
    }
}

pub mod clear_headers {
    use edk::abi::*;
    use super::ensure_cli;

    edk::edk_raw_cmd! {
        name: "清空请求头",
        eg: "ClearHeaders",
        explain: "清空 gRPC 客户端的全部默认请求 Metadata 头。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_NULL,
        symbol: "internet_fnGrpcClientClearHeaders",
        args: [],
        fn: implement,
    }

    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            ensure_cli(s).clear_headers();
        }
    }
}

pub mod set_timeout {
    use edk::abi::*;
    use super::ensure_cli;
    use crate::runtime::read_i32;

    edk::edk_raw_cmd! {
        name: "置超时",
        eg: "SetTimeout",
        explain: "设置 gRPC 客户端连接与单次调用的超时时间（毫秒，默认 15000）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_NULL,
        symbol: "internet_fnGrpcClientSetTimeout",
        args: [edk::edk_arg!("超时毫秒", SDT_INT, ArgState::NONE, "超时毫秒数（100..600000）")],
        fn: implement,
    }

    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            ensure_cli(s).set_timeout(read_i32(args, 1, 15_000));
        }
    }
}

pub mod set_insecure_tls {
    use edk::abi::*;
    use super::ensure_cli;
    use crate::runtime::read_bool;

    edk::edk_raw_cmd! {
        name: "置忽略证书",
        eg: "SetInsecureTls",
        explain: "设置连接 https:// gRPC 服务时是否跳过自签名或内网 TLS 证书校验。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_NULL,
        symbol: "internet_fnGrpcClientSetInsecureTls",
        args: [edk::edk_arg!("忽略", SDT_BOOL, ArgState::NONE, "真=忽略证书校验")],
        fn: implement,
    }

    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            ensure_cli(s).set_insecure_tls(read_bool(args, 1, false));
        }
    }
}

pub mod call_bytes {
    use edk::abi::*;
    use super::ensure_cli;
    use crate::runtime::{read_bin, read_json_text, read_text, write_bin};

    edk::edk_raw_cmd! {
        name: "调用字节集",
        eg: "CallBytes",
        explain: "发起同步 HTTP/2 gRPC 一元调用（直接发送和接收原始 Protobuf/二进制载荷字节集）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BIN,
        symbol: "internet_fnGrpcClientCallBytes",
        args: [
            edk::edk_arg!("路径", SDT_TEXT, ArgState::NONE, "gRPC 方法全路径（如 /demo.Calc/Echo）"),
            edk::edk_arg!("请求字节集", SDT_BIN, ArgState::OPTIONAL, "请求消息原始二进制载荷"),
            edk::edk_arg!("元数据JSON", SDT_TEXT, ArgState::OPTIONAL, "可选本次调用附加请求头 JSON 对象（如 {\"x-req-id\":\"1\"}）"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_bin(ret, &[]);
            return;
        };
        let path = read_text(args, 1);
        let req = read_bin(args, 2);
        let meta = read_json_text(args, 3);
        match ensure_cli(s).call_bytes_sync(&path, &req, &meta) {
            Ok(resp) => write_bin(ret, &resp),
            Err(_) => write_bin(ret, &[]),
        }
    }
}

pub mod async_call_bytes {
    use edk::abi::*;
    use super::ensure_cli;
    use crate::runtime::{read_bin, read_json_text, read_text, write_i64};

    edk::edk_raw_cmd! {
        name: "异步调用字节集",
        eg: "AsyncCallBytes",
        explain: "以非阻塞协程方式发起 HTTP/2 gRPC 一元调用（@异步 + @可错误，非 0 grpc-status 或网络失败自动触发 .出错）。",
        category: -1,
        state: CommandState(CommandState::ASYNC.raw() | CommandState::FALLIBLE.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BIN,
        symbol: "internet_fnGrpcClientAsyncCallBytes",
        args: [
            edk::edk_arg!("路径", SDT_TEXT, ArgState::NONE, "gRPC 方法全路径（如 /demo.Calc/Echo）"),
            edk::edk_arg!("请求字节集", SDT_BIN, ArgState::OPTIONAL, "请求消息原始二进制载荷"),
            edk::edk_arg!("元数据JSON", SDT_TEXT, ArgState::OPTIONAL, "可选本次调用附加请求头 JSON 对象"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_cli(s).call_bytes_async(
            read_text(args, 1),
            read_bin(args, 2),
            read_json_text(args, 3),
        );
        write_i64(ret, tid);
    }
}

pub mod call_struct {
    use edk::abi::*;
    use super::ensure_cli;
    use crate::runtime::{read_json_text, read_text, write_bool};

    edk::edk_raw_cmd! {
        name: "调用结构",
        eg: "CallStruct",
        explain: "零样板结构体 gRPC 一元调用：自动将请求自定义数据类型编码为 Protobuf Wire 发送，并将服务端响应自动解码写入响应结构体。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnGrpcClientCallStruct",
        args: [
            edk::edk_arg!("路径", SDT_TEXT, ArgState::NONE, "gRPC 方法全路径（如 /demo.Calc/Add）"),
            edk::edk_arg!(
                "请求结构",
                SDT_ALL,
                ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::RECEIVE_STRUCT_DESC.raw()),
                "欲编码发送的请求自定义数据类型变量"
            ),
            edk::edk_arg!(
                "响应结构",
                SDT_ALL,
                ArgState(
                    ArgState::RECEIVE_VAR.raw()
                        | ArgState::RECEIVE_ALL_TYPE.raw()
                        | ArgState::RECEIVE_STRUCT_DESC.raw()
                ),
                "接收服务端解码结果的响应自定义数据类型变量（参考传参）"
            ),
            edk::edk_arg!("元数据JSON", SDT_TEXT, ArgState::OPTIONAL, "可选本次调用附加请求头 JSON 对象"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        if args.len() < 4 {
            write_bool(ret, false);
            return;
        }
        let path = read_text(args, 1);
        let meta = read_json_text(args, 4);
        let ok = unsafe { ensure_cli(&args[0]).call_struct_sync(&path, &args[2], &args[3], &meta) };
        write_bool(ret, ok);
    }
}

pub mod get_last_status {
    use edk::abi::*;
    use super::ensure_cli;
    use crate::runtime::write_i32;

    edk::edk_raw_cmd! {
        name: "取最后状态码",
        eg: "GetLastStatus",
        explain: "返回最近一次 gRPC 调用的标准 grpc-status 状态码（0=OK，3=INVALID_ARGUMENT，5=NOT_FOUND，12=UNIMPLEMENTED 等）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_INT,
        symbol: "internet_fnGrpcClientGetLastStatus",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let code = args
            .first()
            .map(|s| ensure_cli(s).last_status())
            .unwrap_or(0);
        write_i32(ret, code);
    }
}

pub mod get_last_message {
    use edk::abi::*;
    use super::ensure_cli;
    use crate::runtime::write_text;

    edk::edk_raw_cmd! {
        name: "取最后状态信息",
        eg: "GetLastMessage",
        explain: "返回最近一次 gRPC 响应 Trailers 中的 grpc-message（已自动 percent-decode 为 UTF-8 文本）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnGrpcClientGetLastMessage",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let msg = args
            .first()
            .map(|s| ensure_cli(s).last_message())
            .unwrap_or_default();
        write_text(ret, &msg);
    }
}

pub mod get_response_metadata_json {
    use edk::abi::*;
    use super::ensure_cli;
    use crate::runtime::write_text;

    edk::edk_raw_cmd! {
        name: "取响应元数据JSON",
        eg: "GetResponseMetadataJson",
        explain: "返回最近一次 gRPC 调用的响应头与 Trailers 合并后的 JSON 对象文本。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnGrpcClientGetResponseMetadataJson",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let meta = args
            .first()
            .map(|s| ensure_cli(s).response_metadata_json())
            .unwrap_or_else(|| "{}".to_string());
        write_text(ret, &meta);
    }
}

pub mod get_last_error {
    use edk::abi::*;
    use super::ensure_cli;
    use crate::runtime::write_text;

    edk::edk_raw_cmd! {
        name: "取最后错误",
        eg: "GetLastError",
        explain: "返回 gRPC 客户端最近一次连接或调用的错误描述文本（成功时为空）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnGrpcClientGetLastError",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let err = args
            .first()
            .map(|s| ensure_cli(s).last_error())
            .unwrap_or_default();
        write_text(ret, &err);
    }
}

pub mod close {
    use edk::abi::*;
    use super::ensure_cli;

    edk::edk_raw_cmd! {
        name: "关闭",
        eg: "Close",
        explain: "关闭当前 gRPC 客户端的 HTTP/2 连接。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_NULL,
        symbol: "internet_fnGrpcClientClose",
        args: [],
        fn: implement,
    }

    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            ensure_cli(s).close();
        }
    }
}
