//! Win32 desktop, clipboard, registry, dialog, audio/image, and window-unit EDK command descriptors.
//!
//! Implementations live in `src/commands/win32_sys/`.

use crate::types::type_ids::{DTP_LABEL, DTP_WIN};
use edk::abi::*;
use super::win32_sys_impl::{dialogs_reg, find_units, media_pic, win_units};
use super::OS_WL;

#[edk::edk_cmd(
    name = "改变驱动器", eg = "ChDrive", category = 13, symbol = "krnln_fnChDrive", const_name = FN_CH_DRIVE,
    explain = "改变当前的缺省驱动器。成功返回真，失败返回假"
)]
pub fn fn_ch_drive(
    #[arg(name = "欲改变到的驱动器", explain = "参数值指明一个存在的驱动器。类似“A”、“B”、“C”等，只取用给定文本的第一个字符。如果使用零长度的文本，则当前的驱动器不会改变")] arg1: &str,
) -> bool {
    crate::runtime::file_io::disk::ch_drive(arg1)
}

#[edk::edk_cmd(
    name = "取剪辑板文本", eg = "GetClipBoardText", category = 15, state = OS_WL, symbol = "krnln_fnGetClipBoardText", const_name = FN_GET_CLIP_BOARD_TEXT,
    explain = "返回存放于当前系统剪辑板中的文本。如果当前剪辑板中无文本数据，将返回空文本。Linux 使用 wl-clipboard 或 xclip"
)]
pub fn fn_get_clip_board_text() -> String { crate::runtime::file_io::sys::clipboard_get_text() }

#[edk::edk_cmd(
    name = "置剪辑板文本", eg = "SetClipBoardText", category = 15, state = OS_WL, symbol = "krnln_fnSetClipBoardText", const_name = FN_SET_CLIP_BOARD_TEXT,
    explain = "将指定文本存放到当前系统剪辑板中去，剪辑板中的原有内容被覆盖。成功返回真，失败返回假。Linux 使用 wl-clipboard 或 xclip"
)]
pub fn fn_set_clip_board_text(#[arg(name = "准备置入剪辑板的文本")] arg1: &str) -> bool {
    crate::runtime::file_io::sys::clipboard_set_text(arg1)
}

#[edk::edk_cmd(
    name = "剪辑板中可有文本", eg = "IsHaveTextInClip", category = 15, state = OS_WL, symbol = "krnln_fnIsHaveTextInClip", const_name = FN_IS_HAVE_TEXT_IN_CLIP,
    explain = "如果当前系统剪辑板中有文本数据，则返回真，否则返回假。Linux 使用 wl-clipboard 或 xclip"
)]
pub fn fn_is_have_text_in_clip() -> bool { crate::runtime::file_io::sys::clipboard_has_text() }

#[edk::edk_cmd(
    name = "清除剪辑板", eg = "ClearClipBoard", category = 15, state = OS_WL, symbol = "krnln_fnClearClipBoard", const_name = FN_CLEAR_CLIP_BOARD,
    explain = "清除当前系统剪辑板中的所有数据。Linux 使用 wl-clipboard 或 xclip"
)]
pub fn fn_clear_clip_board() { crate::runtime::file_io::sys::clipboard_clear(); }

#[edk::edk_cmd(
    name = "取屏幕宽度", eg = "GetScreenWidth", category = 15, state = OS_WL, symbol = "krnln_fnGetScreenWidth", const_name = FN_GET_SCREEN_WIDTH,
    explain = "返回屏幕当前显示区域的宽度，单位为像素点。Linux 需要可用的 X11 或 XWayland 显示连接"
)]
pub fn fn_get_screen_width() -> i32 { crate::runtime::file_io::sys::screen_width() }

#[edk::edk_cmd(
    name = "取屏幕高度", eg = "GetScreenHeight", category = 15, state = OS_WL, symbol = "krnln_fnGetScreenHeight", const_name = FN_GET_SCREEN_HEIGHT,
    explain = "返回屏幕当前显示区域的高度，单位为像素点。Linux 需要可用的 X11 或 XWayland 显示连接"
)]
pub fn fn_get_screen_height() -> i32 { crate::runtime::file_io::sys::screen_height() }

#[edk::edk_cmd(
    name = "取鼠标水平位置", eg = "GetCursorHorzPos", category = 15, state = OS_WL, symbol = "krnln_fnGetCursorHorzPos", const_name = FN_GET_CURSOR_HORZ_POS,
    explain = "返回鼠标指针的当前水平位置，单位为像素点，相对于屏幕左边。Linux 需要可用的 X11 或 XWayland 显示连接"
)]
pub fn fn_get_cursor_horz_pos() -> i32 { crate::runtime::file_io::sys::cursor_pos().map_or(i32::MIN, |(x, _)| x) }

#[edk::edk_cmd(
    name = "取鼠标垂直位置", eg = "GetCursorVertPos", category = 15, state = OS_WL, symbol = "krnln_fnGetCursorVertPos", const_name = FN_GET_CURSOR_VERT_POS,
    explain = "返回鼠标指针的当前垂直位置，单位为像素点，相对于屏幕顶边。Linux 需要可用的 X11 或 XWayland 显示连接"
)]
pub fn fn_get_cursor_vert_pos() -> i32 { crate::runtime::file_io::sys::cursor_pos().map_or(i32::MIN, |(_, y)| y) }

#[edk::edk_cmd(
    name = "取颜色数", eg = "GetColorCount", category = 15, state = OS_WL, symbol = "krnln_fnGetColorCount", const_name = FN_GET_COLOR_COUNT,
    explain = "返回当前显示方式所提供的最大颜色显示数目。Linux 需要可用的 X11 或 XWayland 显示连接"
)]
pub fn fn_get_color_count() -> i32 { crate::runtime::file_io::sys::color_count() }

#[edk::edk_cmd(
    name = "取文本注册表项", eg = "GetTextSetting", category = 15, state = CommandState(CommandState::HIDDEN.raw() | CommandState::OS_WIN.raw()), symbol = "krnln_fnGetTextSetting", const_name = FN_GET_TEXT_SETTING,
    explain = "在 Windows 注册表中返回指定的文本类型注册表项设置值"
)]
pub fn fn_get_text_setting(
    #[arg(name = "程序名称", explain = "包含应用程序的名称，用作在注册表中的入口名")] arg1: &str,
    #[arg(name = "节名称", explain = "包含欲读入的注册表项所处的节名称")] arg2: &str,
    #[arg(name = "注册表项名称", explain = "参数值指定欲读入的注册表项在其节中的名称")] arg3: &str,
    #[arg(name = "默认文本", explain = "如果指定的注册表项不存在，将返回此默认文本。如果指定的注册表项不存在且本参数被省略，将返回一个长度为 0 的空文本")] arg4: Option<&str>,
) -> String {
    crate::runtime::file_io::sys::reg_get_setting_text(arg1, arg2, arg3, arg4.unwrap_or(""))
}

