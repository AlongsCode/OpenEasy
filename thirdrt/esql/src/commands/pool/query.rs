//! `数据库连接池` 参数化 SQL 执行与 JSON/标量查询命令（槽位 10..=18）。

pub mod execute {
    use edk::abi::*;
    use super::super::ensure_pool;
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
    use super::super::ensure_pool;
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
    use super::super::ensure_pool;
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
    use super::super::ensure_pool;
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
    use super::super::ensure_pool;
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
    use super::super::ensure_pool;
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
    use super::super::ensure_pool;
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
    use super::super::ensure_pool;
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
    use super::super::ensure_pool;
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
