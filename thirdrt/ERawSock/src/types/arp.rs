//! 数据类型 1「ARP协议」 (ARP)

use edk::abi::*;

static CMDS_INDEX: [i32; 10] = [10, 11, 12, 13, 14, 15, 16, 17, 18, 19];

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("ARP协议"),
    eg_name: edk::cstr!("ARP"),
    explain: edk::cstr!("为了正常使用ARP协议的命令，请先安装WinPcap 3.1驱动。"),
    cmd_count: 10,
    cmds_index: CMDS_INDEX.as_ptr(),
    state: DataTypeState(DataTypeState::OS_WIN.raw() | DataTypeState::OS_LINUX.raw()),
    unit_bmp_id: 0,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 0,
    property_begin: core::ptr::null(),
    get_interface: None,
    element_count: 0,
    element_begin: core::ptr::null(),
};
