//! 支持库自定义数据类型表（按原库 0..N-1 顺序注册）。

pub mod word_app;
pub mod word_documents;
pub mod word_shapes;
pub mod units;

#[allow(dead_code)]
pub static TYPES: [edk::abi::LibDataTypeInfo; 4] = [
    word_app::TYPE_INFO,
    word_documents::TYPE_INFO,
    word_shapes::TYPE_INFO,
    units::TYPE_INFO,
];
