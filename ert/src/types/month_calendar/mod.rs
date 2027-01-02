//! 数据类型 23「月历」 (MonthCalendar, `kind_tag = 0x4B00_0017`).

#[cfg(windows)]
use core::mem::transmute;

use edk::abi::*;

#[cfg(windows)]
mod props;
#[cfg(windows)]
mod state;
#[cfg(windows)]
mod unit;

#[cfg(windows)]
const MONTH_CALENDAR_KIND_TAG: u32 = 0x4B00_0017;

static PROPERTIES: [UnitProperty; 28] = edk::edk_host_public_props![
    edk::edk_unit_prop!("不显示今天", "NoToday", PropertyKind::BOOL, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("不圈注今天", "NoTodayCircel", PropertyKind::BOOL, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("开始星期首日", "StartOfWeek", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "", "星期一\0星期二\0星期三\0星期四\0星期五\0星期六\0星期日\0"),
    edk::edk_unit_prop!("显示星期序号", "ShowWeekNumbers", PropertyKind::BOOL, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("滚动月数", "ScrollRate", PropertyKind::INT, PropertyState::OS_WINDOWS, "本属性指定当按下滚动按钮改变当前显示月时，一次跳过的月的数目"),
    edk::edk_unit_prop!("今天", "today", PropertyKind::DATE_TIME, PropertyState::OS_WINDOWS, "指定现行日期，如果不设定，则自动取系统时间中记录的现行日期"),
    edk::edk_unit_prop!("最小日期", "MinDate", PropertyKind::DATE_TIME, PropertyState::OS_WINDOWS, "指定能被显示的最小日期"),
    edk::edk_unit_prop!("最大日期", "MaxDate", PropertyKind::DATE_TIME, PropertyState::OS_WINDOWS, "指定能被显示的最大日期"),
    edk::edk_unit_prop!("允许选择多天", "AllowMultiSel", PropertyKind::BOOL, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("最多选择天数", "MaxSelCount", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::OS_WINDOWS.raw()), ""),
    edk::edk_unit_prop!("首选择日", "MinSelDay", PropertyKind::DATE_TIME, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::OS_WINDOWS.raw()), "指定现行被选择区域的首日期。如果不允许选择多天，则本属性指定现行被选择的日期"),
    edk::edk_unit_prop!("尾选择日", "MaxSelDay", PropertyKind::DATE_TIME, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::OS_WINDOWS.raw()), "指定现行被选择区域的尾日期。如果不允许选择多天，则本属性无效"),
    edk::edk_unit_prop!("字体", "font", PropertyKind::FONT, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("文本颜色", "TextColor", PropertyKind::COLOR, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("背景颜色", "BackColor", PropertyKind::COLOR_BACK, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("内背景颜色", "MonthBackColor", PropertyKind::COLOR_BACK, PropertyState::OS_WINDOWS, "指定用来实际显示月历部分的背景颜色"),
    edk::edk_unit_prop!("标题颜色", "TitleColor", PropertyKind::COLOR, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("标题背景颜色", "TitleBackColor", PropertyKind::COLOR_BACK, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("非本月颜色", "TrailingColor", PropertyKind::COLOR, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("边框", "border", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "", "无边框\0凹入式\0凸出式\0浅凹入式\0镜框式\0单线边框式\0"),
];

static EVENTS: [EventInfo2; 1] = [
    edk::edk_event2!("选择日期被改变", "当现行被选择的日期或区域被改变后产生此事件"),
];

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = MonthCalendar,
    |id| {
        #[cfg(windows)]
        {
            match id {
                InterfaceId::CREATE_UNIT => {
                    Some(transmute::<PfnCreateUnit, PfnInterface>(
                        unit::create_month_calendar,
                    ))
                }
                InterfaceId::NOTIFY_PROPERTY_CHANGED => {
                    Some(transmute::<PfnNotifyPropertyChanged, PfnInterface>(
                        unit::notify_property_changed_month_calendar,
                    ))
                }
                InterfaceId::GET_ALL_PROPERTY_DATA => {
                    Some(transmute::<PfnGetAllPropertyData, PfnInterface>(
                        unit::get_all_property_data_month_calendar,
                    ))
                }
                InterfaceId::GET_PROPERTY_DATA => {
                    Some(transmute::<PfnGetPropertyData, PfnInterface>(
                        unit::get_property_data_month_calendar,
                    ))
                }
                InterfaceId::LANG_CNV => {
                    Some(transmute::<PfnLangCnv, PfnInterface>(
                        unit::lang_cnv_month_calendar,
                    ))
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

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(23);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("月历"),
    eg_name: edk::cstr!("MonthCalendar"),
    explain: core::ptr::null(),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(
        DataTypeState::WINDOW_UNIT.raw()
            | DataTypeState::CANNOT_GET_FOCUS.raw()
            | DataTypeState::OS_WIN.raw(),
    ),
    unit_bmp_id: 1018,
    event_count: 1,
    event_begin: EVENTS.as_ptr(),
    property_count: 28,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
