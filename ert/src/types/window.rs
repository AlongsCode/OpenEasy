//! 数据类型 0「窗口」 (window) — Pure-Win32 `WTWindow` (`type_id = 0 / 0x00010001`).

use core::ffi::{c_char, c_void};
use core::mem::{size_of, transmute, zeroed};
use core::ptr;

use edk::abi::*;

#[cfg(windows)]
use crate::runtime::image;
#[cfg(windows)]
use crate::runtime::ui_common::{
    apply_lang_cnv_string, bytes_to_hglobal, create_hbitmap_premul, create_hicon_from_bytes,
    create_window_utf8, cstr_to_string, draw_image_mode, ensure_hide_owner_window,
    ensure_window_class_registered, fire_unit_event_full, handle_container_reflect, kind_tag,
    modify_ex_style, modify_style, resolve_back_color, set_blob_from_prop, w32,
    write_cstring_cache, PropReader, PropWriter, ScopedHBitmap, ScopedHIcon, CLR_DEFAULT,
    K_MSG_DESTROY_FORM, K_MSG_DIALOG_KEY, K_MSG_SET_TOPMOST, K_MSG_SET_TRAY_ICON,
    K_MSG_TRAY_CALLBACK,
};
#[cfg(windows)]
use crate::runtime::ui_host;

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

// 1. Binary Property Struct (Exact CPIWinForm v1..v6 Wire Layout)

#[cfg(windows)]
#[derive(Clone, Debug, PartialEq, Eq)]
struct WinFormProps {
    title: String,
    border: i32,
    back_color: u32,
    back_pic: Vec<u8>,
    back_pic_mode: i32,
    max_btn: i32,
    min_btn: i32,
    ctrl_btn: i32,
    start_pos: i32,
    movable: i32,
    icon: Vec<u8>,
    bg_music: Vec<u8>,
    play_times: i32,
    enter_move_focus: i32,
    esc_close: i32,
    f1_help: i32,
    help_file_name: String,
    help_flags: i32,
    show_in_taskbar: i32,
    free_move: i32,
    shape: i32,
    topmost: i32,
    keep_title_bar_active: i32,
    window_class: String,
}

#[cfg(windows)]
impl Default for WinFormProps {
    fn default() -> Self {
        Self {
            title: String::new(),
            border: 2, // 普通固定边框
            back_color: CLR_DEFAULT,
            back_pic: Vec::new(),
            back_pic_mode: 1, // 图片平铺
            max_btn: 0,
            min_btn: 1,
            ctrl_btn: 1,
            start_pos: 1, // 居中
            movable: 1,
            icon: Vec::new(),
            bg_music: Vec::new(),
            play_times: 0, // 循环播放
            enter_move_focus: 0,
            esc_close: 1,
            f1_help: 0,
            help_file_name: String::new(),
            help_flags: 0,
            show_in_taskbar: 1,
            free_move: 0,
            shape: 0, // 矩形
            topmost: 0,
            keep_title_bar_active: 0,
            window_class: String::new(),
        }
    }
}

#[cfg(windows)]
impl WinFormProps {
    fn reset(&mut self) {
        *self = Self::default();
    }

    fn load(&mut self, data: *const u8, size: i32) -> bool {
        self.reset();
        if data.is_null() || size <= 0 {
            return true;
        }
        let mut rd = unsafe { PropReader::from_raw(data, size) };
        let Some(version) = rd.read_u32() else {
            self.reset();
            return false;
        };
        if version > 6 {
            self.reset();
            return false;
        }
        if let Some(v) = rd.read_i32() {
            self.border = v;
        }
        if let Some(v) = rd.read_i32() {
            self.back_pic_mode = v;
        }
        if let Some(v) = rd.read_u32() {
            self.back_color = v;
        }
        if let Some(v) = rd.read_i32() {
            self.max_btn = v;
        }
        if let Some(v) = rd.read_i32() {
            self.min_btn = v;
        }
        if let Some(v) = rd.read_i32() {
            self.ctrl_btn = v;
        }
        if let Some(v) = rd.read_i32() {
            self.start_pos = v;
        }
        if let Some(v) = rd.read_i32() {
            self.movable = v;
        }
        if let Some(v) = rd.read_i32() {
            self.play_times = v;
        }
        if let Some(v) = rd.read_i32() {
            self.enter_move_focus = v;
        }
        if let Some(v) = rd.read_i32() {
            self.esc_close = v;
        }
        if let Some(v) = rd.read_i32() {
            self.f1_help = v;
        }
        if let Some(v) = rd.read_i32() {
            self.help_flags = v;
        }
        if version >= 2 {
            if let Some(v) = rd.read_i32() {
                self.show_in_taskbar = v;
            }
        }
        if version >= 3 {
            if let Some(v) = rd.read_i32() {
                self.free_move = v;
            }
            if let Some(v) = rd.read_i32() {
                self.shape = v;
            }
        }
        if version >= 4 {
            if let Some(v) = rd.read_i32() {
                self.topmost = v;
            }
        }
        if version >= 5 {
            if let Some(v) = rd.read_i32() {
                self.keep_title_bar_active = v;
            }
        }
        if version == 6 {
            if let Some(s) = rd.read_string(true) {
                self.window_class = s;
            }
        }
        if let Some(b) = rd.read_blob() {
            self.back_pic = b;
        }
        if let Some(b) = rd.read_blob() {
            self.icon = b;
        }
        if let Some(b) = rd.read_blob() {
            self.bg_music = b;
        }
        if let Some(s) = rd.read_string(true) {
            self.title = s;
        }
        if let Some(s) = rd.read_string(true) {
            self.help_file_name = s;
        }
        if !rd.is_ok() {
            self.reset();
            return false;
        }
        true
    }

    fn save(&self, wr: &mut PropWriter) {
        wr.write_u32(6);
        wr.write_i32(self.border);
        wr.write_i32(self.back_pic_mode);
        wr.write_u32(self.back_color);
        wr.write_i32(self.max_btn);
        wr.write_i32(self.min_btn);
        wr.write_i32(self.ctrl_btn);
        wr.write_i32(self.start_pos);
        wr.write_i32(self.movable);
        wr.write_i32(self.play_times);
        wr.write_i32(self.enter_move_focus);
        wr.write_i32(self.esc_close);
        wr.write_i32(self.f1_help);
        wr.write_i32(self.help_flags);
        wr.write_i32(self.show_in_taskbar);
        wr.write_i32(self.free_move);
        wr.write_i32(self.shape);
        wr.write_i32(self.topmost);
        wr.write_i32(self.keep_title_bar_active);
        wr.write_string(&self.window_class);
        wr.write_blob(&self.back_pic);
        wr.write_blob(&self.icon);
        wr.write_blob(&self.bg_music);
        wr.write_string(&self.title);
        wr.write_string(&self.help_file_name);
    }
}

// 2. Predefined Normalized Window Shape Polygons (`shape = 4..=29`)

