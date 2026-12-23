//! 数据类型 1「邮槽客户机」 (MailslotClient)

use edk::abi::*;

static CMDS_INDEX: [i32; 5] = [12, 13, 14, 15, 16];

static ELEMENTS: [LibDataTypeElement; 1] = [edk::edk_struct_field!(
    "邮槽客户机句柄",
    "MailslotClient",
    SDT_INT,
    "无",
    ElementState::HIDDEN,
    0
)];

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("邮槽客户机"),
    eg_name: edk::cstr!("MailslotClient"),
    explain: edk::cstr!("向服务器单向发送数据报。Linux 支持本机，Windows 远程投递取决于系统设置。"),
    cmd_count: 5,
    cmds_index: CMDS_INDEX.as_ptr(),
    state: DataTypeState(DataTypeState::OS_WIN.raw() | DataTypeState::OS_LINUX.raw()),
    unit_bmp_id: 0,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 0,
    property_begin: core::ptr::null(),
    get_interface: None,
    element_count: 1,
    element_begin: ELEMENTS.as_ptr(),
};
