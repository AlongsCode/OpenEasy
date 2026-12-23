//! 支持库自定义数据类型表（按原库 0..N-1 顺序注册）。

pub mod mailslot_client;
pub mod mailslot_server;
pub mod map_file;

#[allow(dead_code)]
pub static TYPES: [edk::abi::LibDataTypeInfo; 3] = [
    mailslot_server::TYPE_INFO,
    mailslot_client::TYPE_INFO,
    map_file::TYPE_INFO,
];