#[cfg(windows)]
static SHAPE_COORDS: [u16; 460] = [
    // 0  shape=4   4pts
    0x3FFF, 0x0000, 0x7FFF, 0x7FFF, 0x0000, 0x7FFF, 0x3FFF, 0x0000,
    // 1  shape=5   3pts
    0x0000, 0x0000, 0x7FFF, 0x0000, 0x3FFF, 0x7FFF,
    // 2  shape=6   3pts
    0x0000, 0x0000, 0x7FFF, 0x7FFF, 0x0000, 0x7FFF,
    // 3  shape=7   3pts
    0x7FFF, 0x0000, 0x7FFF, 0x7FFF, 0x0000, 0x7FFF,
    // 4  shape=8   4pts
    0x2AAA, 0x0000, 0x7FFF, 0x0000, 0x5555, 0x7FFF, 0x0000, 0x7FFF,
    // 5  shape=9   5pts
    0x3FFF, 0x0000, 0x7FFF, 0x2FFF, 0x6AAA, 0x7FFF, 0x1555, 0x7FFF, 0x0000, 0x2FFF,
    // 6  shape=10  6pts
    0x1FFF, 0x0000, 0x6000, 0x0000, 0x7FFF, 0x3FFF, 0x6000, 0x7FFF, 0x1FFF, 0x7FFF, 0x0000, 0x3FFF,
    // 7  shape=11  4pts
    0x2AAA, 0x0000, 0x5555, 0x0000, 0x7FFF, 0x7FFF, 0x0000, 0x7FFF,
    // 8  shape=12  4pts
    0x3FFF, 0x0000, 0x7FFF, 0x3FFF, 0x3FFF, 0x7FFF, 0x0000, 0x3FFF,
    // 9  shape=13 10pts
    0x3FFF, 0x0000, 0x31EB, 0x31EB, 0x0000, 0x31EB, 0x27AD, 0x4F5B, 0x1999, 0x7FFF,
    0x3FFF, 0x63D6, 0x6665, 0x7FFF, 0x5851, 0x4F5B, 0x7FFF, 0x31EB, 0x4E13, 0x31EB,
    // 10 shape=14  8pts
    0x3FFF, 0x0000, 0x3332, 0x3332, 0x0000, 0x3FFF, 0x3332, 0x4CCC,
    0x3FFF, 0x7FFF, 0x4CCC, 0x4CCC, 0x7FFF, 0x3FFF, 0x4CCC, 0x3332,
    // 11 shape=15 11pts
    0x3000, 0x0000, 0x0000, 0x1555, 0x2AAA, 0x3555, 0x1FFF, 0x3AAA, 0x4554, 0x5554, 0x3AAA, 0x5AA9,
    0x7FFF, 0x7FFF, 0x5554, 0x4AA9, 0x5FFE, 0x4554, 0x3FFF, 0x2AA9, 0x4AA9, 0x2554,
    // 12 shape=16 24pts
    0x028F, 0x0F5C, 0x1999, 0x2CCC, 0x0000, 0x3332, 0x1333, 0x4665, 0x0000, 0x5709, 0x2147, 0x5332,
    0x1C28, 0x67AD, 0x2E14, 0x5C28, 0x3332, 0x7FFF, 0x3EB7, 0x5851, 0x4E13, 0x7479, 0x5332, 0x5709,
    0x7709, 0x7709, 0x63D6, 0x4CCC, 0x7FFF, 0x4E13, 0x68F4, 0x3D70, 0x7D6F, 0x30A3, 0x63D6, 0x2B84,
    0x6B84, 0x1AE1, 0x5332, 0x1FFF, 0x5709, 0x0000, 0x3FFF, 0x2147, 0x31EB, 0x0E14, 0x2A3D, 0x251E,
    // 13 shape=17 28pts
    0x5851, 0x0000, 0x428E, 0x1999, 0x3999, 0x0B85, 0x3332, 0x2666, 0x1999, 0x170A, 0x1FFF, 0x2E14,
    0x0666, 0x30A3, 0x170A, 0x451E, 0x0000, 0x4CCC, 0x1333, 0x5AE0, 0x07AE, 0x6A3C, 0x1C28, 0x6B84,
    0x1C28, 0x7FFF, 0x2CCC, 0x6B84, 0x3332, 0x7332, 0x3AE0, 0x6665, 0x47AD, 0x7332, 0x48F5, 0x5EB7,
    0x5998, 0x67AD, 0x5851, 0x55C1, 0x6F5B, 0x68F4, 0x6146, 0x48F5, 0x6B84, 0x428E, 0x651D, 0x3709,
    0x7FFF, 0x27AD, 0x6146, 0x2666, 0x68F4, 0x1333, 0x5709, 0x228F,
    // 14 shape=18  6pts
    0x7FFF, 0x3FFF, 0x4924, 0x0000, 0x0000, 0x0000, 0x36DB, 0x3FFF, 0x0000, 0x7FFF, 0x4924, 0x7FFF,
    // 15 shape=19  5pts
    0x1999, 0x0000, 0x0000, 0x1999, 0x0000, 0x7FFF, 0x7FFF, 0x7FFF, 0x7FFF, 0x0000,
    // 16 shape=20  7pts
    0x7FFF, 0x1FFF, 0x7FFF, 0x6000, 0x1FFF, 0x6000, 0x1FFF, 0x7FFF, 0x0000, 0x3FFF, 0x1FFF, 0x0000, 0x1FFF, 0x1FFF,
    // 17 shape=21  7pts
    0x0000, 0x1FFF, 0x0000, 0x6000, 0x6000, 0x6000, 0x6000, 0x7FFF, 0x7FFF, 0x3FFF, 0x6000, 0x0000, 0x6000, 0x1FFF,
    // 18 shape=22  7pts
    0x6000, 0x7FFF, 0x1FFF, 0x7FFF, 0x1FFF, 0x1FFF, 0x0000, 0x1FFF, 0x3FFF, 0x0000, 0x7FFF, 0x1FFF, 0x6000, 0x1FFF,
    // 19 shape=23  7pts
    0x6000, 0x0000, 0x1FFF, 0x0000, 0x1FFF, 0x6000, 0x0000, 0x6000, 0x3FFF, 0x7FFF, 0x7FFF, 0x6000, 0x6000, 0x6000,
    // 20 shape=24 10pts
    0x6000, 0x1FFF, 0x6000, 0x0000, 0x7FFF, 0x3FFF, 0x6000, 0x7FFF, 0x6000, 0x6000, 0x1FFF, 0x6000,
    0x1FFF, 0x7FFF, 0x0000, 0x3FFF, 0x1FFF, 0x0000, 0x1FFF, 0x1FFF,
    // 21 shape=25 10pts
    0x6000, 0x6000, 0x7FFF, 0x6000, 0x3FFF, 0x7FFF, 0x0000, 0x6000, 0x1FFF, 0x6000, 0x1FFF, 0x1FFF,
    0x0000, 0x1FFF, 0x3FFF, 0x0000, 0x7FFF, 0x1FFF, 0x6000, 0x1FFF,
    // 22 shape=26 24pts
    0x3FFF, 0x0000, 0x2666, 0x1999, 0x3332, 0x1999, 0x3332, 0x3332, 0x1999, 0x3332, 0x1999, 0x2666,
    0x0000, 0x3FFF, 0x1999, 0x5999, 0x1999, 0x4CCD, 0x3332, 0x4CCD, 0x3332, 0x6666, 0x2666, 0x6666,
    0x3FFF, 0x7FFF, 0x5999, 0x6666, 0x4CCD, 0x6666, 0x4CCD, 0x4CCD, 0x6666, 0x4CCD, 0x6666, 0x5999,
    0x7FFF, 0x3FFF, 0x6666, 0x2666, 0x6666, 0x3332, 0x4CCD, 0x3332, 0x4CCD, 0x1999, 0x5999, 0x1999,
    // 23 shape=27 17pts
    0x3FFF, 0x0000, 0x2666, 0x2492, 0x3332, 0x2492, 0x3332, 0x4924, 0x1999, 0x4924, 0x1999, 0x36DB,
    0x0000, 0x5B6D, 0x1999, 0x7FFF, 0x1999, 0x6DB6, 0x6665, 0x6DB6, 0x6665, 0x7FFF, 0x7FFF, 0x5B6D,
    0x6665, 0x36DB, 0x6665, 0x4924, 0x4CCC, 0x4924, 0x4CCC, 0x2492, 0x5998, 0x2492,
    // 24 shape=28  8pts
    0x0000, 0x1FFF, 0x0FFF, 0x3FFF, 0x0000, 0x6000, 0x6000, 0x6000,
    0x6000, 0x7FFF, 0x7FFF, 0x3FFF, 0x6000, 0x0000, 0x6000, 0x1FFF,
    // 25 shape=29  5pts
    0x7FFF, 0x3FFF, 0x4924, 0x0000, 0x0000, 0x0000, 0x0000, 0x7FFF, 0x4924, 0x7FFF,
];

#[cfg(windows)]
static SHAPE_OFFSETS: [usize; 26] = [
    0, 8, 14, 20, 26, 34, 44, 56, 64, 72, 92, 108, 130, 178, 234, 246, 256, 270, 284, 298, 312,
    332, 352, 400, 434, 450,
];

#[cfg(windows)]
static SHAPE_POINTS: [usize; 26] = [
    4, 3, 3, 3, 4, 5, 6, 4, 4, 10, 8, 11, 24, 28, 6, 5, 7, 7, 7, 7, 10, 10, 24, 17, 8, 5,
];

// 3. Win32 Helpers for Window Class, Dialog Focus, and Button Lookup

#[cfg(windows)]
fn ensure_winform_class_registered(requested: &str) -> String {
    let cls_style = w32::CS_VREDRAW | w32::CS_HREDRAW | w32::CS_DBLCLKS;
    let null_brush = unsafe { w32::GetStockObject(w32::NULL_BRUSH) };
    let target = if requested.is_empty() {
        "WTWindow"
    } else {
        requested
    };
    if ensure_window_class_registered(target, cls_style, null_brush) {
        return target.to_owned();
    }
    if target != "WTWindow" && ensure_window_class_registered("WTWindow", cls_style, null_brush) {
        return "WTWindow".to_owned();
    }
    target.to_owned()
}

#[cfg(windows)]
fn wide_eq_ascii_ignore_case(wide: &[u16], ascii: &[u8]) -> bool {
    if wide.len() != ascii.len() {
        return false;
    }
    for (&w, &a) in wide.iter().zip(ascii.iter()) {
        if w > 0x7F {
            return false;
        }
        if (w as u8).to_ascii_lowercase() != a.to_ascii_lowercase() {
            return false;
        }
    }
    true
}

#[cfg(windows)]
unsafe fn is_push_button_hwnd(hwnd: Handle) -> bool {
    if hwnd.is_null() || w32::IsWindow(hwnd) == 0 {
        return false;
    }
    let mut cls = [0u16; 32];
    let n = w32::GetClassNameW(hwnd, cls.as_mut_ptr(), cls.len() as i32);
    if n != 6 || !wide_eq_ascii_ignore_case(&cls[..6], b"Button") {
        return false;
    }
    let bs = (w32::get_window_long_ptr(hwnd, w32::GWL_STYLE) as u32) & w32::BS_TYPEMASK;
    bs == w32::BS_PUSHBUTTON || bs == w32::BS_DEFPUSHBUTTON
}

#[cfg(windows)]
unsafe fn is_focusable_child_hwnd(hwnd: Handle) -> bool {
    if hwnd.is_null()
        || w32::IsWindow(hwnd) == 0
        || w32::IsWindowVisible(hwnd) == 0
        || w32::IsWindowEnabled(hwnd) == 0
    {
        return false;
    }
    let style = w32::get_window_long_ptr(hwnd, w32::GWL_STYLE) as u32;
    if (style & w32::WS_TABSTOP) != 0 {
        return true;
    }
    let mut cls = [0u16; 64];
    let n = w32::GetClassNameW(hwnd, cls.as_mut_ptr(), cls.len() as i32);
    if n <= 0 {
        return false;
    }
    let name = &cls[..n as usize];
    wide_eq_ascii_ignore_case(name, b"Edit")
        || wide_eq_ascii_ignore_case(name, b"Button")
        || wide_eq_ascii_ignore_case(name, b"ComboBox")
        || wide_eq_ascii_ignore_case(name, b"ListBox")
        || wide_eq_ascii_ignore_case(name, b"SysListView32")
        || wide_eq_ascii_ignore_case(name, b"SysTreeView32")
}

