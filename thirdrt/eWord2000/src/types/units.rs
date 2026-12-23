//! 数据类型 3「度量单位」 (Units)

use edk::abi::*;

static ELEMENTS: [LibDataTypeElement; 16] = [
    edk::edk_enum_item!("字符", "Character", 1, ""),
    edk::edk_enum_item!("词", "Word", 2, ""),
    edk::edk_enum_item!("句子", "Sentence", 3, ""),
    edk::edk_enum_item!("段落", "Paragraph", 4, ""),
    edk::edk_enum_item!("线", "Line", 5, ""),
    edk::edk_enum_item!("故事", "Story", 6, ""),
    edk::edk_enum_item!("屏幕", "Screen", 7, ""),
    edk::edk_enum_item!("片段", "Section", 8, ""),
    edk::edk_enum_item!("列", "Column", 9, ""),
    edk::edk_enum_item!("行", "Row", 10, ""),
    edk::edk_enum_item!("窗口", "Window", 11, ""),
    edk::edk_enum_item!("单元", "Cell", 12, ""),
    edk::edk_enum_item!("格式化字符", "CharacterFormatting", 13, ""),
    edk::edk_enum_item!("格式化段落", "ParagraphFormatting", 14, ""),
    edk::edk_enum_item!("表格", "Table", 15, ""),
    edk::edk_enum_item!("项目", "Item", 16, ""),
];

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("度量单位"),
    eg_name: edk::cstr!("Units"),
    explain: edk::cstr!("移动时候的度量单位"),
    cmd_count: 0,
    cmds_index: core::ptr::null(),
    state: DataTypeState(DataTypeState::ENUM.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 0,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 0,
    property_begin: core::ptr::null(),
    get_interface: None,
    element_count: 16,
    element_begin: ELEMENTS.as_ptr(),
};
