//! `SQL查询构造器` (`SqlQueryBuilder`) 类方法（槽位 41..=55，共 15 个命令）。

use std::sync::Arc;

use edk::abi::{local_type, MDataInf};

use crate::query_builder::SqlQueryBuilderInner;
use crate::runtime::{ensure_arc_slot, write_arc_compound_ret};

fn ensure_qb(self_arg: &MDataInf) -> Arc<SqlQueryBuilderInner> {
    ensure_arc_slot(self_arg, SqlQueryBuilderInner::new)
}

fn return_self_chain(ret: *mut MDataInf, qb: Arc<SqlQueryBuilderInner>) {
    write_arc_compound_ret(ret, local_type(2), qb);
}

crate::define_arc_lifecycle! {
    ty: crate::query_builder::SqlQueryBuilderInner,
    init: crate::query_builder::SqlQueryBuilderInner::new(),
    ctor: ("_SQL查询构造器构造", "SqlQueryBuilderCtor", "构造 SQL查询构造器 对象。", "esql_fnQueryBuilderCtor"),
    dtor: ("_SQL查询构造器析构", "SqlQueryBuilderDtor", "析构 SQL查询构造器 对象。", "esql_fnQueryBuilderDtor"),
    copy: ("_SQL查询构造器复制", "SqlQueryBuilderCopy", "复制 SQL查询构造器 对象引用。", "esql_fnQueryBuilderCopy", [edk::edk_arg!("源对象", SDT_ALL, ArgState::NONE, "源 SQL查询构造器")]),
}

// ============================================================================
// 链式 / 命令式构造方法 (Slots 44..=52)
// ============================================================================

pub mod table {
    use edk::abi::*;
    use super::{ensure_qb, return_self_chain};
    use crate::runtime::read_text;

