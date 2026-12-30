//! 统一数据库支持库（esql）数据类型定义：
//! - 类型 0 (`local_type(0) = 1`): `数据库连接池` (`SqlPool`)
//! - 类型 1 (`local_type(1) = 2`): `数据库事务` (`SqlTransaction`)
//! - 类型 2 (`local_type(2) = 3`): `SQL查询构造器` (`SqlQueryBuilder`)

use edk::abi::*;

static SQL_POOL_CMDS: [i32; 32] = [
    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25,
    35, 36, 37, 38, 39, 40,
];

static SQL_TX_CMDS: [i32; 8] = [26, 27, 28, 29, 30, 31, 32, 33];

static SQL_QUERY_BUILDER_CMDS: [i32; 15] = [
    41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55,
];

static HANDLE_ELEMENT: [LibDataTypeElement; 1] = [edk::edk_struct_field!(
    "内部句柄指针",
    "InternalPtr",
    SDT_INT_PTR,
    "内部 Tokio / SQLx 智能指针（32/64位自动对齐）",
    ElementState(ElementState::HAS_DEFAULT_VALUE.raw() | ElementState::HIDDEN.raw()),
    0
)];

const OS_BOTH: DataTypeState =
    DataTypeState(DataTypeState::OS_WIN.raw() | DataTypeState::OS_LINUX.raw());

pub static TYPES: [LibDataTypeInfo; 3] = [
    LibDataTypeInfo {
        name: edk::cstr!("数据库连接池"),
        eg_name: edk::cstr!("SqlPool"),
        explain: edk::cstr!("跨平台统一异步关系型数据库连接池（SQLite / MySQL / PostgreSQL）：自动按连接串识别方言，支持参数化防注入查询、@异步/@可错误 协程、事务、零样板结构体与数组映射、@数据表 自动建表、版本化 SQL 目录迁移及慢 SQL 监控。"),
        cmd_count: SQL_POOL_CMDS.len() as i32,
        cmds_index: SQL_POOL_CMDS.as_ptr(),
        state: OS_BOTH,
        unit_bmp_id: 0,
        event_count: 0,
        event_begin: core::ptr::null(),
        property_count: 0,
        property_begin: core::ptr::null(),
        get_interface: None,
        element_count: 1,
        element_begin: HANDLE_ELEMENT.as_ptr(),
    },
    LibDataTypeInfo {
        name: edk::cstr!("数据库事务"),
        eg_name: edk::cstr!("SqlTransaction"),
        explain: edk::cstr!("绑定在单一数据库连接上的 ACID 事务对象，支持参数化执行与 JSON 查询、显式提交/回滚，以及析构时未提交自动回滚保护。"),
        cmd_count: SQL_TX_CMDS.len() as i32,
        cmds_index: SQL_TX_CMDS.as_ptr(),
        state: OS_BOTH,
        unit_bmp_id: 0,
        event_count: 0,
        event_begin: core::ptr::null(),
        property_count: 0,
        property_begin: core::ptr::null(),
        get_interface: None,
        element_count: 1,
        element_begin: HANDLE_ELEMENT.as_ptr(),
    },
    LibDataTypeInfo {
        name: edk::cstr!("SQL查询构造器"),
        eg_name: edk::cstr!("SqlQueryBuilder"),
        explain: edk::cstr!("安全动态参数化 SQL 查询构造器：严格校验表名/列名/排序防注入，支持可选条件、模糊条件、范围条件、分页与多方言（SQLite / MySQL / PostgreSQL $1,$2）输出，可直接配合 数据库连接池.查询JSON / 异步查询JSON 使用。"),
        cmd_count: SQL_QUERY_BUILDER_CMDS.len() as i32,
        cmds_index: SQL_QUERY_BUILDER_CMDS.as_ptr(),
        state: OS_BOTH,
        unit_bmp_id: 0,
        event_count: 0,
        event_begin: core::ptr::null(),
        property_count: 0,
        property_begin: core::ptr::null(),
        get_interface: None,
        element_count: 1,
        element_begin: HANDLE_ELEMENT.as_ptr(),
    },
];
