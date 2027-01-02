//! Redis 支持库命令表（槽位 0..=53 为 `Redis客户端` 成员方法，槽位 54 为启动期 `_Redis钩子注册`）。

mod advanced;
mod collections;
mod conn_strings;

pub use advanced::*;
pub use collections::*;
pub use conn_strings::*;

use std::sync::Arc;

use edk::abi::*;

use crate::client::RedisClientInner;
use crate::runtime::{ensure_arc_slot, read_i32, read_i64};

/// 启动期 `@订阅频道` 钩子注册槽位索引（严格对应 `COMMANDS[54]`，由单元测试断言一致性）。
pub const HOOK_REGISTER_CMD_SLOT: i32 = 54;

pub(super) const OS_WL: CommandState =
    CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw());
pub(super) const OS_WL_ASYNC_FALLIBLE: CommandState = CommandState(
    CommandState::ASYNC.raw()
        | CommandState::FALLIBLE.raw()
        | CommandState::OS_WIN.raw()
        | CommandState::OS_LINUX.raw(),
);

#[inline]
pub(super) fn ensure_client(self_arg: &MDataInf) -> Arc<RedisClientInner> {
    ensure_arc_slot(self_arg, RedisClientInner::new)
}

#[inline]
pub(super) fn read_opt_positive_i32(args: &[MDataInf], idx: usize) -> Option<i32> {
    let v = read_i32(args, idx, 0);
    if v > 0 { Some(v) } else { None }
}

#[inline]
pub(super) fn read_opt_positive_i64(args: &[MDataInf], idx: usize) -> Option<i64> {
    let v = read_i64(args, idx, 0);
    if v > 0 { Some(v) } else { None }
}

pub const COMMANDS: [edk::CmdEntry; 55] = [
    ctor::CMD,                 // 0
    dtor::CMD,                 // 1
    copy::CMD,                 // 2
    connect::CMD,              // 3
    async_connect::CMD,        // 4
    close::CMD,                // 5
    is_connected::CMD,         // 6
    ping::CMD,                 // 7
    select_db::CMD,            // 8
    get_last_error::CMD,       // 9
    set_text::CMD,             // 10
    async_set_text::CMD,       // 11
    get_text::CMD,             // 12
    async_get_text::CMD,       // 13
    set_bin::CMD,              // 14
    get_bin::CMD,              // 15
    set_text_nx::CMD,          // 16
    incr_by::CMD,              // 17
    decr_by::CMD,              // 18
    del::CMD,                  // 19
    exists::CMD,               // 20
    expire::CMD,               // 21
    ttl::CMD,                  // 22
    hset::CMD,                 // 23
    hget::CMD,                 // 24
    hdel::CMD,                 // 25
    hgetall_json::CMD,         // 26
    lpush::CMD,                // 27
    rpush::CMD,                // 28
    lpop::CMD,                 // 29
    rpop::CMD,                 // 30
    lrange_json::CMD,          // 31
    llen::CMD,                 // 32
    sadd::CMD,                 // 33
    srem::CMD,                 // 34
    sismember::CMD,            // 35
    smembers_json::CMD,        // 36
    zadd::CMD,                 // 37
    zscore::CMD,               // 38
    zrange_json::CMD,          // 39
    zrem::CMD,                 // 40
    acquire_lock::CMD,         // 41
    renew_lock::CMD,           // 42
    release_lock::CMD,         // 43
    publish::CMD,              // 44
    async_publish::CMD,        // 45
    start_auto_subscribe::CMD, // 46
    stop_auto_subscribe::CMD,  // 47
    get_auto_sub_count::CMD,   // 48
    set_struct::CMD,           // 49
    get_struct::CMD,           // 50
    exec_json::CMD,            // 51
    async_exec_json::CMD,      // 52
    pipeline_json::CMD,        // 53
    hook_register::CMD,        // 54
];
