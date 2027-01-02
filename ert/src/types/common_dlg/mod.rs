//! 数据类型 30「通用对话框」 (CommonDlg) — 纯 Win32 动态加载 `comdlg32.dll` 对话框组件。
//! 模块入口：元数据表、EDK `ITF_*` 接口与子模块再导出。

#[cfg(windows)]
use core::mem::transmute;

use edk::abi::*;

#[cfg(windows)]
mod cdlg_w32;
mod commands;
#[cfg(windows)]
mod dialog;
#[cfg(windows)]
mod props;
#[cfg(windows)]
mod unit;

pub(crate) use commands::common_dlg_open;

static PROPERTIES: [UnitProperty; 30] = edk::edk_host_public_props![
    edk::edk_unit_prop!("类型", "style", PropertyKind::PICK_INT, PropertyState(PropertyState::GROUP_LINE.raw() | PropertyState::OS_WINDOWS.raw()), "", "打开文件\0保存文件\0字体选择\0打开帮助\0"),
    edk::edk_unit_prop!("标题", "caption", PropertyKind::TEXT, PropertyState::OS_WINDOWS, "仅适用于打开文件和保存文件对话框"),
    edk::edk_unit_prop!("文件名", "FileName", PropertyKind::TEXT, PropertyState::OS_WINDOWS, "从本属性中读取的文件名包括驱动器符和全路径目录，同时本属性也用作初始对话框中的文件名编辑框"),
    edk::edk_unit_prop!("过滤器", "filter", PropertyKind::TEXT, PropertyState::OS_WINDOWS, "过滤器文本由单个或多个成对的文本串组成，每对文本串的第一个描述显示形式，如：“文本文件（*.txt）”；第二个指定实际的过滤匹配符，如：“*.txt”，所有各文本串之间用“|”号隔开。"),
    edk::edk_unit_prop!("初始过滤器", "FilterIndex", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::OS_WINDOWS.raw()), "指定初始的过滤器，0为第一个过滤器"),
    edk::edk_unit_prop!("初始目录", "InitialDir", PropertyKind::TEXT, PropertyState::OS_WINDOWS, "指定当打开对话框时所自动跳转到的目录"),
    edk::edk_unit_prop!("默认文件后缀", "DefExt", PropertyKind::TEXT, PropertyState::OS_WINDOWS, "指定当用户没有输入文件的后缀名称时所自动使用的文件后缀名称"),
    edk::edk_unit_prop!("创建时提示", "CreatePrompt", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "当类型为打开文件对话框时，如果用户指定了一个不存在的文件名称，是否提示用户即将创建它"),
    edk::edk_unit_prop!("文件必须存在", "FileMustExist", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "当类型为打开文件对话框时，是否允许用户指定一个不存在的文件"),
    edk::edk_unit_prop!("文件覆盖提示", "OverWritePrompt", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "当类型为保存文件对话框时，如果用户指定了一个已经存在的文件，是否询问用户确定覆盖此文件"),
    edk::edk_unit_prop!("目录必须存在", "PathMustExist", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "是否允许用户指定一个不存在的目录"),
    edk::edk_unit_prop!("不改变目录", "NoChangeDir", PropertyKind::BOOL, PropertyState(PropertyState::GROUP_LINE.raw() | PropertyState::OS_WINDOWS.raw()), "在对话框关闭后是否自动返回到进入对话框时的文件目录"),
    edk::edk_unit_prop!("字体颜色", "FontColor", PropertyKind::COLOR, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("加粗", "FontBold", PropertyKind::BOOL, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("倾斜", "FontItalic", PropertyKind::BOOL, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("删除线", "StrikeOut", PropertyKind::BOOL, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("下划线", "UnderLine", PropertyKind::BOOL, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("字体名称", "FontName", PropertyKind::TEXT, PropertyState::OS_WINDOWS, "如果不指定字体名称和字体大小，将自动使用标准的Windows图形字体。如果指定了字体大小但没有指定字体名称，将自动使用“宋体”"),
    edk::edk_unit_prop!("字体大小", "FontSize", PropertyKind::INT, PropertyState(PropertyState::GROUP_LINE.raw() | PropertyState::OS_WINDOWS.raw()), "单位为1/72英寸，如果不指定字体名称和字体大小，将自动使用标准的Windows图形字体"),
    edk::edk_unit_prop!("帮助文件名", "HelpFileName", PropertyKind::TEXT, PropertyState::OS_WINDOWS, "指定欲打开帮助文件的名称，如果没有指定帮助文件，将使用默认帮助文件名称，即本易程序的文件名称（不含其后缀）＋“.hlp”后缀"),
    edk::edk_unit_prop!("帮助命令", "HelpCommand", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "", "显示帮助主题\0显示指定标志信息\0弹出指定标志信息\0确定帮助已显示\0显示帮助软件使用方法\0退出帮助\0"),
    edk::edk_unit_prop!("帮助标志值", "HelpContext", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::OS_WINDOWS.raw()), "仅在帮助命令为“显示指定标志信息”和“弹出指定标志信息”时才有效，用于指定相应的帮助标志数值"),
];

/// Component kind tag for `通用对话框` (type_id = 30).
#[cfg(windows)]
pub(crate) const COMMON_DLG_KIND_TAG: u32 = 0x4B00_001E;

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = CommonDlg,
    |id| {
        #[cfg(windows)]
        {
            match id {
                InterfaceId::CREATE_UNIT => {
                    Some(transmute::<PfnCreateUnit, PfnInterface>(unit::create_common_dlg))
                }
                InterfaceId::NOTIFY_PROPERTY_CHANGED => {
                    Some(transmute::<PfnNotifyPropertyChanged, PfnInterface>(
                        unit::notify_property_changed_common_dlg,
                    ))
                }
                InterfaceId::GET_PROPERTY_DATA => {
                    Some(transmute::<PfnGetPropertyData, PfnInterface>(
                        unit::get_property_data_common_dlg,
                    ))
                }
                InterfaceId::GET_ALL_PROPERTY_DATA => {
                    Some(transmute::<PfnGetAllPropertyData, PfnInterface>(
                        unit::get_all_property_data_common_dlg,
                    ))
                }
                InterfaceId::LANG_CNV => {
                    Some(transmute::<PfnLangCnv, PfnInterface>(unit::lang_cnv_common_dlg))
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

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(30);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("通用对话框"),
    eg_name: edk::cstr!("CommonDlg"),
    explain: core::ptr::null(),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(
        DataTypeState::WINDOW_UNIT.raw()
            | DataTypeState::FUNCTION_PROVIDER.raw()
            | DataTypeState::OS_WIN.raw(),
    ),
    unit_bmp_id: 1027,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 30,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
