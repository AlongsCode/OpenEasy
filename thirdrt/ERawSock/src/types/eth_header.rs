//! 数据类型 5「以太网头」 (ETHHeader)

use edk::abi::*;

static ELEMENTS: [LibDataTypeElement; 3] = [
    edk::edk_struct_field!("以太网目的地址", "eh_dst", SDT_TEXT, "当目的地址为ffffffffffff时的地址是广播地址，即所有的以太网接口都要接收广播数据帧。"),
    edk::edk_struct_field!("以太网源地址", "eh_src", SDT_TEXT, ""),
    edk::edk_struct_field!("帧类型", "eh_type", SDT_SHORT, "帧类型表示后面数据的类型，对于ARP请求和应答来说，该字段的值是0x0806。", ElementState::HAS_DEFAULT_VALUE, 2054),
];

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("以太网头"),
    eg_name: edk::cstr!("ETHHeader"),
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
    element_count: 3,
    element_begin: ELEMENTS.as_ptr(),
};
