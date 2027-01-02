//! 数据类型 13「组合框」 (ComboBox)
//! 模块入口：元数据表、Win32 常量、EDK `ITF_*` 接口与子模块再导出。

use edk::abi::*;

mod commands;
mod props;
#[cfg(windows)]
mod state;
#[cfg(windows)]
mod unit;

pub(crate) use commands::*;

#[cfg(windows)]
pub(super) const KIND_TAG_COMBO_BOX: u32 = 0x4B00_000D;

#[cfg(windows)]
pub(super) const K_MSG_COMBO_SEL_COMMITTED: u32 = 0xA711;

#[cfg(windows)]
pub(super) const CBS_SIMPLE: u32 = 0x0001;
#[cfg(windows)]
pub(super) const CBS_DROPDOWN: u32 = 0x0002;
#[cfg(windows)]
pub(super) const CBS_DROPDOWNLIST: u32 = 0x0003;
#[cfg(windows)]
pub(super) const CBS_AUTOHSCROLL: u32 = 0x0040;
#[cfg(windows)]
pub(super) const CBS_SORT: u32 = 0x0100;

#[cfg(windows)]
pub(super) const CB_GETEDITSEL: u32 = 0x0140;
#[cfg(windows)]
pub(super) const CB_LIMITTEXT: u32 = 0x0141;
#[cfg(windows)]
pub(super) const CB_SETEDITSEL: u32 = 0x0142;
#[cfg(windows)]
pub(super) const CB_ADDSTRING: u32 = 0x0143;
#[cfg(windows)]
pub(super) const CB_DELETESTRING: u32 = 0x0144;
#[cfg(windows)]
pub(super) const CB_GETCOUNT: u32 = 0x0146;
#[cfg(windows)]
pub(super) const CB_GETCURSEL: u32 = 0x0147;
#[cfg(windows)]
pub(super) const CB_GETLBTEXT: u32 = 0x0148;
#[cfg(windows)]
pub(super) const CB_GETLBTEXTLEN: u32 = 0x0149;
#[cfg(windows)]
pub(super) const CB_INSERTSTRING: u32 = 0x014A;
#[cfg(windows)]
pub(super) const CB_RESETCONTENT: u32 = 0x014B;
#[cfg(windows)]
pub(super) const CB_SELECTSTRING: u32 = 0x014D;
#[cfg(windows)]
pub(super) const CB_SETCURSEL: u32 = 0x014E;
#[cfg(windows)]
pub(super) const CB_GETITEMDATA: u32 = 0x0150;
#[cfg(windows)]
pub(super) const CB_SETITEMDATA: u32 = 0x0151;
#[cfg(windows)]
pub(super) const CB_SETITEMHEIGHT: u32 = 0x0153;
#[cfg(windows)]
pub(super) const CB_GETITEMHEIGHT: u32 = 0x0154;
#[cfg(windows)]
pub(super) const CB_GETTOPINDEX: u32 = 0x015B;
#[cfg(windows)]
pub(super) const CB_SETTOPINDEX: u32 = 0x015C;
#[cfg(windows)]
pub(super) const CB_ERR: isize = -1;

#[cfg(windows)]
pub(super) const CBN_DBLCLK: u16 = 2;
#[cfg(windows)]
pub(super) const CBN_SETFOCUS: u16 = 3;
#[cfg(windows)]
pub(super) const CBN_KILLFOCUS: u16 = 4;
#[cfg(windows)]
pub(super) const CBN_EDITCHANGE: u16 = 5;
#[cfg(windows)]
pub(super) const CBN_DROPDOWN: u16 = 7;
#[cfg(windows)]
pub(super) const CBN_CLOSEUP: u16 = 8;
#[cfg(windows)]
pub(super) const CBN_SELENDOK: u16 = 9;