#[edk::edk_cmd(
    name = "取数值注册表项", eg = "GetNumSetting", category = 15, state = CommandState(CommandState::HIDDEN.raw() | CommandState::OS_WIN.raw()), symbol = "krnln_fnGetNumSetting", const_name = FN_GET_NUM_SETTING,
    explain = "在 Windows 注册表中返回指定的数值类型注册表项设置值"
)]
pub fn fn_get_num_setting(
    #[arg(name = "程序名称", explain = "包含应用程序的名称，用作在注册表中的入口名")] arg1: &str,
    #[arg(name = "节名称", explain = "包含欲读入的注册表项所处的节名称")] arg2: &str,
    #[arg(name = "注册表项名称", explain = "参数值指定欲读入的注册表项在其节中的名称")] arg3: &str,
    #[arg(name = "默认数值", explain = "如果指定的注册表项不存在，将返回此默认数值。如果指定的注册表项不存在且本参数被省略，将返回数值 0")] arg4: Option<i32>,
) -> i32 {
    crate::runtime::file_io::sys::reg_get_setting_num(arg1, arg2, arg3, arg4.unwrap_or(0))
}

#[edk::edk_cmd(
    name = "取字节集注册表项", eg = "GetBinSetting", category = 15, state = CommandState(CommandState::HIDDEN.raw() | CommandState::OS_WIN.raw()), symbol = "krnln_fnGetBinSetting", const_name = FN_GET_BIN_SETTING,
    explain = "在 Windows 注册表中返回指定的字节集类型注册表项设置值"
)]
pub fn fn_get_bin_setting(
    #[arg(name = "程序名称", explain = "包含应用程序的名称，用作在注册表中的入口名")] arg1: &str,
    #[arg(name = "节名称", explain = "包含欲读入的注册表项所处的节名称")] arg2: &str,
    #[arg(name = "注册表项名称", explain = "参数值指定欲读入的注册表项在其节中的名称")] arg3: &str,
    #[arg(name = "默认字节集", explain = "如果指定的注册表项不存在，将返回此默认字节集。如果指定的注册表项不存在且本参数被省略，将返回空字节集")] arg4: Option<&[u8]>,
) -> edk::Bytes {
    edk::Bytes(crate::runtime::file_io::sys::reg_get_setting_bin(arg1, arg2, arg3, arg4.unwrap_or(&[])))
}

edk::edk_raw_cmd! {
    const_name: FN_SAVE_SETTING, entry_name: fn_save_setting, name: "写注册表项", eg: "SaveSetting",
    explain: "在 Windows 注册表中保存或建立指定的注册表项设置值。成功返回真，否则返回假",
    category: 15, state: CommandState(CommandState::HIDDEN.raw() | CommandState::OS_WIN.raw()), ret: SDT_BOOL, symbol: "krnln_fnSaveSetting",
    args: [
        edk::edk_arg!("程序名称", SDT_TEXT, ArgState::NONE, "包含应用程序的名称，用作在注册表中的入口名"),
        edk::edk_arg!("节名称", SDT_TEXT, ArgState::NONE, "包含欲写入的注册表项所处的节名称"),
        edk::edk_arg!("注册表项名称", SDT_TEXT, ArgState::NONE, "参数值指定欲写入的注册表项在其节中的名称"),
        edk::edk_arg!("欲写入值", SDT_ALL, ArgState::NONE, "参数值指定欲写入到指定注册表项中的值，只能为数值、文本或者字节集，否则命令将失败"),
    ],
    fn: dialogs_reg::save_setting_cmd,
}

#[edk::edk_cmd(
    name = "删除注册表项", eg = "DeleteSetting", category = 15, state = CommandState(CommandState::HIDDEN.raw() | CommandState::OS_WIN.raw()), symbol = "krnln_fnDeleteSetting", const_name = FN_DELETE_SETTING,
    explain = "在 Windows 注册表中，删除应用程序项目入口、注册表节或注册表项。成功返回真，否则返回假"
)]
pub fn fn_delete_setting(
    #[arg(name = "程序名称", explain = "包含应用程序的名称，用作在注册表中的入口名。如果该入口中已不存在节，且下一参数被省略或为空，则将此应用程序入口删除")] arg1: &str,
    #[arg(name = "节名称", explain = "指定包含被删除注册表项的节名称。如果下一参数被省略或为空，则将此注册表节连同其中所有的注册表项都删除")] arg2: Option<&str>,
    #[arg(name = "注册表项名称", explain = "参数值指定要删除注册表项的名称")] arg3: Option<&str>,
) -> bool {
    crate::runtime::file_io::sys::reg_delete_setting(arg1, arg2, arg3)
}

edk::edk_raw_cmd! {
    const_name: FN_INPUT_BOX, entry_name: fn_input_box, name: "输入框", eg: "InputBox",
    explain: "在一对话框中显示提示，等待用户输入正文并按下按钮。如果用户在确认输入后（按下“确认输入”按钮或回车键）退出，返回真，否则返回假",
    category: 15, ret: SDT_BOOL, symbol: "krnln_fnInputBox",
    args: [
        edk::edk_arg!("提示信息", SDT_TEXT, ArgState::OPTIONAL, "如果提示信息包含多行，可在各行之间用回车符 (即“字符 (13)”)、换行符 (即“字符 (10)”) 或回车换行符的组合 (即：“字符 (13) + 字符 (10)”) 来分隔。如果提示信息太长或行数过多，超过部分将不会被显示出来"),
        edk::edk_arg!("窗口标题", SDT_TEXT, ArgState::OPTIONAL, "参数值指定显示在对话框标题栏中的文本。如果省略，默认为文本“请输入：”"),
        edk::edk_arg!("初始文本", SDT_TEXT, ArgState::OPTIONAL, "参数值指定初始设置到对话框输入文本框中的内容"),
        edk::edk_arg!("存放输入内容的变量", SDT_ALL, ArgState::RECEIVE_VAR, "参数值所指定的变量可以为数值或文本型，用于以不同的数据类型取回输入内容"),
        edk::edk_arg!("输入方式", SDT_INT, ArgState::OPTIONAL, "参数值可以为以下常量值： 1、#输入文本； 2、#输入整数； 3、#输入小数； 4、#输入密码。如果省略本参数，默认为“#输入文本”"),
        edk::edk_arg!("父窗口", SDT_ALL, ArgState::OPTIONAL, "指定输入框的父窗口,可以是一个\"窗口\"类型数据或者一个整数型窗口句柄.如果被省略,默认为无."),
    ],
    fn: dialogs_reg::input_box_cmd,
}