#[cfg(windows)]
unsafe extern "system" fn enum_default_button_proc(h_child: w32::HWND, lp: w32::LPARAM) -> w32::BOOL {
    let found = &mut *(lp as *mut Handle);
    if w32::IsWindowVisible(h_child) == 0 || w32::IsWindowEnabled(h_child) == 0 {
        return 1;
    }
    let mut cls = [0u16; 32];
    let n = w32::GetClassNameW(h_child, cls.as_mut_ptr(), cls.len() as i32);
    if n == 6 && wide_eq_ascii_ignore_case(&cls[..6], b"Button") {
        let bs = (w32::get_window_long_ptr(h_child, w32::GWL_STYLE) as u32) & w32::BS_TYPEMASK;
        if bs == w32::BS_DEFPUSHBUTTON {
            *found = h_child;
            return 0;
        }
    }
    1
}

#[cfg(windows)]
unsafe fn find_default_button_child(h_form: Handle) -> Handle {
    let mut found: Handle = ptr::null_mut();
    w32::EnumChildWindows(
        h_form,
        enum_default_button_proc,
        (&mut found as *mut Handle) as w32::LPARAM,
    );
    found
}

#[cfg(windows)]
unsafe extern "system" fn enum_focusable_children_proc(
    h_child: w32::HWND,
    lp: w32::LPARAM,
) -> w32::BOOL {
    let list = &mut *(lp as *mut Vec<Handle>);
    if is_focusable_child_hwnd(h_child) {
        list.push(h_child);
    }
    1
}

#[cfg(windows)]
unsafe fn skip_focus_child(h_form: Handle, current: Handle, forward: bool) -> bool {
    if h_form.is_null() || w32::IsWindow(h_form) == 0 {
        return false;
    }
    let start = if !current.is_null() && current != h_form && w32::IsChild(h_form, current) != 0 {
        current
    } else {
        ptr::null_mut()
    };
    let next = w32::GetNextDlgTabItem(h_form, start, if forward { 0 } else { 1 });
    if !next.is_null()
        && next != current
        && w32::IsWindowVisible(next) != 0
        && w32::IsWindowEnabled(next) != 0
    {
        w32::SetFocus(next);
        return true;
    }

    let mut candidates: Vec<Handle> = Vec::new();
    w32::EnumChildWindows(
        h_form,
        enum_focusable_children_proc,
        (&mut candidates as *mut Vec<Handle>) as w32::LPARAM,
    );
    if candidates.is_empty() {
        return false;
    }
    let len = candidates.len();
    let mut target_idx = if forward { 0 } else { len - 1 };
    for (i, &c) in candidates.iter().enumerate() {
        if c == current {
            target_idx = if forward {
                (i + 1) % len
            } else {
                (i + len - 1) % len
            };
            break;
        }
    }
    let target = candidates[target_idx];
    if target.is_null() || target == current {
        return false;
    }
    w32::SetFocus(target);
    true
}

// 4. Pure-Rust WinFormState & Painting / Styling / Shape Methods

#[cfg(windows)]
struct WinFormState {
    hwnd: Handle,
    form_id: u32,
    unit_id: u32,
    in_design_mode: bool,
    props: WinFormProps,
    design_wnd: Handle,
    user_parent_wnd: Handle,
    has_activated: bool,
    has_tray_icon: bool,
    icon_big: ScopedHIcon,
    icon_small: ScopedHIcon,
    tray_icon: ScopedHIcon,
    back_pic_bmp: ScopedHBitmap,
    back_pic_w: i32,
    back_pic_h: i32,
    back_pic_has_alpha: bool,
    title_cache: Vec<u8>,
    help_file_cache: Vec<u8>,
    window_class_cache: Vec<u8>,
}

#[cfg(windows)]
impl WinFormState {
    fn new(
        props: WinFormProps,
        form_id: u32,
        unit_id: u32,
        design_wnd: Handle,
        user_parent_wnd: Handle,
        in_design_mode: bool,
    ) -> Self {
        Self {
            hwnd: ptr::null_mut(),
            form_id,
            unit_id,
            in_design_mode,
            props,
            design_wnd,
            user_parent_wnd,
            has_activated: false,
            has_tray_icon: false,
            icon_big: ScopedHIcon::default(),
            icon_small: ScopedHIcon::default(),
            tray_icon: ScopedHIcon::default(),
            back_pic_bmp: ScopedHBitmap::default(),
            back_pic_w: 0,
            back_pic_h: 0,
            back_pic_has_alpha: false,
            title_cache: Vec::new(),
            help_file_cache: Vec::new(),
            window_class_cache: Vec::new(),
        }
    }

    fn rebuild_back_pic(&mut self) {
        self.back_pic_bmp.reset(ptr::null_mut());
        self.back_pic_w = 0;
        self.back_pic_h = 0;
        self.back_pic_has_alpha = false;
        if self.props.back_pic.is_empty() {
            return;
        }
        let Some(img) = image::decode(&self.props.back_pic, 32) else {
            return;
        };
        let hb = create_hbitmap_premul(&img);
        if hb.is_null() {
            return;
        }
        self.back_pic_bmp.reset(hb);
        self.back_pic_w = img.width as i32;
        self.back_pic_h = img.height as i32;
        self.back_pic_has_alpha = img.has_alpha;
    }

    unsafe fn set_tray_icon(&mut self, icon: Handle, tip_utf8: &str) {
        if self.hwnd.is_null() || w32::IsWindow(self.hwnd) == 0 {
            if !icon.is_null() {
                w32::DestroyIcon(icon);
            }
            self.has_tray_icon = false;
            self.tray_icon.reset(ptr::null_mut());
            return;
        }
        let mut nid = w32::NOTIFYICONDATAW {
            cbSize: size_of::<w32::NOTIFYICONDATAW>() as u32,
            hWnd: self.hwnd,
            uID: 100,
            uCallbackMessage: K_MSG_TRAY_CALLBACK,
            ..Default::default()
        };
        if !tip_utf8.is_empty() {
            let wtip: Vec<u16> = tip_utf8.encode_utf16().collect();
            let max_chars = nid.szTip.len() - 1;
            let n = wtip.len().min(max_chars);
            nid.szTip[..n].copy_from_slice(&wtip[..n]);
            nid.szTip[n] = 0;
        }
        if self.has_tray_icon {
            if !icon.is_null() {
                nid.uFlags = w32::NIF_ICON | w32::NIF_MESSAGE | w32::NIF_TIP;
                nid.hIcon = icon;
                let _ = w32::shell_notify_icon(w32::NIM_MODIFY, &nid);
            } else {
                let _ = w32::shell_notify_icon(w32::NIM_DELETE, &nid);
                self.has_tray_icon = false;
            }
            self.tray_icon.reset(icon);
        } else {
            if !icon.is_null() {
                nid.uFlags = w32::NIF_ICON | w32::NIF_MESSAGE | w32::NIF_TIP;
                nid.hIcon = icon;
                let _ = w32::shell_notify_icon(w32::NIM_ADD, &nid);
                self.has_tray_icon = true;
            }
            self.tray_icon.reset(icon);
        }
    }

    unsafe fn apply_show_in_taskbar(&self) {
        if self.in_design_mode
            || !self.user_parent_wnd.is_null()
            || self.hwnd.is_null()
            || w32::IsWindow(self.hwnd) == 0
        {
            return;
        }
        let show = self.props.show_in_taskbar != 0;
        let target_owner = if show {
            ptr::null_mut()
        } else {
            ensure_hide_owner_window()
        };
        let cur_owner = w32::GetWindow(self.hwnd, w32::GW_OWNER);
        if cur_owner == target_owner {
            return;
        }
        let was_visible = w32::IsWindowVisible(self.hwnd) != 0;
        if was_visible {
            w32::ShowWindow(self.hwnd, w32::SW_HIDE);
        }
        w32::set_window_long_ptr(self.hwnd, w32::GWLP_HWNDPARENT, target_owner as isize);
        modify_ex_style(
            self.hwnd,
            w32::WS_EX_APPWINDOW,
            if show { w32::WS_EX_APPWINDOW } else { 0 },
            w32::SWP_FRAMECHANGED,
        );
        if was_visible {
            w32::ShowWindow(self.hwnd, w32::SW_SHOWNA);
        }
    }

    unsafe fn apply_win_box_type(&self) {
        if self.hwnd.is_null() || w32::IsWindow(self.hwnd) == 0 {
            return;
        }
        let mut add = 0u32;
        if self.props.border != 0 {
            if !self.props.title.is_empty() || self.props.ctrl_btn == 1 {
                add |= w32::WS_CAPTION;
            }
            if self.props.ctrl_btn == 1 {
                add |= w32::WS_SYSMENU;
            }
            add |= w32::WS_DLGFRAME;
        }
        if self.props.max_btn == 1 {
            add |= w32::WS_MAXIMIZEBOX;
        }
        if self.props.min_btn == 1 {
            add |= w32::WS_MINIMIZEBOX;
        }

        const BOX_MASK: u32 =
            w32::WS_CAPTION | w32::WS_SYSMENU | w32::WS_MAXIMIZEBOX | w32::WS_MINIMIZEBOX;
        let full = w32::get_window_long_ptr(self.hwnd, w32::GWL_STYLE) as u32;
        let cur = full & BOX_MASK;
        if cur != (add & BOX_MASK) || (self.props.border != 0 && (full & w32::WS_DLGFRAME) == 0) {
            modify_style(self.hwnd, BOX_MASK, add, w32::SWP_FRAMECHANGED);
        }
    }

