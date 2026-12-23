//! 数据类型 10「PPT对齐方式」 (Alignment)

use edk::abi::*;

static ELEMENTS: [LibDataTypeElement; 6] = [
    edk::edk_enum_item!("混合", "AlignmentMixed", -2, ""),
    edk::edk_enum_item!("居左", "AlignmentLeft", 1, ""),
    edk::edk_enum_item!("居中", "AlignmentCenter", 2, ""),
    edk::edk_enum_item!("居右", "AlignmentRight", 3, ""),
    edk::edk_enum_item!("自适应", "AlignmentJustify", 4, ""),
    edk::edk_enum_item!("分散", "AlignmentDistribute", 5, ""),
];

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("PPT对齐方式"),
    eg_name: edk::cstr!("Alignment"),
    explain: edk::cstr!("文字对齐方式"),
    cmd_count: 0,
    cmds_index: core::ptr::null(),
    state: DataTypeState(DataTypeState::ENUM.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 0,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 0,
    property_begin: core::ptr::null(),
    get_interface: None,
    element_count: 6,
    element_begin: ELEMENTS.as_ptr(),
};
