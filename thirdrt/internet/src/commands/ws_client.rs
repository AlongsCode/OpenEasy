//! `WebSocket客户端` 类方法（槽位 132..=147）。


fn ensure_ws_client(self_arg: &edk::abi::MDataInf) -> std::sync::Arc<crate::ws_client::WsClientInner> {
    crate::runtime::ensure_arc_slot(self_arg, || crate::ws_client::WsClientInner::new())
}

crate::define_arc_lifecycle! {
    ty: crate::ws_client::WsClientInner,
    init: crate::ws_client::WsClientInner::new(),
    ctor: ("_WebSocket客户端构造", "WsClientCtor", "构造 WebSocket客户端 对象。", "internet_fnWsClientCtor"),
    dtor: ("_WebSocket客户端析构", "WsClientDtor", "析构 WebSocket客户端 对象。", "internet_fnWsClientDtor"),
    copy: ("_WebSocket客户端拷贝", "WsClientCopy", "拷贝 WebSocket客户端 对象引用。", "internet_fnWsClientCopy", [edk::edk_arg!("源对象", SDT_ALL, ArgState::NONE, "源 WebSocket客户端")]),
}

pub mod connect {
    use edk::abi::*;
    use super::ensure_ws_client;
    use crate::runtime::{read_i32, read_json_text, read_text, write_bool};

