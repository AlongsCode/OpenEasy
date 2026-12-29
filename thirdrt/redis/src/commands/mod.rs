//! Redis 支持库命令表（槽位 0..=53 为 `Redis客户端` 成员方法，槽位 54 为启动期 `_Redis钩子注册`）。

use std::sync::Arc;

use edk::abi::*;
use edk::reflect::StructArgRef;

use crate::client::RedisClientInner;
use crate::pubsub::register_hook_from_arg;
use crate::runtime::{
    copy_arc_slot, drop_arc_slot, ensure_arc_slot, read_bin, read_bool, read_f64, read_i32,
    read_i64, read_text, read_text_opt, set_arc_slot, write_bin, write_bool, write_f64, write_i32,
    write_i64, write_text,
};

/// 启动期 `@订阅频道` 钩子注册槽位索引（严格对应 `COMMANDS[54]`，由单元测试断言一致性）。
pub const HOOK_REGISTER_CMD_SLOT: i32 = 54;

const OS_WL: CommandState = CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw());
const OS_WL_ASYNC_FALLIBLE: CommandState = CommandState(
    CommandState::ASYNC.raw()
        | CommandState::FALLIBLE.raw()
        | CommandState::OS_WIN.raw()
        | CommandState::OS_LINUX.raw(),
);

#[inline]
fn ensure_client(self_arg: &MDataInf) -> Arc<RedisClientInner> {
    ensure_arc_slot(self_arg, RedisClientInner::new)
}

#[inline]
fn read_opt_positive_i32(args: &[MDataInf], idx: usize) -> Option<i32> {
    let v = read_i32(args, idx, 0);
    if v > 0 { Some(v) } else { None }
}

#[inline]
fn read_opt_positive_i64(args: &[MDataInf], idx: usize) -> Option<i64> {
    let v = read_i64(args, idx, 0);
    if v > 0 { Some(v) } else { None }
}

// ============================================================================
// 0..=2: 隐藏构造 / 析构 / 复制
// ============================================================================

pub mod ctor {
    use super::*;
    edk::edk_raw_cmd! {
        name: "_Redis客户端构造",
        eg: "RedisClientCtor",
        explain: "构造 Redis客户端 对象。",
        category: -1,
        state: CommandState(CommandState::OBJECT_CONSTRUCT.raw() | CommandState::HIDDEN.raw() | OS_WL.raw()),
        ret: SDT_NULL,
        symbol: "redis_fnClientCtor",
        args: [],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            unsafe { set_arc_slot(s, Arc::new(RedisClientInner::new())) };
        }
    }
}

pub mod dtor {
    use super::*;
    edk::edk_raw_cmd! {
        name: "_Redis客户端析构",
        eg: "RedisClientDtor",
        explain: "析构 Redis客户端 对象并释放连接池引用。",
        category: -1,
        state: CommandState(CommandState::OBJECT_FREE.raw() | CommandState::HIDDEN.raw() | OS_WL.raw()),
        ret: SDT_NULL,
        symbol: "redis_fnClientDtor",
        args: [],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            unsafe { drop_arc_slot::<RedisClientInner>(s) };
        }
    }
}

pub mod copy {
    use super::*;
    edk::edk_raw_cmd! {
        name: "_Redis客户端复制",
        eg: "RedisClientCopy",
        explain: "复制 Redis客户端 对象引用（共享底层线程安全连接池）。",
        category: -1,
        state: CommandState(CommandState::OBJECT_COPY.raw() | CommandState::HIDDEN.raw() | OS_WL.raw()),
        ret: SDT_NULL,
        symbol: "redis_fnClientCopy",
        args: [edk::edk_arg!("源对象", SDT_ALL, ArgState::NONE, "源 Redis客户端")],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if args.len() >= 2 {
            unsafe { copy_arc_slot::<RedisClientInner>(&args[0], &args[1]) };
        }
    }
}

// ============================================================================
// 3..=9: 连接与管理
// ============================================================================

