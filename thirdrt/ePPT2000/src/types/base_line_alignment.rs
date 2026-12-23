//! 数据类型 11「基准线对齐」 (BaseLineAlignment)

use edk::abi::*;

static ELEMENTS: [LibDataTypeElement; 5] = [
    edk::edk_enum_item!("混合对齐", "BaselineAlignMixed", -2, ""),
    edk::edk_enum_item!("基准对齐", "BaselineAlignBaseline", 1, ""),
    edk::edk_enum_item!("居顶", "BaselineAlignTop", 2, ""),
    edk::edk_enum_item!("居中", "BaselineAlignCenter", 3, ""),
    edk::edk_enum_item!("远东50度", "BaselineAlignFarEast50", 4, ""),
];

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("基准线对齐"),
    eg_name: edk::cstr!("BaseLineAlignment"),
    explain: edk::cstr!("文字的基准线对齐方式"),
    cmd_count: 0,
    cmds_index: core::ptr::null(),
    state: DataTypeState(DataTypeState::ENUM.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 0,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 0,
    property_begin: core::ptr::null(),
    get_interface: None,
    element_count: 5,
    element_begin: ELEMENTS.as_ptr(),
};
