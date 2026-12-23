//! 数据类型 4「ICMP报头」 (ICMPHeader)

use edk::abi::*;

static ELEMENTS: [LibDataTypeElement; 5] = [
    edk::edk_struct_field!("ICMP类型", "type", SDT_BYTE, "0->回送应答  8->回送请求", ElementState::HAS_DEFAULT_VALUE, 8),
    edk::edk_struct_field!("子类型码", "code", SDT_BYTE, "保存与特定ICMP 报文类型相关的细节信息"),
    edk::edk_struct_field!("ICMP校验和", "checksum", SDT_SHORT, ""),
    edk::edk_struct_field!("序号", "seq", SDT_SHORT, ""),
    edk::edk_struct_field!("标识符", "id", SDT_SHORT, "", ElementState::HAS_DEFAULT_VALUE, 1),
];

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("ICMP报头"),
    eg_name: edk::cstr!("ICMPHeader"),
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
    element_count: 5,
    element_begin: ELEMENTS.as_ptr(),
};
