//! 支持库常量表（按原库 0..N-1 顺序保留全部元数据）。

use edk::abi::LibConstInfo;

#[allow(dead_code)]
pub static CONSTANTS: [LibConstInfo; 4] = [
    edk::edk_const_num!("无风格", "", 0.0, ""),
    edk::edk_const_num!("蓝色风格", "", 1.0, ""),
    edk::edk_const_num!("绿色风格", "", 2.0, ""),
    edk::edk_const_num!("银色风格", "", 3.0, ""),
];
