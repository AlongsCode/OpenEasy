//! `数据库连接池` 零样板结构体与实体映射命令（槽位 19..=24）。

pub mod query_struct {
    use edk::abi::*;
    use edk::reflect::StructArgRef;
    use super::super::ensure_pool;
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
    use super::super::ensure_pool;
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
    use super::super::ensure_pool;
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
    use super::super::ensure_pool;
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
    use super::super::ensure_pool;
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
    use super::super::ensure_pool;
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