static PROPERTIES: [UnitProperty; 25] = edk::edk_host_public_props![
    edk::edk_unit_prop!("类型", "style", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "注意: 修改本属性会丢失动态添加的项目(以原静态项目覆盖)", "可编辑列表式\0可编辑下拉式\0不可编辑下拉式\0"),
    edk::edk_unit_prop!("内容", "context", PropertyKind::TEXT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::OS_WINDOWS.raw()), "本属性指定在下拉列表框编辑部分中的文本内容。当类型为“不可编辑下拉式”时，本属性无效"),
    edk::edk_unit_prop!("最大文本长度", "TextLimit", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::OS_WINDOWS.raw()), "本属性指定在下拉列表框的编辑部分所允许输入的最大文本长度，为0表示没有限制。当类型为“不可编辑下拉式”时，本属性无效"),
    edk::edk_unit_prop!("起始选择位置", "SelStart", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或设置所选择文本的起始点；0 为位置 1 ，1 为位置 2，如此类推。如果没有文本被选中，则指出光标位置。如果设置位置时使用值 -1，则将当前光标位置移动到文本尾部。当类型为“不可编辑下拉式”时，本属性无效"),
    edk::edk_unit_prop!("被选择字符数", "SelLength", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或设置所选择的字符数。如果设置字符数时使用值 -1，则选择所有文本。当类型为“不可编辑下拉式”时，本属性无效"),
    edk::edk_unit_prop!("被选择文本", "SelText", PropertyKind::TEXT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或替换当前在下拉列表框编辑部分中所选择的文本。当类型为“不可编辑下拉式”时，本属性无效"),
    edk::edk_unit_prop!("自动排序", "sort", PropertyKind::BOOL, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("行间距", "RowExtra", PropertyKind::INT, PropertyState::OS_WINDOWS, "本属性指定各列表项目行之间的间距尺寸"),
    edk::edk_unit_prop!("文本颜色", "TextColor", PropertyKind::COLOR, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("背景颜色", "BackColor", PropertyKind::COLOR_BACK, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("字体", "font", PropertyKind::FONT, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("现行选中项", "CurSel", PropertyKind::INT, PropertyState::OS_WINDOWS, "本属性指定下拉列表框中现行被选中的列表项目的位置，位置值从 0 开始， -1 表示现行没有被选中的列表项"),
    edk::edk_unit_prop!("列表项目", "", PropertyKind::CUSTOMIZE, PropertyState::OS_WINDOWS, "本属性指定各列表项目"),
    edk::edk_unit_prop!("项目数值", "", PropertyKind::CUSTOMIZE, PropertyState::OS_WINDOWS, "本属性指定与各列表项目相关联的数值，该数值在程序中可以被取出或修改"),
    edk::edk_unit_prop!("数据源", "DataSource", PropertyKind::DATA_SOURCE, PropertyState::OS_WINDOWS, "指定提供数据的数据源组件名"),
    edk::edk_unit_prop!("数据列", "DataCol", PropertyKind::DATA_COLUMN, PropertyState::OS_WINDOWS, "指定数据源中的数据列，可以是列名或以1开始的列序号文本"),
    edk::edk_unit_prop!("除去重复", "nodup", PropertyKind::BOOL, PropertyState(PropertyState::HIDDEN.raw() | PropertyState::OS_WINDOWS.raw()), "指定是否除去从数据源中取得的重复数据列数据"),
];

static EVENTS: [EventInfo2; 5] = [
    edk::edk_event2!("列表项被选择", ""),
    edk::edk_event2!("编辑内容被改变", ""),
    edk::edk_event2!("将弹出列表", "在将弹出组合框的列表部分之前产生此事件。在处理此事件时，可以即时填充组合框中的列表项目"),
    edk::edk_event2!("列表被关闭", "在关闭被弹出的组合框列表部分后产生此事件"),
    edk::edk_event2!("双击选择", "当使用鼠标左键在某列表项目上双击时产生此事件"),
];

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = ComboBox,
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

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(13);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("组合框"),
    eg_name: edk::cstr!("ComboBox"),
    explain: core::ptr::null(),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::OS_WIN.raw() | 0x200u32),
    unit_bmp_id: 268,
    event_count: 5,
    event_begin: EVENTS.as_ptr(),
    property_count: 25,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