    unsafe fn apply_border(&self) {
        if self.hwnd.is_null() || w32::IsWindow(self.hwnd) == 0 {
            return;
        }
        let mut add_style = if self.props.border != 0 {
            w32::WS_DLGFRAME
        } else {
            0
        };
        let mut add_ex = if self.props.border != 0 && self.in_design_mode {
            w32::WS_EX_DLGMODALFRAME
        } else {
            0
        };
        if !self.in_design_mode && matches!(self.props.border, 1 | 3 | 5) {
            add_style |= w32::WS_THICKFRAME;
        }
        if matches!(self.props.border, 3 | 4) {
            add_ex |= w32::WS_EX_TOOLWINDOW;
        }
        if matches!(self.props.border, 5 | 6) {
            add_ex |= w32::WS_EX_CLIENTEDGE;
        }
        modify_ex_style(
            self.hwnd,
            w32::WS_EX_DLGMODALFRAME | w32::WS_EX_TOOLWINDOW | w32::WS_EX_CLIENTEDGE,
            add_ex,
            w32::SWP_FRAMECHANGED | w32::SWP_DRAWFRAME,
        );
        modify_style(
            self.hwnd,
            w32::WS_DLGFRAME | w32::WS_THICKFRAME,
            add_style,
            w32::SWP_FRAMECHANGED | w32::SWP_DRAWFRAME,
        );
        self.apply_win_box_type();
    }

    unsafe fn apply_window_shape(&self) {
        apply_window_shape_for_hwnd(self.hwnd, self.props.shape);
    }

    unsafe fn apply_icon(&mut self) {
        if self.hwnd.is_null() || w32::IsWindow(self.hwnd) == 0 {
            return;
        }
        let big_ic = create_hicon_from_bytes(&self.props.icon, w32::GetSystemMetrics(w32::SM_CXICON));
        let small_ic =
            create_hicon_from_bytes(&self.props.icon, w32::GetSystemMetrics(w32::SM_CXSMICON));
        if big_ic.is_null() && small_ic.is_null() {
            let def_ic = w32::LoadIconW(ptr::null_mut(), 32512usize as *const u16);
            w32::SendMessageW(self.hwnd, w32::WM_SETICON, w32::ICON_BIG, def_ic as isize);
            w32::SendMessageW(self.hwnd, w32::WM_SETICON, w32::ICON_SMALL, def_ic as isize);
            self.icon_big.reset(ptr::null_mut());
            self.icon_small.reset(ptr::null_mut());
            return;
        }
        let use_big = if !big_ic.is_null() { big_ic } else { small_ic };
        let use_small = if !small_ic.is_null() { small_ic } else { big_ic };
        w32::SendMessageW(self.hwnd, w32::WM_SETICON, w32::ICON_BIG, use_big as isize);
        w32::SendMessageW(self.hwnd, w32::WM_SETICON, w32::ICON_SMALL, use_small as isize);
        self.icon_big.reset(big_ic);
        self.icon_small.reset(small_ic);
    }

    unsafe fn apply_movable(&self) {
        if self.hwnd.is_null() || w32::IsWindow(self.hwnd) == 0 {
            return;
        }
        if self.props.movable != 0 {
            w32::GetSystemMenu(self.hwnd, 1);
        } else {
            let sys_menu = w32::GetSystemMenu(self.hwnd, 0);
            if !sys_menu.is_null() {
                w32::DeleteMenu(sys_menu, w32::SC_MOVE, w32::MF_BYCOMMAND);
            }
        }
    }

    unsafe fn invalidate_form(&self) {
        if self.hwnd.is_null() || w32::IsWindow(self.hwnd) == 0 {
            return;
        }
        w32::InvalidateRect(self.hwnd, ptr::null(), 1);
        let mut child = w32::GetTopWindow(self.hwnd);
        while !child.is_null() {
            if w32::IsWindowVisible(child) != 0
                && ((w32::get_window_long_ptr(child, w32::GWL_EXSTYLE) as u32)
                    & w32::WS_EX_TRANSPARENT)
                    != 0
            {
                w32::InvalidateRect(child, ptr::null(), 0);
            }
            child = w32::GetWindow(child, w32::GW_HWNDNEXT);
        }
    }

    unsafe fn sync_title_from_hwnd(&mut self) {
        if !self.hwnd.is_null() && w32::IsWindow(self.hwnd) != 0 {
            self.props.title = edk::ui::win32::get_window_text_utf8(self.hwnd);
        }
    }
}

#[cfg(windows)]
unsafe fn apply_window_shape_for_hwnd(hwnd: Handle, shape: i32) {
    if hwnd.is_null() || w32::IsWindow(hwnd) == 0 {
        return;
    }
    if shape == 0 {
        w32::SetWindowRgn(hwnd, ptr::null_mut(), 1);
        return;
    }
    let mut rc = w32::RECT::default();
    w32::GetWindowRect(hwnd, &mut rc);
    let w = rc.right - rc.left;
    let h = rc.bottom - rc.top;
    if w <= 0 || h <= 0 {
        return;
    }
    let rgn: Handle = match shape {
        1 => w32::CreateEllipticRgn(0, 0, w, h),
        2 => {
            let r = (w / 5).min(h / 5);
            w32::CreateRoundRectRgn(0, 0, w, h, r, r)
        }
        3 => {
            let outer = w32::CreateEllipticRgn(0, 0, w, h);
            let inner = w32::CreateEllipticRgn(w / 4, h / 4, w - w / 4, h - h / 4);
            if !outer.is_null() && !inner.is_null() {
                w32::CombineRgn(outer, outer, inner, w32::RGN_DIFF);
            }
            if !inner.is_null() {
                w32::DeleteObject(inner);
            }
            outer
        }
        4..=29 => {
            let idx = (shape - 4) as usize;
            let off = SHAPE_OFFSETS[idx];
            let n = SHAPE_POINTS[idx];
            if n < 2 {
                return;
            }
            let hdc = w32::GetDC(hwnd);
            if hdc.is_null() {
                return;
            }
            w32::BeginPath(hdc);
            w32::MoveToEx(
                hdc,
                w32::MulDiv(SHAPE_COORDS[off] as i32, w, 0x7FFF),
                w32::MulDiv(SHAPE_COORDS[off + 1] as i32, h, 0x7FFF),
                ptr::null_mut(),
            );
            for i in 1..n {
                let px = SHAPE_COORDS[off + i * 2] as i32;
                let py = SHAPE_COORDS[off + i * 2 + 1] as i32;
                w32::LineTo(hdc, w32::MulDiv(px, w, 0x7FFF), w32::MulDiv(py, h, 0x7FFF));
            }
            w32::CloseFigure(hdc);
            w32::EndPath(hdc);
            let pr = w32::PathToRegion(hdc);
            w32::ReleaseDC(hwnd, hdc);
            pr
        }
        _ => return,
    };
    if !rgn.is_null() && w32::SetWindowRgn(hwnd, rgn, 1) == 0 {
        w32::DeleteObject(rgn);
    }
}

#[cfg(windows)]
unsafe fn paint_winform_surface(state_raw: *mut c_void, hwnd: Handle, hdc: Handle, dirty: w32::RECT) {
    if hdc.is_null() || w32::IsRectEmpty(&dirty) != 0 || hwnd.is_null() {
        return;
    }
    // Snapshot paint parameters without holding `&WinFormState` across IDE `0x83E8` callback.
    let (back_color, bmp, bw, bh, has_alpha, pic_mode, in_design, design_wnd) = {
        let st = &*(state_raw as *const WinFormState);
        (
            st.props.back_color,
            st.back_pic_bmp.get(),
            st.back_pic_w,
            st.back_pic_h,
            st.back_pic_has_alpha,
            st.props.back_pic_mode,
            st.in_design_mode,
            st.design_wnd,
        )
    };

    let mut client = w32::RECT::default();
    w32::GetClientRect(hwnd, &mut client);
    let color = resolve_back_color(back_color);
    if !bmp.is_null() && bw > 0 && bh > 0 {
        draw_image_mode(
            hdc,
            bmp,
            bw,
            bh,
            has_alpha,
            client,
            Some(dirty),
            pic_mode,
            color,
            true,
        );
    } else {
        let br = w32::CreateSolidBrush(color);
        if !br.is_null() {
            w32::FillRect(hdc, &dirty, br);
            w32::DeleteObject(br);
        }
    }

    if in_design {
        // Exact original krnln designer 8x8 dot-grid callback (0x83E8):
        // handled by both MFC IDE (ide) and ALGUI IDE (easy_fne_host32.cpp).
        let host = if !design_wnd.is_null() && w32::IsWindow(design_wnd) != 0 {
            design_wnd
        } else {
            w32::GetParent(hwnd)
        };
        if !host.is_null() && w32::IsWindow(host) != 0 {
            w32::SendMessageW(
                host,
                0x83E8,
                (&dirty as *const w32::RECT) as usize,
                hdc as isize,
            );
        } else {
            let spacing = 8i32;
            let first_x = (0i32.max(dirty.left) + spacing - 1) / spacing * spacing;
            let first_y = (0i32.max(dirty.top) + spacing - 1) / spacing * spacing;
            let mut y = first_y;
            while y < dirty.bottom {
                let mut x = first_x;
                while x < dirty.right {
                    w32::SetPixelV(hdc, x, y, 0x0000_0000);
                    x += spacing;
                }
                y += spacing;
            }
        }
    }
}

