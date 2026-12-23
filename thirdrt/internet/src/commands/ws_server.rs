//! `WebSocket服务器` 类方法（槽位 54..=66）。

crate::define_arc_lifecycle! {
    ty: crate::ws_server::WsServerInner,
    init: crate::ws_server::WsServerInner::new(),
    ctor: ("_WebSocket服务器构造", "WsServerCtor", "构造 WebSocket服务器 对象。", "internet_fnWsServerCtor"),
    dtor: ("_WebSocket服务器析构", "WsServerDtor", "析构 WebSocket服务器 对象。", "internet_fnWsServerDtor"),
    copy: ("_WebSocket服务器拷贝", "WsServerCopy", "拷贝 WebSocket服务器 对象引用。", "internet_fnWsServerCopy", [edk::edk_arg!("源对象", SDT_ALL, ArgState::NONE, "源 WebSocket服务器")]),
}

fn ensure_ws(self_arg: &edk::abi::MDataInf) -> std::sync::Arc<crate::ws_server::WsServerInner> {
    crate::runtime::ensure_arc_slot(self_arg, || crate::ws_server::WsServerInner::new())
}

pub mod start {
    use edk::abi::*;
    use super::ensure_ws;
    use crate::runtime::{read_i32, read_ptr_usize, read_text, write_bool};
    use crate::ws_server::PfnWsEventCallback;

    edk::edk_raw_cmd! {
        name: "启动",
        eg: "Start",
        explain: "启动 WebSocket 服务器监听（RFC 6455）。事件回调签名：(事件类型: 整数型, 客户句柄: 长整数型, 内容: 文本型)，事件类型 1=连接 2=收到文本 3=断开。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnWsServerStart",
        args: [
            edk::edk_arg!("端口", SDT_INT, ArgState::NONE, "监听端口（0 表示自动分配）"),
            edk::edk_arg!("事件回调", SDT_SUB_PTR, ArgState::OPTIONAL, "可选 WebSocket 事件回调子程序指针"),
            edk::edk_arg!("监听地址", SDT_TEXT, ArgState::OPTIONAL, "默认 0.0.0.0"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_bool(ret, false);
            return;
        };
        let port = read_i32(args, 1, 0).clamp(0, 65535) as u16;
        let cb_addr = read_ptr_usize(args, 2);
        let cb: Option<PfnWsEventCallback> = if cb_addr != 0 {
            Some(unsafe { core::mem::transmute(cb_addr) })
        } else {
            None
        };
        let host = read_text(args, 3);
        write_bool(ret, ensure_ws(s).start(port, cb, &host));
    }
}

pub mod stop {
    use edk::abi::*;
    use super::ensure_ws;
    use crate::runtime::write_bool;