edk::edk_raw_cmd! {
    const_name: FN_MSG_BOX, entry_name: fn_msg_box, name: "信息框", eg: "MsgBox",
    explain: "在对话框中显示信息，等待用户单击按钮，并返回一个整数告诉用户单击哪一个按钮。该整数为以下常量值之一： 0、#确认钮； 1、#取消钮； 2、#放弃钮； 3、#重试钮； 4、#忽略钮； 5、#是钮； 6、#否钮。如果对话框有“取消”按钮，则按下 ESC 键与单击“取消”按钮的效果相同",
    category: 15, ret: SDT_INT, symbol: "krnln_fnMsgBox",
    args: [
        edk::edk_arg!("提示信息", SDT_ALL, ArgState::NONE, "提示信息只能为文本、数值、逻辑值或日期时间。如果提示信息为文本且包含多行，可在各行之间用回车符 (即“字符 (13)”)、换行符 (即“字符 (10)”) 或回车换行符的组合 (即：“字符 (13) + 字符 (10)”) 来分隔"),
        edk::edk_arg!("按钮", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "参数值由以下几组常量值组成，在将这些常量值相加以生成参数值时，每组值只能取用一个数字（第五组除外）： \r\n  第一组（描述对话框中显示按钮的类型与数目）：\r\n    0、#确认钮； 1、#确认取消钮； 2、#放弃重试忽略钮； 3、#取消是否钮；     4、#是否钮； 5、#重试取消钮\r\n  第二组（描述图标的样式）：\r\n    16、#错误图标； 32、#询问图标； 48、#警告图标； 64、#信息图标\r\n  第三组（说明哪一个按钮是缺省默认值）：\r\n    0、#默认按钮一； 256、#默认按钮二； 512、#默认按钮三； 768、#默认按钮四\r\n  第四组（决定如何等待消息框结束）：\r\n    0、#程序等待； 4096、#系统等待\r\n  第五组（其它）：\r\n    65536、#位于前台； 524288、#文本右对齐\r\n"),
        edk::edk_arg!("窗口标题", SDT_TEXT, ArgState::OPTIONAL, "参数值指定显示在对话框标题栏中的文本。如果省略，默认为文本“信息：”"),
        edk::edk_arg!("父窗口", SDT_ALL, ArgState::OPTIONAL, "指定信息框的父窗口,可以是一个\"窗口\"类型数据或者一个整数型窗口句柄.如果被省略,默认为无."),
    ],
    fn: dialogs_reg::msg_box_cmd,
}

#[edk::edk_cmd(
    name = "鸣叫", eg = "beep", category = 15, state = OS_WL, symbol = "krnln_fnBeep", const_name = FN_BEEP,
    explain = "通过计算机媒体设备或者喇叭发出一个声音"
)]
pub fn fn_beep() { crate::runtime::file_io::sys::beep(); }

edk::edk_raw_cmd! {
    const_name: FN_PLAY_MUSIC, entry_name: fn_play_music, name: "播放音乐", eg: "PlayMusic",
    explain: "可以播放 .WAV、.MID 声音文件或相应格式的字节集声音数据、声音资源。成功返回真，失败返回假",
    category: 16, state: OS_WL, ret: SDT_BOOL, symbol: "krnln_fnPlayMusic",
    args: [
        edk::edk_arg!("欲播放的音乐", SDT_ALL, ArgState::NONE, "参数值可以为 .WAV、.MID 声音文件名称或相应格式的字节集声音数据、声音资源"),
        edk::edk_arg!("是否循环播放", SDT_BOOL, ArgState::OPTIONAL, "为真表示指定音乐将被循环播放，否则仅只播放一次。如果本参数被省略，默认为仅播放一次"),
    ],
    fn: media_pic::play_music_cmd,
}

#[edk::edk_cmd(
    name = "停止播放", eg = "PlayStop", category = 16, state = OS_WL, symbol = "krnln_fnPlayStop", const_name = FN_PLAY_STOP,
    explain = "停止正在播放的音乐"
)]
pub fn fn_play_stop() { crate::runtime::file_io::media::stop_all(); }

edk::edk_raw_cmd! {
    const_name: FN_LOAD_WIN, entry_name: fn_load_win, name: "载入", eg: "LoadWin",
    explain: "载入指定的窗口，根据窗口的“可视”属性决定是否显示它。成功返回真，失败返回假",
    category: 18, ret: SDT_BOOL, symbol: "krnln_fnLoadWin",
    args: [
        edk::edk_arg!("欲载入的窗口", DTP_WIN, ArgState::NONE, "参数值指定欲载入的窗口"),
        edk::edk_arg!("父窗口", DTP_WIN, ArgState::OPTIONAL, "参数值指定欲载入窗口的父窗口，此窗口必须已经被载入。如果本参数被省略，表示无父窗口。如果窗口具有父窗口，其位置将永远位于父窗口的上面；当父窗口被关闭时，窗口将自动被关闭；当父窗口被禁止时，窗口将自动被禁止"),
        edk::edk_arg!("是否采用对话框方式", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE, "参数值指定用户在对被载入窗口进行操作的同时是否允许同时对其他窗口进行操作，如果本参数值为真且被载入窗口的“可视”属性为真，则命令将一直等待到该窗口被销毁后才返回", 1),
    ],
    fn: win_units::load_win_cmd,
}

edk::edk_raw_cmd! {
    const_name: FN_IS_CREATED, entry_name: fn_is_created, name: "是否已创建", eg: "IsCreated",
    explain: "如果指定的窗口或窗口组件有效且已经被载入或创建，返回真，否则返回假。对于窗口菜单项组件，如果其所处窗口已经被载入，命令将返回真，否则返回假",
    category: 18, ret: SDT_BOOL, symbol: "krnln_fnIsCreated",
    args: [edk::edk_arg!("欲被检查的窗口或窗口组件", SDT_ALL)],
    fn: win_units::is_created_cmd,
}

