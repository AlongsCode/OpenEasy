//! `gRPC服务器` (`GrpcServer`) 类方法（槽位 294..=303，共 10 个命令）。

fn ensure_srv(self_arg: &edk::abi::MDataInf) -> std::sync::Arc<crate::grpc::GrpcServerInner> {
    crate::runtime::ensure_arc_slot(self_arg, crate::grpc::GrpcServerInner::new)
}

crate::define_arc_lifecycle! {
    ty: crate::grpc::GrpcServerInner,
    init: crate::grpc::GrpcServerInner::new(),
    ctor: ("_gRPC服务器构造", "GrpcServerCtor", "构造 gRPC服务器 对象。", "internet_fnGrpcServerCtor"),
    dtor: ("_gRPC服务器析构", "GrpcServerDtor", "析构 gRPC服务器 对象（自动停止监听）。", "internet_fnGrpcServerDtor"),
    copy: ("_gRPC服务器复制", "GrpcServerCopy", "复制 gRPC服务器 对象引用。", "internet_fnGrpcServerCopy", []),
}

pub mod start {
    use edk::abi::*;
    use super::ensure_srv;
    use crate::runtime::{read_text, write_bool};

    edk::edk_raw_cmd! {
        name: "启动",
        eg: "Start",
        explain: "启动原生 HTTP/2 gRPC 服务器（支持 :0 随机端口；留空证书/私钥以 h2c 明文 HTTP/2 启动，提供 PEM 证书与私钥则启用 TLS ALPN h2）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnGrpcServerStart",
        args: [
            edk::edk_arg!("监听地址", SDT_TEXT, ArgState::NONE, "监听地址（如 127.0.0.1:50051、0.0.0.0:50051 或 :0 随机端口）"),
            edk::edk_arg!("证书文件", SDT_TEXT, ArgState::OPTIONAL, "可选 TLS 证书 PEM 文件路径"),
            edk::edk_arg!("私钥文件", SDT_TEXT, ArgState::OPTIONAL, "可选 TLS 私钥 PEM 文件路径"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| {
                ensure_srv(s).start(
                    &read_text(args, 1),
                    &read_text(args, 2),
                    &read_text(args, 3),
                )
            })
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod stop {
    use edk::abi::*;
    use super::ensure_srv;

    edk::edk_raw_cmd! {
        name: "停止",
        eg: "Stop",
        explain: "优雅停止 gRPC 服务器监听并向活跃 HTTP/2 连接发送 GOAWAY。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_NULL,
        symbol: "internet_fnGrpcServerStop",
        args: [],
        fn: implement,
    }

    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            ensure_srv(s).stop();
        }
    }
}

pub mod is_running {
    use edk::abi::*;
    use super::ensure_srv;
    use crate::runtime::write_bool;

    edk::edk_raw_cmd! {
        name: "是否运行中",
        eg: "IsRunning",
        explain: "返回 gRPC 服务器当前是否处于运行状态。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnGrpcServerIsRunning",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| ensure_srv(s).is_running())
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod get_port {
    use edk::abi::*;
    use super::ensure_srv;
    use crate::runtime::write_i32;

    edk::edk_raw_cmd! {
        name: "取监听端口",
        eg: "GetPort",
        explain: "返回 gRPC 服务器实际绑定的 TCP 端口号（启动地址使用 :0 时可借此获取随机分配端口）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_INT,
        symbol: "internet_fnGrpcServerGetPort",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let port = args
            .first()
            .map(|s| ensure_srv(s).port() as i32)
            .unwrap_or(0);
        write_i32(ret, port);
    }
}

pub mod get_method_count {
    use edk::abi::*;
    use super::ensure_srv;
    use crate::runtime::write_i32;

    edk::edk_raw_cmd! {
        name: "取已注册方法数",
        eg: "GetMethodCount",
        explain: "返回当前 gRPC 服务器可见的已注册方法总数（含显式注册与 @gRPC方法 自动挂载）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_INT,
        symbol: "internet_fnGrpcServerGetMethodCount",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let n = args
            .first()
            .map(|s| ensure_srv(s).method_count() as i32)
            .unwrap_or(0);
        write_i32(ret, n);
    }
}

pub mod get_methods_json {
    use edk::abi::*;
    use super::ensure_srv;
    use crate::runtime::write_text;

    edk::edk_raw_cmd! {
        name: "取已注册方法列表JSON",
        eg: "GetMethodsJson",
        explain: "以 JSON 字符串数组形式返回所有已注册 gRPC 方法路径列表（如 [\"/demo.Calc/Echo\"]）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnGrpcServerGetMethodsJson",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let json = args
            .first()
            .map(|s| ensure_srv(s).methods_json())
            .unwrap_or_else(|| "[]".to_string());
        write_text(ret, &json);
    }
}

pub mod get_last_error {
    use edk::abi::*;
    use super::ensure_srv;
    use crate::runtime::write_text;

    edk::edk_raw_cmd! {
        name: "取最后错误",
        eg: "GetLastError",
        explain: "返回 gRPC 服务器最近一次启动或配置的错误描述文本。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnGrpcServerGetLastError",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let err = args
            .first()
            .map(|s| ensure_srv(s).last_error())
            .unwrap_or_default();
        write_text(ret, &err);
    }
}