    edk::edk_raw_cmd! {
        name: "停止",
        eg: "Stop",
        explain: "停止 WebSocket 服务器监听。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnWsServerStop",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args.first().map(|s| ensure_ws(s).stop()).unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod get_port {
    use edk::abi::*;
    use super::ensure_ws;
    use crate::runtime::write_i32;

    edk::edk_raw_cmd! {
        name: "取监听端口",
        eg: "GetPort",
        explain: "返回 WebSocket 服务器实际监听端口。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_INT,
        symbol: "internet_fnWsServerGetPort",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let port = args
            .first()
            .map(|s| ensure_ws(s).port() as i32)
            .unwrap_or(0);
        write_i32(ret, port);
    }
}

pub mod send_text {
    use edk::abi::*;
    use super::ensure_ws;
    use crate::runtime::{read_i64, read_text, write_bool};

    edk::edk_raw_cmd! {
        name: "发送文本",
        eg: "SendText",
        explain: "向指定 WebSocket 客户发送 UTF-8 文本帧。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnWsServerSendText",
        args: [
            edk::edk_arg!("客户句柄", SDT_INT64, ArgState::NONE, "客户连接句柄"),
            edk::edk_arg!("内容", SDT_TEXT, ArgState::NONE, "发送文本内容"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_bool(ret, false);
            return;
        };
        let ok = ensure_ws(s).send_text(read_i64(args, 1, 0), &read_text(args, 2));
        write_bool(ret, ok);
    }
}

pub mod join_channel {
    use edk::abi::*;
    use super::ensure_ws;
    use crate::runtime::{read_i64, read_text, write_bool};

    edk::edk_raw_cmd! {
        name: "加入频道",
        eg: "JoinChannel",
        explain: "将指定 WebSocket 客户加入频道房间，用于分组广播。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnWsServerJoinChannel",
        args: [
            edk::edk_arg!("客户句柄", SDT_INT64, ArgState::NONE, "客户连接句柄"),
            edk::edk_arg!("频道名", SDT_TEXT, ArgState::NONE, "频道房间名称"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_bool(ret, false);
            return;
        };
        let ok = ensure_ws(s).join_channel(read_i64(args, 1, 0), &read_text(args, 2));
        write_bool(ret, ok);
    }
}

pub mod leave_channel {
    use edk::abi::*;
    use super::ensure_ws;
    use crate::runtime::{read_i64, read_text, write_bool};

    edk::edk_raw_cmd! {
        name: "离开频道",
        eg: "LeaveChannel",
        explain: "将指定 WebSocket 客户移出频道房间。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnWsServerLeaveChannel",
        args: [
            edk::edk_arg!("客户句柄", SDT_INT64, ArgState::NONE, "客户连接句柄"),
            edk::edk_arg!("频道名", SDT_TEXT, ArgState::NONE, "频道房间名称"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_bool(ret, false);
            return;
        };
        let ok = ensure_ws(s).leave_channel(read_i64(args, 1, 0), &read_text(args, 2));
        write_bool(ret, ok);
    }
}

pub mod broadcast_channel {
    use edk::abi::*;
    use super::ensure_ws;
    use crate::runtime::{read_text, write_i32};

    edk::edk_raw_cmd! {
        name: "频道广播",
        eg: "BroadcastChannel",
        explain: "向频道内所有已加入的客户广播文本消息，返回成功发送的客户数量。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_INT,
        symbol: "internet_fnWsServerBroadcastChannel",
        args: [
            edk::edk_arg!("频道名", SDT_TEXT, ArgState::NONE, "频道名称"),
            edk::edk_arg!("内容", SDT_TEXT, ArgState::NONE, "广播文本内容"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i32(ret, 0);
            return;
        };
        let n = ensure_ws(s).broadcast_channel(&read_text(args, 1), &read_text(args, 2));
        write_i32(ret, n);
    }
}

pub mod set_client_attr {
    use edk::abi::*;
    use super::ensure_ws;
    use crate::runtime::{read_i64, read_text, write_bool};

    edk::edk_raw_cmd! {
        name: "置客户属性",
        eg: "SetClientAttr",
        explain: "在指定 WebSocket 客户会话中保存自定义键值对。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnWsServerSetClientAttr",
        args: [
            edk::edk_arg!("客户句柄", SDT_INT64, ArgState::NONE, "客户连接句柄"),
            edk::edk_arg!("键名", SDT_TEXT, ArgState::NONE, "属性键名"),
            edk::edk_arg!("值", SDT_TEXT, ArgState::NONE, "属性值"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_bool(ret, false);
            return;
        };
        let ok = ensure_ws(s).set_attr(read_i64(args, 1, 0), &read_text(args, 2), &read_text(args, 3));
        write_bool(ret, ok);
    }
}

pub mod get_client_attr {
    use edk::abi::*;
    use super::ensure_ws;
    use crate::runtime::{read_i64, read_text, write_text};

    edk::edk_raw_cmd! {
        name: "取客户属性",
        eg: "GetClientAttr",
        explain: "读取指定 WebSocket 客户会话中保存的属性值。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnWsServerGetClientAttr",
        args: [
            edk::edk_arg!("客户句柄", SDT_INT64, ArgState::NONE, "客户连接句柄"),
            edk::edk_arg!("键名", SDT_TEXT, ArgState::NONE, "属性键名"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_text(ret, "");
            return;
        };
        let v = ensure_ws(s).get_attr(read_i64(args, 1, 0), &read_text(args, 2));
        write_text(ret, &v);
    }
}

pub mod disconnect_client {
    use edk::abi::*;
    use super::ensure_ws;
    use crate::runtime::{read_i64, write_bool};

    edk::edk_raw_cmd! {
        name: "断开客户",
        eg: "DisconnectClient",
        explain: "主动关闭并断开指定 WebSocket 客户连接。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnWsServerDisconnectClient",
        args: [edk::edk_arg!("客户句柄", SDT_INT64, ArgState::NONE, "客户连接句柄")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_bool(ret, false);
            return;
        };
        let ok = ensure_ws(s).disconnect(read_i64(args, 1, 0));
        write_bool(ret, ok);
    }
}


// ============================================================================
// v2.0 Extended WsServer Methods (Slots 127..=131)
// ============================================================================

pub mod send_bin {
    use edk::abi::*;
    use super::ensure_ws;
    use crate::runtime::{read_bin, read_i64, write_bool};

    edk::edk_raw_cmd! {
        name: "发送字节集",
        eg: "SendBin",
        explain: "向指定 WebSocket 客户发送原始二进制帧。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnWsServerSendBin",
        args: [
            edk::edk_arg!("客户句柄", SDT_INT64, ArgState::NONE, "客户连接句柄"),
            edk::edk_arg!("数据", SDT_BIN, ArgState::NONE, "二进制数据"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| ensure_ws(s).send_bin(read_i64(args, 1, 0), &read_bin(args, 2)))
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod broadcast_all {
    use edk::abi::*;
    use super::ensure_ws;
    use crate::runtime::{read_text, write_i32};

    edk::edk_raw_cmd! {
        name: "广播全部",
        eg: "BroadcastAll",
        explain: "向当前所有在线 WebSocket 客户广播文本消息，返回成功发送数量。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_INT,
        symbol: "internet_fnWsServerBroadcastAll",
        args: [edk::edk_arg!("内容", SDT_TEXT, ArgState::NONE, "广播文本内容")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let n = args
            .first()
            .map(|s| ensure_ws(s).broadcast_all(&read_text(args, 1)))
            .unwrap_or(0);
        write_i32(ret, n);
    }
}

pub mod get_client_count {
    use edk::abi::*;
    use super::ensure_ws;
    use crate::runtime::write_i32;

    edk::edk_raw_cmd! {
        name: "取在线人数",
        eg: "GetClientCount",
        explain: "返回当前在线的 WebSocket 客户端总数。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_INT,
        symbol: "internet_fnWsServerGetClientCount",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let n = args.first().map(|s| ensure_ws(s).client_count()).unwrap_or(0);
        write_i32(ret, n);
    }
}

pub mod get_channel_count {
    use edk::abi::*;
    use super::ensure_ws;
    use crate::runtime::{read_text, write_i32};

    edk::edk_raw_cmd! {
        name: "取频道人数",
        eg: "GetChannelCount",
        explain: "返回指定频道内当前已加入的客户端人数。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_INT,
        symbol: "internet_fnWsServerGetChannelCount",
        args: [edk::edk_arg!("频道名", SDT_TEXT, ArgState::NONE, "频道房间名称")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let n = args
            .first()
            .map(|s| ensure_ws(s).channel_count(&read_text(args, 1)))
            .unwrap_or(0);
        write_i32(ret, n);
    }
}

pub mod broadcast_channel_bin {
    use edk::abi::*;
    use super::ensure_ws;
    use crate::runtime::{read_bin, read_text, write_i32};

    edk::edk_raw_cmd! {
        name: "广播频道字节集",
        eg: "BroadcastChannelBin",
        explain: "向频道内所有成员广播二进制帧，返回成功发送人数。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_INT,
        symbol: "internet_fnWsServerBroadcastChannelBin",
        args: [
            edk::edk_arg!("频道名", SDT_TEXT, ArgState::NONE, "频道房间名称"),
            edk::edk_arg!("数据", SDT_BIN, ArgState::NONE, "广播二进制数据"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let n = args
            .first()
            .map(|s| ensure_ws(s).broadcast_channel_bin(&read_text(args, 1), &read_bin(args, 2)))
            .unwrap_or(0);
        write_i32(ret, n);
    }
}