edk::edk_raw_cmd! {
    const_name: FN_GET_SUB_ADR, entry_name: fn_get_sub_adr, name: "取子程序地址", eg: "GetSubAdr",
    explain: "本命令已经被废弃",
    category: 18, state: CommandState(CommandState::HIDDEN.raw() | CommandState::OS_WIN.raw()), ret: SDT_INT_PTR,
    level: CommandLevel::HIGH, symbol: "krnln_fnGetSubAdr",
    args: [
        edk::edk_arg!("欲取地址的子程序", SDT_SUB_PTR, ArgState::NONE, "注意子程序的参数及返回值格式必须与DLL回调函数所要求的完全一致，否则结果不能预测。"),
        edk::edk_arg!("取用序号", SDT_INT, ArgState::NONE, "只能从0到19，注意执行命令时将取消本序号上以前所取出的子程序地址，所以必须首先确认原来的子程序地址已经不再被DLL回调，否则结果不能预测。"),
    ],
    fn: win_units::get_sub_adr_cmd,
}

edk::edk_raw_cmd! {
    const_name: FN_COMPRESS_BMP, entry_name: fn_compress_bmp, name: "压缩图片", eg: "CompressBMP",
    explain: "本命令已经不再被支持",
    category: 18, state: CommandState(CommandState::HIDDEN.raw() | CommandState::OS_WIN.raw()), ret: SDT_BIN, symbol: "krnln_fnCompressBMP",
    args: [
        edk::edk_arg!("欲压缩的BMP图片数据", SDT_ALL),
        edk::edk_arg!("压缩比例及是否转换为灰度", SDT_INT),
    ],
    fn: win_units::compress_bmp_cmd,
}

edk::edk_raw_cmd! {
    const_name: FN_GET_EVENT_UNIT, entry_name: fn_get_event_unit, name: "取事件组件", eg: "GetEventUnit",
    explain: "返回一个有效的组件型数据，指定当前所正在处理的事件是从何组件实际产生的。本命令主要用于在事件处理子程序中动态确定事件的来源。注意：只能在处理事件的过程首部使用本命令，如果在其它情况下使用，将产生运行时错误",
    category: 18, ret: SDT_ALL, level: CommandLevel::SECONDARY, symbol: "krnln_fnGetEventUnit",
    fn: win_units::get_event_unit_cmd,
}

edk::edk_raw_cmd! {
    const_name: FN_EVENT_POST, entry_name: fn_event_post, name: "事件转移", eg: "EventPost",
    explain: "设置将第一个组件上产生的所有事件转交由第二个同窗口同类型组件的事件处理子程序去处理，就好象此事件是在第二个组件上实际发生的一样。本命令可用来设置用同一事件处理子程序处理来自多个同类型组件的事件。使用时可与“取事件组件”命令、对象的“标记”属性等相配合。设置成功返回真，失败返回假",
    category: 18, ret: SDT_BOOL, level: CommandLevel::SECONDARY, symbol: "krnln_fnEventPost",
    args: [
        edk::edk_arg!("组件一", SDT_ALL, ArgState::NONE, "参数值指定欲将其事件转移的组件。如果该参数值指定的不是窗口内的组件，而是窗口本身，则不考虑“组件二”参数的设置情况，直接取消被指定窗口上所有组件事件转移设置"),
        edk::edk_arg!("组件二", SDT_ALL, ArgState::OPTIONAL, "参数值指定组件一事件转移到的目的组件，必须与组件一的类型相同且在同一窗口内，否则命令会失败。如果本参数被省略，将取消组件一的原有事件转移设置"),
    ],
    fn: win_units::event_post_cmd,
}

edk::edk_raw_cmd! {
    const_name: FN_COPY_WIN_UNIT, entry_name: fn_copy_win_unit, name: "复制窗口组件", eg: "CopyWinUnit",
    explain: "复制创建与指定窗口组件设计状态完全一致的新组件。该被复制组件将放在原组件的下面，其事件被自动转移到原组件上。如果复制时被复制窗口组件所在的窗口尚未被载入，那么复制出来的窗口组件也不会被立即创建，而会等到其所在窗口将来被载入时一并创建。并且此时复制出来的窗口组件将永久存在，就好象是用户在设计窗口时所加入的一样，不会因为其所在窗口被销毁而被抛弃；如果复制时被复制窗口组件所在的窗口已经被载入，该组件会被立即创建，但此时无论该组件的“可视”属性是真还是假，创建后的单元都将不会被显示，以便于用户进行属性调整。此时复制出来的窗口组件为临时存在，在其所在窗口被销毁后，此窗口组件将被抛弃，下次再载入原窗口时此窗口组件将不复存在。成功返回真，失败返回假",
    category: 18, ret: SDT_BOOL, level: CommandLevel::SECONDARY, symbol: "krnln_fnCopyWinUnit",
    args: [
        edk::edk_arg!("欲被复制的窗口组件", SDT_ALL, ArgState::NONE, "参数值不能为窗口本身、窗口菜单项组件、选择夹窗口组件"),
        edk::edk_arg!("存放新创建组件的变量", SDT_ALL, ArgState::RECEIVE_VAR, "该变量数据类型必须与被复制窗口组件数据类型完全一致，否则命令会失败"),
    ],
    fn: win_units::copy_win_unit_cmd,
}

#[edk::edk_cmd(
    name = "处理事件", eg = "DoEvents", category = 18, level = secondary, symbol = "krnln_fnDoEvents", const_name = FN_DO_EVENTS,
    explain = "暂时转让控制权，以便让 Windows 操作系统有机会处理其它的如用户键盘或鼠标输入等事件。直到操作系统处理并发送完程序队列中的所有事件后，命令才会返回"
)]
pub fn fn_do_events() { win_units::do_events(); }

edk::edk_raw_cmd! {
    const_name: FN_LOAD_PIC, entry_name: fn_load_pic, name: "载入图片", eg: "LoadPic",
    explain: "载入指定图片，以供画板、打印机等对象的“画图片”、“取图片宽度”、“取图片高度”之类成员命令使用。如成功则返回被载入图片的图片号，失败返回 0",
    category: 18, state: OS_WL, ret: SDT_INT_PTR, symbol: "krnln_fnLoadPic",
    args: [edk::edk_arg!("欲被载入的图片", SDT_ALL, ArgState::NONE, "参数值可以为 .JPG、.GIF、.BMP、.DIB、.ICO、.CUR 等等被支持格式的图片数据、图片资源或图片文件名")],
    fn: media_pic::load_pic_cmd,
}

