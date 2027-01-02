//! 数据类型 14「列表框」 (ListBox)
//! 模块入口：元数据表、Win32 常量、EDK `ITF_*` 接口与子模块再导出。

use edk::abi::*;

mod commands;
mod props;
#[cfg(windows)]
mod unit;

pub(crate) use commands::*;
pub(crate) use props::*;

#[cfg(windows)]
pub(super) const KIND_TAG_LIST_BOX: u32 = 0x4B00_000E;

#[cfg(windows)]
pub(crate) const LBS_NOTIFY: u32 = 0x0001;
#[cfg(windows)]
pub(crate) const LBS_SORT: u32 = 0x0002;
#[cfg(windows)]
pub(crate) const LBS_MULTIPLESEL: u32 = 0x0008;
#[cfg(windows)]
pub(crate) const LBS_OWNERDRAWFIXED: u32 = 0x0010;
#[cfg(windows)]
pub(crate) const LBS_HASSTRINGS: u32 = 0x0040;
#[cfg(windows)]
pub(crate) const LBS_USETABSTOPS: u32 = 0x0080;
#[cfg(windows)]
pub(crate) const LBS_NOINTEGRALHEIGHT: u32 = 0x0100;
#[cfg(windows)]
pub(crate) const LBS_MULTICOLUMN: u32 = 0x0200;
#[cfg(windows)]
pub(crate) const LBS_EXTENDEDSEL: u32 = 0x0800;

#[cfg(windows)]
pub(crate) const LB_ADDSTRING: u32 = 0x0180;
#[cfg(windows)]
pub(crate) const LB_INSERTSTRING: u32 = 0x0181;
#[cfg(windows)]
pub(crate) const LB_DELETESTRING: u32 = 0x0182;
#[cfg(windows)]
pub(crate) const LB_RESETCONTENT: u32 = 0x0184;
#[cfg(windows)]
pub(crate) const LB_SETSEL: u32 = 0x0185;
#[cfg(windows)]
pub(crate) const LB_SETCURSEL: u32 = 0x0186;
#[cfg(windows)]
pub(crate) const LB_GETSEL: u32 = 0x0187;
#[cfg(windows)]
pub(crate) const LB_GETCURSEL: u32 = 0x0188;
#[cfg(windows)]
pub(crate) const LB_GETTEXT: u32 = 0x0189;
#[cfg(windows)]
pub(crate) const LB_GETTEXTLEN: u32 = 0x018A;
#[cfg(windows)]
pub(crate) const LB_GETCOUNT: u32 = 0x018B;
#[cfg(windows)]
pub(crate) const LB_SELECTSTRING: u32 = 0x018C;
#[cfg(windows)]
pub(crate) const LB_GETTOPINDEX: u32 = 0x018E;
#[cfg(windows)]
pub(crate) const LB_GETSELCOUNT: u32 = 0x0190;
#[cfg(windows)]
pub(crate) const LB_SETTOPINDEX: u32 = 0x0197;
#[cfg(windows)]
pub(crate) const LB_GETITEMRECT: u32 = 0x0198;
#[cfg(windows)]
pub(crate) const LB_GETITEMDATA: u32 = 0x0199;
#[cfg(windows)]
pub(crate) const LB_SETITEMDATA: u32 = 0x019A;
#[cfg(windows)]
pub(crate) const LB_SETCARETINDEX: u32 = 0x019E;
#[cfg(windows)]
pub(crate) const LB_GETCARETINDEX: u32 = 0x019F;
#[cfg(windows)]
pub(crate) const LB_SETITEMHEIGHT: u32 = 0x01A0;
#[cfg(windows)]
pub(crate) const LB_GETITEMHEIGHT: u32 = 0x01A1;
#[cfg(windows)]
pub(crate) const LB_ITEMFROMPOINT: u32 = 0x01A9;
#[cfg(windows)]
pub(crate) const LB_ERR: isize = -1;

#[cfg(windows)]
pub(crate) const LBN_SELCHANGE: u16 = 1;
#[cfg(windows)]
pub(crate) const LBN_DBLCLK: u16 = 2;

static PROPERTIES: [UnitProperty; 22] = edk::edk_host_public_props![
    edk::edk_unit_prop!("边框", "border", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "", "无边框\0凹入式\0凸出式\0浅凹入式\0镜框式\0单线边框式\0"),
    edk::edk_unit_prop!("自动排序", "sort", PropertyKind::BOOL, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("多列", "MultiCol", PropertyKind::BOOL, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("行间距", "RowExtra", PropertyKind::INT, PropertyState::OS_WINDOWS, "本属性指定各列表项目行之间的间距尺寸"),
    edk::edk_unit_prop!("文本颜色", "TextColor", PropertyKind::COLOR, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("背景颜色", "BackColor", PropertyKind::COLOR_BACK, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("字体", "font", PropertyKind::FONT, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("允许选择多项", "AllowMutiSel", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "本属性指定是否允许用户同时选择列表框中的多个列表项"),
    edk::edk_unit_prop!("现行选中项", "CurSel", PropertyKind::INT, PropertyState::OS_WINDOWS, "本属性指定列表框中现行被选中列表项目的位置，位置值从0开始，-1表示现行没有被选中的列表项。如果“允许选择多项”属性为真，则本属性无效，其值恒为 -1"),
    edk::edk_unit_prop!("列表项目", "", PropertyKind::CUSTOMIZE, PropertyState::OS_WINDOWS, "本属性指定各列表项目"),
    edk::edk_unit_prop!("项目数值", "", PropertyKind::CUSTOMIZE, PropertyState::OS_WINDOWS, "本属性指定与各列表项目相关联的数值，该数值在程序中可以被取出或修改"),
    edk::edk_unit_prop!("数据源", "DataSource", PropertyKind::DATA_SOURCE, PropertyState::OS_WINDOWS, "指定提供数据的数据源组件名"),
    edk::edk_unit_prop!("数据列", "DataCol", PropertyKind::DATA_COLUMN, PropertyState::OS_WINDOWS, "指定数据源中的数据列，可以是列名或以1开始的列序号文本"),
    edk::edk_unit_prop!("除去重复", "nodup", PropertyKind::BOOL, PropertyState(PropertyState::HIDDEN.raw() | PropertyState::OS_WINDOWS.raw()), "指定是否除去从数据源中取得的重复数据列数据"),
];

static EVENTS: [EventInfo2; 2] = [
    edk::edk_event2!("列表项被选择", "如果当前所选择的列表项或区域被改变即产生此事件"),
    edk::edk_event2!("双击选择", "当使用鼠标左键在某列表项目上双击时产生此事件"),
];

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = ListBox,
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

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(14);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("列表框"),
    eg_name: edk::cstr!("ListBox"),
    explain: core::ptr::null(),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 269,
    event_count: 2,
    event_begin: EVENTS.as_ptr(),
    property_count: 22,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
