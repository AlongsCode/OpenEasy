//! `数据库连接池` (`SqlPool`) 类方法（槽位 0..=25 及追加槽位 35..=40，共 32 个命令）。

use std::sync::Arc;

use crate::pool::SqlPoolInner;

fn ensure_pool(self_arg: &edk::abi::MDataInf) -> Arc<SqlPoolInner> {
    crate::runtime::ensure_arc_slot(self_arg, SqlPoolInner::new)
}

crate::define_arc_lifecycle! {
    ty: crate::pool::SqlPoolInner,
    init: crate::pool::SqlPoolInner::new(),
    ctor: ("_数据库连接池构造", "SqlPoolCtor", "构造 数据库连接池 对象。", "esql_fnPoolCtor"),
    dtor: ("_数据库连接池析构", "SqlPoolDtor", "析构 数据库连接池 对象。", "esql_fnPoolDtor"),
    copy: ("_数据库连接池复制", "SqlPoolCopy", "复制 数据库连接池 对象引用。", "esql_fnPoolCopy", [edk::edk_arg!("源对象", SDT_ALL, ArgState::NONE, "源 数据库连接池")]),
}

// ============================================================================
// 连接与配置 (Slots 3..=9)
// ============================================================================

pub mod connect {
    use edk::abi::*;
    use super::ensure_pool;
    use crate::runtime::{read_i32, read_text, write_bool};

    edk::edk_raw_cmd! {
        name: "连接",
        eg: "Connect",
        explain: "根据连接串前缀自动识别 SQLite（sqlite:// / sqlite::memory:）、MySQL（mysql://）或 PostgreSQL（postgres:// / postgresql://）并建立连接池。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "esql_fnPoolConnect",
        args: [
            edk::edk_arg!("连接串", SDT_TEXT, ArgState::NONE, "数据库连接串（如 sqlite::memory:、sqlite://app.db、mysql://user:pass@host/db、postgres://user:pass@host/db）"),
            edk::edk_arg!("最大连接数", SDT_INT, ArgState::OPTIONAL, "连接池最大连接数，省略或 <=0 默认 10"),
            edk::edk_arg!("超时毫秒", SDT_INT, ArgState::OPTIONAL, "连接与获取超时（毫秒），省略或 <=0 默认 10000"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_bool(ret, false);
            return;
        };
        let ok = ensure_pool(s).connect_sync(
            &read_text(args, 1),
            read_i32(args, 2, 10),
            read_i32(args, 3, 10_000),
        );
        write_bool(ret, ok);
    }
}

pub mod async_connect {
    use edk::abi::*;
    use super::ensure_pool;
    use crate::runtime::{read_i32, read_text, write_i64};

    edk::edk_raw_cmd! {
        name: "异步连接",
        eg: "AsyncConnect",
        explain: "无阻塞协程建立 SQLite / MySQL / PostgreSQL 数据库连接池（@异步 + @可错误，失败自动触发 .出错）。",
        category: -1,
        state: CommandState(
            CommandState::ASYNC.raw()
                | CommandState::FALLIBLE.raw()
                | CommandState::OS_WIN.raw()
                | CommandState::OS_LINUX.raw()
        ),
        ret: SDT_BOOL,
        symbol: "esql_fnPoolAsyncConnect",
        args: [
            edk::edk_arg!("连接串", SDT_TEXT, ArgState::NONE, "数据库连接串"),
            edk::edk_arg!("最大连接数", SDT_INT, ArgState::OPTIONAL, "连接池最大连接数，省略或 <=0 默认 10"),
            edk::edk_arg!("超时毫秒", SDT_INT, ArgState::OPTIONAL, "连接与获取超时（毫秒），省略或 <=0 默认 10000"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_pool(s).connect_async(
            read_text(args, 1),
            read_i32(args, 2, 10),
            read_i32(args, 3, 10_000),
        );
        write_i64(ret, tid);
    }
}

pub mod close {
    use edk::abi::*;
    use super::ensure_pool;

    edk::edk_raw_cmd! {
        name: "关闭",
        eg: "Close",
        explain: "关闭当前数据库连接池并释放所有底层连接。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_NULL,
        symbol: "esql_fnPoolClose",
        args: [],
        fn: implement,
    }

    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            ensure_pool(s).close();
        }
    }
}

pub mod is_connected {
    use edk::abi::*;
    use super::ensure_pool;
    use crate::runtime::write_bool;

