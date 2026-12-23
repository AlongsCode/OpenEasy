//! 数据类型 2「命令类型」 (CmdType)

use edk::abi::*;

static ELEMENTS: [LibDataTypeElement; 11] = [
    edk::edk_enum_item!("等待接收数据", "", 0, ""),
    edk::edk_enum_item!("验证用户名", "", 1, ""),
    edk::edk_enum_item!("验证口令", "", 2, ""),
    edk::edk_enum_item!("接收邮件", "", 3, ""),
    edk::edk_enum_item!("获取邮件信息", "", 4, ""),
    edk::edk_enum_item!("获取邮件大小", "", 5, ""),
    edk::edk_enum_item!("删除邮件", "", 6, ""),
    edk::edk_enum_item!("重置邮件", "", 7, ""),
    edk::edk_enum_item!("获取邮件序号", "", 8, ""),
    edk::edk_enum_item!("接收邮件前几行", "", 9, ""),
    edk::edk_enum_item!("其它", "", 10, ""),
];

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("命令类型"),
    eg_name: edk::cstr!("CmdType"),
    explain: edk::cstr!("本数据类型包括了接收邮件命令的常量"),
    cmd_count: 0,
    cmds_index: core::ptr::null(),
    state: DataTypeState(
        DataTypeState::ENUM.raw() | DataTypeState::OS_WIN.raw() | DataTypeState::OS_LINUX.raw(),
    ),
    unit_bmp_id: 0,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 0,
    property_begin: core::ptr::null(),
    get_interface: None,
    element_count: 11,
    element_begin: ELEMENTS.as_ptr(),
};
