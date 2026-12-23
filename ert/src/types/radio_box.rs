//! 数据类型 12「单选框」 (RadioBox)，复用 check_box 的切换按钮实现。

use edk::abi::*;

static PROPERTIES: [UnitProperty; 19] = edk::edk_host_public_props![
    edk::edk_unit_prop!("图片", "pic", PropertyKind::PIC, PropertyState::OS_WINDOWS, "本属性指定显示在单选框上的图片"),
    edk::edk_unit_prop!("按钮形式", "PushLike", PropertyKind::BOOL, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("平面", "flat", PropertyKind::BOOL, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("标题", "caption", PropertyKind::TEXT, PropertyState::OS_WINDOWS, "标题只有在图片为空时才有效，如果希望某一字符成为此单选框的访问键，可以在该字符前面加上一个 & 字符"),
    edk::edk_unit_prop!("标题居左", "LeftCaption", PropertyKind::BOOL, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("横向对齐方式", "HorzAlign", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "", "左边\0居中\0右边\0"),
    edk::edk_unit_prop!("纵向对齐方式", "VertAlign", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "", "顶边\0居中\0底边\0"),
    edk::edk_unit_prop!("文本颜色", "TextColor", PropertyKind::COLOR, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("背景颜色", "BackColor", PropertyKind::COLOR_BACK, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("字体", "font", PropertyKind::FONT, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("选中", "Checked", PropertyKind::BOOL, PropertyState::OS_WINDOWS, ""),
];

static EVENTS: [EventInfo2; 1] = [
    edk::edk_event2!("被单击", "当单击单选框后即产生此事件"),
];

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = RadioBox,
    |id| {
        #[cfg(windows)]
        { crate::types::check_box::dispatch_toggle_interface::<true>(id) }
        #[cfg(not(windows))]
        { let _ = id; None }
    }
}

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(12);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("单选框"),
    eg_name: edk::cstr!("RadioBox"),
    explain: core::ptr::null(),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::OS_WIN.raw() | 0x400u32),
    unit_bmp_id: 267,
    event_count: 1,
    event_begin: EVENTS.as_ptr(),
    property_count: 19,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
