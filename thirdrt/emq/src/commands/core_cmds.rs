//! `消息队列客户端` 构造/析构/复制、连接管理与 Core NATS 发布/请求/订阅命令（槽位 0..=19）。

use super::*;

// ============================================================================
// 0..=2: 消息队列客户端 隐藏构造 / 析构 / 复制
// ============================================================================

pub mod client_ctor {
    use super::*;
    edk::edk_raw_cmd! {
        name: "_消息队列客户端构造",
        eg: "MqClientCtor",
        explain: "构造 消息队列客户端 对象。",
        category: -1,
        state: CommandState(CommandState::OBJECT_CONSTRUCT.raw() | CommandState::HIDDEN.raw() | OS_WL.raw()),
        ret: SDT_NULL,
        symbol: "emq_fnClientCtor",
        args: [],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            unsafe { set_arc_slot(s, Arc::new(MqClientInner::new())) };
        }
    }
}

pub mod client_dtor {
    use super::*;
    edk::edk_raw_cmd! {
        name: "_消息队列客户端析构",
        eg: "MqClientDtor",
        explain: "析构 消息队列客户端 对象并释放底层会话引用。",
        category: -1,
        state: CommandState(CommandState::OBJECT_FREE.raw() | CommandState::HIDDEN.raw() | OS_WL.raw()),
        ret: SDT_NULL,
        symbol: "emq_fnClientDtor",
        args: [],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            unsafe { drop_arc_slot::<MqClientInner>(s) };
        }
    }
}

pub mod client_copy {
    use super::*;
    edk::edk_raw_cmd! {
        name: "_消息队列客户端复制",
        eg: "MqClientCopy",
        explain: "复制 消息队列客户端 引用（共享底层异步会话）。",
        category: -1,
        state: CommandState(CommandState::OBJECT_COPY.raw() | CommandState::HIDDEN.raw() | OS_WL.raw()),
        ret: SDT_NULL,
        symbol: "emq_fnClientCopy",
        args: [edk::edk_arg!("源对象", SDT_ALL, ArgState::NONE, "源 消息队列客户端")],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if args.len() >= 2 {
            unsafe { copy_arc_slot::<MqClientInner>(&args[0], &args[1]) };
        }
    }
}

// ============================================================================
// 3..=8: 连接与状态管理
// ============================================================================

