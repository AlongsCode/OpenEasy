//! `数据库连接池` 版本化 SQL 迁移与慢 SQL 监控命令（槽位 35..=40）。

pub mod run_migrations {
    use edk::abi::*;
    use super::super::ensure_pool;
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
    use super::super::ensure_pool;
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
    use super::super::ensure_pool;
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

pub mod set_slow_sql_threshold {
    use edk::abi::*;
    use super::super::ensure_pool;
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
    use super::super::ensure_pool;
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
    use super::super::ensure_pool;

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