// 5. WinForm Subclass Message Handler & WM_NCDESTROY Cleanup

#[cfg(windows)]
unsafe fn winform_msg_handler(
    state_raw: *mut c_void,
    hwnd: Handle,
    msg: u32,
    wparam: usize,
    lparam: isize,
) -> Option<isize> {
    // 1. EDK Fast Path container reflection (0 parent subclasses for all hosted child controls!)
    if let Some(lr) = handle_container_reflect(hwnd, msg, wparam, lparam) {
        return Some(lr);
    }

    if state_raw.is_null() {
        return None;
    }

    match msg {
        w32::WM_ERASEBKGND => {
            let hdc = wparam as Handle;
            if !hdc.is_null() && w32::WindowFromDC(hdc) != hwnd {
                let mut dirty = w32::RECT::default();
                if w32::GetClipBox(hdc, &mut dirty) <= 0 || w32::IsRectEmpty(&dirty) != 0 {
                    w32::GetClientRect(hwnd, &mut dirty);
                }
                paint_winform_surface(state_raw, hwnd, hdc, dirty);
            }
            Some(1)
        }

        w32::WM_PAINT => {
            let mut ps: w32::PAINTSTRUCT = zeroed();
            let hdc = w32::BeginPaint(hwnd, &mut ps);
            if !hdc.is_null() {
                let mut dirty = ps.rc_paint;
                if w32::IsRectEmpty(&dirty) != 0 {
                    w32::GetClipBox(hdc, &mut dirty);
                }
                paint_winform_surface(state_raw, hwnd, hdc, dirty);
            }
            w32::EndPaint(hwnd, &ps);
            Some(0)
        }

        w32::WM_PRINTCLIENT => {
            let hdc = wparam as Handle;
            if !hdc.is_null() {
                let mut rc = w32::RECT::default();
                w32::GetClientRect(hwnd, &mut rc);
                paint_winform_surface(state_raw, hwnd, hdc, rc);
            }
            Some(0)
        }

        w32::WM_NCACTIVATE => {
            let (in_design, keep_active) = {
                let st = &*(state_raw as *const WinFormState);
                (st.in_design_mode, st.props.keep_title_bar_active != 0)
            };
            if in_design || (wparam == 0 && keep_active) {
                let en = if w32::IsWindowEnabled(hwnd) != 0 { 1 } else { 0 };
                return Some(w32::DefSubclassProc(hwnd, w32::WM_NCACTIVATE, en, 0));
            }
            None
        }

        w32::WM_NCHITTEST => {
            let (in_design, free_move) = {
                let st = &*(state_raw as *const WinFormState);
                (st.in_design_mode, st.props.free_move != 0)
            };
            if !in_design && free_move {
                let hit = w32::DefSubclassProc(hwnd, msg, wparam, lparam);
                return Some(if hit == w32::HTCLIENT {
                    w32::HTCAPTION
                } else {
                    hit
                });
            }
            None
        }

        w32::WM_SIZE => {
            let (in_design, form_id, unit_id, shape) = {
                let st = &*(state_raw as *const WinFormState);
                (st.in_design_mode, st.form_id, st.unit_id, st.props.shape)
            };
            if shape != 0 {
                apply_window_shape_for_hwnd(hwnd, shape);
            }
            if !in_design {
                let _ = fire_unit_event_full(form_id, unit_id, 4, &[]); // 尺寸被改变
            }
            None
        }

        w32::WM_MOVE => {
            let (in_design, form_id, unit_id) = {
                let st = &*(state_raw as *const WinFormState);
                (st.in_design_mode, st.form_id, st.unit_id)
            };
            if !in_design {
                let _ = fire_unit_event_full(form_id, unit_id, 3, &[]); // 位置被改变
            }
            None
        }

        w32::WM_SHOWWINDOW => {
            let (in_design, form_id, unit_id) = {
                let st = &*(state_raw as *const WinFormState);
                (st.in_design_mode, st.form_id, st.unit_id)
            };
            if !in_design {
                let ev = if wparam != 0 { 10 } else { 11 }; // 被显示 / 被隐藏
                let _ = fire_unit_event_full(form_id, unit_id, ev, &[]);
            }
            None
        }

        w32::WM_ACTIVATE => {
            let (in_design, form_id, unit_id, fire_first) = {
                let st = &mut *(state_raw as *mut WinFormState);
                let state = (wparam & 0xFFFF) as u16;
                if !st.in_design_mode && state != w32::WA_INACTIVE && !st.has_activated {
                    st.has_activated = true;
                    (false, st.form_id, st.unit_id, true)
                } else {
                    (st.in_design_mode, st.form_id, st.unit_id, false)
                }
            };
            if !in_design {
                let state = (wparam & 0xFFFF) as u16;
                if state != w32::WA_INACTIVE {
                    if fire_first {
                        let _ = fire_unit_event_full(form_id, unit_id, 8, &[]); // 首次激活
                    }
                    if w32::IsWindow(hwnd) != 0 {
                        let _ = fire_unit_event_full(form_id, unit_id, 5, &[]); // 被激活
                    }
                } else {
                    let _ = fire_unit_event_full(form_id, unit_id, 6, &[]); // 被取消激活
                }
            }
            None
        }

        w32::WM_COMMAND => {
            if lparam == 0 {
                let (in_design, form_id) = {
                    let st = &*(state_raw as *const WinFormState);
                    (st.in_design_mode, st.form_id)
                };
                let cmd_id = (wparam & 0xFFFF) as u32;
                if !in_design
                    && cmd_id >= crate::runtime::menu_runtime::MENU_CMD_BASE
                    && crate::runtime::core_app::dispatch_menu_command(form_id, cmd_id)
                {
                    return Some(0);
                }
            }
            None
        }

        w32::WM_CLOSE => {
            let (in_design, form_id, unit_id) = {
                let st = &*(state_raw as *const WinFormState);
                (st.in_design_mode, st.form_id, st.unit_id)
            };
            if !in_design {
                let mut allow = true;
                for ev_idx in [12i32, 1i32] {
                    // 窗口可否被关闭, 可否被关闭
                    let (handled, has_ret, ret) = fire_unit_event_full(form_id, unit_id, ev_idx, &[]);
                    if handled && has_ret && ret == 0 {
                        allow = false;
                        break;
                    }
                }
                if allow && w32::IsWindow(hwnd) != 0 {
                    w32::DestroyWindow(hwnd);
                }
                return Some(0);
            }
            None
        }

        w32::WM_QUERYENDSESSION => {
            let (in_design, form_id, unit_id) = {
                let st = &*(state_raw as *const WinFormState);
                (st.in_design_mode, st.form_id, st.unit_id)
            };
            if !in_design {
                let (handled, has_ret, ret) = fire_unit_event_full(form_id, unit_id, 1, &[]);
                let ok = w32::IsWindow(hwnd) == 0 || !handled || !has_ret || ret != 0;
                return Some(if ok { 1 } else { 0 });
            }
            None
        }

        w32::WM_DESTROY => {
            let (in_design, form_id, unit_id) = {
                let st = &*(state_raw as *const WinFormState);
                (st.in_design_mode, st.form_id, st.unit_id)
            };
            if !in_design {
                let _ = fire_unit_event_full(form_id, unit_id, 2, &[]); // 将被销毁
            }
            if w32::IsWindow(hwnd) != 0 {
                let st = &mut *(state_raw as *mut WinFormState);
                st.set_tray_icon(ptr::null_mut(), "");
            }
            None
        }

        K_MSG_TRAY_CALLBACK => {
            let (in_design, form_id, unit_id) = {
                let st = &*(state_raw as *const WinFormState);
                (st.in_design_mode, st.form_id, st.unit_id)
            };
            if !in_design {
                let action = match lparam as u32 {
                    w32::WM_LBUTTONUP => 1,      // #单击左键
                    w32::WM_LBUTTONDBLCLK => 2,  // #双击
                    w32::WM_RBUTTONUP | w32::WM_CONTEXTMENU => 3, // #单击右键
                    _ => 0,
                };
                if action != 0 {
                    let _ = fire_unit_event_full(form_id, unit_id, 9, &[action]); // 托盘事件
                }
            }
            Some(0)
        }

        K_MSG_DESTROY_FORM => {
            if w32::IsWindow(hwnd) != 0 {
                w32::DestroyWindow(hwnd);
            }
            Some(0)
        }

        K_MSG_DIALOG_KEY => {
            let (in_design, esc_close, enter_move_focus) = {
                let st = &*(state_raw as *const WinFormState);
                (
                    st.in_design_mode,
                    st.props.esc_close != 0,
                    st.props.enter_move_focus != 0,
                )
            };
            if in_design {
                return Some(0);
            }
            let vk = wparam & 0xFFFF;
            let shift = (wparam & 0x1_0000) != 0;
            let mut src = lparam as Handle;
            if src.is_null() || w32::IsWindow(src) == 0 {
                src = hwnd;
            }
            if vk == w32::VK_ESCAPE {
                if esc_close {
                    w32::SendMessageW(hwnd, w32::WM_CLOSE, 0, 0);
                    return Some(1);
                }
                return Some(0);
            }
            if vk == w32::VK_RETURN {
                if src != hwnd && is_push_button_hwnd(src) {
                    w32::SendMessageW(src, w32::BM_CLICK, 0, 0);
                    return Some(1);
                }
                if enter_move_focus && skip_focus_child(hwnd, src, true) {
                    return Some(1);
                }
                let def_btn = find_default_button_child(hwnd);
                if !def_btn.is_null() {
                    w32::SendMessageW(def_btn, w32::BM_CLICK, 0, 0);
                    return Some(1);
                }
                return Some(0);
            }
            if vk == w32::VK_TAB {
                return Some(if skip_focus_child(hwnd, src, !shift) { 1 } else { 0 });
            }
            Some(0)
        }

        K_MSG_SET_TRAY_ICON => {
            let icon = wparam as Handle;
            let tip_ptr = lparam as *const c_char;
            let tip = cstr_to_string(tip_ptr);
            let st = &mut *(state_raw as *mut WinFormState);
            st.set_tray_icon(icon, &tip);
            Some(1)
        }

        K_MSG_SET_TOPMOST => {
            let st = &mut *(state_raw as *mut WinFormState);
            st.props.topmost = if wparam != 0 { 1 } else { 0 };
            Some(1)
        }

        // Designer private init/refresh notifications (ide/SupportLibrary.cpp)
        0x806F | 0x8076 => Some(0),

        _ => None,
    }
}

