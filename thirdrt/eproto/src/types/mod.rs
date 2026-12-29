//! 支持库自定义数据类型表。

pub mod pb_message;

pub static TYPES: [edk::abi::LibDataTypeInfo; 1] = [pb_message::TYPE_INFO];
