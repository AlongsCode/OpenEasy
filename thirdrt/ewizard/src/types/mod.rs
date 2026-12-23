//! 支持库自定义数据类型表（按原库 0..N-1 顺序注册）。

pub mod app_item_type;
pub mod app_item_property;
pub mod app_item_data_type;

#[allow(dead_code)]
pub static TYPES: [edk::abi::LibDataTypeInfo; 3] = [
    app_item_type::TYPE_INFO,
    app_item_property::TYPE_INFO,
    app_item_data_type::TYPE_INFO,
];
