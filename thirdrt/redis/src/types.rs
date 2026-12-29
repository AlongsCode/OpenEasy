//! Redis 支持库数据类型定义（类型 0：`Redis客户端`，单隐藏 `SDT_INT_PTR` 成员持有 `Arc<RedisClientInner>`）。

use edk::abi::*;

static REDIS_CLIENT_CMDS: [i32; 54] = [
    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25,
    26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49,
    50, 51, 52, 53,
];

static HANDLE_ELEMENT: [LibDataTypeElement; 1] = [edk::edk_struct_field!(
    "内部句柄指针",
    "InternalPtr",
    SDT_INT_PTR,
    "内部异步 Redis 连接池 Arc 智能指针（32/64位自动对齐）",
    ElementState(ElementState::HAS_DEFAULT_VALUE.raw() | ElementState::HIDDEN.raw()),
    0
)];

const OS_BOTH: DataTypeState =
    DataTypeState(DataTypeState::OS_WIN.raw() | DataTypeState::OS_LINUX.raw());

pub static TYPES: [LibDataTypeInfo; 1] = [LibDataTypeInfo {
    name: edk::cstr!("Redis客户端"),
    eg_name: edk::cstr!("RedisClient"),
    explain: edk::cstr!(
        "跨平台高性能异步 Redis 客户端：纯 Rust RESP2/RESP3 协议引擎、TLS (rediss://)、自动重连连接池、String/Hash/List/Set/ZSet、原子分布式锁、单 RTT Pipeline、零样板结构体直存（@Redis前缀）以及 @订阅频道 启动期免注册自动订阅。"
    ),
    cmd_count: REDIS_CLIENT_CMDS.len() as i32,
    cmds_index: REDIS_CLIENT_CMDS.as_ptr(),
    state: OS_BOTH,
    unit_bmp_id: 0,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 0,
    property_begin: core::ptr::null(),
    get_interface: None,
    element_count: 1,
    element_begin: HANDLE_ELEMENT.as_ptr(),
}];