#[cfg(windows)]
unsafe fn winform_on_nc_destroy(state_raw: *mut c_void, hwnd: Handle) {
    if state_raw.is_null() {
        return;
    }
    let st = &mut *(state_raw as *mut WinFormState);
    if st.has_tray_icon {
        let nid = w32::NOTIFYICONDATAW {
            cbSize: size_of::<w32::NOTIFYICONDATAW>() as u32,
            hWnd: hwnd,
            uID: 100,
            ..Default::default()
        };
        let _ = w32::shell_notify_icon(w32::NIM_DELETE, &nid);
        st.has_tray_icon = false;
    }
    st.hwnd = ptr::null_mut();
    // Note: `ui_host::core_common_subclass_proc` automatically fires
    // `notify_unit_destroyed(form_id, 0)` for `kind_tag::WIN_FORM`.
}

// 6. WinForm `ITF_*` Component Callbacks

#[cfg(windows)]
#[allow(clippy::too_many_arguments)]
unsafe extern "system" fn create_winform(
    all_data: *mut Byte,
    all_data_size: i32,
    dw_style: Dword,
    h_parent_raw: Handle,
    u_id: u32,
    h_menu_raw: Handle,
    mut x: i32,
    mut y: i32,
    cx: i32,
    cy: i32,
    win_form_id: Dword,
    unit_id: Dword,
    h_design_raw: Handle,
    bl_in_design_mode: Bool,
) -> HUnit {
    let mut props = WinFormProps::default();
    if !props.load(all_data, all_data_size) {
        return 0;
    }

    let in_design = bl_in_design_mode != 0;
    let border = props.border.clamp(0, 6);
    props.border = border;

    let mut style = dw_style | w32::WS_CLIPCHILDREN;
    let mut ex_style = 0u32;

    if border != 0 {
        if !props.title.is_empty() || props.ctrl_btn == 1 {
            style |= w32::WS_CAPTION;
        }
        if props.ctrl_btn == 1 {
            style |= w32::WS_SYSMENU;
        }
        if in_design {
            ex_style |= w32::WS_EX_DLGMODALFRAME;
        } else {
            style |= w32::WS_DLGFRAME;
        }
    }
    match border {
        1 => style |= w32::WS_THICKFRAME,
        3 => {
            style |= w32::WS_THICKFRAME;
            ex_style |= w32::WS_EX_TOOLWINDOW;
        }
        4 => ex_style |= w32::WS_EX_TOOLWINDOW,
        5 => {
            style |= w32::WS_THICKFRAME;
            ex_style |= w32::WS_EX_CLIENTEDGE;
        }
        6 => ex_style |= w32::WS_EX_CLIENTEDGE,
        _ => {}
    }
    if props.max_btn == 1 {
        style |= w32::WS_MAXIMIZEBOX;
    }
    if props.min_btn == 1 {
        style |= w32::WS_MINIMIZEBOX;
    }

    if !in_design {
        match props.start_pos {
            1 => {
                x = (w32::GetSystemMetrics(w32::SM_CXSCREEN) - cx) / 2;
                y = (w32::GetSystemMetrics(w32::SM_CYSCREEN) - cy) / 2;
            }
            2 => style |= w32::WS_MINIMIZE,
            3 => {
                if (style & w32::WS_THICKFRAME) != 0 {
                    style |= w32::WS_MAXIMIZE;
                }
            }
            _ => {}
        }
    }

    if in_design {
        // Design mode: child window hosted inside IDE designer canvas (no thickframe/popup).
        style = (style & !(w32::WS_POPUP | w32::WS_THICKFRAME))
            | w32::WS_CHILD
            | w32::WS_CLIPSIBLINGS;
    } else if !h_parent_raw.is_null() {
        style = (style & !w32::WS_CHILD) | w32::WS_POPUP;
    } else {
        style &= !w32::WS_CHILD;
    }

    let h_create_parent = if !in_design && h_parent_raw.is_null() && props.show_in_taskbar == 0 {
        ensure_hide_owner_window()
    } else {
        h_parent_raw
    };

    let menu_or_id = if in_design {
        (u_id as usize) as Handle
    } else {
        h_menu_raw
    };

    let cls_name = ensure_winform_class_registered(&props.window_class);
    let hwnd = create_window_utf8(
        ex_style,
        &cls_name,
        &props.title,
        style,
        x,
        y,
        cx,
        cy,
        h_create_parent,
        menu_or_id,
    );
    if hwnd.is_null() {
        if !in_design && !h_menu_raw.is_null() {
            w32::DestroyMenu(h_menu_raw);
        }
        return 0;
    }

    let mut state = Box::new(WinFormState::new(
        props,
        win_form_id,
        unit_id,
        h_design_raw,
        h_parent_raw,
        in_design,
    ));
    state.hwnd = hwnd;

    if !state.props.title.is_empty() {
        let _ = edk::ui::win32::set_window_text_utf8(hwnd, &state.props.title);
    }
    state.apply_win_box_type();

    let mut rc = w32::RECT::default();
    w32::GetWindowRect(hwnd, &mut rc);
    if (rc.right - rc.left) != cx || (rc.bottom - rc.top) != cy {
        w32::MoveWindow(hwnd, x, y, cx, cy, 1);
    }
    state.apply_icon();
    state.rebuild_back_pic();
    if state.props.shape != 0 {
        state.apply_window_shape();
    }
    w32::SendMessageW(
        hwnd,
        w32::WM_SETFONT,
        w32::GetStockObject(w32::DEFAULT_GUI_FONT) as usize,
        1,
    );
    if !in_design && state.props.topmost == 1 {
        w32::SetWindowPos(
            hwnd,
            w32::HWND_TOPMOST,
            0,
            0,
            0,
            0,
            w32::SWP_NOSIZE | w32::SWP_NOMOVE | w32::SWP_NOACTIVATE,
        );
    }
    if state.props.movable == 0 {
        state.apply_movable();
    }

    let hunit = ui_host::register_native_unit(
        hwnd,
        ptr::null_mut(),
        win_form_id,
        unit_id,
        in_design,
        kind_tag::WIN_FORM,
        state,
        Some(winform_msg_handler),
        None,
        Some(winform_on_nc_destroy),
    );
    if hunit == 0 {
        w32::DestroyWindow(hwnd);
        return 0;
    }
    if w32::IsWindowVisible(hwnd) != 0 {
        w32::InvalidateRect(hwnd, ptr::null(), 1);
    }
    hunit
}

#[cfg(windows)]
unsafe extern "system" fn property_update_ui_winform(h_unit: HUnit, index: i32) -> Bool {
    ui_host::with_unit_state::<WinFormState, Bool>(h_unit, kind_tag::WIN_FORM, |st| {
        let p = &st.props;
        let enabled = match index {
            4 => !p.back_pic.is_empty(),              // 底图方式
            6 => !p.bg_music.is_empty(),              // 播放次数
            8 | 9 => p.border != 0 && p.ctrl_btn != 0, // 最大化/最小化按钮
            16 | 17 => p.f1_help != 0,                // 帮助文件名/帮助标志值
            _ => true,
        };
        if enabled { 1 } else { 0 }
    })
    .unwrap_or(0)
}

