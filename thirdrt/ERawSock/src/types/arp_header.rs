//! 数据类型 6「ARP头」 (ARPHeader)

use edk::abi::*;

static ELEMENTS: [LibDataTypeElement; 9] = [
    edk::edk_struct_field!("硬件类型", "hw_type", SDT_SHORT, "表示硬件地址类型，以太网地址的值为1。", ElementState::HAS_DEFAULT_VALUE, 1),
    edk::edk_struct_field!("协议类型", "prot_type", SDT_SHORT, "表示要映射的协议地址类型，它的值为0x0800表示IP地址。", ElementState::HAS_DEFAULT_VALUE, 2048),
    edk::edk_struct_field!("硬件地址长度", "hw_addr_size", SDT_BYTE, "以太网为6字节的硬件地址。", ElementState::HAS_DEFAULT_VALUE, 6),
    edk::edk_struct_field!("协议地址长度", "prot_addr_size", SDT_BYTE, "IP协议为4字节。", ElementState::HAS_DEFAULT_VALUE, 4),
    edk::edk_struct_field!("操作类型", "opt", SDT_SHORT, "1表示ARP请求，2表示ARP应答", ElementState::HAS_DEFAULT_VALUE, 1),
    edk::edk_struct_field!("发送端以太网地址", "src_hw_addr", SDT_TEXT, ""),
    edk::edk_struct_field!("发送端IP地址", "src_ip_addr", SDT_TEXT, ""),
    edk::edk_struct_field!("目的以太网地址", "des_hw_addr", SDT_TEXT, ""),
    edk::edk_struct_field!("目的IP地址", "des_ip_addr", SDT_TEXT, ""),
];

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("ARP头"),
    eg_name: edk::cstr!("ARPHeader"),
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
    element_count: 9,
    element_begin: ELEMENTS.as_ptr(),
};
