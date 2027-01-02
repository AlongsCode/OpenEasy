//! Redis Hash, List, Set, and ZSet commands (slots 23..=40).

use edk::abi::*;

use crate::runtime::{
    read_bool, read_f64, read_i64, read_text, read_text_opt, write_bool, write_f64, write_i32,
    write_i64, write_text,
};

use super::{ensure_client, OS_WL};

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

