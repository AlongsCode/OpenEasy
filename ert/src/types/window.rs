//! 数据类型 0「窗口」 (window) — Pure-Win32 `WTWindow` (`type_id = 0 / 0x00010001`).

#[cfg(windows)]
use core::mem::transmute;

use edk::abi::*;

#[cfg(windows)]
mod helpers;
#[cfg(windows)]
mod props;
#[cfg(windows)]
mod state;
#[cfg(windows)]
mod unit;
#[cfg(windows)]
mod wnd_proc;
#[cfg(all(test, windows))]
mod tests;

#[cfg(windows)]
use unit::*;

static PROPERTIES: [UnitProperty; 32] = edk::edk_host_public_props![
    edk::edk_unit_prop!("标题", "caption", PropertyKind::TEXT, PropertyState::OS_WINDOWS, "本属性指定窗口的标题文本"),
    edk::edk_unit_prop!("边框", "border", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "本属性指定窗口边框的类型", "无边框\0普通可调边框\0普通固定边框\0窄标题可调边框\0窄标题固定边框\0镜框式可调边框\0镜框式固定边框\0"),
    edk::edk_unit_prop!("底色", "BackColor", PropertyKind::COLOR_BACK, PropertyState::OS_WINDOWS, "本属性指定窗口背景的颜色"),
    edk::edk_unit_prop!("底图", "BackPic", PropertyKind::PIC, PropertyState::OS_WINDOWS, "本属性指定显示在窗口背景上的图片"),
    edk::edk_unit_prop!("底图方式", "BackPicMode", PropertyKind::PICK_INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::OS_WINDOWS.raw()), "如果设定了底图，本属性指定窗口背景上底图的显示方式", "图片居左上\0图片平铺\0图片居中\0缩放图片\0"),
    edk::edk_unit_prop!("背景音乐", "BackMusic", PropertyKind::MUSIC, PropertyState::OS_WINDOWS, "本属性指定当窗口调入时自动开始播放的音乐"),
    edk::edk_unit_prop!("播放次数", "PlayCount", PropertyKind::PICK_INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::OS_WINDOWS.raw()), "本属性指定背景音乐的播放次数", "循环播放\0仅播放一次\0不播放\0"),
    edk::edk_unit_prop!("控制按钮", "CtrlBtn", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "本属性设置是否显示窗口上的所有控制按钮及窗口控制菜单"),
    edk::edk_unit_prop!("最大化按钮", "MaxBtn", PropertyKind::BOOL, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::OS_WINDOWS.raw()), "本属性设置是否显示窗口右上角的最大化或还原按钮"),
    edk::edk_unit_prop!("最小化按钮", "MinBtn", PropertyKind::BOOL, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::OS_WINDOWS.raw()), "本属性设置是否显示窗口右上角的最小化按钮"),
    edk::edk_unit_prop!("位置", "pos", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "本属性设置窗口的位置及状态。注意如果欲设置为“最大化”，“边框”属性必须不为固定类边框", "通常\0居中\0最小化\0最大化\0"),
    edk::edk_unit_prop!("可否移动", "CanMove", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "本属性设置窗口位置能否被移动"),
    edk::edk_unit_prop!("图标", "icon", PropertyKind::ICON, PropertyState::OS_WINDOWS, "本属性设置窗口左上角所显示的图标"),
    edk::edk_unit_prop!("回车下移焦点", "EnterToNext", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "本属性如果设置为真，运行时当用户在本窗口上按下回车键后，将自动将当前焦点转移到下一个组件。本属性如果设置为假，当用户在本窗口上按下回车键后，将等同于按下具有“默认”属性的按钮"),
    edk::edk_unit_prop!("Esc键关闭", "EscClose", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "本属性设置运行时用户是否可以用 Esc 键关闭本窗口"),
    edk::edk_unit_prop!("F1键打开帮助", "F1OpenHelp", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "本属性设置运行时用户是否可以用 F1 键打开有关本窗口的帮助信息"),
    edk::edk_unit_prop!("帮助文件名", "HelpFileName", PropertyKind::FILE_NAME, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::OS_WINDOWS.raw()), "指定欲打开帮助文件的名称，如果没有指定帮助文件，将使用默认帮助文件名称，即本易程序的文件名称（不含其后缀）＋“.hlp”后缀", "请输入帮助文件的名称：\0帮助文件 (*.hlp)|*.hlp\0hlp\00"),
    edk::edk_unit_prop!("帮助标志值", "HelpContext", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::OS_WINDOWS.raw()), "用于在帮助文件中指定相应的帮助标志数值。本属性如果为零，则显示帮助主题"),
    edk::edk_unit_prop!("在任务条中显示", "ShowInTaskBar", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "设置本窗口是否出现在 Windows 系统的任务条中"),
    edk::edk_unit_prop!("随意移动", "HitMove", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "设置当用户在窗口上任何位置按下鼠标左键后是否进入窗口整体移动模式。注意如果本属性设置为真，则在本窗口及其中所有不能接收输入焦点的子组件上均不能再接收到“鼠标左键被按下”和“鼠标左键被放开”事件"),
    edk::edk_unit_prop!("外形", "shape", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "设置窗口的外形", "矩形\0椭圆\0圆角矩形\0环\0正三角\0倒三角\0左三角\0右三角\0平行四边形\0五边形\0六边形\0梯形\0菱形\0五角星\0十字星\0闪电形\0爆炸形1\0爆炸形2\0燕尾\0折角矩形\0左箭头\0右箭头\0上箭头\0下箭头\0左右箭头\0上下箭头\0十字箭头\0丁字箭头\0燕尾箭头\0五边形箭头\0"),
    edk::edk_unit_prop!("总在最前", "Topmost", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "设置本窗口永远位于其它窗口的前面"),
    edk::edk_unit_prop!("保持标题条激活", "KeepTitleBarActive", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "如果希望本窗口在非激活状态下其标题条仍然与激活状态时相同，请设置本属性为真"),
    edk::edk_unit_prop!("窗口类名", "ClassName", PropertyKind::TEXT, PropertyState::OS_WINDOWS, "指定本窗口在创建时所使用的窗口类名。本属性仅设计时设置有效"),
];

