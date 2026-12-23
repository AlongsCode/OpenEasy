//! 数据类型 3「PPT格式」 (PPTFileFormat)

use edk::abi::*;

static ELEMENTS: [LibDataTypeElement; 18] = [
    edk::edk_enum_item!("文稿格式", "SaveAsPresentation", 1, ""),
    edk::edk_enum_item!("PowerPoint7格式", "SaveAsPowerPoint7", 2, ""),
    edk::edk_enum_item!("PowerPoint4格式", "SaveAsPowerPoint4", 3, ""),
    edk::edk_enum_item!("PowerPoint3格式", "SaveAsPowerPoint3", 4, ""),
    edk::edk_enum_item!("模板格式", "SaveAsTemplate", 5, ""),
    edk::edk_enum_item!("RTF格式", "SaveAsRTF", 6, ""),
    edk::edk_enum_item!("Show格式", "SaveAsShow", 7, ""),
    edk::edk_enum_item!("AddIn格式", "SaveAsAddIn", 8, ""),
    edk::edk_enum_item!("PowerPoint4远东格式", "SaveAsPowerPoint4FarEast", 10, ""),
    edk::edk_enum_item!("默认格式", "SaveAsDefault", 11, ""),
    edk::edk_enum_item!("HTML格式", "SaveAsHTML", 12, ""),
    edk::edk_enum_item!("HTMLv3格式", "SaveAsHTMLv3", 13, ""),
    edk::edk_enum_item!("HTMLDual格式", "SaveAsHTMLDual", 14, ""),
    edk::edk_enum_item!("MetaFile格式", "SaveAsMetaFile", 15, ""),
    edk::edk_enum_item!("Gif格式", "SaveAsGIF", 16, ""),
    edk::edk_enum_item!("JPEG格式", "SaveAsJPG", 17, ""),
    edk::edk_enum_item!("PNG格式", "SaveAsPNG", 18, ""),
    edk::edk_enum_item!("BMP格式", "SaveAsBMP", 19, ""),
];

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("PPT格式"),
    eg_name: edk::cstr!("PPTFileFormat"),
    explain: edk::cstr!("PowerPoint文件的保存格式"),
    cmd_count: 0,
    cmds_index: core::ptr::null(),
    state: DataTypeState(DataTypeState::ENUM.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 0,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 0,
    property_begin: core::ptr::null(),
    get_interface: None,
    element_count: 18,
    element_begin: ELEMENTS.as_ptr(),
};