    edk::edk_raw_cmd! {
        name: "连接",
        eg: "Connect",
        explain: "同步连接 WebSocket 服务器（同时支持 ws:// 与 TLS 加密 wss://）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnWsClientConnect",
        args: [
            edk::edk_arg!("网址", SDT_TEXT, ArgState::NONE, "WebSocket URL，如 ws://127.0.0.1:8080/ws 或 wss://..."),
            edk::edk_arg!("附加请求头", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::OPTIONAL.raw()), "可选握手请求头（支持 Key: Value 换行文本或原生 JSON 对象）"),
            edk::edk_arg!("超时毫秒", SDT_INT, ArgState::OPTIONAL, "连接超时毫秒，默认 10000"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| {
                ensure_ws_client(s).connect_sync(
                    &read_text(args, 1),
                    &read_json_text(args, 2),
                    read_i32(args, 3, 10_000).max(200) as u64,
                )
            })
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod connect_async {
    use edk::abi::*;
    use super::ensure_ws_client;
    use crate::runtime::{read_i32, read_json_text, read_text, write_i64};

    edk::edk_raw_cmd! {
        name: "异步连接",
        eg: "AsyncConnect",
        explain: "非阻塞异步连接 ws:// 或 wss://，成功返回真，失败返回假。",
        category: -1,
        state: CommandState(CommandState::ASYNC.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnWsClientAsyncConnect",
        args: [
            edk::edk_arg!("网址", SDT_TEXT, ArgState::NONE, "WebSocket URL"),
            edk::edk_arg!("附加请求头", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::OPTIONAL.raw()), "可选握手请求头（支持 Key: Value 换行文本或原生 JSON 对象）"),
            edk::edk_arg!("超时毫秒", SDT_INT, ArgState::OPTIONAL, "连接超时毫秒，默认 10000"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let tid = args
            .first()
            .map(|s| {
                ensure_ws_client(s).connect_async(
                    &read_text(args, 1),
                    &read_json_text(args, 2),
                    read_i32(args, 3, 10_000).max(200) as u64,
                )
            })
            .unwrap_or(0);
        write_i64(ret, tid);
    }
}

pub mod send_text {
    use edk::abi::*;
    use super::ensure_ws_client;
    use crate::runtime::{read_text, write_bool};

    edk::edk_raw_cmd! {
        name: "发送文本",
        eg: "SendText",
        explain: "向服务器发送 UTF-8 文本帧。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnWsClientSendText",
        args: [edk::edk_arg!("内容", SDT_TEXT, ArgState::NONE, "文本内容")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| ensure_ws_client(s).send_text(&read_text(args, 1)))
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod send_bin {
    use edk::abi::*;
    use super::ensure_ws_client;
    use crate::runtime::{read_bin, write_bool};

    edk::edk_raw_cmd! {
        name: "发送字节集",
        eg: "SendBin",
        explain: "向服务器发送原始二进制帧。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnWsClientSendBin",
        args: [edk::edk_arg!("数据", SDT_BIN, ArgState::NONE, "二进制字节集")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| ensure_ws_client(s).send_bin(&read_bin(args, 1)))
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod recv_text {
    use edk::abi::*;
    use super::ensure_ws_client;
    use crate::runtime::{read_i32, write_text};

    edk::edk_raw_cmd! {
        name: "接收文本",
        eg: "RecvText",
        explain: "同步等待并接收下一条文本消息（超时毫秒为 0 表示无限等待）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnWsClientRecvText",
        args: [edk::edk_arg!("超时毫秒", SDT_INT, ArgState::OPTIONAL, "默认 10000，0=不超时")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let txt = args
            .first()
            .map(|s| ensure_ws_client(s).recv_text_sync(read_i32(args, 1, 10_000).max(0) as u64))
            .unwrap_or_default();
        write_text(ret, &txt);
    }
}

pub mod recv_text_async {
    use edk::abi::*;
    use super::ensure_ws_client;
    use crate::runtime::{read_i32, write_i64};

    edk::edk_raw_cmd! {
        name: "异步接收文本",
        eg: "AsyncRecvText",
        explain: "非阻塞异步接收下一条文本消息，直接返回收到的文本。",
        category: -1,
        state: CommandState(CommandState::ASYNC.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnWsClientAsyncRecvText",
        args: [edk::edk_arg!("超时毫秒", SDT_INT, ArgState::OPTIONAL, "默认 10000，0=不超时")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let tid = args
            .first()
            .map(|s| ensure_ws_client(s).recv_text_async(read_i32(args, 1, 10_000).max(0) as u64))
            .unwrap_or(0);
        write_i64(ret, tid);
    }
}

pub mod recv_bin {
    use edk::abi::*;
    use super::ensure_ws_client;
    use crate::runtime::{read_i32, write_bin};

    edk::edk_raw_cmd! {
        name: "接收字节集",
        eg: "RecvBin",
        explain: "同步等待并接收下一条二进制消息。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BIN,
        symbol: "internet_fnWsClientRecvBin",
        args: [edk::edk_arg!("超时毫秒", SDT_INT, ArgState::OPTIONAL, "默认 10000，0=不超时")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let data = args
            .first()
            .map(|s| ensure_ws_client(s).recv_bin_sync(read_i32(args, 1, 10_000).max(0) as u64))
            .unwrap_or_default();
        write_bin(ret, &data);
    }
}

pub mod recv_bin_async {
    use edk::abi::*;
    use super::ensure_ws_client;
    use crate::runtime::{read_i32, write_i64};

    edk::edk_raw_cmd! {
        name: "异步接收字节集",
        eg: "AsyncRecvBin",
        explain: "非阻塞异步接收下一条二进制消息，直接返回收到的字节集。",
        category: -1,
        state: CommandState(CommandState::ASYNC.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BIN,
        symbol: "internet_fnWsClientAsyncRecvBin",
        args: [edk::edk_arg!("超时毫秒", SDT_INT, ArgState::OPTIONAL, "默认 10000，0=不超时")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let tid = args
            .first()
            .map(|s| ensure_ws_client(s).recv_bin_async(read_i32(args, 1, 10_000).max(0) as u64))
            .unwrap_or(0);
        write_i64(ret, tid);
    }
}

pub mod send_ping {
    use edk::abi::*;
    use super::ensure_ws_client;
    use crate::runtime::{read_bytes_any, write_bool};

    edk::edk_raw_cmd! {
        name: "发送心跳",
        eg: "SendPing",
        explain: "发送 WebSocket Ping 心跳帧保活。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnWsClientSendPing",
        args: [edk::edk_arg!("负载数据", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::OPTIONAL.raw()), "可选心跳负载")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| ensure_ws_client(s).send_ping(&read_bytes_any(args, 1)))
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod close {
    use edk::abi::*;
    use super::ensure_ws_client;
    use crate::runtime::write_bool;

    edk::edk_raw_cmd! {
        name: "关闭",
        eg: "Close",
        explain: "发送 Close 帧并断开 WebSocket 连接。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnWsClientClose",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args.first().map(|s| ensure_ws_client(s).close()).unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod is_connected {
    use edk::abi::*;
    use super::ensure_ws_client;
    use crate::runtime::write_bool;

    edk::edk_raw_cmd! {
        name: "是否已连接",
        eg: "IsConnected",
        explain: "返回当前 WebSocket 连接是否处于活跃状态。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnWsClientIsConnected",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| ensure_ws_client(s).is_connected())
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod get_last_error {
    use edk::abi::*;
    use super::ensure_ws_client;
    use crate::runtime::write_text;

    edk::edk_raw_cmd! {
        name: "取最后错误",
        eg: "GetLastError",
        explain: "返回最近一次操作失败的错误描述。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnWsClientGetLastError",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let e = args
            .first()
            .map(|s| ensure_ws_client(s).last_error())
            .unwrap_or_default();
        write_text(ret, &e);
    }
}

pub mod set_insecure_tls {
    use edk::abi::*;
    use super::ensure_ws_client;
    use crate::runtime::{read_bool, write_bool};

    edk::edk_raw_cmd! {
        name: "置忽略证书错误",
        eg: "SetInsecureTls",
        explain: "设置 wss:// 连接时是否忽略自签名 TLS 证书校验。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnWsClientSetInsecureTls",
        args: [edk::edk_arg!("是否忽略", SDT_BOOL, ArgState::NONE, "真=忽略证书校验")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_bool(ret, false);
            return;
        };
        ensure_ws_client(s).set_insecure_tls(read_bool(args, 1, false));
        write_bool(ret, true);
    }
}

pub mod set_auto_heartbeat {
    use edk::abi::*;
    use super::ensure_ws_client;
    use crate::runtime::{read_bool, read_i32, read_text, write_bool};

    edk::edk_raw_cmd! {
        name: "置自动心跳",
        eg: "SetAutoHeartbeat",
        explain: "开启或关闭底层 Tokio 原生定时心跳（零易语言协程开销，适配数千条 wss:// 长连接保活；连接前后均可动态修改）。间隔毫秒<=0 表示关闭；默认发送 RFC 6455 Ping 帧，文本模式=真 时发送自定义文本心跳帧（如 {\"op\":\"ping\"}）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnWsClientSetAutoHeartbeat",
        args: [
            edk::edk_arg!("间隔毫秒", SDT_INT, ArgState::NONE, "心跳周期毫秒（<=0 关闭，>0 最小 100ms，推荐 15000~30000）"),
            edk::edk_arg!("心跳内容", SDT_TEXT, ArgState::OPTIONAL, "可选心跳负载文本（Ping 帧负载或文本心跳正文）"),
            edk::edk_arg!("文本模式", SDT_BOOL, ArgState::OPTIONAL, "假=发送 RFC 6455 Ping 帧（默认），真=发送文本帧"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_bool(ret, false);
            return;
        };
        ensure_ws_client(s).set_auto_heartbeat(
            read_i32(args, 1, 0),
            &read_text(args, 2),
            read_bool(args, 3, false),
        );
        write_bool(ret, true);
    }
}