static EVENTS: [EventInfo2; 13] = [
    edk::edk_event2!("创建完毕", "当窗口及其中的所有组件均被创建后在显示之前产生此事件，用户可以在响应此事件期间做一些初始化工作。本事件为该窗口的第一个事件"),
    edk::edk_event2!("可否被关闭", "在窗口及计算机被关闭之前产生此事件，用于询问该关闭操作是否允许被继续。如果返回假则不允许关闭，返回真或不返回值允许关闭", EventState(EventState::RETURN_BOOL.raw() | EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()), SDT_BOOL),
    edk::edk_event2!("将被销毁", "当窗口将被销毁前产生此事件。窗口被销毁后所有对此窗口及其内部组件的修改都将被作废"),
    edk::edk_event2!("位置被改变", "当窗口的位置被改变时产生此事件"),
    edk::edk_event2!("尺寸被改变", "当窗口的尺寸被改变后产生此事件"),
    edk::edk_event2!("被激活", "当窗口转换为激活状态时产生此事件"),
    edk::edk_event2!("被取消激活", "当窗口转换为非激活状态时产生此事件"),
    edk::edk_event2!("空闲", "当系统正处于空闲状态时产生此事件，用户可以在响应此事件时做一些后台处理工作。如果事件处理子程序返回假或者不返回值，在此次空闲期间系统将不再产生空闲事件（可以降低 CPU 占用率）。如果返回真，系统将继续产生空闲事件", EventState(EventState::RETURN_BOOL.raw() | EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()), [
        edk::edk_event_arg2!("已空闲时间", "指示自系统本次进入空闲状态后到现在所经过的空闲时间，单位为毫秒。用户程序在空闲状态下所进行的大工作量操作最好等到此值较大时进行", EventArgState::NONE, SDT_INT),
    ], SDT_BOOL),
    edk::edk_event2!("首次激活", "当窗口创建完毕后被首次激活显示时产生此事件，在此事件及此事件后用户可以开始在窗口内的画板组件上写出内容"),
    edk::edk_event2!("托盘事件", "当用户用鼠标单击或双击本窗口对象“置托盘图标”方法所设置的图标后即产生本事件", EventState(EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()), [
        edk::edk_event_arg2!("操作类型", "指示用户操作类型，可能为的值为：1、#单击左键；2、#双击；3、#单击右键", EventArgState::NONE, SDT_INT),
    ], SDT_NULL),
    edk::edk_event2!("被显示", "当窗口被显示时产生此事件"),
    edk::edk_event2!("被隐藏", "当窗口被隐藏时产生此事件"),
    edk::edk_event2!("窗口可否被关闭", "在窗口被关闭之前产生此事件，用于询问窗口可否被关闭。如果返回假则不允许窗口被关闭，返回真或不返回值允许关闭", EventState(EventState::RETURN_BOOL.raw() | EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()), SDT_BOOL),
];

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = window,
    |id| {
        #[cfg(windows)]
        {
            match id {
                InterfaceId::CREATE_UNIT => {
                    Some(transmute::<PfnCreateUnit, PfnInterface>(create_winform))
                }
                InterfaceId::PROPERTY_UPDATE_UI => {
                    Some(transmute::<PfnPropertyUpdateUi, PfnInterface>(
                        property_update_ui_winform,
                    ))
                }
                InterfaceId::NOTIFY_PROPERTY_CHANGED => {
                    Some(transmute::<PfnNotifyPropertyChanged, PfnInterface>(
                        notify_property_changed_winform,
                    ))
                }
                InterfaceId::GET_ALL_PROPERTY_DATA => {
                    Some(transmute::<PfnGetAllPropertyData, PfnInterface>(
                        get_all_property_data_winform,
                    ))
                }
                InterfaceId::GET_PROPERTY_DATA => {
                    Some(transmute::<PfnGetPropertyData, PfnInterface>(
                        get_property_data_winform,
                    ))
                }
                InterfaceId::GET_ICON_PROPERTY_DATA => {
                    Some(transmute::<PfnGetIconPropertyData, PfnInterface>(
                        get_icon_property_data_winform,
                    ))
                }
                InterfaceId::IS_NEED_THIS_KEY => {
                    Some(transmute::<PfnIsNeedThisKey, PfnInterface>(
                        is_need_this_key_winform,
                    ))
                }
                InterfaceId::LANG_CNV => {
                    Some(transmute::<PfnLangCnv, PfnInterface>(lang_cnv_winform))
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

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(0);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("窗口"),
    eg_name: edk::cstr!("window"),
    explain: edk::cstr!("本类型对象的方法被除开功能型外所有的窗口组件共享"),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::CONTAINER.raw() | DataTypeState::OS_WIN.raw() | 0x10u32),
    unit_bmp_id: 0,
    event_count: 13,
    event_begin: EVENTS.as_ptr(),
    property_count: 32,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
