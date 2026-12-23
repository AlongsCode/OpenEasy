//! 数据类型 8「ARP常量」 (ArpConst)

use edk::abi::*;

static ELEMENTS: [LibDataTypeElement; 6] = [
    edk::edk_enum_item!("IP协议", "IP_PROTO_TYPE", 2048, ""),
    edk::edk_enum_item!("ARP协议", "ARP_FRAME_TYPE", 2054, ""),
    edk::edk_enum_item!("ARP请求", "ARP_REQUEST", 1, ""),
    edk::edk_enum_item!("ARP应答", "ARP_REPLY", 2, ""),
    edk::edk_enum_item!("直接模式", "NDIS_PACKET_TYPE_DIRECTED", 1, ""),
    edk::edk_enum_item!("混杂模式", "NDIS_PACKET_TYPE_PROMISCUOUS", 2, ""),
];

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("ARP常量"),
    eg_name: edk::cstr!("ArpConst"),
    explain: edk::cstr!("本对象枚举了所有用于ARP操作的常量。"),
    cmd_count: 0,
    cmds_index: core::ptr::null(),
    state: DataTypeState(DataTypeState::ENUM.raw() | DataTypeState::OS_WIN.raw() | DataTypeState::OS_LINUX.raw()),
    unit_bmp_id: 0,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 0,
    property_begin: core::ptr::null(),
    get_interface: None,
    element_count: 6,
    element_begin: ELEMENTS.as_ptr(),
};
