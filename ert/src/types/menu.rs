//! 数据类型 2「菜单」 (menu)

use edk::abi::*;

static PROPERTIES: [UnitProperty; 4] = [
    edk::edk_unit_prop!("标题", "caption", PropertyKind::TEXT, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("选中", "Picked", PropertyKind::BOOL, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("禁止", "disable", PropertyKind::BOOL, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("可视", "visible", PropertyKind::BOOL, PropertyState::OS_WINDOWS, ""),
];

static EVENTS: [EventInfo2; 1] = [
    edk::edk_event2!("被选择", "当菜单项被用户选择后即产生此事件"),
];

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(2);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("菜单"),
    eg_name: edk::cstr!("menu"),
    explain: edk::cstr!("用作指定某一个菜单项目"),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::OS_WIN.raw() | 0x4u32),
    unit_bmp_id: 0,
    event_count: 1,
    event_begin: EVENTS.as_ptr(),
    property_count: 4,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: None,
    element_count: 0,
    element_begin: core::ptr::null(),
};
