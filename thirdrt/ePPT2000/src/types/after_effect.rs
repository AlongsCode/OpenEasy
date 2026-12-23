//! 数据类型 15「播放后效果」 (AfterEffect)

use edk::abi::*;

static ELEMENTS: [LibDataTypeElement; 5] = [
    edk::edk_enum_item!("混合", "AfterEffectMixed", -2, ""),
    edk::edk_enum_item!("不变暗", "AfterEffectNothing", 0, ""),
    edk::edk_enum_item!("隐藏", "AfterEffectHide", 1, ""),
    edk::edk_enum_item!("目的颜色", "AfterEffectDim", 2, ""),
    edk::edk_enum_item!("单击后隐藏", "AfterEffectHideOnClick", 3, ""),
];

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("播放后效果"),
    eg_name: edk::cstr!("AfterEffect"),
    explain: edk::cstr!("动画播放后效果。"),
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