#[cfg(windows)]
unsafe extern "system" fn notify_property_changed_winform(
    h_unit: HUnit,
    index: i32,
    value: *mut UnitPropertyValue,
    tip: *mut *mut c_char,
) -> Bool {
    if !tip.is_null() {
        *tip = ptr::null_mut();
    }
    if value.is_null() {
        return 0;
    }
    let val = &*value;
    let _ = ui_host::with_unit_state::<WinFormState, ()>(h_unit, kind_tag::WIN_FORM, |st| {
        match index {
            0 => {
                let new_title = cstr_to_string(val.text);
                if st.props.title != new_title {
                    st.props.title = new_title;
                    let _ = edk::ui::win32::set_window_text_utf8(st.hwnd, &st.props.title);
                    st.apply_win_box_type();
                }
            }
            1 => {
                st.props.border = val.int_val.clamp(0, 6);
                st.apply_border();
            }
            2 => {
                st.props.back_color = val.color;
                st.invalidate_form();
            }
            3 => {
                if !set_blob_from_prop(&mut st.props.back_pic, val) {
                    return;
                }
                st.rebuild_back_pic();
                st.invalidate_form();
            }
            4 => {
                st.props.back_pic_mode = val.int_val.clamp(0, 3);
                if !st.props.back_pic.is_empty() {
                    st.invalidate_form();
                }
            }
            5 => {
                let _ = set_blob_from_prop(&mut st.props.bg_music, val);
            }
            6 => {
                st.props.play_times = val.int_val.clamp(0, 2);
            }
            7 => {
                st.props.ctrl_btn = if val.bool_val != 0 { 1 } else { 0 };
                st.apply_win_box_type();
            }
            8 => {
                st.props.max_btn = if val.bool_val != 0 { 1 } else { 0 };
                st.apply_win_box_type();
            }
            9 => {
                st.props.min_btn = if val.bool_val != 0 { 1 } else { 0 };
                st.apply_win_box_type();
            }
            10 => {
                st.props.start_pos = val.int_val.clamp(0, 3);
                if !st.in_design_mode && !st.hwnd.is_null() && w32::IsWindowVisible(st.hwnd) != 0 {
                    match st.props.start_pos {
                        0 => {
                            w32::ShowWindow(st.hwnd, w32::SW_SHOWNORMAL);
                        }
                        1 => {
                            if w32::IsIconic(st.hwnd) != 0 || w32::IsZoomed(st.hwnd) != 0 {
                                w32::ShowWindow(st.hwnd, w32::SW_RESTORE);
                            }
                            let mut rc = w32::RECT::default();
                            w32::GetWindowRect(st.hwnd, &mut rc);
                            let nx = (w32::GetSystemMetrics(w32::SM_CXSCREEN) - (rc.right - rc.left)) / 2;
                            let ny = (w32::GetSystemMetrics(w32::SM_CYSCREEN) - (rc.bottom - rc.top)) / 2;
                            w32::SetWindowPos(
                                st.hwnd,
                                ptr::null_mut(),
                                nx,
                                ny,
                                0,
                                0,
                                w32::SWP_NOSIZE | w32::SWP_NOZORDER | w32::SWP_NOACTIVATE,
                            );
                        }
                        2 => {
                            w32::ShowWindow(st.hwnd, w32::SW_MINIMIZE);
                        }
                        3 => {
                            w32::ShowWindow(st.hwnd, w32::SW_MAXIMIZE);
                        }
                        _ => {}
                    }
                }
            }
            11 => {
                st.props.movable = if val.bool_val != 0 { 1 } else { 0 };
                st.apply_movable();
            }
            12 => {
                if !set_blob_from_prop(&mut st.props.icon, val) {
                    return;
                }
                st.apply_icon();
            }
            13 => st.props.enter_move_focus = if val.bool_val != 0 { 1 } else { 0 },
            14 => st.props.esc_close = if val.bool_val != 0 { 1 } else { 0 },
            15 => st.props.f1_help = if val.bool_val != 0 { 1 } else { 0 },
            16 => st.props.help_file_name = cstr_to_string(val.file_name),
            17 => st.props.help_flags = val.int_val,
            18 => {
                st.props.show_in_taskbar = if val.bool_val != 0 { 1 } else { 0 };
                st.apply_show_in_taskbar();
            }
            19 => st.props.free_move = if val.bool_val != 0 { 1 } else { 0 },
            20 => {
                st.props.shape = val.int_val.clamp(0, 29);
                st.apply_window_shape();
            }
            21 => {
                st.props.topmost = if val.bool_val != 0 { 1 } else { 0 };
                if !st.in_design_mode && !st.hwnd.is_null() && w32::IsWindow(st.hwnd) != 0 {
                    w32::SetWindowPos(
                        st.hwnd,
                        if st.props.topmost != 0 {
                            w32::HWND_TOPMOST
                        } else {
                            w32::HWND_NOTOPMOST
                        },
                        0,
                        0,
                        0,
                        0,
                        w32::SWP_NOSIZE | w32::SWP_NOMOVE | w32::SWP_NOACTIVATE,
                    );
                }
            }
            22 => st.props.keep_title_bar_active = if val.bool_val != 0 { 1 } else { 0 },
            23 => st.props.window_class = cstr_to_string(val.text),
            _ => {}
        }
    });
    0 // All window properties update in place without recreating the form HWND.
}

#[cfg(windows)]
unsafe extern "system" fn get_property_data_winform(
    h_unit: HUnit,
    index: i32,
    value: *mut UnitPropertyValue,
) -> Bool {
    if value.is_null() {
        return 0;
    }
    let out = &mut *value;
    ui_host::with_unit_state::<WinFormState, Bool>(h_unit, kind_tag::WIN_FORM, |st| {
        match index {
            0 => {
                st.sync_title_from_hwnd();
                out.text = write_cstring_cache(&mut st.title_cache, &st.props.title);
            }
            1 => out.int_val = st.props.border,
            2 => out.color = st.props.back_color,
            3 => {
                out.data = UnitPropertyBinary {
                    data: if st.props.back_pic.is_empty() {
                        ptr::null_mut()
                    } else {
                        st.props.back_pic.as_mut_ptr()
                    },
                    data_size: st.props.back_pic.len() as i32,
                };
            }
            4 => out.int_val = st.props.back_pic_mode,
            5 => {
                out.data = UnitPropertyBinary {
                    data: if st.props.bg_music.is_empty() {
                        ptr::null_mut()
                    } else {
                        st.props.bg_music.as_mut_ptr()
                    },
                    data_size: st.props.bg_music.len() as i32,
                };
            }
            6 => out.int_val = st.props.play_times,
            7 => out.bool_val = st.props.ctrl_btn,
            8 => out.bool_val = st.props.max_btn,
            9 => out.bool_val = st.props.min_btn,
            10 => {
                if st.in_design_mode || st.hwnd.is_null() {
                    out.int_val = st.props.start_pos;
                } else {
                    out.int_val = if w32::IsIconic(st.hwnd) != 0 {
                        2
                    } else if w32::IsZoomed(st.hwnd) != 0 {
                        3
                    } else {
                        0
                    };
                }
            }
            11 => out.bool_val = st.props.movable,
            12 => {
                out.data = UnitPropertyBinary {
                    data: if st.props.icon.is_empty() {
                        ptr::null_mut()
                    } else {
                        st.props.icon.as_mut_ptr()
                    },
                    data_size: st.props.icon.len() as i32,
                };
            }
            13 => out.bool_val = st.props.enter_move_focus,
            14 => out.bool_val = st.props.esc_close,
            15 => out.bool_val = st.props.f1_help,
            16 => {
                out.file_name =
                    write_cstring_cache(&mut st.help_file_cache, &st.props.help_file_name);
            }
            17 => out.int_val = st.props.help_flags,
            18 => out.bool_val = st.props.show_in_taskbar,
            19 => out.bool_val = st.props.free_move,
            20 => out.int_val = st.props.shape,
            21 => out.bool_val = st.props.topmost,
            22 => out.bool_val = st.props.keep_title_bar_active,
            23 => {
                out.text = write_cstring_cache(&mut st.window_class_cache, &st.props.window_class);
            }
            _ => return 0,
        }
        1
    })
    .unwrap_or(0)
}

#[cfg(windows)]
unsafe extern "system" fn get_all_property_data_winform(h_unit: HUnit) -> Handle {
    ui_host::with_unit_state::<WinFormState, Handle>(h_unit, kind_tag::WIN_FORM, |st| {
        st.sync_title_from_hwnd();
        let mut wr = PropWriter::with_capacity(
            128 + st.props.back_pic.len()
                + st.props.icon.len()
                + st.props.bg_music.len()
                + st.props.title.len()
                + st.props.help_file_name.len()
                + st.props.window_class.len(),
        );
        st.props.save(&mut wr);
        wr.to_hglobal(None)
    })
    .unwrap_or(ptr::null_mut())
}

#[cfg(windows)]
unsafe extern "system" fn get_icon_property_data_winform(
    all_data: *mut Byte,
    all_data_size: i32,
) -> Handle {
    let mut p = WinFormProps::default();
    if !p.load(all_data, all_data_size) || p.icon.is_empty() {
        return ptr::null_mut();
    }
    bytes_to_hglobal(&p.icon)
}

#[cfg(windows)]
unsafe extern "system" fn is_need_this_key_winform(_h_unit: HUnit, _key: Word) -> Bool {
    0
}

#[cfg(windows)]
unsafe extern "system" fn lang_cnv_winform(
    all_data: *mut Byte,
    all_data_size: *mut i32,
    fn_cnv: Option<PfnCnv>,
    param: isize,
) -> Handle {
    if all_data_size.is_null() || fn_cnv.is_none() {
        return ptr::null_mut();
    }
    let mut p = WinFormProps::default();
    if !p.load(all_data, *all_data_size) {
        return ptr::null_mut();
    }
    apply_lang_cnv_string(&mut p.title, fn_cnv, param);
    apply_lang_cnv_string(&mut p.help_file_name, fn_cnv, param);
    apply_lang_cnv_string(&mut p.window_class, fn_cnv, param);
    let mut wr = PropWriter::with_capacity(
        128 + p.back_pic.len()
            + p.icon.len()
            + p.bg_music.len()
            + p.title.len()
            + p.help_file_name.len()
            + p.window_class.len(),
    );
    p.save(&mut wr);
    wr.to_hglobal(Some(&mut *all_data_size))
}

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

