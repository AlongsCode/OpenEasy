//! 支持库自定义数据类型表（按原库 0..N-1 顺序注册）。

pub mod erpc_server;
pub mod erpc_client;
pub mod erpc_context;

#[allow(dead_code)]
pub static TYPES: [edk::abi::LibDataTypeInfo; 3] = [
    erpc_server::TYPE_INFO,
    erpc_client::TYPE_INFO,
    erpc_context::TYPE_INFO,
];
