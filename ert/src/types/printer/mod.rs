//! 数据类型 32「打印机」 (printer, `type_id = 32` / `0x00010021`).
//!   (`GetDefaultPrinterW`, `OpenPrinterW`, `ClosePrinter`, `DocumentPropertiesW`,
//!   `AddFormW`, `SetFormW`, `DeleteFormW`, `GetFormW`, `EnumFormsW`) via `LoadLibraryW` +
//!   `GetProcAddress` on first use.
//!   brushes, 8-direction gradients, picture handle rendering, and text formatting.

#[cfg(windows)]
use core::mem::transmute;

use edk::abi::*;

#[cfg(windows)]
mod dyn_print;
#[cfg(windows)]
mod props;
#[cfg(windows)]
mod state;
#[cfg(windows)]
mod unit;
mod commands;
mod forms;
#[cfg(all(test, windows))]
mod tests;

pub(crate) use commands::*;
pub(crate) use forms::*;

static PROPERTIES: [UnitProperty; 35] = edk::edk_host_public_props![
    edk::edk_unit_prop!("绘画单位", "unit", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "本属性指定绘画时所使用的单位，坐标系的 X 轴从左到右，Y 轴从上到下", "像素点\0 0.1毫米\0 0.01毫米\0 0.01英寸\0 0.001英寸\0 1/1440英寸\0"),
    edk::edk_unit_prop!("画笔类型", "PenStyle", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "", "空笔\0直线\0划线\0点线\0点划线\0双点划线\0内直线\0"),
    edk::edk_unit_prop!("画出方式", "DrawRop2", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "有关各种画出方式的说明为： 0、黑色：始终画出黑色；1、非或笔：或笔的相反；2、与非笔：背景色以及画笔反相二者共有颜色的组合；3、非复制笔：复制笔的相反；4、与笔非：画笔以及已有颜色反相二者共有颜色的组合；5、反转：已有颜色的反相；6、异或笔：画笔的颜色以及已有颜色的组合，只取其一；7、非与笔：与笔的相反；8、与笔：画笔和已有二者共有颜色的组合；9、非异或笔：异或笔的相反；10、无操作：原有保持不变。该设置实际上关闭画笔；11、或非笔：已有颜色与画笔颜色反相的组合；12、复制笔（缺省值）：画笔颜色；13、或笔非：画笔颜色与已有颜色的反相的组合；14、或笔：画笔颜色与已有颜色的组合；15、白色：始终画出白色", "黑色\0非或笔\0与非笔\0非复制笔\0与笔非\0反转\0异或笔\0非与笔\0与笔\0非异或笔\0无操作\0或非笔\0复制笔\0或笔非\0或笔\0白色\0"),
    edk::edk_unit_prop!("画笔粗细", "PenWidth", PropertyKind::INT, PropertyState::OS_WINDOWS, "使用现行绘画单位，如果为0，表示画笔的粗细为一个像素点。注意：当画笔类型为划线、点线、点划线、双点划线时，本属性无效，画笔宽度始终为一个像素点"),
    edk::edk_unit_prop!("画笔颜色", "PenColor", PropertyKind::COLOR, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("刷子类型", "BrushStyle", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "各种格式刷子将使用当前文本背景颜色作为刷子背景颜色", "空刷子\0颜色刷子\0右斜线\0直交叉线\0斜交叉线\0左斜线\0横线\0竖线\0 5%色点\0 10%色点\0 20%色点\0 25%色点\0 30%色点\0 40%色点\0 50%色点\0 60%色点\0 70%色点\0 75%色点\0 80%色点\0 90%色点\0浅色上对角线\0浅色下对角线\0深色上对角线\0深色下对角线\0宽上对角线\0宽下对角线\0浅色竖线\0浅色横线\0窄竖线\0窄横线\0深色竖线\0深色横线\0上对角虚线\0下对角虚线\0横虚线\0竖虚线\0小纸屑\0大纸屑\0之字形\0波浪线\0对角砖形\0横向砖形\0纺织物\0方格呢\0草皮\0虚格线\0点式菱形\0瓦形\0棚架\0球体\0小网格\0大网格\0小棋盘\0大棋盘\0空心菱形\0实心菱形\0"),
    edk::edk_unit_prop!("刷子颜色", "BrushColor", PropertyKind::COLOR, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("文本颜色", "TextColor", PropertyKind::COLOR, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("文本背景颜色", "TextBackColor", PropertyKind::COLOR_TRANS, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("字体", "font", PropertyKind::FONT, PropertyState(PropertyState::GROUP_LINE.raw() | PropertyState::OS_WINDOWS.raw()), ""),
    edk::edk_unit_prop!("打印作业名", "title", PropertyKind::TEXT, PropertyState::OS_WINDOWS, "在打印过程中，本属性的内容将显示在由系统自动提供的打印状态对话框及 Windows 打印管理器中。如果为空，默认为“未命名打印作业”"),
    edk::edk_unit_prop!("打印份数", "PrintCopies", PropertyKind::INT, PropertyState::OS_WINDOWS, "本属性用作为打印设置对话框中的打印份数编辑框提供初始值，当用户从打印设置对话框中确认返回后，属性值提供用户所实际设置的需要打印份数。需了解的是：如果被选定打印机硬件支持多份拷贝功能，无论用户设置打印份数为多少，打印设置对话框永远返回 1 ，多份打印被转交给打印机硬件去自动完成。如果在进入打印设置对话框前置属性值为 -1 ，表明现行易程序不支持多份打印，此时系统会自动检查当前所选择打印机硬件，如果该打印机硬件支持多份拷贝，将允许用户指定打印份数并启用硬件多份拷贝功能，否则不允许，打印设置对话框返回后属性值保持不变。如果使用“开始打印”方法进入打印时没有调用打印设置对话框，本属性值保持不变"),
    edk::edk_unit_prop!("多份打印方式", "Collate", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "本属性用作为打印设置对话框中“份数”组中的“分页”选择框提供初始值，当用户从打印设置对话框中确认返回后，属性值提供用户所实际设置的值。如果使用“开始打印”方法进入打印时没有调用打印设置对话框，本属性值保持不变"),
    edk::edk_unit_prop!("最小页号", "MinPage", PropertyKind::INT, PropertyState::OS_WINDOWS, "本属性用作为打印设置对话框提供最小页号值，如果在进入打印设置对话框前置属性值为 -1 ，打印设置对话框中将不允许用户设置页打印范围。如果使用“开始打印”方法进入打印时没有调用打印设置对话框，本属性值保持不变"),
    edk::edk_unit_prop!("最大页号", "MaxPage", PropertyKind::INT, PropertyState::OS_WINDOWS, "本属性用作为打印设置对话框提供最大页号值。如果置为 -1 ，表示最大页号不受限制。如果“最小页号”属性值被置为 -1 ，本属性无意义。如果使用“开始打印”方法进入打印时没有调用打印设置对话框，本属性值保持不变"),
    edk::edk_unit_prop!("首页页号", "FromPage", PropertyKind::INT, PropertyState::OS_WINDOWS, "本属性用作为打印设置对话框中的首打印页页号编辑框提供初始值，当用户从打印设置对话框中确认返回后，属性值提供用户所实际设置的首打印页页号，此值将在“最小页号”属性值及“最大页号”属性值之间。但如果用户选择了全部打印或者打印选择区，本属性值将为 -1 。如果“最小页号”属性值被置为 -1 ，本属性无意义。如果使用“开始打印”方法进入打印时没有调用打印设置对话框，本属性值保持不变"),
    edk::edk_unit_prop!("末页页号", "ToPage", PropertyKind::INT, PropertyState::OS_WINDOWS, "本属性用作为打印设置对话框中的末打印页页号编辑框提供初始值，如果置为 -1 ，表示不提供。当用户从打印设置对话框中确认返回后，属性值提供用户所实际设置的末打印页页号，此值将在“首页页号”属性值及“最大页号”属性值之间。但如果用户选择了全部打印或者打印选择区，本属性值将为 -1 。如果“最小页号”属性值被置为 -1 ，本属性无意义。如果使用“开始打印”方法进入打印时没有调用打印设置对话框，本属性值保持不变"),
    edk::edk_unit_prop!("打印选择区", "PrintSel", PropertyKind::INT, PropertyState(PropertyState::GROUP_LINE.raw() | PropertyState::OS_WINDOWS.raw()), "本属性用作为打印设置对话框中“选择的范围”选择框提供初始值，为 1 表示真，为 0 表示假。当用户从打印设置对话框中确认返回后，属性值提供用户所实际设置的值。如果在进入打印设置对话框前置属性值为 -1 ，打印设置对话框中将不允许用户选取该选择框。如果使用“开始打印”方法进入打印时没有调用打印设置对话框，本属性值保持不变"),
    edk::edk_unit_prop!("左边空", "LeftSpace", PropertyKind::INT, PropertyState::OS_WINDOWS, "本属性指定打印时打印纸左边所留空白的尺寸，使用现行绘画单位，由系统自动提供支持"),
    edk::edk_unit_prop!("顶边空", "TopSpace", PropertyKind::INT, PropertyState::OS_WINDOWS, "本属性指定打印时打印纸顶边所留空白的尺寸，使用现行绘画单位，由系统自动提供支持"),
    edk::edk_unit_prop!("右边空", "RightSpace", PropertyKind::INT, PropertyState::OS_WINDOWS, "本属性指定打印时打印纸右边所留空白的尺寸，使用现行绘画单位，由系统自动提供支持"),
    edk::edk_unit_prop!("底边空", "BottomSpace", PropertyKind::INT, PropertyState::OS_WINDOWS, "本属性指定打印时打印纸底边所留空白的尺寸，使用现行绘画单位，由系统自动提供支持"),
    edk::edk_unit_prop!("当前页号", "page", PropertyKind::INT, PropertyState(PropertyState::READ_ONLY.raw() | PropertyState::OS_WINDOWS.raw()), "本属性提供现行打印页的页号，由系统自行维护。页号值从“首页页号”属性值开始，如果“最小页号”属性值被置为 -1 ，页号值从 1 开始。在以下情况下属性值被自动增一： 1、使用“写文本行”方法打印一行文本并且要打印文本行的高度当前页容纳不下（此时将会首先自动换页）； 2、使用“换页”方法。本属性仅在打印作业过程中有效"),
    edk::edk_unit_prop!("已打印份数", "copies", PropertyKind::INT, PropertyState(PropertyState::READ_ONLY.raw() | PropertyState::OS_WINDOWS.raw()), "本属性提供现行所已经打印的份数（含当前份），由系统自行维护。在调用“开始下一份”方法后，本属性值被自动加一"),
    edk::edk_unit_prop!("打印区宽度", "width", PropertyKind::INT, PropertyState(PropertyState::READ_ONLY.raw() | PropertyState::OS_WINDOWS.raw()), "本属性提供了打印纸实际可打印区域宽度减去左右边空后的值，使用现行绘画单位，仅在打印作业过程中有效"),
    edk::edk_unit_prop!("打印区高度", "height", PropertyKind::INT, PropertyState(PropertyState::READ_ONLY.raw() | PropertyState::OS_WINDOWS.raw()), "本属性提供了打印纸实际可打印区域高度减去上下边空后的值，使用现行绘画单位，仅在打印作业过程中有效"),
    edk::edk_unit_prop!("打印被中止", "abort", PropertyKind::BOOL, PropertyState(PropertyState::READ_ONLY.raw() | PropertyState::OS_WINDOWS.raw()), "如果在打印时使用了系统所提供的打印状态对话框，并且在打印过程中用户已经选择中止打印取消了打印作业（系统自动支持），本属性值为真，否则为假。易程序在进行打印的过程中一旦发现本属性值为真，应该退出此过程"),
];

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(32);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("打印机"),
    eg_name: edk::cstr!("printer"),
    explain: core::ptr::null(),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(
        DataTypeState::WINDOW_UNIT.raw()
            | DataTypeState::FUNCTION_PROVIDER.raw()
            | DataTypeState::OS_WIN.raw(),
    ),
    unit_bmp_id: 1035,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 35,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};

/// Unique `kind_tag` for `[32] 打印机` (`0x4B00_0000 | 32`).
#[cfg(windows)]
pub(crate) const PRINTER_KIND_TAG: u32 = 0x4B00_0020;

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = printer,
    |id| {
        #[cfg(windows)]
        {
            match id {
                InterfaceId::CREATE_UNIT => {
                    Some(transmute::<PfnCreateUnit, PfnInterface>(unit::create_unit))
                }
                InterfaceId::NOTIFY_PROPERTY_CHANGED => {
                    Some(transmute::<PfnNotifyPropertyChanged, PfnInterface>(
                        unit::notify_property_changed,
                    ))
                }
                InterfaceId::GET_PROPERTY_DATA => {
                    Some(transmute::<PfnGetPropertyData, PfnInterface>(
                        unit::get_property_data,
                    ))
                }
                InterfaceId::GET_ALL_PROPERTY_DATA => {
                    Some(transmute::<PfnGetAllPropertyData, PfnInterface>(
                        unit::get_all_property_data,
                    ))
                }
                InterfaceId::LANG_CNV => {
                    Some(transmute::<PfnLangCnv, PfnInterface>(unit::lang_cnv))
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
