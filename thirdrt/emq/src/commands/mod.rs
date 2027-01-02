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

pub(super) const OS_WL: CommandState = CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw());
pub(super) const OS_WL_ASYNC_FALLIBLE: CommandState = CommandState(
    CommandState::ASYNC.raw()
        | CommandState::FALLIBLE.raw()
        | CommandState::OS_WIN.raw()
        | CommandState::OS_LINUX.raw(),
);

#[inline]
pub(super) fn ensure_client(self_arg: &MDataInf) -> Arc<MqClientInner> {
    ensure_arc_slot(self_arg, MqClientInner::new)
}

#[inline]
pub(super) fn ensure_msg(self_arg: &MDataInf) -> Arc<QueueMessageInner> {
    ensure_arc_slot(self_arg, QueueMessageInner::empty)
}

#[inline]
pub(super) fn read_opt_positive_u64(args: &[MDataInf], idx: usize) -> Option<u64> {
    let v = read_i64(args, idx, 0);
    if v > 0 { Some(v as u64) } else { None }
}

#[inline]
pub(super) fn read_opt_positive_i64(args: &[MDataInf], idx: usize) -> Option<i64> {
    let v = read_i64(args, idx, 0);
    if v > 0 { Some(v) } else { None }
}

#[inline]
pub(super) fn read_opt_positive_i32(args: &[MDataInf], idx: usize) -> Option<i32> {
    let v = read_i32(args, idx, 0);
    if v > 0 { Some(v) } else { None }
}


mod core_cmds;
mod jetstream_msg;

pub use self::core_cmds::*;
pub use self::jetstream_msg::*;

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
