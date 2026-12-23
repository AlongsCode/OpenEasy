//! 支持库自定义数据类型表（按原库 0..N-1 顺序注册）。

pub mod attachment_info;
pub mod cmd_type;
pub mod mail_info;

#[allow(dead_code)]
pub static TYPES: [edk::abi::LibDataTypeInfo; 3] = [
    mail_info::TYPE_INFO,
    attachment_info::TYPE_INFO,
    cmd_type::TYPE_INFO,
];
