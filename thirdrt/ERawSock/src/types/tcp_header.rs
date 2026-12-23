//! 数据类型 3「TCP报头」 (TCPHeader)

use edk::abi::*;

static ELEMENTS: [LibDataTypeElement; 10] = [
    edk::edk_struct_field!("源端口", "th_sport", SDT_SHORT, ""),
    edk::edk_struct_field!("目的端口", "th_dport", SDT_SHORT, ""),
    edk::edk_struct_field!("序列号", "th_seq", SDT_INT, ""),
    edk::edk_struct_field!("确认号", "th_ack", SDT_INT, ""),
    edk::edk_struct_field!("首部长度及保留字", "th_lenres", SDT_BYTE, ""),
    edk::edk_struct_field!("标志位", "th_flag", SDT_BYTE, "实现不同的标志位探测，2是SYN，1是FIN，16是ACK探测 等等"),
    edk::edk_struct_field!("窗口大小", "th_win", SDT_SHORT, ""),
    edk::edk_struct_field!("校验和", "th_sum", SDT_SHORT, ""),
    edk::edk_struct_field!("紧急数据偏移量", "th_urp", SDT_SHORT, ""),
    edk::edk_struct_field!("选项和填充", "th_options", SDT_INT, ""),
];

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("TCP报头"),
    eg_name: edk::cstr!("TCPHeader"),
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
    element_count: 10,
    element_begin: ELEMENTS.as_ptr(),
};
