//! `数据库事务` (`SqlTransaction`) 类方法（槽位 26..=33，共 8 个命令）。

use std::sync::Arc;

use crate::pool::SqlTxInner;

fn ensure_tx(self_arg: &edk::abi::MDataInf) -> Arc<SqlTxInner> {
    crate::runtime::ensure_arc_slot(self_arg, SqlTxInner::new_empty)
}

crate::define_arc_lifecycle! {
    ty: crate::pool::SqlTxInner,
    init: crate::pool::SqlTxInner::new_empty(),
    ctor: ("_数据库事务构造", "SqlTxCtor", "构造 数据库事务 对象。", "esql_fnTxCtor"),
    dtor: ("_数据库事务析构", "SqlTxDtor", "析构 数据库事务 对象（未提交自动回滚）。", "esql_fnTxDtor"),
    copy: ("_数据库事务复制", "SqlTxCopy", "复制 数据库事务 对象引用。", "esql_fnTxCopy", [edk::edk_arg!("源对象", SDT_ALL, ArgState::NONE, "源 数据库事务")]),
}

pub mod execute {
    use edk::abi::*;
    use super::ensure_tx;
    use crate::runtime::{read_json_or_text_opt, read_text, write_i64};

    edk::edk_raw_cmd! {
        name: "执行",
        eg: "Execute",
        explain: "在当前事务中执行参数化 SQL 语句，返回受影响行数，失败返回 -1。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_INT64,
        symbol: "esql_fnTxExecute",
        args: [
            edk::edk_arg!("SQL", SDT_TEXT, ArgState::NONE, "欲执行的 SQL 语句"),
            edk::edk_arg!("参数JSON", SDT_ALL, ArgState::OPTIONAL, "可选：原生 JSON 数组或 JSON 数组文本"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, -1);
            return;
        };
        let params = read_json_or_text_opt(args, 2);
        let affected = ensure_tx(s).execute_sync(&read_text(args, 1), params.as_deref());
        write_i64(ret, affected);
    }
}

pub mod query_json {
    use edk::abi::*;
    use super::ensure_tx;
    use crate::runtime::{read_json_or_text_opt, read_text, write_text};

    edk::edk_raw_cmd! {
        name: "查询JSON",
        eg: "QueryJson",
        explain: "在当前事务中执行参数化 SELECT 查询并返回 JSON 对象数组文本。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "esql_fnTxQueryJson",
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
        let json = ensure_tx(s).query_json_sync(&read_text(args, 1), params.as_deref());
        write_text(ret, &json);
    }
}

pub mod commit {
    use edk::abi::*;
    use super::ensure_tx;
    use crate::runtime::write_bool;

    edk::edk_raw_cmd! {
        name: "提交",
        eg: "Commit",
        explain: "提交当前数据库事务并持久化所有变更。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "esql_fnTxCommit",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| ensure_tx(s).commit_sync())
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod rollback {
    use edk::abi::*;
    use super::ensure_tx;
    use crate::runtime::write_bool;

    edk::edk_raw_cmd! {
        name: "回滚",
        eg: "Rollback",
        explain: "回滚当前数据库事务并撤销所有未提交变更。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "esql_fnTxRollback",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| ensure_tx(s).rollback_sync())
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod get_last_error {
    use edk::abi::*;
    use super::ensure_tx;
    use crate::runtime::write_text;

    edk::edk_raw_cmd! {
        name: "取最后错误",
        eg: "GetLastError",
        explain: "返回当前事务最近一次操作的错误描述文本（成功时为空文本）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "esql_fnTxGetLastError",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let msg = args
            .first()
            .map(|s| ensure_tx(s).last_error())
            .unwrap_or_default();
        write_text(ret, &msg);
    }
}
