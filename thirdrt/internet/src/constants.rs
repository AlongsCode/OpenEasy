//! 互联网扩展支持库（enet）导出常量。

use edk::abi::{ConstType, LibConstInfo};

pub static CONSTANTS: [LibConstInfo; 3] = [
    LibConstInfo {
        name: edk::cstr!("WS事件_客户连接"),
        eg_name: edk::cstr!("WS_EVENT_CONNECT"),
        explain: edk::cstr!("WebSocket 客户完成握手连接事件（值 = 1）"),
        layout: 1,
        const_type: ConstType::NUM,
        text: core::ptr::null(),
        value: 1.0,
    },
    LibConstInfo {
        name: edk::cstr!("WS事件_收到文本"),
        eg_name: edk::cstr!("WS_EVENT_TEXT"),
        explain: edk::cstr!("WebSocket 收到客户端文本帧事件（值 = 2）"),
        layout: 1,
        const_type: ConstType::NUM,
        text: core::ptr::null(),
        value: 2.0,
    },
    LibConstInfo {
        name: edk::cstr!("WS事件_客户断开"),
        eg_name: edk::cstr!("WS_EVENT_DISCONNECT"),
        explain: edk::cstr!("WebSocket 客户端断开连接事件（值 = 3）"),
        layout: 1,
        const_type: ConstType::NUM,
        text: core::ptr::null(),
        value: 3.0,
    },
];
