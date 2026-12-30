//! 消息队列支持库命令表：
//! - 槽位 0..=29：`消息队列客户端` 成员方法
//! - 槽位 30..=45：`队列消息` 成员方法
//! - 槽位 46：启动期隐藏钩子注册命令 `_队列消费钩子注册`

use std::sync::Arc;

use edk::abi::*;

use crate::client::MqClientInner;
use crate::consumer::register_hook_from_arg;
use crate::jetstream::QueueMessageInner;
use crate::types::{
    copy_arc_slot, drop_arc_slot, ensure_arc_slot, read_bin, read_i32, read_i64,
    read_json_or_text_opt, read_text, read_text_opt, set_arc_slot, write_arc_compound_ret,
    write_bin, write_bool, write_i32, write_i64, write_json_from_str, write_text, TYPE_QUEUE_MSG,
};

/// 启动期 `@消费队列` 钩子注册槽位索引（严格对应 `COMMANDS[46]`，由单元测试断言一致性）。
pub const MQ_CONSUMER_HOOK_SLOT: i32 = 46;

const OS_WL: CommandState = CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw());
const OS_WL_ASYNC_FALLIBLE: CommandState = CommandState(
    CommandState::ASYNC.raw()
        | CommandState::FALLIBLE.raw()
        | CommandState::OS_WIN.raw()
        | CommandState::OS_LINUX.raw(),
);

#[inline]
fn ensure_client(self_arg: &MDataInf) -> Arc<MqClientInner> {
    ensure_arc_slot(self_arg, MqClientInner::new)
}

#[inline]
fn ensure_msg(self_arg: &MDataInf) -> Arc<QueueMessageInner> {
    ensure_arc_slot(self_arg, QueueMessageInner::empty)
}

#[inline]
fn read_opt_positive_u64(args: &[MDataInf], idx: usize) -> Option<u64> {
    let v = read_i64(args, idx, 0);
    if v > 0 { Some(v as u64) } else { None }
}

#[inline]
fn read_opt_positive_i64(args: &[MDataInf], idx: usize) -> Option<i64> {
    let v = read_i64(args, idx, 0);
    if v > 0 { Some(v) } else { None }
}

#[inline]
fn read_opt_positive_i32(args: &[MDataInf], idx: usize) -> Option<i32> {
    let v = read_i32(args, idx, 0);
    if v > 0 { Some(v) } else { None }
}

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

// ============================================================================
// 20..=26: JetStream 持久化流与持久化消费者
// ============================================================================

