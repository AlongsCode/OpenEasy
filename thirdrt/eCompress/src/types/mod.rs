//! 支持库自定义数据类型表（按原库 0..N-1 顺序注册）。

pub mod zip;
pub mod zip_archive;

#[allow(dead_code)]
pub static TYPES: [edk::abi::LibDataTypeInfo; 2] = [zip::TYPE_INFO, zip_archive::TYPE_INFO];
