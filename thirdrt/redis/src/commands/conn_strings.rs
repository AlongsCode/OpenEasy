//! Redis client lifecycle, connection management, and string/key commands (slots 0..=22).

use std::sync::Arc;

use edk::abi::*;

use crate::client::RedisClientInner;
use crate::runtime::{
    copy_arc_slot, drop_arc_slot, read_bin, read_i32, read_i64, read_text, read_text_opt,
    set_arc_slot, write_bin, write_bool, write_i32, write_i64, write_text,
};

use super::{
    ensure_client, read_opt_positive_i32, read_opt_positive_i64, OS_WL, OS_WL_ASYNC_FALLIBLE,
};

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