pub mod create_stream {
    use super::*;
    edk::edk_raw_cmd! {
        name: "创建流",
        eg: "CreateStream",
        explain: "创建 JetStream 持久化流（$JS.API.STREAM.CREATE.<流名称>），主题列表支持 JSON 数组如 [\"orders.*\"]。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "emq_fnCreateStream",
        args: [
            edk::edk_arg!("流名称", SDT_TEXT, ArgState::NONE, "JetStream 流名称（不可含空格或点号）"),
            edk::edk_arg!("主题列表JSON", SDT_TEXT, ArgState::NONE, "JSON 字符串数组如 [\"orders.*\",\"pay.>\"]"),
            edk::edk_arg!("最大保留条数", SDT_INT64, ArgState::OPTIONAL, "可选：最多保留消息条数，省略或 <=0 不限制"),
            edk::edk_arg!("最大保留秒数", SDT_INT64, ArgState::OPTIONAL, "可选：消息最大存活秒数，省略或 <=0 不限制"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| {
                let name = read_text(args, 1);
                let subjects = read_json_or_text_opt(args, 2).unwrap_or_default();
                ensure_client(s).create_stream_sync(
                    &name,
                    &subjects,
                    read_opt_positive_i64(args, 3),
                    read_opt_positive_i64(args, 4),
                )
            })
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod delete_stream {
    use super::*;
    edk::edk_raw_cmd! {
        name: "删除流",
        eg: "DeleteStream",
        explain: "删除指定的 JetStream 持久化流（$JS.API.STREAM.DELETE.<流名称>）。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "emq_fnDeleteStream",
        args: [edk::edk_arg!("流名称", SDT_TEXT, ArgState::NONE, "欲删除的 JetStream 流名称")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| ensure_client(s).delete_stream_sync(&read_text(args, 1)))
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod jet_publish {
    use super::*;
    edk::edk_raw_cmd! {
        name: "持久发布",
        eg: "JetPublish",
        explain: "向 JetStream 流持久化发布消息并等待落盘 PubAck JSON（{stream, seq, duplicate}），可选传入消息ID 启用 Nats-Msg-Id 幂等去重。",
        category: -1,
        state: OS_WL,
        ret: JSON_DATA_TYPE,
        symbol: "emq_fnJetPublish",
        args: [
            edk::edk_arg!("主题", SDT_TEXT, ArgState::NONE, "匹配目标流主题规则的主题名"),
            edk::edk_arg!("载荷文本", SDT_TEXT, ArgState::NONE, "欲持久化的消息内容"),
            edk::edk_arg!("消息ID", SDT_TEXT, ArgState::OPTIONAL, "可选：Nats-Msg-Id 去重唯一标识"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let json = args
            .first()
            .map(|s| {
                let subj = read_text(args, 1);
                let payload = read_text(args, 2);
                let msg_id = read_text_opt(args, 3);
                ensure_client(s).jet_publish_sync(&subj, &payload, msg_id.as_deref())
            })
            .unwrap_or_default();
        write_json_from_str(ret, &json);
    }
}

pub mod async_jet_publish {
    use super::*;
    edk::edk_raw_cmd! {
        name: "异步持久发布",
        eg: "AsyncJetPublish",
        explain: "非阻塞协程执行 JetStream 持久化发布并等待 PubAck JSON（@异步 + @可错误），支持 Nats-Msg-Id 去重。",
        category: -1,
        state: OS_WL_ASYNC_FALLIBLE,
        ret: JSON_DATA_TYPE,
        symbol: "emq_fnAsyncJetPublish",
        args: [
            edk::edk_arg!("主题", SDT_TEXT, ArgState::NONE, "目标流主题名"),
            edk::edk_arg!("载荷文本", SDT_TEXT, ArgState::NONE, "欲持久化的消息内容"),
            edk::edk_arg!("消息ID", SDT_TEXT, ArgState::OPTIONAL, "可选：Nats-Msg-Id 去重唯一标识"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_client(s).jet_publish_async(
            read_text(args, 1),
            read_text(args, 2),
            read_text_opt(args, 3),
        );
        write_i64(ret, tid);
    }
}

pub mod create_consumer {
    use super::*;
    edk::edk_raw_cmd! {
        name: "创建消费者",
        eg: "CreateConsumer",
        explain: "在指定流上创建显式确认（ack_policy=explicit, deliver_policy=all）的持久化拉取消费者（$JS.API.CONSUMER.CREATE.<流>.<消费者>）。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "emq_fnCreateConsumer",
        args: [
            edk::edk_arg!("流名称", SDT_TEXT, ArgState::NONE, "所属 JetStream 流名称"),
            edk::edk_arg!("消费者名", SDT_TEXT, ArgState::NONE, "持久化消费者名称 (durable_name)"),
            edk::edk_arg!("过滤主题", SDT_TEXT, ArgState::OPTIONAL, "可选：仅消费匹配该主题规则的消息"),
            edk::edk_arg!("最大投递次数", SDT_INT, ArgState::OPTIONAL, "可选：最大重试投递次数 (max_deliver)"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| {
                let stream = read_text(args, 1);
                let durable = read_text(args, 2);
                let filter = read_text_opt(args, 3);
                ensure_client(s).create_consumer_sync(
                    &stream,
                    &durable,
                    filter.as_deref(),
                    read_opt_positive_i32(args, 4),
                )
            })
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod pull_message {
    use super::*;
    edk::edk_raw_cmd! {
        name: "拉取消息",
        eg: "PullMessage",
        explain: "从 JetStream 持久化消费者同步拉取单条消息（$JS.API.CONSUMER.MSG.NEXT.<流>.<消费者>），超时无消息时返回无效 队列消息。",
        category: -1,
        state: OS_WL,
        ret: TYPE_QUEUE_MSG,
        symbol: "emq_fnPullMessage",
        args: [
            edk::edk_arg!("流名称", SDT_TEXT, ArgState::NONE, "所属 JetStream 流名称"),
            edk::edk_arg!("消费者名", SDT_TEXT, ArgState::NONE, "持久化消费者名称"),
            edk::edk_arg!("超时毫秒", SDT_INT, ArgState::OPTIONAL, "长轮询等待超时毫秒数，默认 5000"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let msg = args
            .first()
            .map(|s| {
                ensure_client(s).pull_message_sync(
                    &read_text(args, 1),
                    &read_text(args, 2),
                    read_opt_positive_u64(args, 3),
                )
            })
            .unwrap_or_else(|| Arc::new(QueueMessageInner::empty()));
        write_arc_compound_ret(ret, TYPE_QUEUE_MSG, msg);
    }
}

pub mod async_pull_message {
    use super::*;
    edk::edk_raw_cmd! {
        name: "异步拉取消息",
        eg: "AsyncPullMessage",
        explain: "非阻塞协程从 JetStream 持久化消费者拉取单条消息（@异步 + @可错误）。",
        category: -1,
        state: OS_WL_ASYNC_FALLIBLE,
        ret: TYPE_QUEUE_MSG,
        symbol: "emq_fnAsyncPullMessage",
        args: [
            edk::edk_arg!("流名称", SDT_TEXT, ArgState::NONE, "所属 JetStream 流名称"),
            edk::edk_arg!("消费者名", SDT_TEXT, ArgState::NONE, "持久化消费者名称"),
            edk::edk_arg!("超时毫秒", SDT_INT, ArgState::OPTIONAL, "长轮询等待超时毫秒数，默认 5000"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_client(s).pull_message_async(
            read_text(args, 1),
            read_text(args, 2),
            read_opt_positive_u64(args, 3),
        );
        write_i64(ret, tid);
    }
}

// ============================================================================
// 27..=29: 声明式 `@消费队列` 自动消费控制
// ============================================================================

pub mod start_auto_consume {
    use super::*;
    edk::edk_raw_cmd! {
        name: "启动自动消费",
        eg: "StartAutoConsume",
        explain: "根据启动期通过 @消费队列（及可选 @消费组 / @消费流）收集的全部子程序，自动建立订阅或 JetStream 持久化拉取循环并派发回调。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "emq_fnStartAutoConsume",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| ensure_client(s).start_auto_consume_sync())
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod stop_auto_consume {
    use super::*;
    edk::edk_raw_cmd! {
        name: "停止自动消费",
        eg: "StopAutoConsume",
        explain: "停止当前客户端启动的全部 @消费队列 后台自动消费循环。",
        category: -1,
        state: OS_WL,
        ret: SDT_NULL,
        symbol: "emq_fnStopAutoConsume",
        args: [],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            ensure_client(s).stop_auto_consume();
        }
    }
}

pub mod get_auto_consume_count {
    use super::*;
    edk::edk_raw_cmd! {
        name: "取自动消费数",
        eg: "GetAutoConsumeCount",
        explain: "返回当前处于运行状态的自动消费处理器数量。",
        category: -1,
        state: OS_WL,
        ret: SDT_INT,
        symbol: "emq_fnGetAutoConsumeCount",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let n = args
            .first()
            .map(|s| ensure_client(s).auto_consume_count())
            .unwrap_or(0);
        write_i32(ret, n);
    }
}

// ============================================================================
// 30..=45: 队列消息（类型 1）构造/析构/复制与显式 ACK/NAK/TERM/WPI
// ============================================================================

pub mod msg_ctor {
    use super::*;
    edk::edk_raw_cmd! {
        name: "_队列消息构造",
        eg: "QueueMsgCtor",
        explain: "构造空 队列消息 对象。",
        category: -1,
        state: CommandState(CommandState::OBJECT_CONSTRUCT.raw() | CommandState::HIDDEN.raw() | OS_WL.raw()),
        ret: SDT_NULL,
        symbol: "emq_fnMsgCtor",
        args: [],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            unsafe { set_arc_slot(s, Arc::new(QueueMessageInner::empty())) };
        }
    }
}

pub mod msg_dtor {
    use super::*;
    edk::edk_raw_cmd! {
        name: "_队列消息析构",
        eg: "QueueMsgDtor",
        explain: "析构 队列消息 对象并释放内部引用。",
        category: -1,
        state: CommandState(CommandState::OBJECT_FREE.raw() | CommandState::HIDDEN.raw() | OS_WL.raw()),
        ret: SDT_NULL,
        symbol: "emq_fnMsgDtor",
        args: [],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            unsafe { drop_arc_slot::<QueueMessageInner>(s) };
        }
    }
}

pub mod msg_copy {
    use super::*;
    edk::edk_raw_cmd! {
        name: "_队列消息复制",
        eg: "QueueMsgCopy",
        explain: "复制 队列消息 引用（共享确认状态与载荷）。",
        category: -1,
        state: CommandState(CommandState::OBJECT_COPY.raw() | CommandState::HIDDEN.raw() | OS_WL.raw()),
        ret: SDT_NULL,
        symbol: "emq_fnMsgCopy",
        args: [edk::edk_arg!("源对象", SDT_ALL, ArgState::NONE, "源 队列消息")],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if args.len() >= 2 {
            unsafe { copy_arc_slot::<QueueMessageInner>(&args[0], &args[1]) };
        }
    }
}

pub mod msg_ack {
    use super::*;
    edk::edk_raw_cmd! {
        name: "确认",
        eg: "Ack",
        explain: "向 JetStream 发送显式确认 (+ACK)，标记本条消息已成功消费。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "emq_fnMsgAck",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| ensure_msg(s).ack_sync())
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod msg_nak {
    use super::*;
    edk::edk_raw_cmd! {
        name: "拒绝",
        eg: "Nak",
        explain: "向 JetStream 发送拒绝重投（-NAK 或带延迟的 -NAK {\"delay\":ns}）。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "emq_fnMsgNak",
        args: [edk::edk_arg!(
            "延迟重投毫秒",
            SDT_INT64,
            ArgState::OPTIONAL,
            "可选：延迟指定毫秒后再重新投递，省略或 <=0 立即重投"
        )],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| ensure_msg(s).nak_sync(read_opt_positive_i64(args, 1)))
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod msg_term {
    use super::*;
    edk::edk_raw_cmd! {
        name: "终止",
        eg: "Term",
        explain: "向 JetStream 发送终止指令 (+TERM)，声明该消息不可重试（死信终止）。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "emq_fnMsgTerm",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| ensure_msg(s).term_sync())
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod msg_in_progress {
    use super::*;
    edk::edk_raw_cmd! {
        name: "续期",
        eg: "InProgress",
        explain: "向 JetStream 发送处理中心跳 (+WPI)，延长当前消息的 AckWait 超时窗口。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "emq_fnMsgInProgress",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| ensure_msg(s).in_progress_sync())
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod msg_reply {
    use super::*;
    edk::edk_raw_cmd! {
        name: "回复",
        eg: "Reply",
        explain: "向该消息的回复主题 (reply_to) 发布响应文本（适用于 Core NATS 请求-回复服务端）。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "emq_fnMsgReply",
        args: [edk::edk_arg!("载荷文本", SDT_TEXT, ArgState::NONE, "回复载荷文本")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| ensure_msg(s).reply_sync(&read_text(args, 1)))
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod msg_get_subject {
    use super::*;
    edk::edk_raw_cmd! {
        name: "取主题",
        eg: "GetSubject",
        explain: "返回该消息所属的 NATS 主题名称。",
        category: -1,
        state: OS_WL,
        ret: SDT_TEXT,
        symbol: "emq_fnMsgGetSubject",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let s = args
            .first()
            .map(|o| ensure_msg(o).subject().to_string())
            .unwrap_or_default();
        write_text(ret, &s);
    }
}

pub mod msg_get_reply_to {
    use super::*;
    edk::edk_raw_cmd! {
        name: "取回复主题",
        eg: "GetReplyTo",
        explain: "返回该消息携带的回复主题（Core 请求收件箱或 JetStream $JS.ACK 确认主题）。",
        category: -1,
        state: OS_WL,
        ret: SDT_TEXT,
        symbol: "emq_fnMsgGetReplyTo",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let s = args
            .first()
            .map(|o| ensure_msg(o).reply_to().to_string())
            .unwrap_or_default();
        write_text(ret, &s);
    }
}

pub mod msg_get_text {
    use super::*;
    edk::edk_raw_cmd! {
        name: "取文本",
        eg: "GetText",
        explain: "以 UTF-8 文本形式返回消息载荷。",
        category: -1,
        state: OS_WL,
        ret: SDT_TEXT,
        symbol: "emq_fnMsgGetText",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let s = args
            .first()
            .map(|o| ensure_msg(o).text())
            .unwrap_or_default();
        write_text(ret, &s);
    }
}

pub mod msg_get_bin {
    use super::*;
    edk::edk_raw_cmd! {
        name: "取字节集",
        eg: "GetBin",
        explain: "以原始二进制字节集返回消息载荷。",
        category: -1,
        state: OS_WL,
        ret: SDT_BIN,
        symbol: "emq_fnMsgGetBin",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let b = args
            .first()
            .map(|o| ensure_msg(o).bytes().to_vec())
            .unwrap_or_default();
        write_bin(ret, &b);
    }
}

pub mod msg_get_json {
    use super::*;
    edk::edk_raw_cmd! {
        name: "取JSON",
        eg: "GetJson",
        explain: "将消息载荷解析为核心库原生 JSON 对象返回。",
        category: -1,
        state: OS_WL,
        ret: JSON_DATA_TYPE,
        symbol: "emq_fnMsgGetJson",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let s = args
            .first()
            .map(|o| ensure_msg(o).text())
            .unwrap_or_default();
        write_json_from_str(ret, &s);
    }
}

pub mod msg_get_headers_json {
    use super::*;
    edk::edk_raw_cmd! {
        name: "取消息头JSON",
        eg: "GetHeadersJson",
        explain: "以核心库原生 JSON 对象返回消息携带的全部 NATS/1.0 消息头键值对。",
        category: -1,
        state: OS_WL,
        ret: JSON_DATA_TYPE,
        symbol: "emq_fnMsgGetHeadersJson",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let s = args
            .first()
            .map(|o| ensure_msg(o).headers_json())
            .unwrap_or_else(|| "{}".to_string());
        write_json_from_str(ret, &s);
    }
}

pub mod msg_get_sequence {
    use super::*;
    edk::edk_raw_cmd! {
        name: "取序号",
        eg: "GetSequence",
        explain: "返回 JetStream 流序号（Core NATS 非持久化消息返回 0）。",
        category: -1,
        state: OS_WL,
        ret: SDT_INT64,
        symbol: "emq_fnMsgGetSequence",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let seq = args
            .first()
            .map(|o| ensure_msg(o).sequence())
            .unwrap_or(0);
        write_i64(ret, seq);
    }
}

pub mod msg_is_valid {
    use super::*;
    edk::edk_raw_cmd! {
        name: "是否有效",
        eg: "IsValid",
        explain: "返回当前 队列消息 对象是否持有有效消息（超时空拉取或默认构造返回假）。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "emq_fnMsgIsValid",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|o| ensure_msg(o).is_valid())
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

// ============================================================================
// 46: 隐藏全局槽位 `_队列消费钩子注册`
// ============================================================================

pub mod consumer_hook_register {
    use super::*;
    edk::edk_raw_cmd! {
        name: "_队列消费钩子注册",
        eg: "MqConsumerHookRegister",
        explain: "内部命令：供 easycl 启动期 @easy_register_attr_hooks 注册 @消费队列 处理子程序。",
        category: 1,
        state: CommandState(CommandState::HIDDEN.raw() | OS_WL.raw()),
        ret: SDT_INT,
        symbol: "emq_fnConsumerHookRegister",
        args: [edk::edk_arg!("注册描述指针", SDT_PTR, ArgState::NONE, "AttrHookRegistration* 指针")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let cnt = args.first().map(register_hook_from_arg).unwrap_or(0);
        write_i32(ret, cnt);
    }
}

pub const COMMANDS: [edk::CmdEntry; 47] = [
    client_ctor::CMD,            // 0
    client_dtor::CMD,            // 1
    client_copy::CMD,            // 2
    connect::CMD,                // 3
    async_connect::CMD,          // 4
    close::CMD,                  // 5
    is_connected::CMD,           // 6
    ping::CMD,                   // 7
    get_last_error::CMD,         // 8
    publish::CMD,                // 9
    async_publish::CMD,          // 10
    publish_bin::CMD,            // 11
    async_publish_bin::CMD,      // 12
    request::CMD,                // 13
    async_request::CMD,          // 14
    request_msg::CMD,            // 15
    subscribe::CMD,              // 16
    next_sub_msg::CMD,           // 17
    async_next_sub_msg::CMD,     // 18
    unsubscribe::CMD,            // 19
    create_stream::CMD,          // 20
    delete_stream::CMD,          // 21
    jet_publish::CMD,            // 22
    async_jet_publish::CMD,      // 23
    create_consumer::CMD,        // 24
    pull_message::CMD,           // 25
    async_pull_message::CMD,     // 26
    start_auto_consume::CMD,     // 27
    stop_auto_consume::CMD,      // 28
    get_auto_consume_count::CMD, // 29
    msg_ctor::CMD,               // 30
    msg_dtor::CMD,               // 31
    msg_copy::CMD,               // 32
    msg_ack::CMD,                // 33
    msg_nak::CMD,                // 34
    msg_term::CMD,               // 35
    msg_in_progress::CMD,        // 36
    msg_reply::CMD,              // 37
    msg_get_subject::CMD,        // 38
    msg_get_reply_to::CMD,       // 39
    msg_get_text::CMD,           // 40
    msg_get_bin::CMD,            // 41
    msg_get_json::CMD,           // 42
    msg_get_headers_json::CMD,   // 43
    msg_get_sequence::CMD,       // 44
    msg_is_valid::CMD,           // 45
    consumer_hook_register::CMD, // 46
];