    edk::edk_raw_cmd! {
        name: "表名",
        eg: "Table",
        explain: "设置查询目标数据表名（自动校验合法标识符并按方言安全转义，支持 schema.table，可链式调用）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: local_type(2),
        symbol: "esql_fnQueryBuilderTable",
        args: [
            edk::edk_arg!("表名", SDT_TEXT, ArgState::NONE, "目标数据表名（仅允许安全标识符字符或 schema.table）"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let qb = args
            .first()
            .map(ensure_qb)
            .unwrap_or_else(|| std::sync::Arc::new(crate::query_builder::SqlQueryBuilderInner::new()));
        qb.set_table(&read_text(args, 1));
        return_self_chain(ret, qb);
    }
}

pub mod select {
    use edk::abi::*;
    use super::{ensure_qb, return_self_chain};
    use crate::runtime::read_text;

    edk::edk_raw_cmd! {
        name: "选择列",
        eg: "Select",
        explain: "设置 SELECT 返回列表达式（如 \"id, name, email\" 或 \"*\"，自动校验列名与安全聚合函数，默认 \"*\"，可链式调用）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: local_type(2),
        symbol: "esql_fnQueryBuilderSelect",
        args: [
            edk::edk_arg!("列名表达式", SDT_TEXT, ArgState::NONE, "逗号分隔的安全列名或聚合表达式，留空默认 \"*\""),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let qb = args
            .first()
            .map(ensure_qb)
            .unwrap_or_else(|| std::sync::Arc::new(crate::query_builder::SqlQueryBuilderInner::new()));
        qb.set_select(&read_text(args, 1));
        return_self_chain(ret, qb);
    }
}

pub mod where_cond {
    use edk::abi::*;
    use super::{ensure_qb, return_self_chain};
    use crate::runtime::{read_dynamic_arg, read_text};

    edk::edk_raw_cmd! {
        name: "条件",
        eg: "Where",
        explain: "追加 AND (<条件表达式>) 并安全绑定参数（支持传入原生 JSON 数组 [1, \"a\"]、JSON 数组文本或单个标量参数，省略表示无参数，可链式调用）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: local_type(2),
        symbol: "esql_fnQueryBuilderWhere",
        args: [
            edk::edk_arg!("条件表达式", SDT_TEXT, ArgState::NONE, "WHERE 条件片段（如 \"status = ?\" 或 \"deleted_at IS NULL\"）"),
            edk::edk_arg!("参数JSON", SDT_ALL, ArgState::OPTIONAL, "可选：原生 JSON 数组、JSON 数组文本或单个标量参数"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let qb = args
            .first()
            .map(ensure_qb)
            .unwrap_or_else(|| std::sync::Arc::new(crate::query_builder::SqlQueryBuilderInner::new()));
        qb.add_where(&read_text(args, 1), read_dynamic_arg(args, 2));
        return_self_chain(ret, qb);
    }
}

pub mod where_opt {
    use edk::abi::*;
    use super::{ensure_qb, return_self_chain};
    use crate::runtime::{read_dynamic_arg, read_text};

    edk::edk_raw_cmd! {
        name: "可选条件",
        eg: "WhereOpt",
        explain: "仅当参数值为非空文本或非零标量时才追加 AND (<条件表达式>) 并绑定该参数；若为空文本 \"\"、0、假或省略则自动跳过（专为多条件筛选列表设计，可链式调用）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: local_type(2),
        symbol: "esql_fnQueryBuilderWhereOpt",
        args: [
            edk::edk_arg!("条件表达式", SDT_TEXT, ArgState::NONE, "WHERE 条件片段（如 \"dept_id = ?\"）"),
            edk::edk_arg!("参数值", SDT_ALL, ArgState::OPTIONAL, "任意标量/文本/JSON 参数值；空文本、0、假或省略将跳过该条件"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let qb = args
            .first()
            .map(ensure_qb)
            .unwrap_or_else(|| std::sync::Arc::new(crate::query_builder::SqlQueryBuilderInner::new()));
        qb.add_where_optional(&read_text(args, 1), read_dynamic_arg(args, 2));
        return_self_chain(ret, qb);
    }
}

pub mod where_like {
    use edk::abi::*;
    use super::{ensure_qb, return_self_chain};
    use crate::runtime::read_text;

    edk::edk_raw_cmd! {
        name: "模糊条件",
        eg: "WhereLike",
        explain: "当关键词非空时追加安全的 col LIKE ? 条件，并将 \"%关键词%\" 作为绑定参数加入（关键词为空自动跳过，防 SQL 注入，可链式调用）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: local_type(2),
        symbol: "esql_fnQueryBuilderWhereLike",
        args: [
            edk::edk_arg!("列名", SDT_TEXT, ArgState::NONE, "欲模糊匹配的列名（校验安全标识符）"),
            edk::edk_arg!("关键词", SDT_TEXT, ArgState::OPTIONAL, "模糊搜索关键词，为空或省略时跳过该条件"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let qb = args
            .first()
            .map(ensure_qb)
            .unwrap_or_else(|| std::sync::Arc::new(crate::query_builder::SqlQueryBuilderInner::new()));
        qb.add_where_like(&read_text(args, 1), &read_text(args, 2));
        return_self_chain(ret, qb);
    }
}

pub mod where_range {
    use edk::abi::*;
    use super::{ensure_qb, return_self_chain};
    use crate::runtime::{read_dynamic_arg, read_text};

    edk::edk_raw_cmd! {
        name: "范围条件",
        eg: "WhereRange",
        explain: "按传入的最小值与/或最大值自动追加 col >= ? 与/或 col <= ? 参数化条件（省略或空文本表示该侧不限，数值 0 视为有效边界，可链式调用）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: local_type(2),
        symbol: "esql_fnQueryBuilderWhereRange",
        args: [
            edk::edk_arg!("列名", SDT_TEXT, ArgState::NONE, "目标列名（校验安全标识符）"),
            edk::edk_arg!("最小值", SDT_ALL, ArgState::OPTIONAL, "可选下界值（省略或空文本跳过 >= 条件）"),
            edk::edk_arg!("最大值", SDT_ALL, ArgState::OPTIONAL, "可选上界值（省略或空文本跳过 <= 条件）"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let qb = args
            .first()
            .map(ensure_qb)
            .unwrap_or_else(|| std::sync::Arc::new(crate::query_builder::SqlQueryBuilderInner::new()));
        qb.add_where_range(
            &read_text(args, 1),
            read_dynamic_arg(args, 2),
            read_dynamic_arg(args, 3),
        );
        return_self_chain(ret, qb);
    }
}

pub mod order_by {
    use edk::abi::*;
    use super::{ensure_qb, return_self_chain};
    use crate::runtime::read_text;

    edk::edk_raw_cmd! {
        name: "排序",
        eg: "OrderBy",
        explain: "追加经过严格白名单校验的 ORDER BY 排序表达式（如 \"created_at DESC, id ASC\"，留空清空排序，防 ORDER BY 注入，可链式调用）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: local_type(2),
        symbol: "esql_fnQueryBuilderOrderBy",
        args: [
            edk::edk_arg!("排序表达式", SDT_TEXT, ArgState::NONE, "逗号分隔的 \"列名 [ASC|DESC]\" 表达式"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let qb = args
            .first()
            .map(ensure_qb)
            .unwrap_or_else(|| std::sync::Arc::new(crate::query_builder::SqlQueryBuilderInner::new()));
        qb.add_order_by(&read_text(args, 1));
        return_self_chain(ret, qb);
    }
}

pub mod paginate {
    use edk::abi::*;
    use super::{ensure_qb, return_self_chain};
    use crate::runtime::read_i64;

    edk::edk_raw_cmd! {
        name: "分页",
        eg: "Paginate",
        explain: "设置 1 基页码与每页条数，自动换算 LIMIT / OFFSET（每页条数 <= 0 取消分页，可链式调用）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: local_type(2),
        symbol: "esql_fnQueryBuilderPaginate",
        args: [
            edk::edk_arg!("页码", SDT_INT, ArgState::NONE, "1 基页码（小于 1 自动按 1 处理）"),
            edk::edk_arg!("每页条数", SDT_INT, ArgState::NONE, "每页返回记录数（<= 0 清除分页）"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let qb = args
            .first()
            .map(ensure_qb)
            .unwrap_or_else(|| std::sync::Arc::new(crate::query_builder::SqlQueryBuilderInner::new()));
        qb.set_paginate(read_i64(args, 1, 1), read_i64(args, 2, 0));
        return_self_chain(ret, qb);
    }
}

pub mod reset {
    use edk::abi::*;
    use super::{ensure_qb, return_self_chain};

    edk::edk_raw_cmd! {
        name: "重置",
        eg: "Reset",
        explain: "清空查询构造器中的表名、选择列、所有条件、绑定参数、排序与分页状态，便于复用（可链式调用）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: local_type(2),
        symbol: "esql_fnQueryBuilderReset",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let qb = args
            .first()
            .map(ensure_qb)
            .unwrap_or_else(|| std::sync::Arc::new(crate::query_builder::SqlQueryBuilderInner::new()));
        qb.reset();
        return_self_chain(ret, qb);
    }
}

// ============================================================================
// SQL 与参数输出方法 (Slots 53..=55)
// ============================================================================

pub mod build_sql {
    use edk::abi::*;
    use super::ensure_qb;
    use crate::runtime::{read_text_opt, write_text};

    edk::edk_raw_cmd! {
        name: "生成SQL",
        eg: "BuildSql",
        explain: "生成完整参数化 SELECT ... FROM ... WHERE ... ORDER BY ... LIMIT ... OFFSET ... SQL 文本；方言传入 \"postgres\" 时自动将占位符转写为 $1, $2，传入 \"mysql\" 使用反引号转义标识符。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "esql_fnQueryBuilderBuildSql",
        args: [
            edk::edk_arg!("方言", SDT_TEXT, ArgState::OPTIONAL, "可选：\"sqlite\" / \"mysql\" / \"postgres\"，省略默认 \"sqlite\""),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let sql = args
            .first()
            .map(|s| ensure_qb(s).build_sql(read_text_opt(args, 1).as_deref()))
            .unwrap_or_default();
        write_text(ret, &sql);
    }
}

pub mod build_count_sql {
    use edk::abi::*;
    use super::ensure_qb;
    use crate::runtime::{read_text_opt, write_text};

    edk::edk_raw_cmd! {
        name: "生成计数SQL",
        eg: "BuildCountSql",
        explain: "生成与当前 WHERE 条件一致的 SELECT COUNT(*) FROM ... WHERE ... SQL 文本（自动剔除 ORDER BY / LIMIT / OFFSET，方言为 \"postgres\" 时自动转写 $1, $2）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "esql_fnQueryBuilderBuildCountSql",
        args: [
            edk::edk_arg!("方言", SDT_TEXT, ArgState::OPTIONAL, "可选：\"sqlite\" / \"mysql\" / \"postgres\"，省略默认 \"sqlite\""),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let sql = args
            .first()
            .map(|s| ensure_qb(s).build_count_sql(read_text_opt(args, 1).as_deref()))
            .unwrap_or_default();
        write_text(ret, &sql);
    }
}

pub mod get_params_json {
    use edk::abi::*;
    use super::ensure_qb;
    use crate::runtime::write_json_from_str;

    edk::edk_raw_cmd! {
        name: "取参数JSON",
        eg: "GetParamsJson",
        explain: "以原生 JSON 数组返回当前构造器收集的全部绑定参数，可直接传入 数据库连接池.查询JSON / 异步查询JSON / 查询标量整数。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: JSON_DATA_TYPE,
        symbol: "esql_fnQueryBuilderGetParamsJson",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let json = args
            .first()
            .map(|s| ensure_qb(s).params_json())
            .unwrap_or_else(|| "[]".to_string());
        write_json_from_str(ret, &json);
    }
}
