//! 数据类型 3「字体」 (font)

use edk::abi::*;

static ELEMENTS: edk::SyncTable<[LibDataTypeElement; 7]> = edk::SyncTable::new([
    edk::edk_struct_field!("角度", "orient", SDT_INT, "以 1 / 10 度为单位"),
    edk::edk_struct_field!("加粗", "FontBold", SDT_BOOL, ""),
    edk::edk_struct_field!("倾斜", "FontItalic", SDT_BOOL, ""),
    edk::edk_struct_field!("删除线", "StrikeOut", SDT_BOOL, ""),
    edk::edk_struct_field!("下划线", "UnderLine", SDT_BOOL, ""),
    edk::edk_struct_field!("字体大小", "FontSize", SDT_INT, "单位为点（1 / 72 英寸）", ElementState::HAS_DEFAULT_VALUE, 9),
    edk::edk_struct_field!("字体名称", "FontName", SDT_TEXT, "", ElementState::HAS_DEFAULT_VALUE, 0),
]);

pub fn init_text_defaults(info: &mut LibDataTypeInfo) {
    unsafe {
        let elems = &mut *ELEMENTS.get();
        elems[6].default_value = edk::cstr!("宋体") as isize;
        info.element_begin = elems.as_ptr();
    }
}

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(3);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("字体"),
    eg_name: edk::cstr!("font"),
    explain: core::ptr::null(),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState::OS_WIN,
    unit_bmp_id: 0,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 0,
    property_begin: core::ptr::null(),
    get_interface: None,
    element_count: 7,
    element_begin: core::ptr::null(),
};
