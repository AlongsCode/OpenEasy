//! 数据类型 9「视图类型」 (ViewType)

use edk::abi::*;

static ELEMENTS: [LibDataTypeElement; 9] = [
    edk::edk_enum_item!("幻灯片浏览", "ViewSlide", 1, ""),
    edk::edk_enum_item!("幻灯片大纲", "ViewSlideMaster", 2, ""),
    edk::edk_enum_item!("备注页", "ViewNotesPage", 3, ""),
    edk::edk_enum_item!("分发大纲", "ViewHandoutMaster", 4, ""),
    edk::edk_enum_item!("备注大纲", "ViewNotesMaster", 5, ""),
    edk::edk_enum_item!("大纲视图", "ViewOutline", 6, ""),
    edk::edk_enum_item!("幻灯片排列", "ViewSlideSorter", 7, ""),
    edk::edk_enum_item!("标题大纲", "ViewTitleMaster", 8, ""),
    edk::edk_enum_item!("正常视图", "ViewNormal", 9, ""),
];

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("视图类型"),
    eg_name: edk::cstr!("ViewType"),
    explain: edk::cstr!("PPT程序界面的视图类型"),
    cmd_count: 0,
    cmds_index: core::ptr::null(),
    state: DataTypeState(DataTypeState::ENUM.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 0,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 0,
    property_begin: core::ptr::null(),
    get_interface: None,
    element_count: 9,
    element_begin: ELEMENTS.as_ptr(),
};