pub mod connect {
    use super::*;
    edk::edk_raw_cmd! {
        name: "连接",
        eg: "Connect",
        explain: "同步连接 NATS / JetStream 服务器，支持 nats://、tls://、nats+tls://、token 与 user:pass 认证及逗号分隔多节点。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "emq_fnConnect",
        args: [
            edk::edk_arg!("地址URL", SDT_TEXT, ArgState::NONE, "如 nats://127.0.0.1:4222、nats://user:pass@host:4222 或 tls://token@host:4222"),
            edk::edk_arg!("超时毫秒", SDT_INT, ArgState::OPTIONAL, "连接与请求默认超时毫秒数，默认 5000"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_bool(ret, false);
            return;
        };
        let ok = ensure_client(s).connect_sync(&read_text(args, 1), read_opt_positive_u64(args, 2));
        write_bool(ret, ok);
    }
}

pub mod async_connect {
    use super::*;
    edk::edk_raw_cmd! {
        name: "异步连接",
        eg: "AsyncConnect",
        explain: "以非阻塞协程方式连接 NATS / JetStream 服务器（@异步 + @可错误）。",
        category: -1,
        state: OS_WL_ASYNC_FALLIBLE,
        ret: SDT_BOOL,
        symbol: "emq_fnAsyncConnect",
        args: [
            edk::edk_arg!("地址URL", SDT_TEXT, ArgState::NONE, "NATS 连接 URL"),
            edk::edk_arg!("超时毫秒", SDT_INT, ArgState::OPTIONAL, "连接与请求超时毫秒数，默认 5000"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_client(s).connect_async(read_text(args, 1), read_opt_positive_u64(args, 2));
        write_i64(ret, tid);
    }
}

pub mod close {
    use super::*;
    edk::edk_raw_cmd! {
        name: "关闭",
        eg: "Close",
        explain: "关闭消息队列连接并停止全部后台订阅与自动消费任务。",
        category: -1,
        state: OS_WL,
        ret: SDT_NULL,
        symbol: "emq_fnClose",
        args: [],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            ensure_client(s).close();
        }
    }
}

pub mod is_connected {
    use super::*;
    edk::edk_raw_cmd! {
        name: "是否已连接",
        eg: "IsConnected",
        explain: "返回当前消息队列客户端是否处于已连接状态。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "emq_fnIsConnected",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| ensure_client(s).is_connected())
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod ping {
    use super::*;
    edk::edk_raw_cmd! {
        name: "心跳",
        eg: "Ping",
        explain: "向 NATS 服务端发送 PING 并等待 PONG 确认，同时可用于刷出待发缓冲区。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "emq_fnPing",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| ensure_client(s).ping_sync())
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod get_last_error {
    use super::*;
    edk::edk_raw_cmd! {
        name: "取最后错误",
        eg: "GetLastError",
        explain: "返回最近一次消息队列操作失败的详细错误文本。",
        category: -1,
        state: OS_WL,
        ret: SDT_TEXT,
        symbol: "emq_fnGetLastError",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let msg = args
            .first()
            .map(|s| ensure_client(s).last_error())
            .unwrap_or_default();
        write_text(ret, &msg);
    }
}

// ============================================================================
// 9..=19: Core NATS Pub/Sub、请求-回复与订阅
// ============================================================================

pub mod publish {
    use super::*;
    edk::edk_raw_cmd! {
        name: "发布",
        eg: "Publish",
        explain: "向指定主题发布文本消息（支持可选回复主题与 NATS/1.0 消息头 JSON，自动选择 PUB 或 HPUB）。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "emq_fnPublish",
        args: [
            edk::edk_arg!("主题", SDT_TEXT, ArgState::NONE, "目标 NATS 主题名，如 orders.created"),
            edk::edk_arg!("载荷文本", SDT_TEXT, ArgState::NONE, "UTF-8 文本载荷"),
            edk::edk_arg!("回复主题", SDT_TEXT, ArgState::OPTIONAL, "可选：供接收方回复的主题"),
            edk::edk_arg!("消息头JSON", SDT_TEXT, ArgState::OPTIONAL, "可选：JSON 对象格式消息头，如 {\"Trace-Id\":\"abc\"}"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| {
                let subj = read_text(args, 1);
                let payload = read_text(args, 2);
                let reply = read_text_opt(args, 3);
                let hdrs = read_json_or_text_opt(args, 4);
                ensure_client(s).publish_bytes_sync(
                    &subj,
                    payload.as_bytes(),
                    reply.as_deref(),
                    hdrs.as_deref(),
                )
            })
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod async_publish {
    use super::*;
    edk::edk_raw_cmd! {
        name: "异步发布",
        eg: "AsyncPublish",
        explain: "非阻塞协程发布文本消息（@异步 + @可错误）。",
        category: -1,
        state: OS_WL_ASYNC_FALLIBLE,
        ret: SDT_BOOL,
        symbol: "emq_fnAsyncPublish",
        args: [
            edk::edk_arg!("主题", SDT_TEXT, ArgState::NONE, "目标主题名"),
            edk::edk_arg!("载荷文本", SDT_TEXT, ArgState::NONE, "UTF-8 文本载荷"),
            edk::edk_arg!("回复主题", SDT_TEXT, ArgState::OPTIONAL, "可选：回复主题"),
            edk::edk_arg!("消息头JSON", SDT_TEXT, ArgState::OPTIONAL, "可选：消息头 JSON 对象"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_client(s).publish_bytes_async(
            "消息队列客户端.异步发布",
            read_text(args, 1),
            read_text(args, 2).into_bytes(),
            read_text_opt(args, 3),
            read_json_or_text_opt(args, 4),
        );
        write_i64(ret, tid);
    }
}

pub mod publish_bin {
    use super::*;
    edk::edk_raw_cmd! {
        name: "发布字节集",
        eg: "PublishBin",
        explain: "以二进制安全方式向指定主题发布字节集载荷（支持含 \\0/\\r\\n 的任意二进制帧）。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "emq_fnPublishBin",
        args: [
            edk::edk_arg!("主题", SDT_TEXT, ArgState::NONE, "目标主题名"),
            edk::edk_arg!("载荷数据", SDT_BIN, ArgState::NONE, "原始字节集数据"),
            edk::edk_arg!("回复主题", SDT_TEXT, ArgState::OPTIONAL, "可选：回复主题"),
            edk::edk_arg!("消息头JSON", SDT_TEXT, ArgState::OPTIONAL, "可选：消息头 JSON 对象"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| {
                let subj = read_text(args, 1);
                let data = read_bin(args, 2);
                let reply = read_text_opt(args, 3);
                let hdrs = read_json_or_text_opt(args, 4);
                ensure_client(s).publish_bytes_sync(
                    &subj,
                    &data,
                    reply.as_deref(),
                    hdrs.as_deref(),
                )
            })
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod async_publish_bin {
    use super::*;
    edk::edk_raw_cmd! {
        name: "异步发布字节集",
        eg: "AsyncPublishBin",
        explain: "非阻塞协程发布二进制字节集载荷（@异步 + @可错误）。",
        category: -1,
        state: OS_WL_ASYNC_FALLIBLE,
        ret: SDT_BOOL,
        symbol: "emq_fnAsyncPublishBin",
        args: [
            edk::edk_arg!("主题", SDT_TEXT, ArgState::NONE, "目标主题名"),
            edk::edk_arg!("载荷数据", SDT_BIN, ArgState::NONE, "原始字节集数据"),
            edk::edk_arg!("回复主题", SDT_TEXT, ArgState::OPTIONAL, "可选：回复主题"),
            edk::edk_arg!("消息头JSON", SDT_TEXT, ArgState::OPTIONAL, "可选：消息头 JSON 对象"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_client(s).publish_bytes_async(
            "消息队列客户端.异步发布字节集",
            read_text(args, 1),
            read_bin(args, 2),
            read_text_opt(args, 3),
            read_json_or_text_opt(args, 4),
        );
        write_i64(ret, tid);
    }
}

pub mod request {
    use super::*;
    edk::edk_raw_cmd! {
        name: "请求",
        eg: "Request",
        explain: "基于共享收件箱发送 NATS 请求并同步等待回复文本，超时或无响应者时返回空文本并记录错误。",
        category: -1,
        state: OS_WL,
        ret: SDT_TEXT,
        symbol: "emq_fnRequest",
        args: [
            edk::edk_arg!("主题", SDT_TEXT, ArgState::NONE, "目标服务主题名"),
            edk::edk_arg!("载荷文本", SDT_TEXT, ArgState::NONE, "请求载荷文本"),
            edk::edk_arg!("超时毫秒", SDT_INT, ArgState::OPTIONAL, "等待回复超时毫秒数，默认使用连接超时"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let text = args
            .first()
            .map(|s| {
                ensure_client(s).request_text_sync(
                    &read_text(args, 1),
                    &read_text(args, 2),
                    read_opt_positive_u64(args, 3),
                )
            })
            .unwrap_or_default();
        write_text(ret, &text);
    }
}

pub mod async_request {
    use super::*;
    edk::edk_raw_cmd! {
        name: "异步请求",
        eg: "AsyncRequest",
        explain: "非阻塞协程发送 NATS 请求并等待回复文本（@异步 + @可错误）。",
        category: -1,
        state: OS_WL_ASYNC_FALLIBLE,
        ret: SDT_TEXT,
        symbol: "emq_fnAsyncRequest",
        args: [
            edk::edk_arg!("主题", SDT_TEXT, ArgState::NONE, "目标服务主题名"),
            edk::edk_arg!("载荷文本", SDT_TEXT, ArgState::NONE, "请求载荷文本"),
            edk::edk_arg!("超时毫秒", SDT_INT, ArgState::OPTIONAL, "等待回复超时毫秒数"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_client(s).request_text_async(
            read_text(args, 1),
            read_text(args, 2),
            read_opt_positive_u64(args, 3),
        );
        write_i64(ret, tid);
    }
}

pub mod request_msg {
    use super::*;
    edk::edk_raw_cmd! {
        name: "请求消息",
        eg: "RequestMsg",
        explain: "发送 NATS 请求并以完整 队列消息 对象返回响应（可读取二进制载荷与消息头）。",
        category: -1,
        state: OS_WL,
        ret: TYPE_QUEUE_MSG,
        symbol: "emq_fnRequestMsg",
        args: [
            edk::edk_arg!("主题", SDT_TEXT, ArgState::NONE, "目标服务主题名"),
            edk::edk_arg!("载荷文本", SDT_TEXT, ArgState::NONE, "请求载荷文本"),
            edk::edk_arg!("超时毫秒", SDT_INT, ArgState::OPTIONAL, "等待回复超时毫秒数"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let msg = args
            .first()
            .map(|s| {
                ensure_client(s).request_msg_sync(
                    &read_text(args, 1),
                    &read_text(args, 2),
                    read_opt_positive_u64(args, 3),
                )
            })
            .unwrap_or_else(|| Arc::new(QueueMessageInner::empty()));
        write_arc_compound_ret(ret, TYPE_QUEUE_MSG, msg);
    }
}

pub mod subscribe {
    use super::*;
    edk::edk_raw_cmd! {
        name: "订阅",
        eg: "Subscribe",
        explain: "订阅 NATS 主题（支持 * / > 通配符与可选队列组），返回正数订阅ID，失败返回 0。",
        category: -1,
        state: OS_WL,
        ret: SDT_INT64,
        symbol: "emq_fnSubscribe",
        args: [
            edk::edk_arg!("主题", SDT_TEXT, ArgState::NONE, "订阅主题或通配符模式，如 events.* 或 orders.>"),
            edk::edk_arg!("队列组", SDT_TEXT, ArgState::OPTIONAL, "可选：队列组名称，同组内负载均衡投递"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let sid = args
            .first()
            .map(|s| {
                let subj = read_text(args, 1);
                let grp = read_text_opt(args, 2);
                ensure_client(s).subscribe_sync(&subj, grp.as_deref())
            })
            .unwrap_or(0);
        write_i64(ret, sid);
    }
}

pub mod next_sub_msg {
    use super::*;
    edk::edk_raw_cmd! {
        name: "接收订阅消息",
        eg: "NextSubMsg",
        explain: "从指定订阅ID阻塞接收下一条消息，超时返回无效 队列消息（是否有效() 为假）。",
        category: -1,
        state: OS_WL,
        ret: TYPE_QUEUE_MSG,
        symbol: "emq_fnNextSubMsg",
        args: [
            edk::edk_arg!("订阅ID", SDT_INT64, ArgState::NONE, "由 订阅() 返回的订阅ID"),
            edk::edk_arg!("超时毫秒", SDT_INT, ArgState::OPTIONAL, "等待超时毫秒数，默认 5000"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let msg = args
            .first()
            .map(|s| {
                ensure_client(s).next_sub_msg_sync(read_i64(args, 1, 0), read_opt_positive_u64(args, 2))
            })
            .unwrap_or_else(|| Arc::new(QueueMessageInner::empty()));
        write_arc_compound_ret(ret, TYPE_QUEUE_MSG, msg);
    }
}

pub mod async_next_sub_msg {
    use super::*;
    edk::edk_raw_cmd! {
        name: "异步接收订阅消息",
        eg: "AsyncNextSubMsg",
        explain: "非阻塞协程接收指定订阅ID的下一条消息（@异步 + @可错误）。",
        category: -1,
        state: OS_WL_ASYNC_FALLIBLE,
        ret: TYPE_QUEUE_MSG,
        symbol: "emq_fnAsyncNextSubMsg",
        args: [
            edk::edk_arg!("订阅ID", SDT_INT64, ArgState::NONE, "由 订阅() 返回的订阅ID"),
            edk::edk_arg!("超时毫秒", SDT_INT, ArgState::OPTIONAL, "等待超时毫秒数，默认 5000"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_client(s)
            .next_sub_msg_async(read_i64(args, 1, 0), read_opt_positive_u64(args, 2));
        write_i64(ret, tid);
    }
}

pub mod unsubscribe {
    use super::*;
    edk::edk_raw_cmd! {
        name: "取消订阅",
        eg: "Unsubscribe",
        explain: "取消指定订阅ID（UNSUB sid [max_msgs]）；指定最大保留条数时收满后自动退订。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "emq_fnUnsubscribe",
        args: [
            edk::edk_arg!("订阅ID", SDT_INT64, ArgState::NONE, "由 订阅() 返回的订阅ID"),
            edk::edk_arg!("最大保留条数", SDT_INT, ArgState::OPTIONAL, "可选：继续接收指定条数后自动退订，省略或 <=0 立即退订"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| {
                ensure_client(s)
                    .unsubscribe_sync(read_i64(args, 1, 0), read_opt_positive_u64(args, 2))
            })
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

