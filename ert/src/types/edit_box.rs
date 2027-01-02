//! 数据类型 4「编辑框」 (EditBox)
//! all 21 custom properties (`0..=20`), UTF-8 BMP `PasswordChar`,
//! `WM_CTLCOLOREDIT` + `WM_CTLCOLORSTATIC`, `WM_CHAR` input-mode filtering,
//! `EN_KILLFOCUS` numeric/date clamping & formatting (modes `5..=11`),
//! live `EM_GETSEL` partial sync + `-1` semantics, sibling `"msctls_updown32"`
//! spin buddy (auto wrap-around + manual `Event[1] 调节钮被按下`),
//! `IsNeedThisKey(VK_RETURN)`, `PropertyUpdateUi`, `LangCnv`,
//! 12 automatic common events via `ui_host`, and exact `CPIEdit v1/v2` wire parity.

use edk::abi::*;

#[cfg(windows)]
mod props;
#[cfg(windows)]
mod state;
#[cfg(windows)]
mod unit;
#[cfg(all(test, windows))]
mod tests;

#[cfg(windows)]
use unit::*;

static PROPERTIES: [UnitProperty; 29] = edk::edk_host_public_props![
    edk::edk_unit_prop!("内容", "context", PropertyKind::TEXT, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("边框", "border", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "", "无边框\0凹入式\0凸出式\0浅凹入式\0镜框式\0单线边框式\0"),
    edk::edk_unit_prop!("文本颜色", "TextColor", PropertyKind::COLOR, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("背景颜色", "BackColor", PropertyKind::COLOR_BACK, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("字体", "font", PropertyKind::FONT, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("隐藏选择", "HideSel", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "本属性指定失去输入焦点后是否还显示当前被选择的区域"),
    edk::edk_unit_prop!("最大允许长度", "MaxAllowLength", PropertyKind::INT, PropertyState::OS_WINDOWS, "本属性设置最大允许输入到本组件中的字符数目，如为0则输入字符数目不受限制。"),
    edk::edk_unit_prop!("是否允许多行", "AllowMultiLines", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "本属性设置本组件是否允许输入多行文本。"),
    edk::edk_unit_prop!("滚动条", "ScrollBar", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "滚动条只有在多行方式下才有效", "无\0横向滚动条\0纵向滚动条\0横向及纵向滚动条\0"),
    edk::edk_unit_prop!("对齐方式", "AlignMode", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "", "左对齐\0居中\0右对齐\0"),
    edk::edk_unit_prop!("输入方式", "InputMode", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "", "通常方式\0只读方式\0密码输入\0整数文本输入\0小数文本输入\0输入字节\0输入短整数\0输入整数\0输入长整数\0输入小数\0输入双精度小数\0输入日期时间\0"),
    edk::edk_unit_prop!("密码遮盖字符", "PasswordChar", PropertyKind::TEXT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::OS_WINDOWS.raw()), "本属性设置当输入方式为“密码输入”时输入字符后显示在输入框中的替代字符。"),
    edk::edk_unit_prop!("转换方式", "ConvertMode", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "", "无\0大写->小写\0小写->大写\0"),
    edk::edk_unit_prop!("调节器方式", "spin", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "调节器只有在单行方式下才有效", "无调节器\0自动调节器\0手动调节器\0"),
    edk::edk_unit_prop!("调节器底限值", "SpinMin", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::OS_WINDOWS.raw()), "只有在自动调节器方式下才有效，最小不能小于-32767"),
    edk::edk_unit_prop!("调节器上限值", "SpinMax", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::OS_WINDOWS.raw()), "只有在自动调节器方式下才有效，最大不能超过32767"),
    edk::edk_unit_prop!("起始选择位置", "SelStart", PropertyKind::INT, PropertyState::OS_WINDOWS, "返回或设置所选择文本的起始点；0 为位置 1 ，1 为位置 2，如此类推。如果没有文本被选中，则指出光标位置。如果设置位置时使用值 -1，则将当前光标位置移动到文本尾部"),
    edk::edk_unit_prop!("被选择字符数", "SelLength", PropertyKind::INT, PropertyState::OS_WINDOWS, "返回或设置所选择的字符数。如果设置字符数时使用值 -1，则选择文本框内的所有字符"),
    edk::edk_unit_prop!("被选择文本", "SelText", PropertyKind::TEXT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或替换当前所选择的文本"),
    edk::edk_unit_prop!("数据源", "DataSource", PropertyKind::DATA_SOURCE, PropertyState::OS_WINDOWS, "指定提供数据的数据源组件名"),
    edk::edk_unit_prop!("数据列", "DataCol", PropertyKind::DATA_COLUMN, PropertyState::OS_WINDOWS, "指定数据源中的数据列，可以是列名或以1开始的列序号文本"),
];

static EVENTS: [EventInfo2; 2] = [
    edk::edk_event2!("内容被改变", "当编辑框的内容被修改后即产生此事件"),
    edk::edk_event2!("调节钮被按下", "只有调节器方式为“手动调节器”时才会产生此事件", EventState(EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()), [
        edk::edk_event_arg2!("按钮值", "如果按下的是调节器的向上箭头按钮，参数值为 1，否则为 -1", EventArgState::NONE, SDT_INT),
    ], SDT_NULL),
];

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = EditBox,
    |id| {
        #[cfg(windows)]
        {
            match id {
                InterfaceId::CREATE_UNIT => Some(core::mem::transmute::<PfnCreateUnit, PfnInterface>(create_edit_box)),
                InterfaceId::PROPERTY_UPDATE_UI => Some(core::mem::transmute::<PfnPropertyUpdateUi, PfnInterface>(property_update_ui_edit_box)),
                InterfaceId::NOTIFY_PROPERTY_CHANGED => Some(core::mem::transmute::<PfnNotifyPropertyChanged, PfnInterface>(notify_property_changed_edit_box)),
                InterfaceId::GET_ALL_PROPERTY_DATA => Some(core::mem::transmute::<PfnGetAllPropertyData, PfnInterface>(get_all_property_data_edit_box)),
                InterfaceId::GET_PROPERTY_DATA => Some(core::mem::transmute::<PfnGetPropertyData, PfnInterface>(get_property_data_edit_box)),
                InterfaceId::IS_NEED_THIS_KEY => Some(core::mem::transmute::<PfnIsNeedThisKey, PfnInterface>(is_need_this_key_edit_box)),
                InterfaceId::LANG_CNV => Some(core::mem::transmute::<PfnLangCnv, PfnInterface>(lang_cnv_edit_box)),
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

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(4);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("编辑框"),
    eg_name: edk::cstr!("EditBox"),
    explain: core::ptr::null(),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 261,
    event_count: 2,
    event_begin: EVENTS.as_ptr(),
    property_count: 29,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
