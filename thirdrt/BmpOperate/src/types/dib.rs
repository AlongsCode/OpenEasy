//! 数据类型 0「位图」 (DIB)

use edk::abi::*;

static CMDS_INDEX: [i32; 34] = [0, 1, 2, 3, 16, 10, 27, 4, 5, 6, 7, 8, 9, 21, 13, 14, 17, 18, 15, 11, 19, 12, 20, 23, 22, 28, 24, 25, 26, 29, 30, 31, 32, 33];

// A host record stores one Rust object pointer and the original second hidden slot.
const HANDLE_TYPE: DataType = if cfg!(target_pointer_width = "64") { SDT_INT_PTR } else { SDT_INT };

static ELEMENTS: [LibDataTypeElement; 2] = [
    edk::edk_struct_field!("this", "", HANDLE_TYPE, "", ElementState::HIDDEN, 0),
    edk::edk_struct_field!("错误信息(STL 的 string)", "", SDT_INT, "", ElementState::HIDDEN, 0),
];

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("位图"),
    eg_name: edk::cstr!("DIB"),
    explain: edk::cstr!("该类型支持对标准的bmp文件格式数据的相关操作，各种压缩格式暂不支持。注：16位的bmp仅支持BI_RGB格式"),
    cmd_count: 34,
    cmds_index: CMDS_INDEX.as_ptr(),
    state: DataTypeState(DataTypeState::OS_WIN.raw() | DataTypeState::OS_LINUX.raw()),
    unit_bmp_id: 0,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 0,
    property_begin: core::ptr::null(),
    get_interface: None,
    element_count: 2,
    element_begin: ELEMENTS.as_ptr(),
};
