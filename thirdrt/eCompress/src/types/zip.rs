//! 数据类型 0「ZIP压缩」 (ZIP)

use edk::abi::*;

static CMDS_INDEX: [i32; 4] = [0, 1, 2, 3];

static EVENTS: [EventInfo2; 2] = [
    edk::edk_event2!("压缩进度", "本事件用作提供当前压缩的进度值，如果想获取文字信息请调用“取进度提示”命令。用户事件处理子程序如果返回“假”，则中止压缩工作，返回“真”或不返回值继续压缩", EventState(EventState::RETURN_BOOL.raw() | EventState::VERSION2.raw()), [
        edk::edk_event_arg2!("已完成百分比", "当前已完成压缩工作的百分比", EventArgState::NONE, SDT_INT),
    ], SDT_BOOL),
    edk::edk_event2!("解压缩进度", "本事件用作提供当前解压缩的进度值，如果想获取文字信息请调用“取进度提示”命令。用户事件处理子程序如果返回“假”，则中止解压缩工作，返回“真”或不返回值继续解压缩", EventState(EventState::RETURN_BOOL.raw() | EventState::VERSION2.raw()), [
        edk::edk_event_arg2!("已完成百分比", "当前已完成解压缩工作的百分比", EventArgState::NONE, SDT_INT),
    ], SDT_BOOL),
];

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("ZIP压缩"),
    eg_name: edk::cstr!("ZIP"),
    explain: edk::cstr!("本数据类型支持ZIP格式的文件压缩/解压缩"),
    cmd_count: 4,
    cmds_index: CMDS_INDEX.as_ptr(),
    state: DataTypeState(
        DataTypeState::WINDOW_UNIT.raw()
            | DataTypeState::FUNCTION_PROVIDER.raw()
            | DataTypeState::OS_WIN.raw(),
    ),
    unit_bmp_id: 104,
    event_count: 2,
    event_begin: EVENTS.as_ptr(),
    property_count: 0,
    property_begin: core::ptr::null(),
    #[cfg(windows)]
    get_interface: Some(crate::component::get_interface),
    #[cfg(not(windows))]
    get_interface: None,
    element_count: 0,
    element_begin: core::ptr::null(),
};
