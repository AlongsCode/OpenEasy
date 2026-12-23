//! `内存缓存` 类方法（槽位 148..=164）。


fn ensure_cache(self_arg: &edk::abi::MDataInf) -> std::sync::Arc<crate::cache::MemoryCacheInner> {
    crate::runtime::ensure_arc_slot(self_arg, || crate::cache::MemoryCacheInner::new())
}

crate::define_arc_lifecycle! {
    ty: crate::cache::MemoryCacheInner,
    init: crate::cache::MemoryCacheInner::new(),
    ctor: ("_内存缓存构造", "MemoryCacheCtor", "构造 内存缓存 对象。", "internet_fnCacheCtor"),
    dtor: ("_内存缓存析构", "MemoryCacheDtor", "析构 内存缓存 对象。", "internet_fnCacheDtor"),
    copy: ("_内存缓存拷贝", "MemoryCacheCopy", "拷贝 内存缓存 对象引用。", "internet_fnCacheCopy", [edk::edk_arg!("源对象", SDT_ALL, ArgState::NONE, "源 内存缓存")]),
}

pub mod set_max_capacity {
    use edk::abi::*;
    use super::ensure_cache;
    use crate::runtime::{read_i32, write_bool};

    edk::edk_raw_cmd! {
        name: "置最大容量",
        eg: "SetMaxCapacity",
        explain: "设置缓存最大键数量（超出时自动淘汰过期项及最久未访问项，默认 100000）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnCacheSetMaxCapacity",
        args: [edk::edk_arg!("最大条数", SDT_INT, ArgState::NONE, "最大缓存键数量")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_bool(ret, false);
            return;
        };
        ensure_cache(s).set_max_capacity(read_i32(args, 1, 100_000).max(1) as usize);
        write_bool(ret, true);
    }
}

pub mod set_text {
    use edk::abi::*;
    use super::ensure_cache;
    use crate::runtime::{read_i64, read_text, write_bool};

    edk::edk_raw_cmd! {
        name: "存入",
        eg: "Set",
        explain: "存入文本键值（过期秒数 <= 0 表示永不过期）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnCacheSet",
        args: [
            edk::edk_arg!("键名", SDT_TEXT, ArgState::NONE, "缓存键名"),
            edk::edk_arg!("值", SDT_TEXT, ArgState::NONE, "缓存文本值"),
            edk::edk_arg!("过期秒数", SDT_INT64, ArgState::OPTIONAL, "生存时间秒数，0 或省略为永不过期"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_bool(ret, false);
            return;
        };
        ensure_cache(s).set_text(&read_text(args, 1), &read_text(args, 2), read_i64(args, 3, 0));
        write_bool(ret, true);
    }
}

pub mod get_text {
    use edk::abi::*;
    use super::ensure_cache;
    use crate::runtime::{read_text, write_text};

