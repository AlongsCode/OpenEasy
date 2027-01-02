//! 数据类型 15「选择列表框」 (ChkListBox)
//! 模块入口：元数据表、EDK `ITF_*` 接口与子模块再导出。

use edk::abi::*;

mod commands;
mod props;
#[cfg(windows)]
mod state;
#[cfg(windows)]
mod unit;

pub(crate) use commands::*;

#[cfg(windows)]
pub(super) const KIND_TAG_CHK_LIST_BOX: u32 = 0x4B00_000F;

static PROPERTIES: [UnitProperty; 17] = edk::edk_host_public_props![
    edk::edk_unit_prop!("边框", "border", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "", "无边框\0凹入式\0凸出式\0浅凹入式\0镜框式\0单线边框式\0"),
    edk::edk_unit_prop!("自动排序", "sort", PropertyKind::BOOL, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("多列", "MultiCol", PropertyKind::BOOL, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("行间距", "RowExtra", PropertyKind::INT, PropertyState::OS_WINDOWS, "本属性指定各列表项目行之间的间距尺寸"),
    edk::edk_unit_prop!("单选", "OnlyPickOne", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "本属性指定是否只允许选择一项列表项"),
    edk::edk_unit_prop!("字体", "font", PropertyKind::FONT, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("现行选中项", "CurSel", PropertyKind::INT, PropertyState::OS_WINDOWS, "本属性指定列表框中现行被选中的列表项目的位置，位置值从0开始，-1表示现行没有被选中的列表项"),
    edk::edk_unit_prop!("列表项目", "", PropertyKind::CUSTOMIZE, PropertyState::OS_WINDOWS, "本属性指定各列表项目"),
    edk::edk_unit_prop!("项目数值", "", PropertyKind::CUSTOMIZE, PropertyState::OS_WINDOWS, "本属性指定与各列表项目相关联的数值，该数值在程序中可以被取出或修改"),
];

static EVENTS: [EventInfo2; 3] = [
    edk::edk_event2!("列表项被选择", "如果当前所选择的列表项被改变即产生此事件"),
    edk::edk_event2!("选中状态被改变", ""),
    edk::edk_event2!("双击选择", "当使用鼠标左键在某列表项目上双击时产生此事件"),
];

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = ChkListBox,
    |id| {
        #[cfg(windows)]
        {
            match id {
                InterfaceId::CREATE_UNIT => Some(core::mem::transmute::<PfnCreateUnit, PfnInterface>(unit::create_unit)),
                InterfaceId::NOTIFY_PROPERTY_CHANGED => Some(core::mem::transmute::<PfnNotifyPropertyChanged, PfnInterface>(unit::notify_property_changed)),
                InterfaceId::GET_PROPERTY_DATA => Some(core::mem::transmute::<PfnGetPropertyData, PfnInterface>(unit::get_property_data)),
                InterfaceId::GET_ALL_PROPERTY_DATA => Some(core::mem::transmute::<PfnGetAllPropertyData, PfnInterface>(unit::get_all_property_data)),
                InterfaceId::LANG_CNV => Some(core::mem::transmute::<PfnLangCnv, PfnInterface>(unit::lang_cnv)),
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

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(15);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("选择列表框"),
    eg_name: edk::cstr!("ChkListBox"),
    explain: core::ptr::null(),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 1032,
    event_count: 3,
    event_begin: EVENTS.as_ptr(),
    property_count: 17,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