#[edk::edk_cmd(
    name = "卸载图片", eg = "UnloadPic", category = 18, state = OS_WL, symbol = "krnln_fnUnloadPic", const_name = FN_UNLOAD_PIC,
    explain = "卸载被载入的图片，图片被卸载后不能再被使用。如果某图片被载入后未被卸载，在易程序退出时将自动被卸载"
)]
pub fn fn_unload_pic(
    #[arg(name = "图片号", explain = "参数值必须为调用“载入图片”命令所返回的图片号")] arg1: edk::IntPtr,
) {
    let _ = crate::runtime::image::unload_picture(arg1.0 as i32);
}

edk::edk_raw_cmd! {
    const_name: FN_EDIT, entry_name: fn_edit, name: "编辑", eg: "edit",
    explain: "提供一个对话框，用作查看或编辑修改当前数据库的记录，起始位置从当前记录开始。本命令退出后当前记录指针被移动到首记录",
    category: 19, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | CommandState::OS_WIN.raw()), symbol: "krnln_fnEdit",
    args: [
        edk::edk_arg!("标题", SDT_TEXT, ArgState::OPTIONAL, "本参数指定对话框的标题，如果被省略，默认为“数据库记录编辑”"),
        edk::edk_arg!("编辑方式", SDT_INT, ArgState::OPTIONAL, "可以为 0 或者以下常量值的组合： 1、#禁止修改； 2、#禁止添加； 4、#禁止删除； 8、#禁止自动判断（注：在默认情况下，系统将自动判断当前字节集字段的内容是否为图片或者声音，然后以对应的方式显示。使用本常量值可以禁止此功能）。 如果被省略，默认值为 0 "),
        edk::edk_arg!("字段范围", SDT_TEXT, ArgState(ArgState::OPTIONAL.raw() | ArgState::RECEIVE_ALL_TYPE.raw()), "本参数的各参数值顺序指定所有欲编辑字段的名称。如果被省略，默认为所有字段"),
    ],
    fn: dialogs_reg::edb_edit_cmd,
}

#[edk::edk_cmd(
    name = "置等待鼠标", eg = "SetWaitCursor", category = 15, symbol = "krnln_fnSetWaitCursor", const_name = FN_SET_WAIT_CURSOR,
    explain = "本命令设置现行鼠标的形状为沙漏形，用作在即将长时间执行程序前提示操作者"
)]
pub fn fn_set_wait_cursor() { crate::runtime::file_io::sys::set_wait_cursor(); }

#[edk::edk_cmd(
    name = "恢复鼠标", eg = "RestroeCursor", category = 15, symbol = "krnln_fnRestroeCursor", const_name = FN_RESTROE_CURSOR,
    explain = "本命令恢复现行鼠标的原有形状，用作与“置等待鼠标”命令配对使用"
)]
pub fn fn_restroe_cursor() { crate::runtime::file_io::sys::restore_cursor(); }

edk::edk_raw_cmd! {
    const_name: FN_PLAY_MIDI, entry_name: fn_play_midi, name: "播放MID", eg: "PlayMID",
    explain: "可以自动连续播放多个 MIDI 声音文件（注意不支持 WAV ）或相应格式的字节集声音数据、声音资源",
    category: 16, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | OS_WL.raw()), symbol: "krnln_fnPlayMidi",
    args: [
        edk::edk_arg!("播放次数", SDT_INT, ArgState::OPTIONAL, "为 -1 表示指定音乐将被循环播放，否则仅只播放指定的次数。如果本参数被省略，默认值为 1 "),
        edk::edk_arg!("间隔时间", SDT_INT, ArgState::OPTIONAL, "指定 MIDI 音乐之间的播放间隔时间，单位为 0.1 秒。如果本参数被省略，默认值为 0 "),
        edk::edk_arg!("欲播放的MIDI音乐", SDT_ALL, ArgState::RECEIVE_ALL_TYPE, "参数值可以为 MIDI 声音文件名称或相应格式的字节集声音数据、声音资源"),
    ],
    fn: media_pic::play_midi_cmd,
}

#[edk::edk_cmd(
    name = "取文本注册项", eg = "GetTextRegItem", category = 15, level = secondary, symbol = "krnln_fnGetTextRegItem", const_name = FN_GET_TEXT_REG_ITEM,
    explain = "在 Windows 注册表中返回指定的文本类型注册表项值。如欲读取注册项默认值，请在项目名后加“\\”号，如“test\\”。"
)]
pub fn fn_get_text_reg_item(
    #[arg(name = "根目录", explain = "可以为以下常量值之一： 1、#根类； 2、#现行设置； 3、#现行用户； 4、#本地机器； 5、#所有用户")] arg1: i32,
    #[arg(name = "全路径注册项名")] arg2: &str,
    #[arg(name = "默认文本", explain = "如果指定的注册表项不存在，将返回此默认文本。如果指定的注册表项不存在且本参数被省略，将返回一个长度为 0 的空文本")] arg3: Option<&str>,
) -> String {
    crate::runtime::file_io::sys::reg_get_item_text(arg1, arg2, arg3.unwrap_or(""))
}

#[edk::edk_cmd(
    name = "取数值注册项", eg = "GetNumRegItem", category = 15, level = secondary, symbol = "krnln_fnGetNumRegItem", const_name = FN_GET_NUM_REG_ITEM,
    explain = "在 Windows 注册表中返回指定的数值类型注册表项值。如欲读取注册项默认值，请在项目名后加“\\”号，如“test\\”。"
)]
pub fn fn_get_num_reg_item(
    #[arg(name = "根目录", explain = "可以为以下常量值之一： 1、#根类； 2、#现行设置； 3、#现行用户； 4、#本地机器； 5、#所有用户")] arg1: i32,
    #[arg(name = "全路径注册项名")] arg2: &str,
    #[arg(name = "默认数值", explain = "如果指定的注册表项不存在，将返回此默认数值。如果指定的注册表项不存在且本参数被省略，将返回数值 0")] arg3: Option<i32>,
) -> i32 {
    crate::runtime::file_io::sys::reg_get_item_num(arg1, arg2, arg3.unwrap_or(0))
}