    edk::edk_raw_cmd! {
        name: "是否已连接",
        eg: "IsConnected",
        explain: "返回当前数据库连接池是否处于已连接状态。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "esql_fnPoolIsConnected",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| ensure_pool(s).is_connected())
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod get_driver {
    use edk::abi::*;
    use super::ensure_pool;
    use crate::runtime::write_text;

    edk::edk_raw_cmd! {
        name: "取驱动类型",
        eg: "GetDriver",
        explain: "返回当前连接池驱动类型名称：\"sqlite\"、\"mysql\" 或 \"postgres\"（未连接时返回空文本）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "esql_fnPoolGetDriver",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let drv = args
            .first()
            .map(|s| ensure_pool(s).driver_name())
            .unwrap_or("");
        write_text(ret, drv);
    }
}

pub mod ping {
    use edk::abi::*;
    use super::ensure_pool;
    use crate::runtime::write_bool;

    edk::edk_raw_cmd! {
        name: "心跳",
        eg: "Ping",
        explain: "发送轻量化探活查询（SELECT 1）检测数据库连接是否可用。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "esql_fnPoolPing",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| ensure_pool(s).ping_sync())
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod get_last_error {
    use edk::abi::*;
    use super::ensure_pool;
    use crate::runtime::write_text;

    edk::edk_raw_cmd! {
        name: "取最后错误",
        eg: "GetLastError",
        explain: "返回最近一次数据库操作的错误描述文本（成功时为空文本）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "esql_fnPoolGetLastError",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let msg = args
            .first()
            .map(|s| ensure_pool(s).last_error())
            .unwrap_or_default();
        write_text(ret, &msg);
    }
}

// ============================================================================
// 参数化 SQL 执行与查询 (Slots 10..=18)
// ============================================================================

pub mod execute {
    use edk::abi::*;
    use super::ensure_pool;
    use crate::runtime::{read_json_or_text_opt, read_text, write_i64};

    edk::edk_raw_cmd! {
        name: "执行",
        eg: "Execute",
        explain: "同步执行参数化 DDL / DML SQL 语句（支持 ? 或 $1 占位符自动按方言适配，防 SQL 注入），返回受影响行数，失败返回 -1。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_INT64,
        symbol: "esql_fnPoolExecute",
        args: [
            edk::edk_arg!("SQL", SDT_TEXT, ArgState::NONE, "欲执行的 SQL 语句，支持 ? 占位符"),
            edk::edk_arg!("参数JSON", SDT_ALL, ArgState::OPTIONAL, "可选：原生 JSON 数组或 JSON 数组文本（如 [\"Alice\", 20]），省略表示无参数"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, -1);
            return;
        };
        let params = read_json_or_text_opt(args, 2);
        let affected = ensure_pool(s).execute_sync(&read_text(args, 1), params.as_deref());
        write_i64(ret, affected);
    }
}

pub mod async_execute {
    use edk::abi::*;
    use super::ensure_pool;
    use crate::runtime::{read_json_or_text_opt, read_text, write_i64};

    edk::edk_raw_cmd! {
        name: "异步执行",
        eg: "AsyncExecute",
        explain: "无阻塞协程执行参数化 SQL 语句并返回受影响行数（@异步 + @可错误，失败自动触发 .出错）。",
        category: -1,
        state: CommandState(
            CommandState::ASYNC.raw()
                | CommandState::FALLIBLE.raw()
                | CommandState::OS_WIN.raw()
                | CommandState::OS_LINUX.raw()
        ),
        ret: SDT_INT64,
        symbol: "esql_fnPoolAsyncExecute",
        args: [
            edk::edk_arg!("SQL", SDT_TEXT, ArgState::NONE, "欲执行的 SQL 语句"),
            edk::edk_arg!("参数JSON", SDT_ALL, ArgState::OPTIONAL, "可选：原生 JSON 数组或 JSON 数组文本"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_pool(s).execute_async(read_text(args, 1), read_json_or_text_opt(args, 2));
        write_i64(ret, tid);
    }
}

pub mod get_last_insert_id {
    use edk::abi::*;
    use super::ensure_pool;
    use crate::runtime::write_i64;

    edk::edk_raw_cmd! {
        name: "取最后插入ID",
        eg: "GetLastInsertId",
        explain: "返回最近一次 INSERT 操作生成的自增主键 ID（SQLite / MySQL / PostgreSQL RETURNING）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_INT64,
        symbol: "esql_fnPoolGetLastInsertId",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let id = args
            .first()
            .map(|s| ensure_pool(s).last_insert_id())
            .unwrap_or(0);
        write_i64(ret, id);
    }
}

pub mod query_json {
    use edk::abi::*;
    use super::ensure_pool;
    use crate::runtime::{read_json_or_text_opt, read_text, write_text};

    edk::edk_raw_cmd! {
        name: "查询JSON",
        eg: "QueryJson",
        explain: "同步执行参数化 SELECT 查询并将全部结果行编码为 JSON 对象数组文本（如 [{\"id\":1,\"name\":\"Alice\"}]）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "esql_fnPoolQueryJson",
        args: [
            edk::edk_arg!("SQL", SDT_TEXT, ArgState::NONE, "查询 SQL 语句"),
            edk::edk_arg!("参数JSON", SDT_ALL, ArgState::OPTIONAL, "可选：原生 JSON 数组或 JSON 数组文本"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_text(ret, "");
            return;
        };
        let params = read_json_or_text_opt(args, 2);
        let json = ensure_pool(s).query_json_sync(&read_text(args, 1), params.as_deref());
        write_text(ret, &json);
    }
}

pub mod async_query_json {
    use edk::abi::*;
    use super::ensure_pool;
    use crate::runtime::{read_json_or_text_opt, read_text, write_i64};

    edk::edk_raw_cmd! {
        name: "异步查询JSON",
        eg: "AsyncQueryJson",
        explain: "无阻塞协程执行参数化 SELECT 查询并返回 JSON 对象数组文本（@异步 + @可错误）。",
        category: -1,
        state: CommandState(
            CommandState::ASYNC.raw()
                | CommandState::FALLIBLE.raw()
                | CommandState::OS_WIN.raw()
                | CommandState::OS_LINUX.raw()
        ),
        ret: SDT_TEXT,
        symbol: "esql_fnPoolAsyncQueryJson",
        args: [
            edk::edk_arg!("SQL", SDT_TEXT, ArgState::NONE, "查询 SQL 语句"),
            edk::edk_arg!("参数JSON", SDT_ALL, ArgState::OPTIONAL, "可选：原生 JSON 数组或 JSON 数组文本"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid =
            ensure_pool(s).query_json_async(read_text(args, 1), read_json_or_text_opt(args, 2));
        write_i64(ret, tid);
    }
}

pub mod query_one_json {
    use edk::abi::*;
    use super::ensure_pool;
    use crate::runtime::{read_json_or_text_opt, read_text, write_text};

    edk::edk_raw_cmd! {
        name: "查询单行JSON",
        eg: "QueryOneJson",
        explain: "同步执行参数化 SELECT 查询并返回首行 JSON 对象文本（无记录或出错时返回空文本）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "esql_fnPoolQueryOneJson",
        args: [
            edk::edk_arg!("SQL", SDT_TEXT, ArgState::NONE, "查询 SQL 语句"),
            edk::edk_arg!("参数JSON", SDT_ALL, ArgState::OPTIONAL, "可选：原生 JSON 数组或 JSON 数组文本"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_text(ret, "");
            return;
        };
        let params = read_json_or_text_opt(args, 2);
        let json = ensure_pool(s).query_one_json_sync(&read_text(args, 1), params.as_deref());
        write_text(ret, &json);
    }
}

pub mod async_query_one_json {
    use edk::abi::*;
    use super::ensure_pool;
    use crate::runtime::{read_json_or_text_opt, read_text, write_i64};

    edk::edk_raw_cmd! {
        name: "异步查询单行JSON",
        eg: "AsyncQueryOneJson",
        explain: "无阻塞协程执行参数化 SELECT 查询并返回首行 JSON 对象文本（无记录返回空文本，@异步 + @可错误）。",
        category: -1,
        state: CommandState(
            CommandState::ASYNC.raw()
                | CommandState::FALLIBLE.raw()
                | CommandState::OS_WIN.raw()
                | CommandState::OS_LINUX.raw()
        ),
        ret: SDT_TEXT,
        symbol: "esql_fnPoolAsyncQueryOneJson",
        args: [
            edk::edk_arg!("SQL", SDT_TEXT, ArgState::NONE, "查询 SQL 语句"),
            edk::edk_arg!("参数JSON", SDT_ALL, ArgState::OPTIONAL, "可选：原生 JSON 数组或 JSON 数组文本"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_pool(s)
            .query_one_json_async(read_text(args, 1), read_json_or_text_opt(args, 2));
        write_i64(ret, tid);
    }
}

pub mod query_scalar_text {
    use edk::abi::*;
    use super::ensure_pool;
    use crate::runtime::{read_json_or_text_opt, read_text, write_text};

    edk::edk_raw_cmd! {
        name: "查询标量文本",
        eg: "QueryScalarText",
        explain: "执行参数化查询并返回首行首列的文本值（无记录、NULL 或出错时返回默认值）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "esql_fnPoolQueryScalarText",
        args: [
            edk::edk_arg!("SQL", SDT_TEXT, ArgState::NONE, "查询 SQL 语句"),
            edk::edk_arg!("参数JSON", SDT_ALL, ArgState::OPTIONAL, "可选：原生 JSON 数组或 JSON 数组文本"),
            edk::edk_arg!("默认值", SDT_TEXT, ArgState::OPTIONAL, "无记录或为 NULL 时的默认返回值"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_text(ret, "");
            return;
        };
        let params = read_json_or_text_opt(args, 2);
        let def = read_text(args, 3);
        let val = ensure_pool(s).query_scalar_text_sync(&read_text(args, 1), params.as_deref(), &def);
        write_text(ret, &val);
    }
}

pub mod query_scalar_int {
    use edk::abi::*;
    use super::ensure_pool;
    use crate::runtime::{read_i64, read_json_or_text_opt, read_text, write_i64};

    edk::edk_raw_cmd! {
        name: "查询标量整数",
        eg: "QueryScalarInt",
        explain: "执行参数化查询并返回首行首列的长整数值（适合 COUNT(*)/SUM(...)，无记录、NULL 或出错时返回默认值）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_INT64,
        symbol: "esql_fnPoolQueryScalarInt",
        args: [
            edk::edk_arg!("SQL", SDT_TEXT, ArgState::NONE, "查询 SQL 语句"),
            edk::edk_arg!("参数JSON", SDT_ALL, ArgState::OPTIONAL, "可选：原生 JSON 数组或 JSON 数组文本"),
            edk::edk_arg!("默认值", SDT_INT64, ArgState::OPTIONAL, "无记录或为 NULL 时的默认返回值，默认 0"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let params = read_json_or_text_opt(args, 2);
        let def = read_i64(args, 3, 0);
        let val = ensure_pool(s).query_scalar_int_sync(&read_text(args, 1), params.as_deref(), def);
        write_i64(ret, val);
    }
}

// ============================================================================
// 零样板结构体与实体映射 (Slots 19..=24)
// ============================================================================

pub mod query_struct {
    use edk::abi::*;
    use edk::reflect::StructArgRef;
    use super::ensure_pool;
    use crate::orm::query_into_struct;
    use crate::runtime::{read_json_or_text_opt, read_text, write_bool};

    edk::edk_raw_cmd! {
        name: "查询到结构",
        eg: "QueryStruct",
        explain: "执行参数化查询并将首行结果按 @列名 或成员名自动填充到目标自定义数据类型结构体，命中返回真。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "esql_fnPoolQueryStruct",
        args: [
            edk::edk_arg!("SQL", SDT_TEXT, ArgState::NONE, "查询 SQL 语句"),
            edk::edk_arg!("参数JSON", SDT_ALL, ArgState::OPTIONAL, "原生 JSON 数组或 JSON 数组文本（留空或省略表示无参数）"),
            edk::edk_arg!(
                "结构体",
                SDT_ALL,
                ArgState(
                    ArgState::RECEIVE_VAR.raw()
                        | ArgState::RECEIVE_ALL_TYPE.raw()
                        | ArgState::RECEIVE_STRUCT_DESC.raw()
                ),
                "接收查询结果的目标自定义数据类型结构体变量（参考传参）"
            ),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_bool(ret, false);
            return;
        };
        let pool = ensure_pool(s);
        let Some(sarg) = args.get(3).and_then(|a| unsafe { StructArgRef::from_arg(a) }) else {
            pool.set_last_error("查询到结构的第 3 个参数必须是有效的自定义数据类型结构体变量");
            write_bool(ret, false);
            return;
        };
        let params = read_json_or_text_opt(args, 2);
        let ok = query_into_struct(&pool, &read_text(args, 1), params.as_deref(), sarg);
        write_bool(ret, ok);
    }
}

pub mod query_struct_array {
    use edk::abi::*;
    use edk::reflect::StructArgRef;
    use super::ensure_pool;
    use crate::orm::query_into_struct_array;
    use crate::runtime::{read_json_or_text_opt, read_text, write_i32};

    edk::edk_raw_cmd! {
        name: "查询到结构数组",
        eg: "QueryStructArray",
        explain: "执行参数化查询并自动分配一维自定义数据类型结构体数组、逐行构造填充，返回结果行数（出错返回 -1）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_INT,
        symbol: "esql_fnPoolQueryStructArray",
        args: [
            edk::edk_arg!("SQL", SDT_TEXT, ArgState::NONE, "查询 SQL 语句"),
            edk::edk_arg!("参数JSON", SDT_ALL, ArgState::OPTIONAL, "原生 JSON 数组或 JSON 数组文本（留空或省略表示无参数）"),
            edk::edk_arg!(
                "结构体数组",
                SDT_ALL,
                ArgState(
                    ArgState::RECEIVE_VAR_OR_ARRAY.raw()
                        | ArgState::RECEIVE_ALL_TYPE.raw()
                        | ArgState::RECEIVE_STRUCT_DESC.raw()
                ),
                "接收查询结果的目标自定义数据类型结构体数组变量（参考传参）"
            ),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i32(ret, -1);
            return;
        };
        let pool = ensure_pool(s);
        let Some(sarg) = args.get(3).and_then(|a| unsafe { StructArgRef::from_arg(a) }) else {
            pool.set_last_error("查询到结构数组的第 3 个参数必须是有效的自定义数据类型结构体数组变量");
            write_i32(ret, -1);
            return;
        };
        let params = read_json_or_text_opt(args, 2);
        let cnt = query_into_struct_array(&pool, &read_text(args, 1), params.as_deref(), sarg);
        write_i32(ret, cnt);
    }
}

pub mod insert_struct {
    use edk::abi::*;
    use edk::reflect::StructArgRef;
    use super::ensure_pool;
    use crate::orm::insert_struct;
    use crate::runtime::{read_text_opt, write_i64};

    edk::edk_raw_cmd! {
        name: "插入结构",
        eg: "InsertStruct",
        explain: "将自定义数据类型结构体自动生成参数化 INSERT 并插入对应数据表（跳过 @忽略列 与值为 0 的 @自增 列并回填新 ID），返回插入 ID 或受影响行数，失败返回 -1。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_INT64,
        symbol: "esql_fnPoolInsertStruct",
        args: [
            edk::edk_arg!(
                "结构体",
                SDT_ALL,
                ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::RECEIVE_STRUCT_DESC.raw()),
                "欲插入的自定义数据类型结构体"
            ),
            edk::edk_arg!("表名", SDT_TEXT, ArgState::OPTIONAL, "可选：覆盖默认表名（留空取 @数据表 属性或结构体名）"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, -1);
            return;
        };
        let pool = ensure_pool(s);
        let Some(sarg) = args.get(1).and_then(|a| unsafe { StructArgRef::from_arg(a) }) else {
            pool.set_last_error("插入结构的第 1 个参数必须是有效的自定义数据类型结构体");
            write_i64(ret, -1);
            return;
        };
        let tbl = read_text_opt(args, 2);
        let res = insert_struct(&pool, sarg, tbl.as_deref());
        write_i64(ret, res);
    }
}

pub mod update_struct {
    use edk::abi::*;
    use edk::reflect::StructArgRef;
    use super::ensure_pool;
    use crate::orm::update_struct;
    use crate::runtime::{read_text_opt, write_i64};

    edk::edk_raw_cmd! {
        name: "更新结构",
        eg: "UpdateStruct",
        explain: "按结构体的 @主键 成员自动生成 WHERE 主键条件的参数化 UPDATE（无主键拒绝执行以防全表误更新），返回受影响行数，失败返回 -1。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_INT64,
        symbol: "esql_fnPoolUpdateStruct",
        args: [
            edk::edk_arg!(
                "结构体",
                SDT_ALL,
                ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::RECEIVE_STRUCT_DESC.raw()),
                "欲更新的自定义数据类型结构体（须含 @主键 成员）"
            ),
            edk::edk_arg!("表名", SDT_TEXT, ArgState::OPTIONAL, "可选：覆盖默认表名（留空取 @数据表 属性或结构体名）"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, -1);
            return;
        };
        let pool = ensure_pool(s);
        let Some(sarg) = args.get(1).and_then(|a| unsafe { StructArgRef::from_arg(a) }) else {
            pool.set_last_error("更新结构的第 1 个参数必须是有效的自定义数据类型结构体");
            write_i64(ret, -1);
            return;
        };
        let tbl = read_text_opt(args, 2);
        let res = update_struct(&pool, sarg, tbl.as_deref());
        write_i64(ret, res);
    }
}

pub mod auto_migrate {
    use edk::abi::*;
    use super::ensure_pool;
    use crate::orm::auto_migrate;
    use crate::runtime::write_i32;

    edk::edk_raw_cmd! {
        name: "自动迁移",
        eg: "AutoMigrate",
        explain: "遍历启动期通过 @数据表 扩展属性自动收集的全部实体结构体，按当前数据库方言执行 CREATE TABLE IF NOT EXISTS 建表，返回已迁移数据表个数（失败返回 -1）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_INT,
        symbol: "esql_fnPoolAutoMigrate",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i32(ret, -1);
            return;
        };
        let count = auto_migrate(&ensure_pool(s));
        write_i32(ret, count);
    }
}

pub mod create_table_struct {
    use edk::abi::*;
    use edk::reflect::StructArgRef;
    use super::ensure_pool;
    use crate::orm::create_table_struct;
    use crate::runtime::{read_text_opt, write_bool};

    edk::edk_raw_cmd! {
        name: "建表结构",
        eg: "CreateTableStruct",
        explain: "针对单个自定义数据类型结构体显式生成并执行方言适配的 CREATE TABLE IF NOT EXISTS 建表语句。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "esql_fnPoolCreateTableStruct",
        args: [
            edk::edk_arg!(
                "结构体",
                SDT_ALL,
                ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::RECEIVE_STRUCT_DESC.raw()),
                "欲建表的自定义数据类型结构体"
            ),
            edk::edk_arg!("表名", SDT_TEXT, ArgState::OPTIONAL, "可选：覆盖默认表名"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_bool(ret, false);
            return;
        };
        let pool = ensure_pool(s);
        let Some(sarg) = args.get(1).and_then(|a| unsafe { StructArgRef::from_arg(a) }) else {
            pool.set_last_error("建表结构的第 1 个参数必须是有效的自定义数据类型结构体");
            write_bool(ret, false);
            return;
        };
        let tbl = read_text_opt(args, 2);
        let ok = create_table_struct(&pool, sarg, tbl.as_deref());
        write_bool(ret, ok);
    }
}

// ============================================================================
// 事务开启 (Slot 25)
// ============================================================================

pub mod begin_tx {
    use edk::abi::*;
    use super::ensure_pool;
    use crate::runtime::write_arc_compound_ret;

    edk::edk_raw_cmd! {
        name: "开始事务",
        eg: "BeginTx",
        explain: "从当前连接池开启一个 ACID 数据库事务并返回 数据库事务 对象；若未显式提交，事务对象析构时自动回滚。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: local_type(1),
        symbol: "esql_fnPoolBeginTx",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let tx = args
            .first()
            .map(|s| ensure_pool(s).begin_tx_sync())
            .unwrap_or_else(|| {
                std::sync::Arc::new(crate::pool::SqlTxInner::new_with_error(
                    "数据库连接池对象无效".to_string(),
                ))
            });
        write_arc_compound_ret(ret, local_type(1), tx);
    }
}

// ============================================================================
// 版本化 SQL 迁移 (Slots 35..=37)
// ============================================================================

pub mod run_migrations {
    use edk::abi::*;
    use super::ensure_pool;
    use crate::runtime::{read_text, read_text_opt, write_i32};

    edk::edk_raw_cmd! {
        name: "执行迁移目录",
        eg: "RunMigrations",
        explain: "扫描指定目录中的 *.sql 版本化迁移脚本（如 V001__init.sql / 001_init.sql），自动维护迁移记录表（默认 _esql_migrations）、校验 SHA-256 防篡改并在事务中按序执行未应用脚本，返回本次新应用的迁移数（失败返回 -1）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_INT,
        symbol: "esql_fnPoolRunMigrations",
        args: [
            edk::edk_arg!("迁移目录路径", SDT_TEXT, ArgState::NONE, "存放 *.sql 迁移脚本的目录路径"),
            edk::edk_arg!("迁移表名", SDT_TEXT, ArgState::OPTIONAL, "可选：迁移记录表名称，省略默认 \"_esql_migrations\""),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i32(ret, -1);
            return;
        };
        let dir = read_text(args, 1);
        let tbl = read_text_opt(args, 2);
        let applied = ensure_pool(s).run_migrations_sync(&dir, tbl.as_deref());
        write_i32(ret, applied);
    }
}

pub mod async_run_migrations {
    use edk::abi::*;
    use super::ensure_pool;
    use crate::runtime::{read_text, read_text_opt, write_i64};

    edk::edk_raw_cmd! {
        name: "异步执行迁移目录",
        eg: "AsyncRunMigrations",
        explain: "无阻塞协程执行目录中的版本化 SQL 迁移脚本并返回本次新应用的迁移数（@异步 + @可错误，校验和篡改或 SQL 失败将触发 .出错）。",
        category: -1,
        state: CommandState(
            CommandState::ASYNC.raw()
                | CommandState::FALLIBLE.raw()
                | CommandState::OS_WIN.raw()
                | CommandState::OS_LINUX.raw()
        ),
        ret: SDT_INT,
        symbol: "esql_fnPoolAsyncRunMigrations",
        args: [
            edk::edk_arg!("迁移目录路径", SDT_TEXT, ArgState::NONE, "存放 *.sql 迁移脚本的目录路径"),
            edk::edk_arg!("迁移表名", SDT_TEXT, ArgState::OPTIONAL, "可选：迁移记录表名称，省略默认 \"_esql_migrations\""),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_pool(s).run_migrations_async(read_text(args, 1), read_text_opt(args, 2));
        write_i64(ret, tid);
    }
}

pub mod get_applied_migrations {
    use edk::abi::*;
    use super::ensure_pool;
    use crate::runtime::{read_text_opt, write_json_from_str};

    edk::edk_raw_cmd! {
        name: "取已应用迁移",
        eg: "GetAppliedMigrations",
        explain: "返回已应用迁移记录列表的原生 JSON 数组，每项包含 version / name / checksum / applied_at。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: JSON_DATA_TYPE,
        symbol: "esql_fnPoolGetAppliedMigrations",
        args: [
            edk::edk_arg!("迁移表名", SDT_TEXT, ArgState::OPTIONAL, "可选：迁移记录表名称，省略默认 \"_esql_migrations\""),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let json = args
            .first()
            .map(|s| ensure_pool(s).applied_migrations_json_sync(read_text_opt(args, 1).as_deref()))
            .unwrap_or_else(|| "[]".to_string());
        write_json_from_str(ret, &json);
    }
}

// ============================================================================
// 慢 SQL 监控 (Slots 38..=40)
// ============================================================================

pub mod set_slow_sql_threshold {
    use edk::abi::*;
    use super::ensure_pool;
    use crate::runtime::read_i64;

    edk::edk_raw_cmd! {
        name: "置慢SQL阈值",
        eg: "SetSlowSqlThreshold",
        explain: "设置慢 SQL 记录阈值（毫秒）：<= 0 关闭监控，> 0 自动将耗时 >= 阈值的 SQL 记录到最近 500 条环形缓冲区（仅记录参数个数，不泄露敏感参数值）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_NULL,
        symbol: "esql_fnPoolSetSlowSqlThreshold",
        args: [
            edk::edk_arg!("阈值毫秒", SDT_INT, ArgState::NONE, "慢 SQL 阈值（毫秒），<= 0 禁用记录"),
        ],
        fn: implement,
    }

    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            ensure_pool(s).set_slow_sql_threshold(read_i64(args, 1, 0));
        }
    }
}

pub mod get_slow_sql_logs {
    use edk::abi::*;
    use super::ensure_pool;
    use crate::runtime::{read_i32, write_json_from_str};

    edk::edk_raw_cmd! {
        name: "取慢SQL日志",
        eg: "GetSlowSqlLogs",
        explain: "返回慢 SQL 监控日志的原生 JSON 数组，每项包含 sql / elapsed_ms / dialect / param_count / timestamp / ok / error。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: JSON_DATA_TYPE,
        symbol: "esql_fnPoolGetSlowSqlLogs",
        args: [
            edk::edk_arg!("最大条数", SDT_INT, ArgState::OPTIONAL, "可选：返回最近 N 条慢 SQL，省略或 <= 0 返回缓冲区全部记录（最多 500 条）"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let json = args
            .first()
            .map(|s| ensure_pool(s).slow_sql_logs_json(read_i32(args, 1, 0)))
            .unwrap_or_else(|| "[]".to_string());
        write_json_from_str(ret, &json);
    }
}

pub mod clear_slow_sql_logs {
    use edk::abi::*;
    use super::ensure_pool;

    edk::edk_raw_cmd! {
        name: "清空慢SQL日志",
        eg: "ClearSlowSqlLogs",
        explain: "清空当前连接池中已记录的所有慢 SQL 日志。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_NULL,
        symbol: "esql_fnPoolClearSlowSqlLogs",
        args: [],
        fn: implement,
    }

    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            ensure_pool(s).clear_slow_sql_logs();
        }
    }
}
