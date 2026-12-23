//! 数据类型 2「FTP辅助对象」 (FtpAssistant)

use edk::abi::*;

static CMDS_INDEX: [i32; 12] = [54, 55, 56, 57, 58, 59, 60, 61, 62, 63, 64, 65];

static ELEMENTS: [LibDataTypeElement; 1] = [
    edk::edk_struct_field!("文件句柄", "DownFileHandle", SDT_INT, "上传文件句柄", ElementState::HIDDEN, 0),
];

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("FTP辅助对象"),
    eg_name: edk::cstr!("FtpAssistant"),
    explain: core::ptr::null(),
    cmd_count: 12,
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
