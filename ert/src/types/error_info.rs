//! 数据类型 52「错误信息」 (ErrorInfo, 0x0001_0035)
//! 配合 `.属性 可错误, 真`、`返回错误` 与 `.尝试 / .出错 (错误) / .尝试结束` 使用。
//! 内存布局与 `easycl` 生成的 `%easy_record_00010035 = type <{ i32, ptr, ptr, ptr }>` 严格一致：
//!   offset 0:     代码 (SDT_INT, i32)
//!   offset 4:     信息 (SDT_TEXT, ptr, krnl_MMalloc 托管)
//!   offset 8/12:  来源 (SDT_TEXT, ptr, krnl_MMalloc 托管)
//!   offset 12/20: 调用栈 (SDT_TEXT, ptr, krnl_MMalloc 托管)

use edk::abi::*;

static ELEMENTS: [LibDataTypeElement; 4] = [
    edk::edk_struct_field!(
        "代码",
        "code",
        SDT_INT,
        "错误代码（0 表示无错误，非 0 表示错误码，例如 400、404、500 或 -1）。"
    ),
    edk::edk_struct_field!(
        "信息",
        "message",
        SDT_TEXT,
        "错误描述文本。"
    ),
    edk::edk_struct_field!(
        "来源",
        "source",
        SDT_TEXT,
        "最初触发该错误的子程序或操作来源名称。"
    ),
    edk::edk_struct_field!(
        "调用栈",
        "call_stack",
        SDT_TEXT,
        "可恢复错误传播的完整逻辑调用栈（外层 -> 内层），未出错时不产生额外开销，支持跨 @异步 协程、.并发 与 ERPC 追踪。"
    ),
];

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(52);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("错误信息"),
    eg_name: edk::cstr!("ErrorInfo"),
    explain: edk::cstr!("可错误子程序与 .尝试/.出错 块捕获的结构化错误信息，包含代码、信息、来源与逻辑调用栈。"),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(
        DataTypeState::OS_WIN.raw()
            | DataTypeState::OS_LINUX.raw()
            | DataTypeState::OS_UNIX.raw(),
    ),
    unit_bmp_id: 0,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 0,
    property_begin: core::ptr::null(),
    get_interface: None,
    element_count: ELEMENTS.len() as i32,
    element_begin: ELEMENTS.as_ptr(),
};