#[edk::edk_cmd(
    name = "取字节集注册项", eg = "GetBinRegItem", category = 15, level = secondary, symbol = "krnln_fnGetBinRegItem", const_name = FN_GET_BIN_REG_ITEM,
    explain = "在 Windows 注册表中返回指定的字节集类型注册表项值。如欲读取注册项默认值，请在项目名后加“\\”号，如“test\\”。"
)]
pub fn fn_get_bin_reg_item(
    #[arg(name = "根目录", explain = "可以为以下常量值之一： 1、#根类； 2、#现行设置； 3、#现行用户； 4、#本地机器； 5、#所有用户")] arg1: i32,
    #[arg(name = "全路径注册项名")] arg2: &str,
    #[arg(name = "默认字节集", explain = "如果指定的注册表项不存在，将返回此默认字节集。如果指定的注册表项不存在且本参数被省略，将返回空字节集")] arg3: Option<&[u8]>,
) -> edk::Bytes {
    edk::Bytes(crate::runtime::file_io::sys::reg_get_item_bin(arg1, arg2, arg3.unwrap_or(&[])))
}

edk::edk_raw_cmd! {
    const_name: FN_SAVE_REG_ITEM, entry_name: fn_save_reg_item, name: "写注册项", eg: "SaveRegItem",
    explain: "在 Windows 注册表中保存或建立指定的注册表项。如欲写入注册项默认值，请在项目名后加“\\”号，如“test\\”。成功返回真，否则返回假。",
    category: 15, ret: SDT_BOOL, level: CommandLevel::SECONDARY, symbol: "krnln_fnSaveRegItem",
    args: [
        edk::edk_arg!("根目录", SDT_INT, ArgState::NONE, "可以为以下常量值之一： 1、#根类； 2、#现行设置； 3、#现行用户； 4、#本地机器； 5、#所有用户"),
        edk::edk_arg!("全路径注册项名", SDT_TEXT),
        edk::edk_arg!("欲写入值", SDT_ALL, ArgState::NONE, "参数值指定欲写入到指定注册表项中的值，只能为数值、文本或者字节集，否则命令将失败"),
    ],
    fn: dialogs_reg::save_reg_item_cmd,
}

#[edk::edk_cmd(
    name = "删除注册项", eg = "DeleteRegItem", category = 15, level = secondary, symbol = "krnln_fnDeleteRegItem", const_name = FN_DELETE_REG_ITEM,
    explain = "在 Windows 注册表中删除指定注册表项或注册表目录。如欲删除注册项默认值，请在项目名后加“\\”号，如“test\\”。成功返回真，否则返回假。注意在删除目录之前必须先删除该目录下所有的项目"
)]
pub fn fn_delete_reg_item(
    #[arg(name = "根目录", explain = "可以为以下常量值之一： 1、#根类； 2、#现行设置； 3、#现行用户； 4、#本地机器； 5、#所有用户")] arg1: i32,
    #[arg(name = "全路径注册项名")] arg2: &str,
) -> bool {
    crate::runtime::file_io::sys::reg_delete_item(arg1, arg2)
}

#[edk::edk_cmd(
    name = "注册项是否存在", eg = "IsRegItemExist", category = 15, level = secondary, symbol = "krnln_fnIsRegItemExist", const_name = FN_IS_REG_ITEM_EXIST,
    explain = "如果指定注册表项存在，返回真，否则返回假。如欲检查注册项是否有默认值，请在项目名后加“\\”号，如“test\\”"
)]
pub fn fn_is_reg_item_exist(
    #[arg(name = "根目录", explain = "可以为以下常量值之一： 1、#根类； 2、#现行设置； 3、#现行用户； 4、#本地机器； 5、#所有用户")] arg1: i32,
    #[arg(name = "全路径注册项名")] arg2: &str,
) -> bool {
    crate::runtime::file_io::sys::reg_item_exists(arg1, arg2)
}

edk::edk_raw_cmd! {
    const_name: FN_PLAY_MP3, entry_name: fn_play_mp3, name: "播放MP3", eg: "PlayMP3",
    explain: "可以自动连续播放多个 MP3 音乐文件",
    category: 16, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | OS_WL.raw()), reserved: 33768, symbol: "krnln_fnPlayMP3",
    args: [
        edk::edk_arg!("播放次数", SDT_INT, ArgState::OPTIONAL, "为 -1 表示指定音乐将被循环播放，否则仅只播放指定的次数。如果本参数被省略，默认值为 1 "),
        edk::edk_arg!("欲播放的MP3文件名", SDT_TEXT, ArgState::RECEIVE_ALL_TYPE),
    ],
    fn: media_pic::play_mp3_cmd,
}

#[edk::edk_cmd(
    name = "取默认底色", eg = "GetBackColor", category = 15, symbol = "krnln_fnGetSysBackColor", const_name = FN_GET_SYS_BACK_COLOR,
    explain = "取回Windows系统的默认窗口背景颜色"
)]
pub fn fn_get_sys_back_color() -> i32 { crate::runtime::file_io::sys::sys_back_color() }

#[edk::edk_cmd(
    name = "快照", eg = "GetWinPic", category = 15, level = high, symbol = "krnln_fnGetWinPic", const_name = FN_GET_WIN_PIC,
    explain = "捕获指定窗口或屏幕上所有现有显示内容，返回相应图片数据。如果失败，返回空字节集"
)]
pub fn fn_get_win_pic(
    #[arg(name = "窗口句柄", explain = "指定欲捕获其显示内容的窗口。如果被省略，默认为捕获屏幕显示内容")] arg1: Option<i32>,
    #[arg(name = "输出宽度", explain = "指定图片的输出宽度。如果小于0，参数值指定的是最终图片输出宽度相对于所取得图片宽度的百分比（最小为10%）；如果等于0，则按图片原宽度输出；如果大于0，指定输出图片的绝对宽度。如果本参数被省略，默认值为0")] arg2: Option<i32>,
    #[arg(name = "输出高度", explain = "指定图片的输出高度。如果小于0，参数值指定的是最终图片输出高度相对于所取得图片高度的百分比（最小为10%）；如果等于0，则按图片原高度输出；如果大于0，指定输出图片的绝对高度。如果本参数被省略，默认值为0")] arg3: Option<i32>,
) -> edk::Bytes {
    edk::Bytes(crate::runtime::file_io::sys::capture_win_pic(arg1, arg2.unwrap_or(0), arg3.unwrap_or(0)))
}

