//! 支持库自定义数据类型表（按原库 0..N-1 顺序注册）。

pub mod excel_app;
pub mod excel_workbooks;
pub mod excel_charts;

#[allow(dead_code)]
pub static TYPES: [edk::abi::LibDataTypeInfo; 3] = [
    excel_app::TYPE_INFO,
    excel_workbooks::TYPE_INFO,
    excel_charts::TYPE_INFO,
];
