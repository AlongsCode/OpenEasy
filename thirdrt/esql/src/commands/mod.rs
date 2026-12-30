//! 命令注册表（槽位 0..=55，共 56 条命令，与 `commands.tsv` 逐槽一一对应）。

#[macro_export]
macro_rules! define_arc_lifecycle {
    (
        ty: $inner:ty,
        init: $init:expr,
        ctor: ($c_name:literal, $c_eg:literal, $c_exp:literal, $c_sym:literal),
        dtor: ($d_name:literal, $d_eg:literal, $d_exp:literal, $d_sym:literal),
        copy: ($k_name:literal, $k_eg:literal, $k_exp:literal, $k_sym:literal, [$($k_args:tt)*]) $(,)?
    ) => {
        pub mod ctor {
            use std::sync::Arc;
            use edk::abi::*;
            use $crate::runtime::set_arc_slot;
            edk::edk_raw_cmd! {
                name: $c_name, eg: $c_eg, explain: $c_exp, category: -1,
                state: CommandState(CommandState::OBJECT_CONSTRUCT.raw() | CommandState::HIDDEN.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
                ret: SDT_NULL, symbol: $c_sym, args: [], fn: implement,
            }
            fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
                if let Some(s) = args.first() {
                    unsafe { set_arc_slot(s, Arc::new($init)) };
                }
            }
        }
        pub mod dtor {
            use edk::abi::*;
            use $crate::runtime::drop_arc_slot;
            edk::edk_raw_cmd! {
                name: $d_name, eg: $d_eg, explain: $d_exp, category: -1,
                state: CommandState(CommandState::OBJECT_FREE.raw() | CommandState::HIDDEN.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
                ret: SDT_NULL, symbol: $d_sym, args: [], fn: implement,
            }
            fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
                if let Some(s) = args.first() {
                    unsafe { drop_arc_slot::<$inner>(s) };
                }
            }
        }
        pub mod copy {
            use edk::abi::*;
            use $crate::runtime::copy_arc_slot;
            edk::edk_raw_cmd! {
                name: $k_name, eg: $k_eg, explain: $k_exp, category: -1,
                state: CommandState(CommandState::OBJECT_COPY.raw() | CommandState::HIDDEN.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
                ret: SDT_NULL, symbol: $k_sym, args: [$($k_args)*], fn: implement,
            }
            fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
                if args.len() >= 2 {
                    unsafe { copy_arc_slot::<$inner>(&args[0], &args[1]) };
                }
            }
        }
    };
}

pub mod entity_reg;
pub mod pool;
pub mod query_builder;
pub mod tx;

pub const COMMANDS: [edk::CmdEntry; 56] = [
    // ---- 数据类型 0: 数据库连接池 (槽位 0..=25) ----
    pool::ctor::CMD,
    pool::dtor::CMD,
    pool::copy::CMD,
    pool::connect::CMD,
    pool::async_connect::CMD,
    pool::close::CMD,
    pool::is_connected::CMD,
    pool::get_driver::CMD,
    pool::ping::CMD,
    pool::get_last_error::CMD,
    pool::execute::CMD,
    pool::async_execute::CMD,
    pool::get_last_insert_id::CMD,
    pool::query_json::CMD,
    pool::async_query_json::CMD,
    pool::query_one_json::CMD,
    pool::async_query_one_json::CMD,
    pool::query_scalar_text::CMD,
    pool::query_scalar_int::CMD,
    pool::query_struct::CMD,
    pool::query_struct_array::CMD,
    pool::insert_struct::CMD,
    pool::update_struct::CMD,
    pool::auto_migrate::CMD,
    pool::create_table_struct::CMD,
    pool::begin_tx::CMD,
    // ---- 数据类型 1: 数据库事务 (槽位 26..=33) ----
    tx::ctor::CMD,
    tx::dtor::CMD,
    tx::copy::CMD,
    tx::execute::CMD,
    tx::query_json::CMD,
    tx::commit::CMD,
    tx::rollback::CMD,
    tx::get_last_error::CMD,
    // ---- 启动期扩展属性钩子槽位 (槽位 34，严禁重排) ----
    entity_reg::CMD,
    // ---- v1.1 追加：数据库连接池 版本化迁移 & 慢 SQL 监控 (槽位 35..=40) ----
    pool::run_migrations::CMD,
    pool::async_run_migrations::CMD,
    pool::get_applied_migrations::CMD,
    pool::set_slow_sql_threshold::CMD,
    pool::get_slow_sql_logs::CMD,
    pool::clear_slow_sql_logs::CMD,
    // ---- v1.1 追加：数据类型 2: SQL查询构造器 (槽位 41..=55) ----
    query_builder::ctor::CMD,
    query_builder::dtor::CMD,
    query_builder::copy::CMD,
    query_builder::table::CMD,
    query_builder::select::CMD,
    query_builder::where_cond::CMD,
    query_builder::where_opt::CMD,
    query_builder::where_like::CMD,
    query_builder::where_range::CMD,
    query_builder::order_by::CMD,
    query_builder::paginate::CMD,
    query_builder::reset::CMD,
    query_builder::build_sql::CMD,
    query_builder::build_count_sql::CMD,
    query_builder::get_params_json::CMD,
];