pub mod connect {
    use super::*;
    edk::edk_raw_cmd! {
        name: "连接",
        eg: "Connect",
        explain: "同步连接 Redis 服务器并初始化连接池，支持 redis://、rediss:// (TLS) 与 host:port 简写。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "redis_fnConnect",
        args: [
            edk::edk_arg!("地址URL", SDT_TEXT, ArgState::NONE, "如 redis://:密码@127.0.0.1:6379/0、rediss://... 或 127.0.0.1:6379"),
            edk::edk_arg!("连接池大小", SDT_INT, ArgState::OPTIONAL, "最大并发连接数，默认 8"),
            edk::edk_arg!("超时毫秒", SDT_INT, ArgState::OPTIONAL, "连接与读写超时毫秒数，默认 5000"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_bool(ret, false);
            return;
        };
        let ok = ensure_client(s).connect_sync(
            &read_text(args, 1),
            read_opt_positive_i32(args, 2),
            read_opt_positive_i32(args, 3),
        );
        write_bool(ret, ok);
    }
}

pub mod async_connect {
    use super::*;
    edk::edk_raw_cmd! {
        name: "异步连接",
        eg: "AsyncConnect",
        explain: "以非阻塞协程方式连接 Redis 服务器并初始化连接池（@异步 + @可错误）。",
        category: -1,
        state: OS_WL_ASYNC_FALLIBLE,
        ret: SDT_BOOL,
        symbol: "redis_fnAsyncConnect",
        args: [
            edk::edk_arg!("地址URL", SDT_TEXT, ArgState::NONE, "Redis 连接 URL"),
            edk::edk_arg!("连接池大小", SDT_INT, ArgState::OPTIONAL, "最大并发连接数，默认 8"),
            edk::edk_arg!("超时毫秒", SDT_INT, ArgState::OPTIONAL, "超时毫秒数，默认 5000"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_client(s).connect_async(
            read_text(args, 1),
            read_opt_positive_i32(args, 2),
            read_opt_positive_i32(args, 3),
        );
        write_i64(ret, tid);
    }
}

pub mod close {
    use super::*;
    edk::edk_raw_cmd! {
        name: "关闭",
        eg: "Close",
        explain: "关闭连接池并停止所有自动订阅任务。",
        category: -1,
        state: OS_WL,
        ret: SDT_NULL,
        symbol: "redis_fnClose",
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
        explain: "返回当前客户端连接池是否处于活跃已连接状态。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "redis_fnIsConnected",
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
        explain: "向 Redis 服务器发送 PING 心跳检测，收到 PONG 返回真。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "redis_fnPing",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| ensure_client(s).ping())
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod select_db {
    use super::*;
    edk::edk_raw_cmd! {
        name: "选库",
        eg: "SelectDb",
        explain: "切换当前连接池默认使用的逻辑数据库编号（SELECT db）。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "redis_fnSelectDb",
        args: [edk::edk_arg!("库号", SDT_INT, ArgState::NONE, "非负逻辑库编号，如 0..15")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| ensure_client(s).select_db(read_i32(args, 1, 0)))
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod get_last_error {
    use super::*;
    edk::edk_raw_cmd! {
        name: "取最后错误",
        eg: "GetLastError",
        explain: "返回最近一次 Redis 操作失败的详细错误文本。",
        category: -1,
        state: OS_WL,
        ret: SDT_TEXT,
        symbol: "redis_fnGetLastError",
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
// 10..=22: String 与通用键操作
// ============================================================================

pub mod set_text {
    use super::*;
    edk::edk_raw_cmd! {
        name: "置文本",
        eg: "SetText",
        explain: "设置字符串键值（SET key val [EX sec]）。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "redis_fnSetText",
        args: [
            edk::edk_arg!("键", SDT_TEXT, ArgState::NONE, "Redis 键名"),
            edk::edk_arg!("值", SDT_TEXT, ArgState::NONE, "欲写入的文本值"),
            edk::edk_arg!("过期秒", SDT_INT64, ArgState::OPTIONAL, "过期时间（秒），省略或 <=0 表示永不过期"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| {
                ensure_client(s).set_text(
                    &read_text(args, 1),
                    &read_text(args, 2),
                    read_opt_positive_i64(args, 3),
                )
            })
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod async_set_text {
    use super::*;
    edk::edk_raw_cmd! {
        name: "异步置文本",
        eg: "AsyncSetText",
        explain: "非阻塞协程写入字符串键值（@异步 + @可错误）。",
        category: -1,
        state: OS_WL_ASYNC_FALLIBLE,
        ret: SDT_BOOL,
        symbol: "redis_fnAsyncSetText",
        args: [
            edk::edk_arg!("键", SDT_TEXT, ArgState::NONE, "Redis 键名"),
            edk::edk_arg!("值", SDT_TEXT, ArgState::NONE, "欲写入的文本值"),
            edk::edk_arg!("过期秒", SDT_INT64, ArgState::OPTIONAL, "过期时间（秒），省略表示永不过期"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_client(s).set_text_async(
            read_text(args, 1),
            read_text(args, 2),
            read_opt_positive_i64(args, 3),
        );
        write_i64(ret, tid);
    }
}

pub mod get_text {
    use super::*;
    edk::edk_raw_cmd! {
        name: "取文本",
        eg: "GetText",
        explain: "读取字符串键值，键不存在时返回默认值。",
        category: -1,
        state: OS_WL,
        ret: SDT_TEXT,
        symbol: "redis_fnGetText",
        args: [
            edk::edk_arg!("键", SDT_TEXT, ArgState::NONE, "Redis 键名"),
            edk::edk_arg!("默认值", SDT_TEXT, ArgState::OPTIONAL, "键不存在时返回的默认文本"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let def = read_text_opt(args, 2).unwrap_or_default();
        let val = args
            .first()
            .map(|s| ensure_client(s).get_text(&read_text(args, 1), &def))
            .unwrap_or(def);
        write_text(ret, &val);
    }
}

pub mod async_get_text {
    use super::*;
    edk::edk_raw_cmd! {
        name: "异步取文本",
        eg: "AsyncGetText",
        explain: "非阻塞协程读取字符串键值（@异步 + @可错误）。",
        category: -1,
        state: OS_WL_ASYNC_FALLIBLE,
        ret: SDT_TEXT,
        symbol: "redis_fnAsyncGetText",
        args: [edk::edk_arg!("键", SDT_TEXT, ArgState::NONE, "Redis 键名")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_client(s).get_text_async(read_text(args, 1));
        write_i64(ret, tid);
    }
}

pub mod set_bin {
    use super::*;
    edk::edk_raw_cmd! {
        name: "置字节集",
        eg: "SetBin",
        explain: "以二进制安全方式写入字节集数据（SET key bytes [EX sec]）。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "redis_fnSetBin",
        args: [
            edk::edk_arg!("键", SDT_TEXT, ArgState::NONE, "Redis 键名"),
            edk::edk_arg!("数据", SDT_BIN, ArgState::NONE, "原始字节集数据"),
            edk::edk_arg!("过期秒", SDT_INT64, ArgState::OPTIONAL, "过期时间（秒）"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| {
                ensure_client(s).set_bin(
                    &read_text(args, 1),
                    &read_bin(args, 2),
                    read_opt_positive_i64(args, 3),
                )
            })
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod get_bin {
    use super::*;
    edk::edk_raw_cmd! {
        name: "取字节集",
        eg: "GetBin",
        explain: "读取二进制安全的字节集键值。",
        category: -1,
        state: OS_WL,
        ret: SDT_BIN,
        symbol: "redis_fnGetBin",
        args: [edk::edk_arg!("键", SDT_TEXT, ArgState::NONE, "Redis 键名")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let bytes = args
            .first()
            .map(|s| ensure_client(s).get_bin(&read_text(args, 1)))
            .unwrap_or_default();
        write_bin(ret, &bytes);
    }
}

pub mod set_text_nx {
    use super::*;
    edk::edk_raw_cmd! {
        name: "仅不存在时置文本",
        eg: "SetTextNx",
        explain: "仅当键不存在时写入文本值（SET key val NX [EX sec]），写入成功返回真。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "redis_fnSetTextNx",
        args: [
            edk::edk_arg!("键", SDT_TEXT, ArgState::NONE, "Redis 键名"),
            edk::edk_arg!("值", SDT_TEXT, ArgState::NONE, "文本值"),
            edk::edk_arg!("过期秒", SDT_INT64, ArgState::OPTIONAL, "过期时间（秒）"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| {
                ensure_client(s).set_text_nx(
                    &read_text(args, 1),
                    &read_text(args, 2),
                    read_opt_positive_i64(args, 3),
                )
            })
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod incr_by {
    use super::*;
    edk::edk_raw_cmd! {
        name: "自增",
        eg: "IncrBy",
        explain: "将键存储的整数值原子递增指定步长（默认 1）并返回最新值。",
        category: -1,
        state: OS_WL,
        ret: SDT_INT64,
        symbol: "redis_fnIncrBy",
        args: [
            edk::edk_arg!("键", SDT_TEXT, ArgState::NONE, "Redis 键名"),
            edk::edk_arg!("步长", SDT_INT64, ArgState::OPTIONAL, "递增步长，默认 1"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let step = read_i64(args, 2, 1);
        let val = args
            .first()
            .map(|s| ensure_client(s).incr_by(&read_text(args, 1), step))
            .unwrap_or(0);
        write_i64(ret, val);
    }
}

pub mod decr_by {
    use super::*;
    edk::edk_raw_cmd! {
        name: "自减",
        eg: "DecrBy",
        explain: "将键存储的整数值原子递减指定步长（默认 1）并返回最新值。",
        category: -1,
        state: OS_WL,
        ret: SDT_INT64,
        symbol: "redis_fnDecrBy",
        args: [
            edk::edk_arg!("键", SDT_TEXT, ArgState::NONE, "Redis 键名"),
            edk::edk_arg!("步长", SDT_INT64, ArgState::OPTIONAL, "递减步长，默认 1"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let step = read_i64(args, 2, 1);
        let val = args
            .first()
            .map(|s| ensure_client(s).decr_by(&read_text(args, 1), step))
            .unwrap_or(0);
        write_i64(ret, val);
    }
}

pub mod del {
    use super::*;
    edk::edk_raw_cmd! {
        name: "删除",
        eg: "Del",
        explain: "删除指定键并返回实际删除的键数量。",
        category: -1,
        state: OS_WL,
        ret: SDT_INT,
        symbol: "redis_fnDel",
        args: [edk::edk_arg!("键", SDT_TEXT, ArgState::NONE, "Redis 键名")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let n = args
            .first()
            .map(|s| ensure_client(s).del(&read_text(args, 1)))
            .unwrap_or(0);
        write_i32(ret, n);
    }
}

pub mod exists {
    use super::*;
    edk::edk_raw_cmd! {
        name: "是否存在",
        eg: "Exists",
        explain: "检测指定键是否存在于 Redis 中。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "redis_fnExists",
        args: [edk::edk_arg!("键", SDT_TEXT, ArgState::NONE, "Redis 键名")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| ensure_client(s).exists(&read_text(args, 1)))
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod expire {
    use super::*;
    edk::edk_raw_cmd! {
        name: "置过期",
        eg: "Expire",
        explain: "为已存在的键设置过期时间（秒）。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "redis_fnExpire",
        args: [
            edk::edk_arg!("键", SDT_TEXT, ArgState::NONE, "Redis 键名"),
            edk::edk_arg!("秒", SDT_INT64, ArgState::NONE, "生存时间（秒）"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| ensure_client(s).expire(&read_text(args, 1), read_i64(args, 2, 0)))
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod ttl {
    use super::*;
    edk::edk_raw_cmd! {
        name: "取剩余时间",
        eg: "Ttl",
        explain: "查询键的剩余过期秒数（-1 表示永不过期，-2 表示键不存在）。",
        category: -1,
        state: OS_WL,
        ret: SDT_INT64,
        symbol: "redis_fnTtl",
        args: [edk::edk_arg!("键", SDT_TEXT, ArgState::NONE, "Redis 键名")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let sec = args
            .first()
            .map(|s| ensure_client(s).ttl(&read_text(args, 1)))
            .unwrap_or(-2);
        write_i64(ret, sec);
    }
}

// ============================================================================
// 23..=26: Hash 操作
// ============================================================================

pub mod hset {
    use super::*;
    edk::edk_raw_cmd! {
        name: "哈希置值",
        eg: "HSet",
        explain: "设置哈希表字段值（HSET key field val）。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "redis_fnHSet",
        args: [
            edk::edk_arg!("键", SDT_TEXT, ArgState::NONE, "哈希表键名"),
            edk::edk_arg!("字段", SDT_TEXT, ArgState::NONE, "字段名"),
            edk::edk_arg!("值", SDT_TEXT, ArgState::NONE, "字段值"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| ensure_client(s).hset(&read_text(args, 1), &read_text(args, 2), &read_text(args, 3)))
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod hget {
    use super::*;
    edk::edk_raw_cmd! {
        name: "哈希取值",
        eg: "HGet",
        explain: "读取哈希表指定字段的值，不存在时返回默认值。",
        category: -1,
        state: OS_WL,
        ret: SDT_TEXT,
        symbol: "redis_fnHGet",
        args: [
            edk::edk_arg!("键", SDT_TEXT, ArgState::NONE, "哈希表键名"),
            edk::edk_arg!("字段", SDT_TEXT, ArgState::NONE, "字段名"),
            edk::edk_arg!("默认值", SDT_TEXT, ArgState::OPTIONAL, "字段不存在时返回的默认值"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let def = read_text_opt(args, 3).unwrap_or_default();
        let val = args
            .first()
            .map(|s| ensure_client(s).hget(&read_text(args, 1), &read_text(args, 2), &def))
            .unwrap_or(def);
        write_text(ret, &val);
    }
}

pub mod hdel {
    use super::*;
    edk::edk_raw_cmd! {
        name: "哈希删除",
        eg: "HDel",
        explain: "删除哈希表中的指定字段并返回删除数量。",
        category: -1,
        state: OS_WL,
        ret: SDT_INT,
        symbol: "redis_fnHDel",
        args: [
            edk::edk_arg!("键", SDT_TEXT, ArgState::NONE, "哈希表键名"),
            edk::edk_arg!("字段", SDT_TEXT, ArgState::NONE, "字段名"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let n = args
            .first()
            .map(|s| ensure_client(s).hdel(&read_text(args, 1), &read_text(args, 2)))
            .unwrap_or(0);
        write_i32(ret, n);
    }
}

pub mod hgetall_json {
    use super::*;
    edk::edk_raw_cmd! {
        name: "哈希取全部JSON",
        eg: "HGetAllJson",
        explain: "获取哈希表全部字段与值并以 JSON 对象文本返回。",
        category: -1,
        state: OS_WL,
        ret: SDT_TEXT,
        symbol: "redis_fnHGetAllJson",
        args: [edk::edk_arg!("键", SDT_TEXT, ArgState::NONE, "哈希表键名")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let s = args
            .first()
            .map(|c| ensure_client(c).hgetall_json(&read_text(args, 1)))
            .unwrap_or_else(|| "{}".to_string());
        write_text(ret, &s);
    }
}

// ============================================================================
// 27..=32: List 操作
// ============================================================================

pub mod lpush {
    use super::*;
    edk::edk_raw_cmd! {
        name: "列表左推",
        eg: "LPush",
        explain: "从列表头部插入元素并返回新列表长度（LPUSH）。",
        category: -1,
        state: OS_WL,
        ret: SDT_INT64,
        symbol: "redis_fnLPush",
        args: [
            edk::edk_arg!("键", SDT_TEXT, ArgState::NONE, "列表键名"),
            edk::edk_arg!("值", SDT_TEXT, ArgState::NONE, "元素文本"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let n = args
            .first()
            .map(|s| ensure_client(s).lpush(&read_text(args, 1), &read_text(args, 2)))
            .unwrap_or(0);
        write_i64(ret, n);
    }
}

pub mod rpush {
    use super::*;
    edk::edk_raw_cmd! {
        name: "列表右推",
        eg: "RPush",
        explain: "从列表尾部追加元素并返回新列表长度（RPUSH）。",
        category: -1,
        state: OS_WL,
        ret: SDT_INT64,
        symbol: "redis_fnRPush",
        args: [
            edk::edk_arg!("键", SDT_TEXT, ArgState::NONE, "列表键名"),
            edk::edk_arg!("值", SDT_TEXT, ArgState::NONE, "元素文本"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let n = args
            .first()
            .map(|s| ensure_client(s).rpush(&read_text(args, 1), &read_text(args, 2)))
            .unwrap_or(0);
        write_i64(ret, n);
    }
}

pub mod lpop {
    use super::*;
    edk::edk_raw_cmd! {
        name: "列表左弹",
        eg: "LPop",
        explain: "移除并返回列表头部元素（LPOP）。",
        category: -1,
        state: OS_WL,
        ret: SDT_TEXT,
        symbol: "redis_fnLPop",
        args: [edk::edk_arg!("键", SDT_TEXT, ArgState::NONE, "列表键名")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let v = args
            .first()
            .map(|s| ensure_client(s).lpop(&read_text(args, 1)))
            .unwrap_or_default();
        write_text(ret, &v);
    }
}

pub mod rpop {
    use super::*;
    edk::edk_raw_cmd! {
        name: "列表右弹",
        eg: "RPop",
        explain: "移除并返回列表尾部元素（RPOP）。",
        category: -1,
        state: OS_WL,
        ret: SDT_TEXT,
        symbol: "redis_fnRPop",
        args: [edk::edk_arg!("键", SDT_TEXT, ArgState::NONE, "列表键名")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let v = args
            .first()
            .map(|s| ensure_client(s).rpop(&read_text(args, 1)))
            .unwrap_or_default();
        write_text(ret, &v);
    }
}

pub mod lrange_json {
    use super::*;
    edk::edk_raw_cmd! {
        name: "列表范围JSON",
        eg: "LRangeJson",
        explain: "按 0-based 区间查询列表元素并以 JSON 数组文本返回（支持 -1 表示末尾）。",
        category: -1,
        state: OS_WL,
        ret: SDT_TEXT,
        symbol: "redis_fnLRangeJson",
        args: [
            edk::edk_arg!("键", SDT_TEXT, ArgState::NONE, "列表键名"),
            edk::edk_arg!("起始", SDT_INT64, ArgState::NONE, "起始下标（0 开始）"),
            edk::edk_arg!("结束", SDT_INT64, ArgState::NONE, "结束下标（-1 表示最后一个）"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let v = args
            .first()
            .map(|s| {
                ensure_client(s).lrange_json(
                    &read_text(args, 1),
                    read_i64(args, 2, 0),
                    read_i64(args, 3, -1),
                )
            })
            .unwrap_or_else(|| "[]".to_string());
        write_text(ret, &v);
    }
}

pub mod llen {
    use super::*;
    edk::edk_raw_cmd! {
        name: "列表长度",
        eg: "LLen",
        explain: "返回列表元素个数（LLEN）。",
        category: -1,
        state: OS_WL,
        ret: SDT_INT64,
        symbol: "redis_fnLLen",
        args: [edk::edk_arg!("键", SDT_TEXT, ArgState::NONE, "列表键名")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let n = args
            .first()
            .map(|s| ensure_client(s).llen(&read_text(args, 1)))
            .unwrap_or(0);
        write_i64(ret, n);
    }
}

// ============================================================================
// 33..=36: Set 操作
// ============================================================================

pub mod sadd {
    use super::*;
    edk::edk_raw_cmd! {
        name: "集合添加",
        eg: "SAdd",
        explain: "向无序集合添加成员并返回新增成员数（SADD）。",
        category: -1,
        state: OS_WL,
        ret: SDT_INT,
        symbol: "redis_fnSAdd",
        args: [
            edk::edk_arg!("键", SDT_TEXT, ArgState::NONE, "集合键名"),
            edk::edk_arg!("成员", SDT_TEXT, ArgState::NONE, "成员文本"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let n = args
            .first()
            .map(|s| ensure_client(s).sadd(&read_text(args, 1), &read_text(args, 2)))
            .unwrap_or(0);
        write_i32(ret, n);
    }
}

pub mod srem {
    use super::*;
    edk::edk_raw_cmd! {
        name: "集合移除",
        eg: "SRem",
        explain: "从无序集合移除成员并返回实际移除数量（SREM）。",
        category: -1,
        state: OS_WL,
        ret: SDT_INT,
        symbol: "redis_fnSRem",
        args: [
            edk::edk_arg!("键", SDT_TEXT, ArgState::NONE, "集合键名"),
            edk::edk_arg!("成员", SDT_TEXT, ArgState::NONE, "成员文本"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let n = args
            .first()
            .map(|s| ensure_client(s).srem(&read_text(args, 1), &read_text(args, 2)))
            .unwrap_or(0);
        write_i32(ret, n);
    }
}

pub mod sismember {
    use super::*;
    edk::edk_raw_cmd! {
        name: "集合是否存在",
        eg: "SIsMember",
        explain: "判断成员是否属于指定集合（SISMEMBER）。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "redis_fnSIsMember",
        args: [
            edk::edk_arg!("键", SDT_TEXT, ArgState::NONE, "集合键名"),
            edk::edk_arg!("成员", SDT_TEXT, ArgState::NONE, "成员文本"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| ensure_client(s).sismember(&read_text(args, 1), &read_text(args, 2)))
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod smembers_json {
    use super::*;
    edk::edk_raw_cmd! {
        name: "集合取全部JSON",
        eg: "SMembersJson",
        explain: "获取无序集合的全部成员并以 JSON 数组文本返回（SMEMBERS）。",
        category: -1,
        state: OS_WL,
        ret: SDT_TEXT,
        symbol: "redis_fnSMembersJson",
        args: [edk::edk_arg!("键", SDT_TEXT, ArgState::NONE, "集合键名")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let v = args
            .first()
            .map(|s| ensure_client(s).smembers_json(&read_text(args, 1)))
            .unwrap_or_else(|| "[]".to_string());
        write_text(ret, &v);
    }
}

// ============================================================================
// 37..=40: ZSet 操作
// ============================================================================

pub mod zadd {
    use super::*;
    edk::edk_raw_cmd! {
        name: "有序集合添加",
        eg: "ZAdd",
        explain: "向有序集合添加或更新成员分数（ZADD key score member）。",
        category: -1,
        state: OS_WL,
        ret: SDT_INT,
        symbol: "redis_fnZAdd",
        args: [
            edk::edk_arg!("键", SDT_TEXT, ArgState::NONE, "有序集合键名"),
            edk::edk_arg!("分数", SDT_DOUBLE, ArgState::NONE, "排序分数"),
            edk::edk_arg!("成员", SDT_TEXT, ArgState::NONE, "成员文本"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let n = args
            .first()
            .map(|s| {
                ensure_client(s).zadd(
                    &read_text(args, 1),
                    read_f64(args, 2, 0.0),
                    &read_text(args, 3),
                )
            })
            .unwrap_or(0);
        write_i32(ret, n);
    }
}

pub mod zscore {
    use super::*;
    edk::edk_raw_cmd! {
        name: "有序集合取分",
        eg: "ZScore",
        explain: "查询有序集合指定成员的分数（ZSCORE），不存在返回 0。",
        category: -1,
        state: OS_WL,
        ret: SDT_DOUBLE,
        symbol: "redis_fnZScore",
        args: [
            edk::edk_arg!("键", SDT_TEXT, ArgState::NONE, "有序集合键名"),
            edk::edk_arg!("成员", SDT_TEXT, ArgState::NONE, "成员文本"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let sc = args
            .first()
            .map(|s| ensure_client(s).zscore(&read_text(args, 1), &read_text(args, 2)))
            .unwrap_or(0.0);
        write_f64(ret, sc);
    }
}

pub mod zrange_json {
    use super::*;
    edk::edk_raw_cmd! {
        name: "有序集合范围JSON",
        eg: "ZRangeJson",
        explain: "按排名区间获取有序集合成员 JSON 数组（支持降序 ZREVRANGE）。",
        category: -1,
        state: OS_WL,
        ret: SDT_TEXT,
        symbol: "redis_fnZRangeJson",
        args: [
            edk::edk_arg!("键", SDT_TEXT, ArgState::NONE, "有序集合键名"),
            edk::edk_arg!("起始", SDT_INT64, ArgState::NONE, "起始排名（0 开始）"),
            edk::edk_arg!("结束", SDT_INT64, ArgState::NONE, "结束排名（-1 表示末尾）"),
            edk::edk_arg!("降序", SDT_BOOL, ArgState::OPTIONAL, "真=从高分到低分，默认假"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let v = args
            .first()
            .map(|s| {
                ensure_client(s).zrange_json(
                    &read_text(args, 1),
                    read_i64(args, 2, 0),
                    read_i64(args, 3, -1),
                    read_bool(args, 4, false),
                )
            })
            .unwrap_or_else(|| "[]".to_string());
        write_text(ret, &v);
    }
}

pub mod zrem {
    use super::*;
    edk::edk_raw_cmd! {
        name: "有序集合移除",
        eg: "ZRem",
        explain: "从有序集合中移除指定成员并返回移除数量（ZREM）。",
        category: -1,
        state: OS_WL,
        ret: SDT_INT,
        symbol: "redis_fnZRem",
        args: [
            edk::edk_arg!("键", SDT_TEXT, ArgState::NONE, "有序集合键名"),
            edk::edk_arg!("成员", SDT_TEXT, ArgState::NONE, "成员文本"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let n = args
            .first()
            .map(|s| ensure_client(s).zrem(&read_text(args, 1), &read_text(args, 2)))
            .unwrap_or(0);
        write_i32(ret, n);
    }
}

// ============================================================================
// 41..=43: 分布式锁
// ============================================================================

pub mod acquire_lock {
    use super::*;
    edk::edk_raw_cmd! {
        name: "获取锁",
        eg: "AcquireLock",
        explain: "基于 SET key token NX PX ms 原子获取分布式锁，成功返回真。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "redis_fnAcquireLock",
        args: [
            edk::edk_arg!("锁键", SDT_TEXT, ArgState::NONE, "分布式锁键名"),
            edk::edk_arg!("令牌", SDT_TEXT, ArgState::NONE, "持有者唯一随机令牌（防止误释放）"),
            edk::edk_arg!("过期毫秒", SDT_INT64, ArgState::NONE, "锁租约时长（毫秒）"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| {
                ensure_client(s).acquire_lock(
                    &read_text(args, 1),
                    &read_text(args, 2),
                    read_i64(args, 3, 5_000),
                )
            })
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod renew_lock {
    use super::*;
    edk::edk_raw_cmd! {
        name: "续期锁",
        eg: "RenewLock",
        explain: "通过 Lua 脚本原子校验令牌并延长分布式锁过期毫秒数，令牌不匹配返回假。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "redis_fnRenewLock",
        args: [
            edk::edk_arg!("锁键", SDT_TEXT, ArgState::NONE, "分布式锁键名"),
            edk::edk_arg!("令牌", SDT_TEXT, ArgState::NONE, "加锁时的唯一令牌"),
            edk::edk_arg!("过期毫秒", SDT_INT64, ArgState::NONE, "新的剩余过期毫秒数"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| {
                ensure_client(s).renew_lock(
                    &read_text(args, 1),
                    &read_text(args, 2),
                    read_i64(args, 3, 5_000),
                )
            })
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod release_lock {
    use super::*;
    edk::edk_raw_cmd! {
        name: "释放锁",
        eg: "ReleaseLock",
        explain: "通过 Lua 脚本原子校验令牌一致后删除锁键，防止误删他人持有的锁。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "redis_fnReleaseLock",
        args: [
            edk::edk_arg!("锁键", SDT_TEXT, ArgState::NONE, "分布式锁键名"),
            edk::edk_arg!("令牌", SDT_TEXT, ArgState::NONE, "加锁时的唯一令牌"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| ensure_client(s).release_lock(&read_text(args, 1), &read_text(args, 2)))
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

// ============================================================================
// 44..=48: Pub/Sub 与 `@订阅频道` 自动订阅
// ============================================================================

pub mod publish {
    use super::*;
    edk::edk_raw_cmd! {
        name: "发布",
        eg: "Publish",
        explain: "向指定频道发布消息并返回接收到该消息的订阅者数量（PUBLISH）。",
        category: -1,
        state: OS_WL,
        ret: SDT_INT64,
        symbol: "redis_fnPublish",
        args: [
            edk::edk_arg!("频道", SDT_TEXT, ArgState::NONE, "目标频道名"),
            edk::edk_arg!("消息", SDT_TEXT, ArgState::NONE, "消息正文文本"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let n = args
            .first()
            .map(|s| ensure_client(s).publish(&read_text(args, 1), &read_text(args, 2)))
            .unwrap_or(0);
        write_i64(ret, n);
    }
}

pub mod async_publish {
    use super::*;
    edk::edk_raw_cmd! {
        name: "异步发布",
        eg: "AsyncPublish",
        explain: "非阻塞协程向频道发布消息并返回接收者数量（@异步 + @可错误）。",
        category: -1,
        state: OS_WL_ASYNC_FALLIBLE,
        ret: SDT_INT64,
        symbol: "redis_fnAsyncPublish",
        args: [
            edk::edk_arg!("频道", SDT_TEXT, ArgState::NONE, "目标频道名"),
            edk::edk_arg!("消息", SDT_TEXT, ArgState::NONE, "消息正文文本"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_client(s).publish_async(read_text(args, 1), read_text(args, 2));
        write_i64(ret, tid);
    }
}

pub mod start_auto_subscribe {
    use super::*;
    edk::edk_raw_cmd! {
        name: "启动自动订阅",
        eg: "StartAutoSubscribe",
        explain: "根据启动期收集的全部 @订阅频道 声明建立独立异步订阅连接（含 */? 自动走 PSUBSCRIBE），收到消息自动回调目标子程序。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "redis_fnStartAutoSubscribe",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| ensure_client(s).start_auto_subscribe())
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod stop_auto_subscribe {
    use super::*;
    edk::edk_raw_cmd! {
        name: "停止自动订阅",
        eg: "StopAutoSubscribe",
        explain: "停止当前客户端的自动订阅连接与后台派发任务。",
        category: -1,
        state: OS_WL,
        ret: SDT_NULL,
        symbol: "redis_fnStopAutoSubscribe",
        args: [],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            ensure_client(s).stop_auto_subscribe();
        }
    }
}

pub mod get_auto_sub_count {
    use super::*;
    edk::edk_raw_cmd! {
        name: "取自动订阅数",
        eg: "GetAutoSubCount",
        explain: "返回当前客户端正在运行的自动订阅路由数量。",
        category: -1,
        state: OS_WL,
        ret: SDT_INT,
        symbol: "redis_fnGetAutoSubCount",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let n = args
            .first()
            .map(|s| ensure_client(s).auto_sub_count())
            .unwrap_or(0);
        write_i32(ret, n);
    }
}

// ============================================================================
// 49..=50: 零样板结构体直存（ArgState::RECEIVE_STRUCT_DESC）
// ============================================================================

pub mod set_struct {
    use super::*;
    edk::edk_raw_cmd! {
        name: "置结构",
        eg: "SetStruct",
        explain: "将自定义数据类型结构体直接序列化为紧凑 JSON 存入 Redis（若结构体标注 @Redis前缀 且键未含该前缀则自动拼接）。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "redis_fnSetStruct",
        args: [
            edk::edk_arg!("键", SDT_TEXT, ArgState::NONE, "Redis 键名或后缀 ID"),
            edk::edk_arg!(
                "结构体",
                SDT_ALL,
                ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::RECEIVE_STRUCT_DESC.raw()),
                "任意自定义数据类型结构体（或其数组）"
            ),
            edk::edk_arg!("过期秒", SDT_INT64, ArgState::OPTIONAL, "过期时间（秒），省略表示永不过期"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        if args.len() < 3 {
            write_bool(ret, false);
            return;
        }
        let client = ensure_client(&args[0]);
        let key = read_text(args, 1);
        let Some(sarg) = (unsafe { StructArgRef::from_arg(&args[2]) }) else {
            write_bool(ret, false);
            return;
        };
        let ok = unsafe { client.set_struct(&key, sarg, read_opt_positive_i64(args, 3)) };
        write_bool(ret, ok);
    }
}

pub mod get_struct {
    use super::*;
    edk::edk_raw_cmd! {
        name: "取到结构",
        eg: "GetStruct",
        explain: "从 Redis 读取 JSON 并直接反序列化写回自定义数据类型结构体（支持 @Redis前缀 自动拼接）。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "redis_fnGetStruct",
        args: [
            edk::edk_arg!("键", SDT_TEXT, ArgState::NONE, "Redis 键名或后缀 ID"),
            edk::edk_arg!(
                "结构体",
                SDT_ALL,
                ArgState(
                    ArgState::RECEIVE_VAR.raw()
                        | ArgState::RECEIVE_ALL_TYPE.raw()
                        | ArgState::RECEIVE_STRUCT_DESC.raw()
                ),
                "接收反序列化结果的自定义数据类型变量（参考传参）"
            ),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        if args.len() < 3 {
            write_bool(ret, false);
            return;
        }
        let client = ensure_client(&args[0]);
        let key = read_text(args, 1);
        let Some(sarg) = (unsafe { StructArgRef::from_arg(&args[2]) }) else {
            write_bool(ret, false);
            return;
        };
        let ok = unsafe { client.get_struct(&key, sarg) };
        write_bool(ret, ok);
    }
}

// ============================================================================
// 51..=53: 通用命令 JSON 与管道执行
// ============================================================================

pub mod exec_json {
    use super::*;
    edk::edk_raw_cmd! {
        name: "执行JSON",
        eg: "ExecJson",
        explain: "执行任意 Redis 命令（以 JSON 数组传参，如 [\"SET\",\"k\",\"v\"]），并以标准 JSON 文本返回结果。",
        category: -1,
        state: OS_WL,
        ret: SDT_TEXT,
        symbol: "redis_fnExecJson",
        args: [edk::edk_arg!("命令JSON数组", SDT_TEXT, ArgState::NONE, "形如 [\"SET\",\"k\",\"v\"] 的命令参数 JSON 数组")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let out = args
            .first()
            .map(|s| ensure_client(s).exec_json(&read_text(args, 1)))
            .unwrap_or_default();
        write_text(ret, &out);
    }
}

pub mod async_exec_json {
    use super::*;
    edk::edk_raw_cmd! {
        name: "异步执行JSON",
        eg: "AsyncExecJson",
        explain: "非阻塞协程执行任意 Redis JSON 命令数组并返回结果 JSON 文本（@异步 + @可错误）。",
        category: -1,
        state: OS_WL_ASYNC_FALLIBLE,
        ret: SDT_TEXT,
        symbol: "redis_fnAsyncExecJson",
        args: [edk::edk_arg!("命令JSON数组", SDT_TEXT, ArgState::NONE, "形如 [\"GET\",\"k\"] 的命令参数 JSON 数组")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_client(s).exec_json_async(read_text(args, 1));
        write_i64(ret, tid);
    }
}

pub mod pipeline_json {
    use super::*;
    edk::edk_raw_cmd! {
        name: "管道执行JSON",
        eg: "PipelineJson",
        explain: "单次网络往返（Pipeline）批量发送多条 Redis 命令，返回每条命令结果的 JSON 数组。",
        category: -1,
        state: OS_WL,
        ret: SDT_TEXT,
        symbol: "redis_fnPipelineJson",
        args: [edk::edk_arg!("命令列表JSON", SDT_TEXT, ArgState::NONE, "二维命令 JSON 数组，如 [[\"SET\",\"a\",\"1\"],[\"GET\",\"a\"]]")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let out = args
            .first()
            .map(|s| ensure_client(s).pipeline_json(&read_text(args, 1)))
            .unwrap_or_default();
        write_text(ret, &out);
    }
}

// ============================================================================
// 54: 隐藏启动期属性钩子注册命令 `_Redis钩子注册`
// ============================================================================

pub mod hook_register {
    use super::*;
    edk::edk_raw_cmd! {
        name: "_Redis钩子注册",
        eg: "RedisHookRegister",
        explain: "内部命令：供 easycl 启动期 @easy_register_attr_hooks 注册 @订阅频道 处理子程序。",
        category: 1,
        state: CommandState(CommandState::HIDDEN.raw() | OS_WL.raw()),
        ret: SDT_INT,
        symbol: "redis_fnHookRegister",
        args: [edk::edk_arg!("注册描述指针", SDT_PTR, ArgState::NONE, "AttrHookRegistration* 指针")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let cnt = args.first().map(register_hook_from_arg).unwrap_or(0);
        write_i32(ret, cnt);
    }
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
