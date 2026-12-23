//! 数据类型 1「附件信息」 (AttachmentInfo)

use edk::abi::*;

static CMDS_INDEX: [i32; 7] = [16, 17, 18, 19, 20, 27, 28];

static ELEMENTS: [LibDataTypeElement; 7] = [
    edk::edk_struct_field!("大小", "Size", SDT_INT, "", ElementState::HIDDEN, 0),
    edk::edk_struct_field!("类型", "type", SDT_TEXT, "", ElementState::HIDDEN, 0),
    edk::edk_struct_field!("文件名", "filename", SDT_TEXT, "", ElementState::HIDDEN, 0),
    edk::edk_struct_field!("编码方式", "encode", SDT_TEXT, "", ElementState::HIDDEN, 0),
    edk::edk_struct_field!("数据", "data", SDT_BIN, "", ElementState::HIDDEN, 0),
    edk::edk_struct_field!(
        "是否嵌入附件",
        "IsRelate",
        SDT_BOOL,
        "一般表示此附件是超文本内容里的图片，声音等",
        ElementState::HIDDEN,
        0
    ),
    edk::edk_struct_field!(
        "名称",
        "Name",
        SDT_TEXT,
        "一般表示此附件是超文本内容里的图片，声音等的文件名",
        ElementState::HIDDEN,
        0
    ),
];

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("附件信息"),
    eg_name: edk::cstr!("AttachmentInfo"),
    explain: core::ptr::null(),
    cmd_count: 7,
    cmds_index: CMDS_INDEX.as_ptr(),
    state: DataTypeState(DataTypeState::OS_WIN.raw() | DataTypeState::OS_LINUX.raw()),
    unit_bmp_id: 0,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 0,
    property_begin: core::ptr::null(),
    get_interface: None,
    element_count: 7,
    element_begin: ELEMENTS.as_ptr(),
};