edk::edk_raw_cmd! {
    const_name: FN_MODI_PRG, entry_name: fn_modi_prg, name: "修改程序", eg: "ModiPrg",
    explain: "自3.0版起已不再支持",
    category: 21, state: CommandState(CommandState::HIDDEN.raw() | CommandState::OS_WIN.raw()), symbol: "krnln_fnModiPrg",
    args: [
        edk::edk_arg!("欲修改项目类型", SDT_INT, ArgState::NONE, "可以为以下常量值之一： 0、#常量； 1、#资源"),
        edk::edk_arg!("欲修改项目名称", SDT_TEXT, ArgState::NONE, "根据上一参数给出具体欲修改项目的名称，对应常量、资源分别为常量名、资源名"),
        edk::edk_arg!("数据", SDT_ALL, ArgState::NONE, "提供欲对指定项目写入的修改数据，数据类型必须与欲修改项目对应。即：为常量提供数值、文本、逻辑值或日期时间，为资源提供字节集"),
    ],
    noop,
}

edk::edk_raw_cmd! {
    const_name: FN_CLEAR_REC, entry_name: fn_clear_rec, name: "清除记录", eg: "ClearRec",
    explain: "自3.0版起已不再支持",
    category: 21, state: CommandState(CommandState::HIDDEN.raw() | CommandState::OS_WIN.raw()), symbol: "krnln_fnClearRec",
    noop,
}

edk::edk_raw_cmd! {
    const_name: FN_WRITE_PRG, entry_name: fn_write_prg, name: "写出程序", eg: "WritePrg",
    explain: "自3.0版起已不再支持",
    category: 21, state: CommandState(CommandState::HIDDEN.raw() | CommandState::OS_WIN.raw()), ret: SDT_TEXT, symbol: "krnln_fnWritePrg",
    args: [edk::edk_arg!("模板程序数据", SDT_BIN, ArgState::NONE, "此数据为用作模板程序的完整易源程序")],
    noop,
}

#[edk::edk_cmd(
    name = "密码输入框", eg = "InputDBPwd", category = 19, symbol = "krnln_fnIptDBPwd", const_name = FN_IPT_DB_PWD,
    explain = "本命令用作输入数据库的访问密码，如果用户在确认输入后（按下“确认”按钮或回车键）退出，返回真，否则返回假"
)]
pub fn fn_ipt_db_pwd(
    #[arg(name = "存放所输入密码的变量")] arg1: edk::ByRef<'_, String>,
    #[arg(name = "已重试次数", explain = "本参数提供已经重试输入密码的次数，用作在对话框中显示剩余次数（允许总次数恒定为3次）。如果本参数被省略，则默认值为0")] arg2: Option<i32>,
) -> bool {
    dialogs_reg::ipt_db_pwd(arg1, arg2)
}

edk::edk_raw_cmd! {
    const_name: EDK_KRNLN_CMD_622, entry_name: edk_krnln_cmd_622, name: "???", eg: "???",
    explain: "本命令所处位置原有命令由于其所在支持库无法被载入，因而被本命令所取代",
    category: 18, state: CommandState(CommandState::ERROR.raw() | OS_WL.raw() | CommandState::OS_UNIX.raw()), symbol: "edk_krnln_cmd_622",
    noop,
}

edk::edk_raw_cmd! {
    const_name: FN_SYNC_PLAY_MP3, entry_name: fn_sync_play_mp3, name: "同步播放MP3", eg: "SyncPlayMP3",
    explain: "播放一次指定的MP3音乐文件，在播放过程中，会自动给指定标签组件发送反馈事件通知，以同步提供当前播放进度百分比",
    category: 16, reserved: 33768, symbol: "krnln_fnSyncPlayMP3",
    args: [
        edk::edk_arg!("欲播放的MP3文件名", SDT_TEXT),
        edk::edk_arg!("起始播放位置", SDT_INT, ArgState::OPTIONAL, "指定MP3的起始播放百分比位置，此值范围应在0-100之间。如果被省略，默认值为零，即从首部起始播放"),
        edk::edk_arg!("欲通知的反馈标签", DTP_LABEL, ArgState::OPTIONAL, "如果本参数提供了有效的标签组件，在MP3播放过程中，会同步不断地给该组件发送反馈事件通知，该事件的第一个参数提供现行播放百分比位置，为0-100之间。MP3播放完毕后，将固定收到一个播放百分比参数为100的事件通知"),
        edk::edk_arg!("保留参数", SDT_TEXT, ArgState::OPTIONAL),
    ],
    fn: media_pic::sync_play_mp3_cmd,
}

#[edk::edk_cmd(
    name = "暂停播放MP3", eg = "PauseMP3Play", category = 16, state = OS_WL, symbol = "krnln_fnPausePlayMP3", const_name = FN_PAUSE_PLAY_MP3,
    explain = "如果当前正在播放由“播放MP3”或“同步播放MP3”命令所指定的MP3音乐，则将其暂停"
)]
pub fn fn_pause_play_mp3() { crate::runtime::file_io::media::pause_mp3(); }

#[edk::edk_cmd(
    name = "继续播放MP3", eg = "UnPauseMP3Play", category = 16, state = OS_WL, symbol = "krnln_fnUnPausePlayMP3", const_name = FN_UN_PAUSE_PLAY_MP3,
    explain = "如果当前由“播放MP3”或“同步播放MP3”命令所播放MP3音乐已经被暂停，则继续播放"
)]
pub fn fn_un_pause_play_mp3() { crate::runtime::file_io::media::unpause_mp3(); }

#[edk::edk_cmd(
    name = "取MP3播放状态", eg = "GetMP3PlayState", category = 16, state = OS_WL, symbol = "krnln_fnGetMP3PlayState", const_name = FN_GET_MP3_PLAY_STATE,
    explain = "返回当前由“播放MP3”或“同步播放MP3”命令所播放MP3音乐的播放状态： 0：已经被停止或未播放； -1：正在播放但被暂停； 1：正在播放"
)]
pub fn fn_get_mp3_play_state() -> i32 { crate::runtime::file_io::media::get_mp3_state() }

