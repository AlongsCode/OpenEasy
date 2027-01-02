//! 数据类型 20「选择夹」 (Tab) — Pure-Win32 `SysTabControl32` (`type_id = 20 / 0x00010015`).
//!   `GET_PROPERTY_DATA`, `LANG_CNV`), leaving `DLG_INIT_CUSTOMIZE_DATA` as `None` so host IDEs
//!   run core `TabUnit` `子夹管理` (`SerializeCStringArray` prop 3 + `childIds` sync) cleanly.

#[cfg(windows)]
use core::mem::transmute;

use edk::abi::*;

mod methods;
#[cfg(windows)]
mod props;
#[cfg(windows)]
mod state;
#[cfg(windows)]
#[allow(dead_code, non_camel_case_types, non_snake_case)]
mod tab_w32;
#[cfg(windows)]
mod unit;
#[cfg(all(test, windows))]
mod tests;

pub(crate) use methods::{tab_get_count, tab_get_name, tab_set_name};
#[cfg(windows)]
use unit::*;

static PROPERTIES: [UnitProperty; 16] = edk::edk_host_public_props![
    edk::edk_unit_prop!("表头方向", "HeaderWay", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "", "上\0下\0左\0右\0"),
    edk::edk_unit_prop!("允许多行表头", "AllowMultiLines", PropertyKind::BOOL, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("字体", "font", PropertyKind::FONT, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("子夹管理", "", PropertyKind::CUSTOMIZE, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("现行子夹", "CurTab", PropertyKind::INT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "本属性指定现行被选中子夹的索引，索引值从 0 开始"),
    edk::edk_unit_prop!("隐藏自身", "HideMe", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "本属性可以用来动态切换数个同一位置处子组件群的显示。此时选择夹本身不会被显示，但用户可以通过改变其“现行子夹”属性来显示指定子夹内的所有子组件。注意在设计时为方便用户定位子组件，表头方向始终为下。另外本属性不支持运行时修改"),
    edk::edk_unit_prop!("是否填充背景", "FillBack", PropertyKind::BOOL, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::OS_WINDOWS.raw()), "“隐藏自身”属性为真时如将本属性设置为假，可能会引起选择夹内一些子组件的刷新问题，此时将此属性设置为真并指定一个合适的背景颜色即可解决此问题"),
    edk::edk_unit_prop!("背景颜色", "BackColor", PropertyKind::COLOR_BACK, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::OS_WINDOWS.raw()), "用作填充被隐藏选择夹的背景的颜色"),
];

static EVENTS: [EventInfo2; 3] = [
    edk::edk_event2!("被单击", "当在选择夹上单击后产生此事件"),
    edk::edk_event2!("将改变子夹", "当现行被选择子夹即将被改变时产生此事件。返回假中止此改变，返回真或不返回值则允许此改变", EventState(EventState::RETURN_BOOL.raw() | EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()), SDT_BOOL),
    edk::edk_event2!("子夹被改变", "当现行被选择子夹已经被改变时产生此事件"),
];

/// Private component tag for `选择夹` (`'KTAB'`), distinct from `ui_common::kind_tag::*`.
#[cfg(windows)]
pub(crate) const TAB_KIND_TAG: u32 = 0x4B54_4142;

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = Tab,
    |id| {
        #[cfg(windows)]
        {
            match id {
                InterfaceId::CREATE_UNIT => {
                    Some(transmute::<PfnCreateUnit, PfnInterface>(create_tab))
                }
                InterfaceId::NOTIFY_PROPERTY_CHANGED => {
                    Some(transmute::<PfnNotifyPropertyChanged, PfnInterface>(
                        notify_property_changed_tab,
                    ))
                }
                InterfaceId::GET_ALL_PROPERTY_DATA => {
                    Some(transmute::<PfnGetAllPropertyData, PfnInterface>(
                        get_all_property_data_tab,
                    ))
                }
                InterfaceId::GET_PROPERTY_DATA => {
                    Some(transmute::<PfnGetPropertyData, PfnInterface>(
                        get_property_data_tab,
                    ))
                }
                InterfaceId::LANG_CNV => {
                    Some(transmute::<PfnLangCnv, PfnInterface>(lang_cnv_tab))
                }
                _ => None,
            }
        }
        #[cfg(not(windows))]
        {
            let _ = id;
            None
        }
    }
}

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(20);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("选择夹"),
    eg_name: edk::cstr!("Tab"),
    explain: core::ptr::null(),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::CONTAINER.raw() | DataTypeState::TAB_UNIT.raw() | DataTypeState::CANNOT_GET_FOCUS.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 1004,
    event_count: 3,
    event_begin: EVENTS.as_ptr(),
    property_count: 16,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