#[cfg(all(test, windows))]
mod tests {
    use super::*;
    use crate::runtime::ui_common;
    use core::ffi::CStr;
    use std::sync::atomic::{AtomicI32, Ordering};

    static VETO_CLOSE: AtomicI32 = AtomicI32::new(1);
    static DESTROY_EVENT_COUNT: AtomicI32 = AtomicI32::new(0);
    static UNIT_DESTROYED_COUNT: AtomicI32 = AtomicI32::new(0);
    static LAST_TRAY_ACTION: AtomicI32 = AtomicI32::new(0);

    unsafe extern "system" fn mock_notify_sys(
        msg: NotifySys,
        p1: NotifyParam,
        _p2: NotifyParam,
    ) -> NotifyRet {
        match msg {
            NotifySys::NRS_EVENT_NOTIFY => {
                if p1 != 0 {
                    let ev = &mut *(p1 as *mut EventNotify);
                    match ev.event_index {
                        12 => {
                            ev.has_ret_val = 1;
                            ev.ret_val = VETO_CLOSE.load(Ordering::SeqCst);
                            return 1;
                        }
                        2 => {
                            DESTROY_EVENT_COUNT.fetch_add(1, Ordering::SeqCst);
                            return 1;
                        }
                        9 => {
                            LAST_TRAY_ACTION.store(ev.arg_value[0], Ordering::SeqCst);
                            return 1;
                        }
                        _ => return 1,
                    }
                }
                0
            }
            NotifySys::NRS_UNIT_DESTROIED => {
                UNIT_DESTROYED_COUNT.fetch_add(1, Ordering::SeqCst);
                1
            }
            _ => 0,
        }
    }

    fn make_2x2_png_alpha() -> Vec<u8> {
        // Minimal valid 1x1 semi-transparent red RGBA PNG (68 bytes).
        // Generated via standard PNG + zlib stored block (CRC32 & Adler32 verified).
        fn crc32(data: &[u8]) -> u32 {
            let mut c = 0xFFFF_FFFFu32;
            for &b in data {
                c ^= b as u32;
                for _ in 0..8 {
                    c = if (c & 1) != 0 {
                        0xEDB8_8320 ^ (c >> 1)
                    } else {
                        c >> 1
                    };
                }
            }
            !c
        }
        fn push_chunk(out: &mut Vec<u8>, tag: &[u8; 4], payload: &[u8]) {
            out.extend_from_slice(&(payload.len() as u32).to_be_bytes());
            let start = out.len();
            out.extend_from_slice(tag);
            out.extend_from_slice(payload);
            let crc = crc32(&out[start..]);
            out.extend_from_slice(&crc.to_be_bytes());
        }
        let mut png = Vec::new();
        png.extend_from_slice(&[137, 80, 78, 71, 13, 10, 26, 10]);
        let mut ihdr = Vec::new();
        ihdr.extend_from_slice(&1u32.to_be_bytes());
        ihdr.extend_from_slice(&1u32.to_be_bytes());
        ihdr.extend_from_slice(&[8, 6, 0, 0, 0]); // 8-bit RGBA
        push_chunk(&mut png, b"IHDR", &ihdr);
        // Raw scanline: filter=0, R=255, G=0, B=0, A=128
        let raw = [0u8, 255, 0, 0, 128];
        let mut s1 = 1u32;
        let mut s2 = 0u32;
        for &b in &raw {
            s1 = (s1 + b as u32) % 65521;
            s2 = (s2 + s1) % 65521;
        }
        let adler = (s2 << 16) | s1;
        let mut z = vec![0x78, 0x01, 0x01, 0x05, 0x00, 0xFA, 0xFF];
        z.extend_from_slice(&raw);
        z.extend_from_slice(&adler.to_be_bytes());
        push_chunk(&mut png, b"IDAT", &z);
        push_chunk(&mut png, b"IEND", &[]);
        png
    }

    #[test]
    fn winform_props_v1_to_v6_roundtrip() {
        let mut p = WinFormProps::default();
        p.title = "Rust纯Win32主窗口".to_owned();
        p.border = 1;
        p.back_color = 0x0033_6699;
        p.back_pic = make_2x2_png_alpha();
        p.back_pic_mode = 3;
        p.icon = vec![0x00, 0x00, 0x01, 0x00];
        p.max_btn = 1;
        p.min_btn = 1;
        p.ctrl_btn = 1;
        p.start_pos = 0;
        p.movable = 0;
        p.enter_move_focus = 1;
        p.esc_close = 1;
        p.f1_help = 1;
        p.help_file_name = "demo.hlp".to_owned();
        p.help_flags = 42;
        p.show_in_taskbar = 0;
        p.free_move = 1;
        p.shape = 13; // 五角星
        p.topmost = 1;
        p.keep_title_bar_active = 1;
        p.window_class = "MyCustomWinFormCls".to_owned();

        let mut wr = PropWriter::new();
        p.save(&mut wr);
        let bytes = wr.bytes();

        let mut p2 = WinFormProps::default();
        assert!(p2.load(bytes.as_ptr(), bytes.len() as i32));
        assert_eq!(p, p2);
    }

    #[test]
    fn winform_runtime_lifecycle_reflect_props_and_close_veto() {
        let _guard = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
        let prev_notify = edk::host::get_notify_sys();
        edk::host::set_notify_sys(Some(mock_notify_sys));
        VETO_CLOSE.store(0, Ordering::SeqCst);
        DESTROY_EVENT_COUNT.store(0, Ordering::SeqCst);
        UNIT_DESTROYED_COUNT.store(0, Ordering::SeqCst);
        LAST_TRAY_ACTION.store(0, Ordering::SeqCst);

        unsafe {
            let hunit = create_winform(
                ptr::null_mut(),
                0,
                0,
                ptr::null_mut(),
                0,
                ptr::null_mut(),
                20,
                20,
                320,
                240,
                0x5001,
                0x0001_0001,
                ptr::null_mut(),
                0,
            );
            assert_ne!(hunit, 0);
            let hwnd = ui_host::get_hwnd_of_cwnd_object(hunit);
            assert!(!hwnd.is_null() && w32::IsWindow(hwnd) != 0);

            // 1. EDK Fast Path container reflection ('EDKR')
            assert_eq!(
                w32::SendMessageW(hwnd, ui_common::WM_EDK_QUERY_REFLECT, 0, 0),
                ui_common::EDK_REFLECT_MAGIC
            );

            // 2. Property updates & reads (title, back_color, PNG-Alpha back_pic, shape, topmost)
            let mut title_buf = b"TestForm\0".to_vec();
            let mut v = UnitPropertyValue::zeroed();
            v.text = title_buf.as_mut_ptr() as *mut c_char;
            notify_property_changed_winform(hunit, 0, &mut v, ptr::null_mut());

            let mut out = UnitPropertyValue::zeroed();
            assert_eq!(get_property_data_winform(hunit, 0, &mut out), 1);
            assert_eq!(CStr::from_ptr(out.text).to_str().unwrap(), "TestForm");

            let mut png = make_2x2_png_alpha();
            v = UnitPropertyValue::zeroed();
            v.data = UnitPropertyBinary {
                data: png.as_mut_ptr(),
                data_size: png.len() as i32,
            };
            notify_property_changed_winform(hunit, 3, &mut v, ptr::null_mut());
            assert_eq!(property_update_ui_winform(hunit, 4), 1); // 底图方式 enabled

            v = UnitPropertyValue::zeroed();
            v.int_val = 13; // 五角星 shape
            notify_property_changed_winform(hunit, 20, &mut v, ptr::null_mut());
            assert_eq!(get_property_data_winform(hunit, 20, &mut out), 1);
            assert_eq!(out.int_val, 13);

            // 3. GetAllPropertyData + LangCnv round-trip
            let hg = get_all_property_data_winform(hunit);
            assert!(!hg.is_null());
            let sz = w32::GlobalSize(hg) as i32;
            let locked = w32::GlobalLock(hg) as *mut u8;
            let mut p_round = WinFormProps::default();
            assert!(p_round.load(locked, sz));
            assert_eq!(p_round.title, "TestForm");
            assert_eq!(p_round.shape, 13);
            assert_eq!(p_round.back_pic, png);
            w32::GlobalUnlock(hg);
            w32::GlobalFree(hg);

            // 4. Tray callback event 9
            w32::SendMessageW(hwnd, K_MSG_TRAY_CALLBACK, 100, w32::WM_LBUTTONDBLCLK as isize);
            assert_eq!(LAST_TRAY_ACTION.load(Ordering::SeqCst), 2);

            // 5. WM_CLOSE veto (event 12 returns 0 -> stays alive)
            w32::SendMessageW(hwnd, w32::WM_CLOSE, 0, 0);
            assert_ne!(w32::IsWindow(hwnd), 0);

            // 6. Allow close via K_MSG_DIALOG_KEY(VK_ESCAPE) -> destroys form + fires event 2 & NRS_UNIT_DESTROIED
            VETO_CLOSE.store(1, Ordering::SeqCst);
            let handled = w32::SendMessageW(hwnd, K_MSG_DIALOG_KEY, w32::VK_ESCAPE, hwnd as isize);
            assert_eq!(handled, 1);
            assert_eq!(w32::IsWindow(hwnd), 0);
            assert_eq!(DESTROY_EVENT_COUNT.load(Ordering::SeqCst), 1);
            assert_eq!(UNIT_DESTROYED_COUNT.load(Ordering::SeqCst), 1);
            assert!(ui_host::get_hwnd_of_cwnd_object(hunit).is_null());
        }
        edk::host::set_notify_sys(prev_notify);
    }

}
