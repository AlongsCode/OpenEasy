//! 数据类型 16「动画方式」 (AnimateBy)

use edk::abi::*;

static ELEMENTS: [LibDataTypeElement; 5] = [
    edk::edk_enum_item!("混合", "AnimateChartMixed", -2, ""),
    edk::edk_enum_item!("按系列", "AnimateBySeries", 1, ""),
    edk::edk_enum_item!("按分类", "AnimateByCatagory", 2, ""),
    edk::edk_enum_item!("按系列元素", "AnimateBySeriesElements", 3, ""),
    edk::edk_enum_item!("按分类元素", "AnimateByCategoryElements", 4, ""),
];

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("动画方式"),
    eg_name: edk::cstr!("AnimateBy"),
    explain: edk::cstr!("动画播放方式"),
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
