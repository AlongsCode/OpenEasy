//! 支持库自定义数据类型表（按原库 0..N-1 顺序注册）。

pub mod security_server;
pub mod security_client;

#[allow(dead_code)]
pub static TYPES: [edk::abi::LibDataTypeInfo; 2] = [
    security_server::TYPE_INFO,
    security_client::TYPE_INFO,
];
