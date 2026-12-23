//! 数据类型 17「文字动画级别」 (TextLevelEffect)

use edk::abi::*;

static ELEMENTS: [LibDataTypeElement; 8] = [
    edk::edk_enum_item!("混合", "AnimateLevelMixed", -2, ""),
    edk::edk_enum_item!("无级别", "AnimateLevelNone", 0, ""),
    edk::edk_enum_item!("第一级", "AnimateByFirstLevel", 1, ""),
    edk::edk_enum_item!("第二级", "AnimateBySecondLevel", 2, ""),
    edk::edk_enum_item!("第三级", "AnimateByThirdLevel", 3, ""),
    edk::edk_enum_item!("第四级", "AnimateByFourthLevel", 4, ""),
    edk::edk_enum_item!("第五级", "AnimateByFifthLevel", 5, ""),
    edk::edk_enum_item!("所有级别", "AnimateByAllLevels", 16, ""),
];

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("文字动画级别"),
    eg_name: edk::cstr!("TextLevelEffect"),
    explain: edk::cstr!("文字动画级别。"),
    cmd_count: 0,
    cmds_index: core::ptr::null(),
    state: DataTypeState(DataTypeState::ENUM.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 0,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 0,
    property_begin: core::ptr::null(),
    get_interface: None,
    element_count: 8,
    element_begin: ELEMENTS.as_ptr(),
};
