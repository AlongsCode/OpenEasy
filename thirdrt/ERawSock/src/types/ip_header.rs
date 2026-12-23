//! 数据类型 2「IP报头」 (IPHeader)

use edk::abi::*;

static ELEMENTS: [LibDataTypeElement; 11] = [
    edk::edk_struct_field!("首部长度及版本号", "h_lenver", SDT_BYTE, "4位首部长度 + 4位IP版本号"),
    edk::edk_struct_field!("服务类型", "tos", SDT_BYTE, ""),
    edk::edk_struct_field!("总长度", "total_len", SDT_SHORT, ""),
    edk::edk_struct_field!("标识", "ident", SDT_SHORT, "", ElementState::HAS_DEFAULT_VALUE, 1),
    edk::edk_struct_field!("标志位", "frag_and_flags", SDT_SHORT, ""),
    edk::edk_struct_field!("生存时间", "ttl", SDT_BYTE, "", ElementState::HAS_DEFAULT_VALUE, 128),
    edk::edk_struct_field!("协议", "proto", SDT_BYTE, "", ElementState::HAS_DEFAULT_VALUE, 6),
    edk::edk_struct_field!("IP首部校验和", "checksum", SDT_SHORT, ""),
    edk::edk_struct_field!("源IP地址", "sourceIP", SDT_TEXT, ""),
    edk::edk_struct_field!("目的IP地址", "destIP", SDT_TEXT, ""),
    edk::edk_struct_field!("选项和填充", "options", SDT_INT, ""),
];

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("IP报头"),
    eg_name: edk::cstr!("IPHeader"),
    explain: core::ptr::null(),
    cmd_count: 0,
    cmds_index: core::ptr::null(),
    state: DataTypeState(DataTypeState::OS_WIN.raw() | DataTypeState::OS_LINUX.raw()),
    unit_bmp_id: 0,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 0,
    property_begin: core::ptr::null(),
    get_interface: None,
    element_count: 11,
    element_begin: ELEMENTS.as_ptr(),
};
