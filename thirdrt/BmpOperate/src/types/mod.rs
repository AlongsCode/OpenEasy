//! 支持库自定义数据类型表（按原库 0..N-1 顺序注册）。

pub mod dib;

#[allow(dead_code)]
pub static TYPES: [edk::abi::LibDataTypeInfo; 1] = [
    dib::TYPE_INFO,
];
