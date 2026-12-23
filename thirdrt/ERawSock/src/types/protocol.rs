//! 数据类型 7「协议类型常量」 (protocol)

use edk::abi::*;

static ELEMENTS: [LibDataTypeElement; 10] = [
    edk::edk_enum_item!("IP协议", "IPPROTO_IP", 0, ""),
    edk::edk_enum_item!("ICMP协议", "IPPROTO_ICMP", 1, ""),
    edk::edk_enum_item!("IGMP协议", "IPPROTO_IGMP", 2, ""),
    edk::edk_enum_item!("GGP协议", "IPPROTO_GGP", 3, ""),
    edk::edk_enum_item!("TCP协议", "IPPROTO_TCP", 6, ""),
    edk::edk_enum_item!("PUP协议", "IPPROTO_PUP", 12, ""),
    edk::edk_enum_item!("UDP协议", "IPPROTO_UDP", 17, ""),
    edk::edk_enum_item!("IDP协议", "IPPROTO_IDP", 22, ""),
    edk::edk_enum_item!("ND协议", "IPPROTO_ND", 77, ""),
    edk::edk_enum_item!("RAW协议", "IPPROTO_RAW", 255, ""),
];

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("协议类型常量"),
    eg_name: edk::cstr!("protocol"),
    explain: edk::cstr!("本对象枚举了所有用于指定套接字时候的协议。"),
    cmd_count: 0,
    cmds_index: core::ptr::null(),
    state: DataTypeState(DataTypeState::ENUM.raw() | DataTypeState::OS_WIN.raw() | DataTypeState::OS_LINUX.raw()),
    unit_bmp_id: 0,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 0,
    property_begin: core::ptr::null(),
    get_interface: None,
    element_count: 10,
    element_begin: ELEMENTS.as_ptr(),
};
