//! `数据库连接池` 连接管理、探活与事务开启命令（槽位 3..=9、25）。

pub mod connect {
    use edk::abi::*;
    use super::super::ensure_pool;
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
    use super::super::ensure_pool;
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
    use super::super::ensure_pool;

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
    use super::super::ensure_pool;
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
    use super::super::ensure_pool;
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
    use super::super::ensure_pool;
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
    use super::super::ensure_pool;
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

pub mod begin_tx {
    use edk::abi::*;
    use super::super::ensure_pool;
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
