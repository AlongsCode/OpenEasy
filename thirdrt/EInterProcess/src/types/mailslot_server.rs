//! 数据类型 0「邮槽服务器」 (MailslotServer)

use edk::abi::*;

static CMDS_INDEX: [i32; 5] = [7, 8, 9, 10, 11];

static ELEMENTS: [LibDataTypeElement; 1] = [edk::edk_struct_field!(
    "邮槽服务器句柄",
    "MailslotServer",
    SDT_INT,
    "无",
    ElementState::HIDDEN,
    0
)];

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("邮槽服务器"),
    eg_name: edk::cstr!("MailslotServer"),
    explain: edk::cstr!("该数据类型提供对邮槽服务器的创建，读写操作的支持"),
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
