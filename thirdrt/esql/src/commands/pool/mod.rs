//! `数据库连接池` (`SqlPool`) 类方法（槽位 0..=25 及追加槽位 35..=40，共 32 个命令）。

mod admin;
mod conn;
mod orm;
mod query;

pub use admin::*;
pub use conn::*;
pub use orm::*;
pub use query::*;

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
