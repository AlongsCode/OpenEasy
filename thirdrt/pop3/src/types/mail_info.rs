//! 数据类型 0「邮件信息」 (MailInfo)

use edk::abi::*;

static CMDS_INDEX: [i32; 14] = [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 21, 22, 23, 26];

static ELEMENT_6_ARY_SPEC: [u8; 5] = [1, 1, 0, 0, 0];

static ELEMENTS: [LibDataTypeElement; 11] = [
    edk::edk_struct_field!(
        "发件人地址指针",
        "SenderAddress",
        SDT_TEXT,
        "",
        ElementState::HIDDEN,
        0
    ),
    edk::edk_struct_field!("主题", "Subject", SDT_TEXT, "", ElementState::HIDDEN, 0),
    edk::edk_struct_field!(
        "日期",
        "DataTime",
        SDT_DATE_TIME,
        "",
        ElementState::HIDDEN,
        0
    ),
    edk::edk_struct_field!(
        "大小",
        "Size",
        SDT_INT,
        "单位为字节",
        ElementState::HIDDEN,
        0
    ),
    edk::edk_struct_field!(
        "文本内容",
        "TextContent",
        SDT_TEXT,
        "",
        ElementState::HIDDEN,
        0
    ),
    edk::edk_struct_field!(
        "附件个数",
        "AttachmentNumber",
        SDT_INT,
        "",
        ElementState::HIDDEN,
        0
    ),
    edk::edk_struct_field!(
        "附件信息",
        "Attachment",
        local_type(1),
        "",
        ElementState::HIDDEN,
        0,
        ELEMENT_6_ARY_SPEC.as_ptr()
    ),
    edk::edk_struct_field!(
        "发件人姓名",
        "SenderName",
        SDT_TEXT,
        "",
        ElementState::HIDDEN,
        0
    ),
    edk::edk_struct_field!(
        "回复地址",
        "ReplyAddress",
        SDT_TEXT,
        "",
        ElementState::HIDDEN,
        0
    ),
    edk::edk_struct_field!(
        "原始信息",
        "OriMessage",
        SDT_TEXT,
        "",
        ElementState::HIDDEN,
        0
    ),
    edk::edk_struct_field!(
        "超文本内容",
        "HTMLContent",
        SDT_TEXT,
        "",
        ElementState::HIDDEN,
        0
    ),
];

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("邮件信息"),
    eg_name: edk::cstr!("MailInfo"),
    explain: core::ptr::null(),
    cmd_count: 14,
    cmds_index: CMDS_INDEX.as_ptr(),
    state: DataTypeState(DataTypeState::OS_WIN.raw() | DataTypeState::OS_LINUX.raw()),
    unit_bmp_id: 0,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 0,
    property_begin: core::ptr::null(),
    get_interface: None,
    element_count: 11,
    element_begin: ELEMENTS.as_ptr(),
};