edk::edk_raw_cmd! {
    const_name: FN_OPEN_MANY_FILE_DIALOG, entry_name: fn_open_many_file_dialog, name: "多文件对话框", eg: "OpenManyFileDialog",
    explain: "显示一个文件打开对话框，允许用户选择或输入多个所需要打开的已存在文件，返回用户所选择或输入后的结果文本数组。如果用户未输入或按“取消”按钮退出，则返回一个成员数为0的空文本数组",
    category: 15, state: CommandState(CommandState::RETURN_ARRAY.raw() | CommandState::OS_WIN.raw()), ret: SDT_TEXT, symbol: "krnln_fnOpenManyFileDialog",
    args: [
        edk::edk_arg!("标题", SDT_TEXT, ArgState::OPTIONAL, "指定文件打开对话框的标题，如果被省略，则默认为“请输入欲打开的文件：”"),
        edk::edk_arg!("过滤器", SDT_TEXT, ArgState::OPTIONAL, "过滤器文本由单个或多个成对的文本串组成，每对文本串的第一个描述显示形式，如：“文本文件（*.txt）”；第二个指定实际的过滤匹配符，如：“*.txt”，所有各文本串之间用“|”号隔开。如果被省略，则默认没有过滤器"),
        edk::edk_arg!("初始过滤器", SDT_INT, ArgState::OPTIONAL, "如果上一参数提供了有效的过滤器文本，则本参数用作指定初始的过滤器，0为第一个过滤器。如果被省略，则默认值为0"),
        edk::edk_arg!("初始目录", SDT_TEXT, ArgState::OPTIONAL, "指定当打开对话框时所自动跳转到的目录，如果被省略，则默认为当前目录"),
        edk::edk_arg!("不改变目录", SDT_BOOL, ArgState::OPTIONAL, "指定在对话框关闭后是否自动返回到进入对话框前的文件目录，如果被省略，则默认值为假"),
        edk::edk_arg!("父窗口", SDT_ALL, ArgState::OPTIONAL, "指定对话框的父窗口,可以是一个\"窗口\"类型数据或者一个整数型窗口句柄.如果被省略,默认为无."),
    ],
    fn: dialogs_reg::open_many_file_dialog_cmd,
}

edk::edk_raw_cmd! {
    const_name: FN_GET_UNIT_NAME, entry_name: fn_get_unit_name, name: "取组件名称", eg: "GetUnitName",
    explain: "返回指定窗口组件的名称，如果所提供对象不是窗口组件，将返回空文本",
    category: 18, ret: SDT_TEXT, symbol: "krnln_fnGetUnitName",
    args: [edk::edk_arg!("窗口组件", SDT_ALL)],
    fn: win_units::get_unit_name_cmd,
}

edk::edk_raw_cmd! {
    const_name: FN_GET_OBJECT_TYPE, entry_name: fn_get_object_type, name: "取对象类型", eg: "GetObjectType",
    explain: "如果指定对象的类型为在支持库内定义的数据类型，则返回该数据类型的名称，否则返回空文本",
    category: 18, state: OS_WL, ret: SDT_TEXT, symbol: "krnln_fnGetObjectType",
    args: [edk::edk_arg!("欲取类型的对象", SDT_ALL)],
    fn: win_units::get_object_type_cmd,
}

edk::edk_raw_cmd! {
    const_name: FN_FIND_UNIT, entry_name: fn_find_unit, name: "寻找组件", eg: "FindUnit",
    explain: "按照指定条件寻找符合要求的窗口组件，成功返回非零寻找句柄，未找到返回零。注意，所返回的非零寻找句柄在不再使用后必须调用“清除组件寻找句柄”命令释放",
    category: 18, ret: SDT_INT_PTR, symbol: "krnln_fnFindUnit",
    args: [
        edk::edk_arg!("父组件", SDT_ALL, ArgState::NONE, "指定欲寻找组件的直接或间接父组件，可以为容器组件或窗口"),
        edk::edk_arg!("名称前缀", SDT_TEXT, ArgState::OPTIONAL, "指定欲寻找组件的名称前缀，只有以此名称开头的组件才能符合要求。如果参数名以\"@\"字符开头,则进行精确名称查找(不包括该\"@\"字符).如果本参数被省略，默认为空文本"),
        edk::edk_arg!("类型", SDT_TEXT, ArgState::OPTIONAL, "指定欲寻找组件的类型名称，如果提供空文本，则表示无类型要求。如果本参数被省略，默认为空文本"),
        edk::edk_arg!("标记最小值", SDT_INT, ArgState::OPTIONAL, "指定欲寻找组件的标记的最小值，只有其“标记”属性转换到的数值大于或等于该值的组件才能符合要求。如果本参数被省略，默认为最小可能整数值"),
        edk::edk_arg!("标记最大值", SDT_INT, ArgState::OPTIONAL, "指定欲寻找组件的标记的最大值，只有其“标记”属性转换到的数值小于或等于该值的组件才能符合要求。如果本参数被省略，默认为最大可能整数值"),
    ],
    fn: find_units::find_unit_cmd,
}

#[edk::edk_cmd(
    name = "取找到组件数目", eg = "GetFoundUnitCount", category = 18, symbol = "krnln_fnGetFoundUnitCount", const_name = FN_GET_FOUND_UNIT_COUNT,
    explain = "返回“寻找组件”命令所找到的组件数目"
)]
pub fn fn_get_found_unit_count(
    #[arg(name = "组件寻找句柄", explain = "由“寻找组件”命令所返回的寻找句柄")] arg1: edk::IntPtr,
) -> i32 {
    find_units::found_count(arg1.0)
}

edk::edk_raw_cmd! {
    const_name: FN_GET_FOUND_UNIT, entry_name: fn_get_found_unit, name: "取所找到组件", eg: "GetFoundUnit",
    explain: "返回“寻找组件”命令所找到的指定索引位置处的组件",
    category: 18, ret: SDT_ALL, symbol: "krnln_fnGetFoundUnit",
    args: [
        edk::edk_arg!("组件寻找句柄", SDT_INT_PTR, ArgState::NONE, "由“寻找组件”命令所返回的寻找句柄"),
        edk::edk_arg!("组件索引位置", SDT_INT, ArgState::NONE, "本参数必须大于等于零且小于“取找到组件数目”所返回的寻找到组件数目"),
    ],
    fn: find_units::get_found_unit_cmd,
}

#[edk::edk_cmd(
    name = "清除组件寻找句柄", eg = "ReleaseFounddHandle", category = 18, symbol = "krnln_fnReleaseFoundHandle", const_name = FN_RELEASE_FOUND_HANDLE,
    explain = "释放“寻找组件”命令所返回的组件寻找句柄，此句柄以后不能再使用"
)]
pub fn fn_release_found_handle(
    #[arg(name = "组件寻找句柄", explain = "由“寻找组件”命令所返回的寻找句柄")] arg1: edk::IntPtr,
) {
    find_units::found_release(arg1.0);
}