    edk::edk_raw_cmd! {
        name: "取出",
        eg: "Get",
        explain: "读取缓存中的文本值（不存在或已过期则返回默认值）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnCacheGet",
        args: [
            edk::edk_arg!("键名", SDT_TEXT, ArgState::NONE, "缓存键名"),
            edk::edk_arg!("默认值", SDT_TEXT, ArgState::OPTIONAL, "不存在或过期时返回的默认文本"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let def = read_text(args, 2);
        let v = args
            .first()
            .and_then(|s| ensure_cache(s).get_text(&read_text(args, 1)))
            .unwrap_or(def);
        write_text(ret, &v);
    }
}

pub mod set_bin {
    use edk::abi::*;
    use super::ensure_cache;
    use crate::runtime::{read_bin, read_i64, read_text, write_bool};

    edk::edk_raw_cmd! {
        name: "存入字节集",
        eg: "SetBin",
        explain: "向缓存存入二进制字节集。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnCacheSetBin",
        args: [
            edk::edk_arg!("键名", SDT_TEXT, ArgState::NONE, "缓存键名"),
            edk::edk_arg!("数据", SDT_BIN, ArgState::NONE, "二进制数据"),
            edk::edk_arg!("过期秒数", SDT_INT64, ArgState::OPTIONAL, "生存时间秒数，0 为永不过期"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_bool(ret, false);
            return;
        };
        ensure_cache(s).set_bin(&read_text(args, 1), read_bin(args, 2), read_i64(args, 3, 0));
        write_bool(ret, true);
    }
}

pub mod get_bin {
    use edk::abi::*;
    use super::ensure_cache;
    use crate::runtime::{read_text, write_bin};

    edk::edk_raw_cmd! {
        name: "取出字节集",
        eg: "GetBin",
        explain: "从缓存读取二进制字节集。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BIN,
        symbol: "internet_fnCacheGetBin",
        args: [edk::edk_arg!("键名", SDT_TEXT, ArgState::NONE, "缓存键名")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let b = args
            .first()
            .and_then(|s| ensure_cache(s).get_bin(&read_text(args, 1)))
            .unwrap_or_default();
        write_bin(ret, &b);
    }
}

pub mod set_json {
    use edk::abi::*;
    use super::ensure_cache;
    use crate::runtime::{read_i64, read_json_text, read_text, write_bool};

    edk::edk_raw_cmd! {
        name: "存入JSON",
        eg: "SetJson",
        explain: "将原生 JSON 对象或 JSON 文本存入缓存。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnCacheSetJson",
        args: [
            edk::edk_arg!("键名", SDT_TEXT, ArgState::NONE, "缓存键名"),
            edk::edk_arg!("JSON数据", SDT_ALL, ArgState::RECEIVE_ALL_TYPE, "原生 JSON 对象或 JSON 文本"),
            edk::edk_arg!("过期秒数", SDT_INT64, ArgState::OPTIONAL, "生存时间秒数，0 为永不过期"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_bool(ret, false);
            return;
        };
        let j = read_json_text(args, 2);
        ensure_cache(s).set_json(&read_text(args, 1), &j, read_i64(args, 3, 0));
        write_bool(ret, true);
    }
}

pub mod get_json {
    use edk::abi::*;
    use super::ensure_cache;
    use crate::runtime::{read_text, write_json_from_str};

    edk::edk_raw_cmd! {
        name: "取出JSON",
        eg: "GetJson",
        explain: "从缓存读取并还原为原生 JSON 对象（不存在则返回空 JSON）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: JSON_DATA_TYPE,
        symbol: "internet_fnCacheGetJson",
        args: [edk::edk_arg!("键名", SDT_TEXT, ArgState::NONE, "缓存键名")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let j = args
            .first()
            .and_then(|s| ensure_cache(s).get_json(&read_text(args, 1)))
            .unwrap_or_default();
        write_json_from_str(ret, &j);
    }
}

pub mod incr {
    use edk::abi::*;
    use super::ensure_cache;
    use crate::runtime::{read_i64, read_text, write_i64};

    edk::edk_raw_cmd! {
        name: "递增",
        eg: "Incr",
        explain: "线程安全原子递增计数（支持负步长递减），返回更新后的最新值。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_INT64,
        symbol: "internet_fnCacheIncr",
        args: [
            edk::edk_arg!("键名", SDT_TEXT, ArgState::NONE, "计数器键名"),
            edk::edk_arg!("步长", SDT_INT64, ArgState::OPTIONAL, "增量步长，默认 1"),
            edk::edk_arg!("过期秒数", SDT_INT64, ArgState::OPTIONAL, "可选刷新过期秒数"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let v = args
            .first()
            .map(|s| ensure_cache(s).incr(&read_text(args, 1), read_i64(args, 2, 1), read_i64(args, 3, 0)))
            .unwrap_or(0);
        write_i64(ret, v);
    }
}

pub mod exists {
    use edk::abi::*;
    use super::ensure_cache;
    use crate::runtime::{read_text, write_bool};

    edk::edk_raw_cmd! {
        name: "存在",
        eg: "Exists",
        explain: "检查指定键是否存在且未过期。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnCacheExists",
        args: [edk::edk_arg!("键名", SDT_TEXT, ArgState::NONE, "缓存键名")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| ensure_cache(s).exists(&read_text(args, 1)))
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod ttl {
    use edk::abi::*;
    use super::ensure_cache;
    use crate::runtime::{read_text, write_i64};

    edk::edk_raw_cmd! {
        name: "剩余秒数",
        eg: "Ttl",
        explain: "返回键剩余生存秒数（-1 表示永不过期，-2 表示不存在或已过期）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_INT64,
        symbol: "internet_fnCacheTtl",
        args: [edk::edk_arg!("键名", SDT_TEXT, ArgState::NONE, "缓存键名")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let v = args
            .first()
            .map(|s| ensure_cache(s).ttl(&read_text(args, 1)))
            .unwrap_or(-2);
        write_i64(ret, v);
    }
}

pub mod delete {
    use edk::abi::*;
    use super::ensure_cache;
    use crate::runtime::{read_text, write_bool};

    edk::edk_raw_cmd! {
        name: "删除",
        eg: "Delete",
        explain: "删除指定缓存键。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnCacheDelete",
        args: [edk::edk_arg!("键名", SDT_TEXT, ArgState::NONE, "缓存键名")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| ensure_cache(s).delete(&read_text(args, 1)))
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod clear {
    use edk::abi::*;
    use super::ensure_cache;
    use crate::runtime::write_bool;

    edk::edk_raw_cmd! {
        name: "清空",
        eg: "Clear",
        explain: "清空所有缓存条目。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnCacheClear",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_bool(ret, false);
            return;
        };
        ensure_cache(s).clear();
        write_bool(ret, true);
    }
}

pub mod count {
    use edk::abi::*;
    use super::ensure_cache;
    use crate::runtime::write_i32;

    edk::edk_raw_cmd! {
        name: "取数量",
        eg: "Count",
        explain: "返回当前未过期的缓存条目总数。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_INT,
        symbol: "internet_fnCacheCount",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let n = args.first().map(|s| ensure_cache(s).count() as i32).unwrap_or(0);
        write_i32(ret, n);
    }
}

pub mod purge_expired {
    use edk::abi::*;
    use super::ensure_cache;
    use crate::runtime::write_i32;

    edk::edk_raw_cmd! {
        name: "清理过期",
        eg: "PurgeExpired",
        explain: "立即扫描并清理所有已过期条目，返回本次清理的条数。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_INT,
        symbol: "internet_fnCachePurgeExpired",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let n = args
            .first()
            .map(|s| ensure_cache(s).purge_expired() as i32)
            .unwrap_or(0);
        write_i32(ret, n);
    }
}
