//! 数据类型 32「打印机」 (printer, `type_id = 32` / `0x00010021`).
//!   (`GetDefaultPrinterW`, `OpenPrinterW`, `ClosePrinter`, `DocumentPropertiesW`,
//!   `AddFormW`, `SetFormW`, `DeleteFormW`, `GetFormW`, `EnumFormsW`) via `LoadLibraryW` +
//!   `GetProcAddress` on first use.
//!   brushes, 8-direction gradients, picture handle rendering, and text formatting.

use core::ffi::{c_char, c_void, CStr};
use core::mem::{size_of, transmute, zeroed};
use core::ptr;

use edk::abi::*;

#[cfg(windows)]
use std::sync::OnceLock;

#[cfg(windows)]
use edk::ui::{from_wide as from_utf16, to_wide_nul as to_utf16};

#[cfg(windows)]
use crate::runtime::ui_common::{
    apply_lang_cnv_font, apply_lang_cnv_string, decode_utf8_or_gbk,
    ensure_window_class_registered, w32, PropReader, PropWriter,
    ScopedHBrush, ScopedHDC, ScopedHFont, ScopedHPen, CLR_DEFAULT,
};

#[cfg(windows)]
fn cstr_bytes_with_nul(s: &str) -> Vec<u8> {
    let mut v = Vec::with_capacity(s.len() + 1);
    v.extend_from_slice(s.as_bytes());
    v.push(0);
    v
}
#[cfg(windows)]
use crate::runtime::ui_host;
#[cfg(windows)]
use crate::runtime::value;
#[cfg(windows)]
use crate::types::draw_panel::draw_common::{
    create_draw_brush, create_draw_pen, create_scaled_draw_font, draw_picture_handle,
    fill_gradient_rect, format_printable_arg, gdi, normalize_rect, paint_non_visual_design_icon,
    query_picture_handle_size, set_draw_unit,
};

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

// 1. Dynamic `comdlg32.dll` & `winspool.drv` ABI + Loaders (ZERO static links)

#[cfg(windows)]
#[allow(dead_code, non_camel_case_types, non_snake_case)]
mod dyn_print {
    use super::*;

    pub const PD_SELECTION: u32 = 0x0000_0001;
    pub const PD_PAGENUMS: u32 = 0x0000_0002;
    pub const PD_NOSELECTION: u32 = 0x0000_0004;
    pub const PD_NOPAGENUMS: u32 = 0x0000_0008;
    pub const PD_COLLATE: u32 = 0x0000_0010;
    pub const PD_PRINTTOFILE: u32 = 0x0000_0020;
    pub const PD_RETURNDEFAULT: u32 = 0x0000_0400;
    pub const PD_USEDEVMODECOPIESANDCOLLATE: u32 = 0x0004_0000;

    pub const OFN_OVERWRITEPROMPT: u32 = 0x0000_0002;
    pub const OFN_HIDEREADONLY: u32 = 0x0000_0004;
    pub const OFN_EXPLORER: u32 = 0x0008_0000;

    pub const DM_ORIENTATION: u32 = 0x0000_0001;
    pub const DM_PAPERSIZE: u32 = 0x0000_0002;
    pub const DM_PAPERLENGTH: u32 = 0x0000_0004;
    pub const DM_PAPERWIDTH: u32 = 0x0000_0008;
    pub const DM_COPIES: u32 = 0x0000_0100;
    pub const DM_COLLATE: u32 = 0x0000_8000;
    pub const DM_FORMNAME: u32 = 0x0001_0000;

    pub const DMORIENT_PORTRAIT: i16 = 1;
    pub const DMORIENT_LANDSCAPE: i16 = 2;
    pub const DMPAPER_USER: i16 = 256;
    pub const DMCOLLATE_TRUE: i16 = 1;

    pub const DM_OUT_BUFFER: u32 = 2;
    pub const DM_IN_BUFFER: u32 = 8;

    pub const CCHFORMNAME: usize = 32;

    pub const STANDARD_RIGHTS_REQUIRED: u32 = 0x000F_0000;
    pub const PRINTER_ACCESS_ADMINISTER: u32 = 0x0000_0004;
    pub const PRINTER_ACCESS_USE: u32 = 0x0000_0008;
    pub const PRINTER_ALL_ACCESS: u32 =
        STANDARD_RIGHTS_REQUIRED | PRINTER_ACCESS_ADMINISTER | PRINTER_ACCESS_USE;

    pub const FORM_USER: u32 = 0;

    /// Exact Win32 `PRINTDLGW` (`commdlg.h`: `pshpack1` on x86 -> 66 bytes; default align on x64 -> 120 bytes).
    #[cfg_attr(target_pointer_width = "32", repr(C, packed(1)))]
    #[cfg_attr(target_pointer_width = "64", repr(C))]
    #[derive(Copy, Clone)]
    pub struct PRINTDLGW {
        pub lStructSize: u32,
        pub hwndOwner: w32::HWND,
        pub hDevMode: Handle,
        pub hDevNames: Handle,
        pub hDC: w32::HDC,
        pub Flags: u32,
        pub nFromPage: u16,
        pub nToPage: u16,
        pub nMinPage: u16,
        pub nMaxPage: u16,
        pub nCopies: u16,
        pub hInstance: w32::HINSTANCE,
        pub lCustData: isize,
        pub lpfnPrintHook: *const c_void,
        pub lpfnSetupHook: *const c_void,
        pub lpPrintTemplateName: *const u16,
        pub lpSetupTemplateName: *const u16,
        pub hPrintTemplate: Handle,
        pub hSetupTemplate: Handle,
    }

    impl Default for PRINTDLGW {
        fn default() -> Self {
            unsafe { zeroed() }
        }
    }

    /// Exact Win32 `OPENFILENAMEW` (`commdlg.h`: `pshpack1` on x86 -> 88 bytes; default align on x64 -> 152 bytes).
    #[cfg_attr(target_pointer_width = "32", repr(C, packed(1)))]
    #[cfg_attr(target_pointer_width = "64", repr(C))]
    #[derive(Copy, Clone)]
    pub struct OPENFILENAMEW {
        pub lStructSize: u32,
        pub hwndOwner: w32::HWND,
        pub hInstance: w32::HINSTANCE,
        pub lpstrFilter: *const u16,
        pub lpstrCustomFilter: *mut u16,
        pub nMaxCustFilter: u32,
        pub nFilterIndex: u32,
        pub lpstrFile: *mut u16,
        pub nMaxFile: u32,
        pub lpstrFileTitle: *mut u16,
        pub nMaxFileTitle: u32,
        pub lpstrInitialDir: *const u16,
        pub lpstrTitle: *const u16,
        pub Flags: u32,
        pub nFileOffset: u16,
        pub nFileExtension: u16,
        pub lpstrDefExt: *const u16,
        pub lCustData: isize,
        pub lpfnHook: *const c_void,
        pub lpTemplateName: *const u16,
        pub pvReserved: *mut c_void,
        pub dwReserved: u32,
        pub FlagsEx: u32,
    }

    impl Default for OPENFILENAMEW {
        fn default() -> Self {
            unsafe { zeroed() }
        }
    }

    #[repr(C)]
    #[derive(Copy, Clone, Default)]
    pub struct DEVNAMES {
        pub wDriverOffset: u16,
        pub wDeviceOffset: u16,
        pub wOutputOffset: u16,
        pub wDefault: u16,
    }

    /// Exact Win32 `DEVMODEW` (220 bytes on both x86 and x64).
    #[repr(C)]
    #[derive(Copy, Clone)]
    pub struct DEVMODEW {
        pub dmDeviceName: [u16; 32],
        pub dmSpecVersion: u16,
        pub dmDriverVersion: u16,
        pub dmSize: u16,
        pub dmDriverExtra: u16,
        pub dmFields: u32,
        pub dmOrientation: i16,
        pub dmPaperSize: i16,
        pub dmPaperLength: i16,
        pub dmPaperWidth: i16,
        pub dmScale: i16,
        pub dmCopies: i16,
        pub dmDefaultSource: i16,
        pub dmPrintQuality: i16,
        pub dmColor: i16,
        pub dmDuplex: i16,
        pub dmYResolution: i16,
        pub dmTTOption: i16,
        pub dmCollate: i16,
        pub dmFormName: [u16; 32],
        pub dmLogPixels: u16,
        pub dmBitsPerPel: u32,
        pub dmPelsWidth: u32,
        pub dmPelsHeight: u32,
        pub dmDisplayFlags: u32,
        pub dmDisplayFrequency: u32,
        pub dmICMMethod: u32,
        pub dmICMIntent: u32,
        pub dmMediaType: u32,
        pub dmDitherType: u32,
        pub dmReserved1: u32,
        pub dmReserved2: u32,
        pub dmPanningWidth: u32,
        pub dmPanningHeight: u32,
    }

    #[repr(C)]
    #[derive(Copy, Clone)]
    pub struct PRINTER_DEFAULTSW {
        pub pDatatype: *mut u16,
        pub pDevMode: *mut DEVMODEW,
        pub DesiredAccess: u32,
    }

    impl Default for PRINTER_DEFAULTSW {
        fn default() -> Self {
            Self {
                pDatatype: ptr::null_mut(),
                pDevMode: ptr::null_mut(),
                DesiredAccess: 0,
            }
        }
    }

    #[repr(C)]
    #[derive(Copy, Clone)]
    pub struct FORM_INFO_1W {
        pub Flags: u32,
        pub pName: *mut u16,
        pub Size: w32::SIZE,
        pub ImageableArea: w32::RECT,
    }

    impl Default for FORM_INFO_1W {
        fn default() -> Self {
            Self {
                Flags: 0,
                pName: ptr::null_mut(),
                Size: w32::SIZE::default(),
                ImageableArea: w32::RECT::default(),
            }
        }
    }

    pub type FnPrintDlgW = unsafe extern "system" fn(*mut PRINTDLGW) -> w32::BOOL;
    pub type FnGetSaveFileNameW = unsafe extern "system" fn(*mut OPENFILENAMEW) -> w32::BOOL;

    pub type FnGetDefaultPrinterW = unsafe extern "system" fn(*mut u16, *mut u32) -> w32::BOOL;
    pub type FnOpenPrinterW =
        unsafe extern "system" fn(*mut u16, *mut Handle, *mut PRINTER_DEFAULTSW) -> w32::BOOL;
    pub type FnClosePrinter = unsafe extern "system" fn(Handle) -> w32::BOOL;
    pub type FnDocumentPropertiesW = unsafe extern "system" fn(
        w32::HWND,
        Handle,
        *mut u16,
        *mut DEVMODEW,
        *mut DEVMODEW,
        u32,
    ) -> i32;
    pub type FnAddFormW = unsafe extern "system" fn(Handle, u32, *mut u8) -> w32::BOOL;
    pub type FnSetFormW = unsafe extern "system" fn(Handle, *mut u16, u32, *mut u8) -> w32::BOOL;
    pub type FnDeleteFormW = unsafe extern "system" fn(Handle, *mut u16) -> w32::BOOL;
    pub type FnGetFormW =
        unsafe extern "system" fn(Handle, *mut u16, u32, *mut u8, u32, *mut u32) -> w32::BOOL;
    pub type FnEnumFormsW =
        unsafe extern "system" fn(Handle, u32, *mut u8, u32, *mut u32, *mut u32) -> w32::BOOL;

    pub struct ComDlgApi {
        pub print_dlg_w: Option<FnPrintDlgW>,
        pub get_save_file_name_w: Option<FnGetSaveFileNameW>,
    }

    pub struct WinSpoolApi {
        pub get_default_printer_w: Option<FnGetDefaultPrinterW>,
        pub open_printer_w: Option<FnOpenPrinterW>,
        pub close_printer: Option<FnClosePrinter>,
        pub document_properties_w: Option<FnDocumentPropertiesW>,
        pub add_form_w: Option<FnAddFormW>,
        pub set_form_w: Option<FnSetFormW>,
        pub delete_form_w: Option<FnDeleteFormW>,
        pub get_form_w: Option<FnGetFormW>,
        pub enum_forms_w: Option<FnEnumFormsW>,
    }

    static COMDLG_API: OnceLock<ComDlgApi> = OnceLock::new();
    static WINSPOOL_API: OnceLock<WinSpoolApi> = OnceLock::new();

    unsafe fn load_proc<T>(hmod: w32::HMODULE, name: &[u8]) -> Option<T> {
        if hmod.is_null() {
            return None;
        }
        let p = w32::GetProcAddress(hmod, name.as_ptr());
        if p.is_null() {
            None
        } else {
            Some(core::mem::transmute_copy(&p))
        }
    }

    pub fn comdlg() -> &'static ComDlgApi {
        COMDLG_API.get_or_init(|| unsafe {
            let wname = to_utf16("comdlg32.dll");
            let hmod = w32::LoadLibraryW(wname.as_ptr());
            ComDlgApi {
                print_dlg_w: load_proc(hmod, b"PrintDlgW\0"),
                get_save_file_name_w: load_proc(hmod, b"GetSaveFileNameW\0"),
            }
        })
    }

    pub fn winspool() -> &'static WinSpoolApi {
        WINSPOOL_API.get_or_init(|| unsafe {
            let wname = to_utf16("winspool.drv");
            let hmod = w32::LoadLibraryW(wname.as_ptr());
            WinSpoolApi {
                get_default_printer_w: load_proc(hmod, b"GetDefaultPrinterW\0"),
                open_printer_w: load_proc(hmod, b"OpenPrinterW\0"),
                close_printer: load_proc(hmod, b"ClosePrinter\0"),
                document_properties_w: load_proc(hmod, b"DocumentPropertiesW\0"),
                add_form_w: load_proc(hmod, b"AddFormW\0"),
                set_form_w: load_proc(hmod, b"SetFormW\0"),
                delete_form_w: load_proc(hmod, b"DeleteFormW\0"),
                get_form_w: load_proc(hmod, b"GetFormW\0"),
                enum_forms_w: load_proc(hmod, b"EnumFormsW\0"),
            }
        })
    }

    pub unsafe fn wide_z_from_ptr(p: *const u16) -> Vec<u16> {
        if p.is_null() {
            return Vec::new();
        }
        let mut len = 0usize;
        while *p.add(len) != 0 {
            len += 1;
            if len > 4096 {
                break;
            }
        }
        if len == 0 {
            return Vec::new();
        }
        let mut v = Vec::with_capacity(len + 1);
        for i in 0..len {
            v.push(*p.add(i));
        }
        v.push(0);
        v
    }

    pub unsafe fn string_from_wide_ptr(p: *const u16) -> String {
        let wz = wide_z_from_ptr(p);
        if wz.is_empty() {
            String::new()
        } else {
            from_utf16(&wz)
        }
    }

    pub unsafe fn get_default_printer_wide_z() -> Vec<u16> {
        let Some(f) = winspool().get_default_printer_w else {
            return Vec::new();
        };
        let mut len: u32 = 0;
        let _ = f(ptr::null_mut(), &mut len);
        if len == 0 {
            return Vec::new();
        }
        let mut buf = vec![0u16; len as usize];
        if f(buf.as_mut_ptr(), &mut len) == 0 {
            return Vec::new();
        }
        while buf.len() > 1 && buf[buf.len() - 2] == 0 {
            buf.pop();
        }
        if buf.is_empty() || *buf.last().unwrap_or(&1) != 0 {
            buf.push(0);
        }
        if buf.len() <= 1 {
            Vec::new()
        } else {
            buf
        }
    }
}

// 2. Exact `CPIPrinter v1` Wire Format (`PrinterProps`)

#[cfg(windows)]
#[derive(Clone, Debug)]
struct PrinterProps {
    unit: i32,
    pen_style: i32,
    draw_rop2: i32,
    pen_width: i32,
    pen_color: u32,
    brush_style: i32,
    brush_color: u32,
    text_color: u32,
    text_back_color: u32,
    font: Vec<u8>,
    title: String,
    print_copies: i32,
    collate: i32,
    min_page: i32,
    max_page: i32,
    from_page: i32,
    to_page: i32,
    print_sel: i32,
    left_space: i32,
    top_space: i32,
    right_space: i32,
    bottom_space: i32,
    // Runtime-only status fields (not serialized in v1)
    page: i32,
    copies: i32,
    abort: i32,
}

#[cfg(windows)]
impl Default for PrinterProps {
    fn default() -> Self {
        Self {
            unit: 1,
            pen_style: 1,
            draw_rop2: 12,
            pen_width: 0,
            pen_color: 0,
            brush_style: 1,
            brush_color: 0x00FF_FFFF,
            text_color: 0,
            text_back_color: CLR_DEFAULT,
            font: Vec::new(),
            title: String::new(),
            print_copies: 1,
            collate: 0,
            min_page: -1,
            max_page: -1,
            from_page: 1,
            to_page: -1,
            print_sel: -1,
            left_space: 0,
            top_space: 0,
            right_space: 0,
            bottom_space: 0,
            page: 1,
            copies: 1,
            abort: 0,
        }
    }
}

#[cfg(windows)]
impl PrinterProps {
    fn reset(&mut self) {
        *self = Self::default();
    }

    fn load(&mut self, data: *const u8, size: i32) -> bool {
        self.reset();
        if data.is_null() || size <= 0 {
            return true;
        }
        let slice = unsafe { core::slice::from_raw_parts(data, size as usize) };
        let mut rd = PropReader::new(slice);
        let Some(ver) = rd.read_u32() else {
            self.reset();
            return false;
        };
        if ver > 1 {
            self.reset();
            return false;
        }
        let ok = (|| -> Option<()> {
            self.unit = rd.read_i32()?;
            self.pen_style = rd.read_i32()?;
            self.draw_rop2 = rd.read_i32()?;
            self.pen_width = rd.read_i32()?;
            self.pen_color = rd.read_u32()?;
            self.brush_style = rd.read_i32()?;
            self.brush_color = rd.read_u32()?;
            self.text_color = rd.read_u32()?;
            self.text_back_color = rd.read_u32()?;
            self.left_space = rd.read_i32()?;
            self.top_space = rd.read_i32()?;
            self.right_space = rd.read_i32()?;
            self.bottom_space = rd.read_i32()?;
            self.print_copies = rd.read_i32()?;
            self.collate = rd.read_i32()?;
            self.min_page = rd.read_i32()?;
            self.max_page = rd.read_i32()?;
            self.from_page = rd.read_i32()?;
            self.to_page = rd.read_i32()?;
            self.print_sel = rd.read_i32()?;
            self.title = rd.read_string(false)?;
            self.font = rd.read_blob()?;
            Some(())
        })()
        .is_some();
        if !ok {
            self.reset();
            return false;
        }
        true
    }

    fn save(&self, wr: &mut PropWriter) {
        wr.write_u32(1);
        wr.write_i32(self.unit);
        wr.write_i32(self.pen_style);
        wr.write_i32(self.draw_rop2);
        wr.write_i32(self.pen_width);
        wr.write_u32(self.pen_color);
        wr.write_i32(self.brush_style);
        wr.write_u32(self.brush_color);
        wr.write_u32(self.text_color);
        wr.write_u32(self.text_back_color);
        wr.write_i32(self.left_space);
        wr.write_i32(self.top_space);
        wr.write_i32(self.right_space);
        wr.write_i32(self.bottom_space);
        wr.write_i32(self.print_copies);
        wr.write_i32(self.collate);
        wr.write_i32(self.min_page);
        wr.write_i32(self.max_page);
        wr.write_i32(self.from_page);
        wr.write_i32(self.to_page);
        wr.write_i32(self.print_sel);
        wr.write_string(&self.title);
        wr.write_blob(&self.font);
    }
}

// 3. Pure-Rust `PrinterState` & Non-Visual Design Window (`_EL_Printer`)

#[cfg(windows)]
struct PrinterState {
    hwnd: Handle,
    in_design_mode: bool,
    props: PrinterProps,
    title_cache: Vec<u8>,
    print_dc: ScopedHDC,
    page_active: bool,
    write_x: i32, // device pixels
    write_y: i32, // device pixels
    device_name_w: Vec<u16>,
    device_name_u8: String,
    pen_handle: ScopedHPen,
    brush_handle: ScopedHBrush,
    font_handle: ScopedHFont,
}

#[cfg(windows)]
impl PrinterState {
    fn new(in_design_mode: bool, props: PrinterProps) -> Self {
        let title_cache = cstr_bytes_with_nul(&props.title);
        Self {
            hwnd: ptr::null_mut(),
            in_design_mode,
            props,
            title_cache,
            print_dc: ScopedHDC::new(ptr::null_mut()),
            page_active: false,
            write_x: 0,
            write_y: 0,
            device_name_w: Vec::new(),
            device_name_u8: String::new(),
            pen_handle: ScopedHPen::new(ptr::null_mut()),
            brush_handle: ScopedHBrush::new(ptr::null_mut()),
            font_handle: ScopedHFont::new(ptr::null_mut()),
        }
    }

    fn sync_title_cache(&mut self) {
        self.title_cache = cstr_bytes_with_nul(&self.props.title);
    }

    unsafe fn recreate_pen(&mut self) {
        if self.in_design_mode {
            return;
        }
        self.pen_handle.reset(create_draw_pen(
            self.props.pen_style,
            self.props.pen_width,
            self.props.pen_color,
        ));
    }

    unsafe fn recreate_brush(&mut self) {
        if self.in_design_mode {
            return;
        }
        self.brush_handle
            .reset(create_draw_brush(self.props.brush_style, self.props.brush_color));
    }

    unsafe fn recreate_font(&mut self) {
        if self.in_design_mode {
            return;
        }
        let hdc = self.print_dc.get();
        self.font_handle.reset(create_scaled_draw_font(
            &self.props.font,
            self.props.unit,
            hdc,
            !hdc.is_null(),
        ));
    }

    unsafe fn apply_map_mode(&self) {
        if self.print_dc.is_valid() {
            set_draw_unit(self.print_dc.get(), self.props.unit);
        }
    }

    unsafe fn begin_draw(&self, is_text: bool) {
        if !self.print_dc.is_valid() {
            return;
        }
        let hdc = self.print_dc.get();
        let hpen = if self.pen_handle.is_valid() {
            self.pen_handle.get()
        } else {
            w32::GetStockObject(gdi::BLACK_PEN)
        };
        let hbr = if self.brush_handle.is_valid() {
            self.brush_handle.get()
        } else {
            w32::GetStockObject(gdi::WHITE_BRUSH)
        };
        let hfont = if self.font_handle.is_valid() {
            self.font_handle.get()
        } else {
            w32::GetStockObject(w32::DEFAULT_GUI_FONT)
        };
        w32::SelectObject(hdc, hpen);
        w32::SelectObject(hdc, hbr);
        w32::SelectObject(hdc, hfont);

        let tc = if is_text {
            self.props.text_color
        } else {
            self.props.brush_color
        } & 0x00FF_FFFF;
        w32::SetTextColor(hdc, tc);
        let transparent = self.props.text_back_color == CLR_DEFAULT;
        w32::SetBkMode(
            hdc,
            if transparent {
                w32::TRANSPARENT
            } else {
                w32::OPAQUE
            },
        );
        w32::SetBkColor(
            hdc,
            if transparent {
                0x00FF_FFFF
            } else {
                self.props.text_back_color & 0x00FF_FFFF
            },
        );
        gdi::SetROP2(hdc, self.props.draw_rop2.clamp(0, 15) + 1);
        gdi::SetPolyFillMode(hdc, gdi::WINDING);
    }

    unsafe fn end_draw(&self) {
        if !self.print_dc.is_valid() {
            return;
        }
        let hdc = self.print_dc.get();
        w32::SelectObject(hdc, w32::GetStockObject(gdi::BLACK_PEN));
        w32::SelectObject(hdc, w32::GetStockObject(gdi::WHITE_BRUSH));
        w32::SelectObject(hdc, w32::GetStockObject(w32::DEFAULT_GUI_FONT));
    }

    unsafe fn ensure_page_started(&mut self) -> bool {
        if !self.print_dc.is_valid() {
            return false;
        }
        if !self.page_active {
            if gdi::StartPage(self.print_dc.get()) <= 0 {
                self.finish_doc(true);
                return false;
            }
            self.page_active = true;
            self.apply_map_mode();
        }
        true
    }

    unsafe fn finish_doc(&mut self, abort_doc: bool) {
        if self.print_dc.is_valid() {
            self.write_x = 0;
            self.write_y = 0;
            self.end_draw();
            if abort_doc {
                self.page_active = false;
                gdi::AbortDoc(self.print_dc.get());
            } else {
                if self.page_active {
                    gdi::EndPage(self.print_dc.get());
                    self.page_active = false;
                }
                gdi::EndDoc(self.print_dc.get());
            }
            self.print_dc.reset(ptr::null_mut());
        }
    }

    unsafe fn new_page(&mut self) -> bool {
        if !self.print_dc.is_valid() {
            return false;
        }
        self.props.page = self.props.page.saturating_add(1);
        self.write_x = 0;
        self.write_y = 0;
        if !self.page_active {
            if gdi::StartPage(self.print_dc.get()) <= 0 {
                self.finish_doc(true);
                return false;
            }
            self.apply_map_mode();
            self.page_active = true;
        }
        self.page_active = false;
        if gdi::EndPage(self.print_dc.get()) <= 0 {
            self.finish_doc(true);
            return false;
        }
        let _ = edk::host::notify(NotifySys::NRS_DO_EVENTS, 0, 0);
        self.print_dc.is_valid()
    }

    unsafe fn new_copy(&mut self) -> bool {
        if !self.print_dc.is_valid() {
            return true;
        }
        self.props.copies = self.props.copies.saturating_add(1);
        self.props.page = if self.props.from_page < 1 {
            1
        } else {
            self.props.from_page
        };
        self.write_x = 0;
        self.write_y = 0;
        if self.page_active {
            self.page_active = false;
            if gdi::EndPage(self.print_dc.get()) <= 0 {
                self.finish_doc(true);
                return false;
            }
        }
        true
    }

    unsafe fn printable_width_units(&self) -> i32 {
        if !self.print_dc.is_valid() {
            return 0;
        }
        let hdc = self.print_dc.get();
        let saved = w32::SaveDC(hdc);
        self.apply_map_mode();
        let mut pt = w32::POINT {
            x: gdi::GetDeviceCaps(hdc, gdi::HORZRES),
            y: 0,
        };
        gdi::DPtoLP(hdc, &mut pt, 1);
        if saved != 0 {
            w32::RestoreDC(hdc, saved);
        }
        (pt.x - self.props.left_space - self.props.right_space).max(0)
    }

    unsafe fn printable_height_units(&self) -> i32 {
        if !self.print_dc.is_valid() {
            return 0;
        }
        let hdc = self.print_dc.get();
        let saved = w32::SaveDC(hdc);
        self.apply_map_mode();
        let mut pt = w32::POINT {
            x: 0,
            y: gdi::GetDeviceCaps(hdc, gdi::VERTRES),
        };
        gdi::DPtoLP(hdc, &mut pt, 1);
        if saved != 0 {
            w32::RestoreDC(hdc, saved);
        }
        (pt.y - self.props.top_space - self.props.bottom_space).max(0)
    }

    unsafe fn resolve_active_or_default_device_wide_z(&self) -> Vec<u16> {
        if !self.device_name_w.is_empty() {
            return self.device_name_w.clone();
        }
        dyn_print::get_default_printer_wide_z()
    }

    unsafe fn start_print(&mut self, owner: Handle, args: &[MDataInf]) -> bool {
        const PAPER_MAP: [u16; 17] = [
            0, 8, 9, 11, 12, 13, 15, 93, 94, 1, 5, 7, 6, 3, 18, 4, 14,
        ];
        if self.print_dc.is_valid() {
            return false;
        }
        self.device_name_w.clear();
        self.device_name_u8.clear();

        let Some(print_dlg_w) = dyn_print::comdlg().print_dlg_w else {
            return false;
        };

        let argc = args.len();
        let want_dialog = argc < 2
            || value::copy_slot(&args[1]).dt_data_type == SDT_NULL
            || value::copy_slot(&args[1]).value.bool_val != 0;

        let mut pd = dyn_print::PRINTDLGW {
            lStructSize: size_of::<dyn_print::PRINTDLGW>() as u32,
            hwndOwner: owner,
            Flags: dyn_print::PD_USEDEVMODECOPIESANDCOLLATE,
            ..Default::default()
        };
        if self.props.min_page < 0 {
            pd.Flags |= dyn_print::PD_NOPAGENUMS;
        }
        if self.props.collate != 0 {
            pd.Flags |= dyn_print::PD_COLLATE;
        }
        if self.props.print_sel < 0 {
            pd.Flags |= dyn_print::PD_NOSELECTION;
        } else if self.props.print_sel != 0 {
            pd.Flags |= dyn_print::PD_SELECTION;
        }

        if self.props.min_page >= 0 {
            let min_p = self.props.min_page.clamp(0, 0xFFFF) as u16;
            pd.nMinPage = min_p;
            let max_p = if self.props.max_page == -1 {
                0xFFFFu16
            } else {
                self.props.max_page.max(self.props.min_page).min(0xFFFF) as u16
            };
            pd.nMaxPage = max_p;
            let fp = self.props.from_page.clamp(min_p as i32, max_p as i32) as u16;
            pd.nFromPage = fp;
            if self.props.to_page != -1 {
                pd.nToPage = self.props.to_page.clamp(fp as i32, max_p as i32) as u16;
            }
        }
        pd.nCopies = self.props.print_copies.clamp(1, 0xFFFF) as u16;

        // First fetch default printer's DEVMODE / DEVNAMES without UI.
        let mut def_pd = pd;
        def_pd.Flags |= dyn_print::PD_RETURNDEFAULT;
        if print_dlg_w(&mut def_pd) != 0 {
            pd.hDevMode = def_pd.hDevMode;
            pd.hDevNames = def_pd.hDevNames;
        }

        let free_pd_handles = |p: &mut dyn_print::PRINTDLGW| {
            let hdm = p.hDevMode;
            if !hdm.is_null() {
                w32::GlobalFree(hdm);
                p.hDevMode = ptr::null_mut();
            }
            let hdn = p.hDevNames;
            if !hdn.is_null() {
                w32::GlobalFree(hdn);
                p.hDevNames = ptr::null_mut();
            }
        };

        let mut has_custom_size = false;
        let mut custom_w: i32 = 0;
        let mut custom_h: i32 = 0;

        let h_dev_mode = pd.hDevMode;
        if !h_dev_mode.is_null() {
            let dm_ptr = w32::GlobalLock(h_dev_mode) as *mut dyn_print::DEVMODEW;
            if !dm_ptr.is_null() {
                let dm = &mut *dm_ptr;
                let mut dev_w: Vec<u16> = Vec::new();
                let h_dev_names = pd.hDevNames;
                if !h_dev_names.is_null() {
                    let dn_ptr = w32::GlobalLock(h_dev_names) as *const dyn_print::DEVNAMES;
                    if !dn_ptr.is_null() {
                        let base = dn_ptr as *const u16;
                        dev_w = dyn_print::wide_z_from_ptr(base.add((*dn_ptr).wDeviceOffset as usize));
                        w32::GlobalUnlock(h_dev_names);
                    }
                }

                dm.dmCopies = self.props.print_copies.clamp(1, i16::MAX as i32) as i16;
                if self.props.collate != 0 {
                    dm.dmCollate = dyn_print::DMCOLLATE_TRUE;
                    dm.dmFields |= dyn_print::DM_COLLATE;
                }

                if argc >= 4 {
                    let s3 = value::copy_slot(&args[3]);
                    let mut paper_type: i32 = 0;
                    let mut form_name_w: Vec<u16> = Vec::new();
                    if s3.dt_data_type == SDT_TEXT && !s3.value.text_ptr.is_null() {
                        let raw = CStr::from_ptr(s3.value.text_ptr).to_bytes();
                        if !raw.is_empty() {
                            let s = decode_utf8_or_gbk(raw);
                            form_name_w = to_utf16(&s);
                            paper_type = -1000;
                        }
                    } else if s3.dt_data_type == SDT_INT {
                        paper_type = s3.value.int_val;
                    }

                    let orient_arg = if argc >= 5 && value::copy_slot(&args[4]).dt_data_type != SDT_NULL {
                        value::copy_slot(&args[4]).value.int_val
                    } else {
                        -1
                    };

                    if paper_type == -1000 && form_name_w.len() > 1 {
                        dm.dmFields |= dyn_print::DM_FORMNAME;
                        let n = (form_name_w.len() - 1).min(dyn_print::CCHFORMNAME - 1);
                        for i in 0..n {
                            dm.dmFormName[i] = form_name_w[i];
                        }
                        dm.dmFormName[n] = 0;
                    } else if paper_type == -1 && argc >= 7 {
                        let s5 = value::copy_slot(&args[5]);
                        let s6 = value::copy_slot(&args[6]);
                        let cw = if s5.dt_data_type != SDT_NULL {
                            s5.value.int_val
                        } else {
                            0
                        };
                        let ch = if s6.dt_data_type != SDT_NULL {
                            s6.value.int_val
                        } else {
                            0
                        };
                        if cw > 0 && ch > 0 {
                            dm.dmPaperSize = dyn_print::DMPAPER_USER;
                            dm.dmPaperWidth = cw.min(i16::MAX as i32) as i16;
                            dm.dmPaperLength = ch.min(i16::MAX as i32) as i16;
                            dm.dmFields |= dyn_print::DM_PAPERSIZE
                                | dyn_print::DM_PAPERWIDTH
                                | dyn_print::DM_PAPERLENGTH;
                            has_custom_size = true;
                            custom_w = cw;
                            custom_h = ch;
                        }
                    } else if paper_type > 0 {
                        dm.dmFields |= dyn_print::DM_PAPERSIZE;
                        if paper_type < 1000 {
                            dm.dmPaperSize = if (paper_type as usize) < PAPER_MAP.len() {
                                PAPER_MAP[paper_type as usize] as i16
                            } else {
                                0
                            };
                        } else {
                            dm.dmPaperSize = (paper_type - 999) as i16;
                        }
                    }

                    if orient_arg == 0 || orient_arg == 1 || orient_arg == 2 {
                        dm.dmFields |= dyn_print::DM_ORIENTATION;
                        dm.dmOrientation = if orient_arg == 1 {
                            dyn_print::DMORIENT_LANDSCAPE
                        } else {
                            dyn_print::DMORIENT_PORTRAIT
                        };
                    }

                    if !dev_w.is_empty() {
                        let ws = dyn_print::winspool();
                        if let (Some(open_p), Some(doc_props), Some(close_p)) =
                            (ws.open_printer_w, ws.document_properties_w, ws.close_printer)
                        {
                            let mut h_prt: Handle = ptr::null_mut();
                            if open_p(dev_w.as_mut_ptr(), &mut h_prt, ptr::null_mut()) != 0
                                && !h_prt.is_null()
                            {
                                let _ = doc_props(
                                    ptr::null_mut(),
                                    h_prt,
                                    dev_w.as_mut_ptr(),
                                    dm_ptr,
                                    dm_ptr,
                                    dyn_print::DM_IN_BUFFER | dyn_print::DM_OUT_BUFFER,
                                );
                                let _ = close_p(h_prt);
                            }
                        }
                    }
                }
                w32::GlobalUnlock(h_dev_mode);
            }
        }

        let mut showed_dialog = false;
        let h_dn_check = pd.hDevNames;
        if want_dialog || h_dn_check.is_null() {
            if print_dlg_w(&mut pd) == 0 {
                free_pd_handles(&mut pd);
                return false;
            }
            showed_dialog = true;
        }

        let mut driver_w: Vec<u16> = Vec::new();
        let mut dev_w: Vec<u16> = Vec::new();
        let h_dn_after = pd.hDevNames;
        if !h_dn_after.is_null() {
            let dn_ptr = w32::GlobalLock(h_dn_after) as *const dyn_print::DEVNAMES;
            if !dn_ptr.is_null() {
                let base = dn_ptr as *const u16;
                driver_w = dyn_print::wide_z_from_ptr(base.add((*dn_ptr).wDriverOffset as usize));
                dev_w = dyn_print::wide_z_from_ptr(base.add((*dn_ptr).wDeviceOffset as usize));
                w32::GlobalUnlock(h_dn_after);
            }
        }

        let h_dm_after = pd.hDevMode;
        let locked_dm = if !h_dm_after.is_null() {
            w32::GlobalLock(h_dm_after) as *mut dyn_print::DEVMODEW
        } else {
            ptr::null_mut()
        };
        if !locked_dm.is_null() && has_custom_size && (*locked_dm).dmPaperSize == dyn_print::DMPAPER_USER {
            (*locked_dm).dmPaperWidth = custom_w.min(i16::MAX as i32) as i16;
            (*locked_dm).dmPaperLength = custom_h.min(i16::MAX as i32) as i16;
        }

        let default_drv = to_utf16("WINSPOOL");
        let hdc = if !dev_w.is_empty() {
            let drv_ptr = if driver_w.is_empty() {
                default_drv.as_ptr()
            } else {
                driver_w.as_ptr()
            };
            gdi::CreateDCW(
                drv_ptr,
                dev_w.as_ptr(),
                ptr::null(),
                locked_dm as *const c_void,
            )
        } else {
            ptr::null_mut()
        };

        let pd_flags = pd.Flags;
        let pd_copies = pd.nCopies;
        let pd_from = pd.nFromPage;
        let pd_to = pd.nToPage;
        let pd_min = pd.nMinPage;
        let pd_max = pd.nMaxPage;

        if showed_dialog {
            if self.props.print_copies != -1 {
                self.props.print_copies =
                    if !locked_dm.is_null() && ((*locked_dm).dmFields & dyn_print::DM_COPIES) != 0 {
                        (*locked_dm).dmCopies as i32
                    } else {
                        pd_copies as i32
                    };
            }
            if self.props.print_sel >= 0 {
                self.props.print_sel = if (pd_flags & dyn_print::PD_SELECTION) != 0 {
                    1
                } else {
                    0
                };
            }
            if !locked_dm.is_null() {
                self.props.collate = if (*locked_dm).dmCollate == dyn_print::DMCOLLATE_TRUE {
                    1
                } else {
                    0
                };
            }
            if self.props.min_page >= 0 {
                if (pd_flags & dyn_print::PD_PAGENUMS) != 0 {
                    let fp = (pd_from as i32).clamp(pd_min as i32, pd_max as i32);
                    let tp = (pd_to as i32).clamp(fp, pd_max as i32);
                    self.props.from_page = fp;
                    self.props.to_page = tp;
                } else {
                    self.props.from_page = -1;
                    self.props.to_page = -1;
                }
            }
        }

        if !locked_dm.is_null() {
            w32::GlobalUnlock(h_dm_after);
        }
        let print_to_file = (pd_flags & dyn_print::PD_PRINTTOFILE) != 0;
        free_pd_handles(&mut pd);

        if hdc.is_null() {
            return false;
        }

        let mut output_file_w: Vec<u16> = Vec::new();
        if print_to_file {
            let Some(get_save) = dyn_print::comdlg().get_save_file_name_w else {
                w32::DeleteDC(hdc);
                return false;
            };
            let mut out_buf = [0u16; 260];
            let init = to_utf16("Output.prn");
            let n = init.len().min(out_buf.len());
            out_buf[..n].copy_from_slice(&init[..n]);
            let filter: Vec<u16> = "打印输出文件 (*.prn)\0*.prn\0所有文件 (*.*)\0*.*\0\0"
                .encode_utf16()
                .collect();
            let def_ext = to_utf16("prn");
            let mut ofn = dyn_print::OPENFILENAMEW {
                lStructSize: size_of::<dyn_print::OPENFILENAMEW>() as u32,
                hwndOwner: owner,
                lpstrFilter: filter.as_ptr(),
                lpstrFile: out_buf.as_mut_ptr(),
                nMaxFile: out_buf.len() as u32,
                lpstrDefExt: def_ext.as_ptr(),
                Flags: dyn_print::OFN_HIDEREADONLY
                    | dyn_print::OFN_OVERWRITEPROMPT
                    | dyn_print::OFN_EXPLORER,
                ..Default::default()
            };
            if get_save(&mut ofn) == 0 {
                w32::DeleteDC(hdc);
                return false;
            }
            output_file_w = dyn_print::wide_z_from_ptr(out_buf.as_ptr());
        }

        self.print_dc.reset(hdc);
        self.device_name_u8 = if dev_w.is_empty() {
            String::new()
        } else {
            from_utf16(&dev_w)
        };
        self.device_name_w = dev_w;
        self.write_x = 0;
        self.write_y = 0;
        self.props.page = if self.props.from_page < 1 {
            1
        } else {
            self.props.from_page
        };
        self.props.copies = 1;
        self.props.abort = 0;

        let doc_title_w = if self.props.title.is_empty() {
            to_utf16("未命名打印作业")
        } else {
            to_utf16(&self.props.title)
        };
        let di = gdi::DOCINFOW {
            cbSize: size_of::<gdi::DOCINFOW>() as i32,
            lpszDocName: doc_title_w.as_ptr(),
            lpszOutput: if output_file_w.is_empty() {
                ptr::null()
            } else {
                output_file_w.as_ptr()
            },
            lpszDatatype: ptr::null(),
            fwType: 0,
        };

        if gdi::StartDocW(self.print_dc.get(), &di) <= 0 {
            self.print_dc.reset(ptr::null_mut());
            return false;
        }

        self.recreate_font();
        self.page_active = false;
        if !self.ensure_page_started() {
            return false;
        }
        self.print_dc.is_valid()
    }
}

#[cfg(windows)]
impl Drop for PrinterState {
    fn drop(&mut self) {
        unsafe {
            self.finish_doc(false);
        }
    }
}

#[cfg(windows)]
fn ensure_printer_class() -> bool {
    let cls_style = w32::CS_HREDRAW | w32::CS_VREDRAW;
    let face_brush = unsafe { w32::GetSysColorBrush(w32::COLOR_BTNFACE) };
    ensure_window_class_registered("_EL_Printer", cls_style, face_brush)
}

#[cfg(windows)]
unsafe fn printer_msg_handler(
    state_raw: *mut c_void,
    hwnd: Handle,
    msg: w32::UINT,
    _wparam: w32::WPARAM,
    _lparam: w32::LPARAM,
) -> Option<w32::LRESULT> {
    if state_raw.is_null() {
        return None;
    }
    let st = &mut *(state_raw as *mut PrinterState);
    match msg {
        w32::WM_DESTROY => {
            st.finish_doc(true);
            None
        }
        w32::WM_ERASEBKGND if st.in_design_mode => Some(1),
        w32::WM_PAINT if st.in_design_mode => {
            let mut ps = w32::PAINTSTRUCT::default();
            let hdc = w32::BeginPaint(hwnd, &mut ps);
            if !hdc.is_null() {
                paint_non_visual_design_icon(hwnd, hdc, 1035);
            }
            w32::EndPaint(hwnd, &ps);
            Some(0)
        }
        _ => None,
    }
}

#[cfg(windows)]
unsafe fn printer_on_nc_destroy(state_raw: *mut c_void, _hwnd: Handle) {
    if !state_raw.is_null() {
        let st = &mut *(state_raw as *mut PrinterState);
        st.finish_doc(true);
        st.hwnd = ptr::null_mut();
    }
}

#[cfg(windows)]
unsafe fn create_non_visual_printer_hwnd(
    style: u32,
    x: i32,
    y: i32,
    cx: i32,
    cy: i32,
    parent: Handle,
    u_id: u32,
    in_design_mode: bool,
) -> Handle {
    let _ = ensure_printer_class();
    let cls_w = to_utf16("_EL_Printer");
    let title_w = to_utf16("");
    if in_design_mode {
        let w = cx.max(28);
        let h = cy.max(28);
        let st = (style & !w32::WS_DISABLED)
            | w32::WS_CHILD
            | w32::WS_VISIBLE
            | w32::WS_CLIPSIBLINGS
            | w32::WS_BORDER;
        w32::CreateWindowExW(
            0,
            cls_w.as_ptr(),
            title_w.as_ptr(),
            st,
            x,
            y,
            w,
            h,
            parent,
            (u_id as usize) as Handle,
            crate::runtime::ui_common::current_hmodule(),
            ptr::null_mut(),
        )
    } else if !parent.is_null() {
        w32::CreateWindowExW(
            0,
            cls_w.as_ptr(),
            title_w.as_ptr(),
            w32::WS_CHILD,
            0,
            0,
            0,
            0,
            parent,
            (u_id as usize) as Handle,
            crate::runtime::ui_common::current_hmodule(),
            ptr::null_mut(),
        )
    } else {
        w32::CreateWindowExW(
            0,
            cls_w.as_ptr(),
            title_w.as_ptr(),
            w32::WS_POPUP,
            0,
            0,
            0,
            0,
            (-3isize) as Handle, // HWND_MESSAGE
            ptr::null_mut(),
            crate::runtime::ui_common::current_hmodule(),
            ptr::null_mut(),
        )
    }
}

#[cfg(windows)]
unsafe fn find_printer_ptr(hunit: HUnit) -> *mut PrinterState {
    if hunit == 0 {
        return ptr::null_mut();
    }
    ui_host::find_unit_state_ptr(hunit, PRINTER_KIND_TAG) as *mut PrinterState
}

#[cfg(windows)]
unsafe fn find_printer_ptr_from_unit(unit: UnitRef) -> *mut PrinterState {
    let hunit = ui_host::resolve_unit_handle(unit.form_id, unit.unit_id, true);
    if hunit != 0 {
        return find_printer_ptr(hunit);
    }
    #[cfg(target_pointer_width = "64")]
    let raw_hwnd = ((unit.form_id as usize) | ((unit.unit_id as usize) << 32)) as Handle;
    #[cfg(target_pointer_width = "32")]
    let raw_hwnd = (unit.form_id as usize) as Handle;
    if !raw_hwnd.is_null() && w32::IsWindow(raw_hwnd) != 0 {
        let h2 = ui_host::find_hunit_by_hwnd(raw_hwnd);
        if h2 != 0 {
            return find_printer_ptr(h2);
        }
    }
    ptr::null_mut()
}

#[cfg(windows)]
unsafe fn find_printer_ptr_from_args(args: &[MDataInf], idx: usize) -> *mut PrinterState {
    if idx >= args.len() {
        return ptr::null_mut();
    }
    let slot = value::copy_slot(&args[idx]);
    find_printer_ptr_from_unit(slot.value.unit)
}

// 4. EDK Interface Callbacks (`ITF_*`)

#[cfg(windows)]
unsafe extern "system" fn create_unit(
    all_data: *mut Byte,
    all_data_size: i32,
    style: u32,
    parent_hwnd: Handle,
    id: u32,
    _h_menu: Handle,
    x: i32,
    y: i32,
    cx: i32,
    cy: i32,
    win_form_id: u32,
    unit_id: u32,
    _reserved: Handle,
    in_design_mode: Bool,
) -> HUnit {
    let mut props = PrinterProps::default();
    if !props.load(all_data, all_data_size) {
        return 0;
    }
    let design = in_design_mode != 0;
    let hwnd = create_non_visual_printer_hwnd(style, x, y, cx, cy, parent_hwnd, id, design);
    if hwnd.is_null() {
        return 0;
    }

    let mut state = Box::new(PrinterState::new(design, props));
    state.hwnd = hwnd;
    state.recreate_pen();
    state.recreate_brush();
    state.recreate_font();

    let hunit = ui_host::register_native_unit(
        hwnd,
        parent_hwnd,
        win_form_id,
        unit_id,
        design,
        PRINTER_KIND_TAG,
        state,
        Some(printer_msg_handler),
        None,
        Some(printer_on_nc_destroy),
    );
    if hunit == 0 {
        w32::DestroyWindow(hwnd);
        return 0;
    }
    hunit
}

#[cfg(windows)]
unsafe extern "system" fn notify_property_changed(
    hunit: HUnit,
    prop_index: i32,
    val: *mut UnitPropertyValue,
    tip: *mut *mut c_char,
) -> Bool {
    if !tip.is_null() {
        *tip = ptr::null_mut();
    }
    if val.is_null() {
        return 0;
    }
    let st_ptr = find_printer_ptr(hunit);
    if st_ptr.is_null() {
        return 0;
    }
    let st = &mut *st_ptr;
    let v = &*val;

    match prop_index {
        0 => {
            let u = v.int_val.clamp(0, 5);
            if st.props.unit != u {
                st.props.unit = u;
                st.recreate_font();
            }
        }
        1 => {
            let ps = v.int_val.clamp(0, 6);
            if st.props.pen_style != ps {
                st.props.pen_style = ps;
                st.recreate_pen();
            }
        }
        2 => st.props.draw_rop2 = v.int_val.clamp(0, 15),
        3 => {
            let pw = v.int_val.clamp(0, 0x7FFF);
            if st.props.pen_width != pw {
                st.props.pen_width = pw;
                st.recreate_pen();
            }
        }
        4 => {
            if st.props.pen_color != v.color {
                st.props.pen_color = v.color;
                st.recreate_pen();
            }
        }
        5 => {
            let bs = v.int_val.clamp(0, 55);
            if st.props.brush_style != bs {
                st.props.brush_style = bs;
                st.recreate_brush();
            }
        }
        6 => {
            if st.props.brush_color != v.color {
                st.props.brush_color = v.color;
                st.recreate_brush();
            }
        }
        7 => st.props.text_color = v.color,
        8 => st.props.text_back_color = v.color,
        9 => {
            if !v.data.data.is_null() && v.data.data_size > 0 {
                st.props.font =
                    core::slice::from_raw_parts(v.data.data, v.data.data_size as usize).to_vec();
            } else {
                st.props.font.clear();
            }
            st.recreate_font();
        }
        10 => {
            if v.text.is_null() {
                st.props.title.clear();
            } else {
                st.props.title = decode_utf8_or_gbk(CStr::from_ptr(v.text).to_bytes());
            }
            st.sync_title_cache();
        }
        11 => st.props.print_copies = v.int_val,
        12 => st.props.collate = if v.bool_val != 0 { 1 } else { 0 },
        13 => st.props.min_page = v.int_val,
        14 => st.props.max_page = v.int_val,
        15 => st.props.from_page = v.int_val,
        16 => st.props.to_page = v.int_val,
        17 => st.props.print_sel = v.int_val,
        18 => st.props.left_space = v.int_val.max(0),
        19 => st.props.top_space = v.int_val.max(0),
        20 => st.props.right_space = v.int_val.max(0),
        21 => st.props.bottom_space = v.int_val.max(0),
        _ => {}
    }
    0
}

#[cfg(windows)]
unsafe extern "system" fn get_property_data(
    hunit: HUnit,
    prop_index: i32,
    out: *mut UnitPropertyValue,
) -> Bool {
    if out.is_null() {
        return 0;
    }
    let st_ptr = find_printer_ptr(hunit);
    if st_ptr.is_null() {
        return 0;
    }
    let st = &mut *st_ptr;
    let o = &mut *out;

    match prop_index {
        0 => o.int_val = st.props.unit,
        1 => o.int_val = st.props.pen_style,
        2 => o.int_val = st.props.draw_rop2,
        3 => o.int_val = st.props.pen_width,
        4 => o.color = st.props.pen_color,
        5 => o.int_val = st.props.brush_style,
        6 => o.color = st.props.brush_color,
        7 => o.color = st.props.text_color,
        8 => o.color = st.props.text_back_color,
        9 => {
            o.data = UnitPropertyBinary {
                data: if st.props.font.is_empty() {
                    ptr::null_mut()
                } else {
                    st.props.font.as_mut_ptr()
                },
                data_size: st.props.font.len() as i32,
            };
        }
        10 => {
            st.sync_title_cache();
            o.text = st.title_cache.as_mut_ptr() as *mut c_char;
        }
        11 => o.int_val = st.props.print_copies,
        12 => o.bool_val = st.props.collate,
        13 => o.int_val = st.props.min_page,
        14 => o.int_val = st.props.max_page,
        15 => o.int_val = st.props.from_page,
        16 => o.int_val = st.props.to_page,
        17 => o.int_val = st.props.print_sel,
        18 => o.int_val = st.props.left_space,
        19 => o.int_val = st.props.top_space,
        20 => o.int_val = st.props.right_space,
        21 => o.int_val = st.props.bottom_space,
        22 => o.int_val = st.props.page,
        23 => o.int_val = st.props.copies,
        24 => o.int_val = st.printable_width_units(),
        25 => o.int_val = st.printable_height_units(),
        26 => o.bool_val = st.props.abort,
        _ => return 0,
    }
    1
}

#[cfg(windows)]
unsafe extern "system" fn get_all_property_data(hunit: HUnit) -> Handle {
    let st_ptr = find_printer_ptr(hunit);
    if st_ptr.is_null() {
        return ptr::null_mut();
    }
    let st = &*st_ptr;
    let mut wr = PropWriter::new();
    st.props.save(&mut wr);
    wr.to_hglobal(None)
}

#[cfg(windows)]
unsafe extern "system" fn lang_cnv(
    all_data: *mut Byte,
    all_data_size: *mut i32,
    fn_cnv: Option<PfnCnv>,
    param: isize,
) -> Handle {
    if all_data_size.is_null() || fn_cnv.is_none() {
        return ptr::null_mut();
    }
    let mut p = PrinterProps::default();
    if !p.load(all_data, *all_data_size) {
        return ptr::null_mut();
    }
    apply_lang_cnv_string(&mut p.title, fn_cnv, param);
    apply_lang_cnv_font(&mut p.font, fn_cnv, param);
    let mut wr = PropWriter::new();
    p.save(&mut wr);
    wr.to_hglobal(Some(&mut *all_data_size))
}

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = printer,
    |id| {
        #[cfg(windows)]
        {
            match id {
                InterfaceId::CREATE_UNIT => {
                    Some(transmute::<PfnCreateUnit, PfnInterface>(create_unit))
                }
                InterfaceId::NOTIFY_PROPERTY_CHANGED => {
                    Some(transmute::<PfnNotifyPropertyChanged, PfnInterface>(
                        notify_property_changed,
                    ))
                }
                InterfaceId::GET_PROPERTY_DATA => {
                    Some(transmute::<PfnGetPropertyData, PfnInterface>(
                        get_property_data,
                    ))
                }
                InterfaceId::GET_ALL_PROPERTY_DATA => {
                    Some(transmute::<PfnGetAllPropertyData, PfnInterface>(
                        get_all_property_data,
                    ))
                }
                InterfaceId::LANG_CNV => {
                    Some(transmute::<PfnLangCnv, PfnInterface>(lang_cnv))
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

// 5. All 32 Printer Member Method Implementations (`pub(crate) fn prt_*`)

#[cfg(windows)]
unsafe fn with_active_printer_draw<F>(unit: UnitRef, is_text: bool, f: F)
where
    F: FnOnce(&mut PrinterState, w32::HDC, i32, i32),
{
    let st_ptr = find_printer_ptr_from_unit(unit);
    if st_ptr.is_null() {
        return;
    }
    let _ = edk::host::notify(NotifySys::NRS_DO_EVENTS, 0, 0);
    let st = &mut *st_ptr;
    if !st.print_dc.is_valid() {
        return;
    }
    st.apply_map_mode();
    if !st.ensure_page_started() {
        return;
    }
    st.begin_draw(is_text);
    let hdc = st.print_dc.get();
    let ox = st.props.left_space;
    let oy = st.props.top_space;
    f(st, hdc, ox, oy);
    st.end_draw();
}

/// `[306]` 取设备句柄 (`GetHDC`)
pub(crate) fn prt_get_hdc(unit: UnitRef) -> edk::IntPtr {
    #[cfg(windows)]
    unsafe {
        let st_ptr = find_printer_ptr_from_unit(unit);
        if !st_ptr.is_null() && (*st_ptr).print_dc.is_valid() {
            return edk::IntPtr((*st_ptr).print_dc.get() as isize);
        }
    }
    #[cfg(not(windows))]
    let _ = unit;
    edk::IntPtr(0)
}

/// `[307]` 开始打印 (`StartDoc`)
pub(crate) fn prt_start_doc_raw(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::runtime::value::write_bool(ret, false);
    #[cfg(windows)]
    unsafe {
        let st_ptr = find_printer_ptr_from_args(args, 0);
        if st_ptr.is_null() {
            return;
        }
        let slot0 = value::copy_slot(&args[0]);
        let owner = ui_host::resolve_unit_hwnd(slot0.value.unit.form_id, 0, false);
        let ok = (*st_ptr).start_print(owner, args);
        crate::runtime::value::write_bool(ret, ok);
    }
    #[cfg(not(windows))]
    let _ = args;
}

/// `[308]` 结束打印 (`EndDoc`)
pub(crate) fn prt_end_doc(unit: UnitRef) {
    #[cfg(windows)]
    unsafe {
        let st_ptr = find_printer_ptr_from_unit(unit);
        if !st_ptr.is_null() {
            (*st_ptr).finish_doc(false);
        }
    }
    #[cfg(not(windows))]
    let _ = unit;
}

/// `[309]` 取消打印 (`AbortDoc`)
pub(crate) fn prt_abort_doc(unit: UnitRef) {
    #[cfg(windows)]
    unsafe {
        let st_ptr = find_printer_ptr_from_unit(unit);
        if !st_ptr.is_null() {
            (*st_ptr).finish_doc(true);
        }
    }
    #[cfg(not(windows))]
    let _ = unit;
}

/// `[310]` 换页 (`NewPage`)
pub(crate) fn prt_new_page(unit: UnitRef) -> bool {
    #[cfg(windows)]
    unsafe {
        let st_ptr = find_printer_ptr_from_unit(unit);
        if !st_ptr.is_null() {
            return (*st_ptr).new_page();
        }
    }
    #[cfg(not(windows))]
    let _ = unit;
    false
}

/// `[311]` 开始下一份 (`NewCopy`)
pub(crate) fn prt_new_copy(unit: UnitRef) -> bool {
    #[cfg(windows)]
    unsafe {
        let st_ptr = find_printer_ptr_from_unit(unit);
        if !st_ptr.is_null() {
            return (*st_ptr).new_copy();
        }
    }
    #[cfg(not(windows))]
    let _ = unit;
    false
}

/// `[312]` 画点 (`SetPixel`)
pub(crate) fn prt_set_pixel(unit: UnitRef, x: i32, y: i32, color: i32) {
    #[cfg(windows)]
    unsafe {
        with_active_printer_draw(unit, false, |_, hdc, ox, oy| {
            w32::SetPixelV(hdc, ox + x, oy + y, (color as u32) & 0x00FF_FFFF);
        });
    }
    #[cfg(not(windows))]
    let _ = (unit, x, y, color);
}

/// `[313]` 画直线 (`LineTo`)
pub(crate) fn prt_line_to(unit: UnitRef, x1: i32, y1: i32, x2: i32, y2: i32) {
    #[cfg(windows)]
    unsafe {
        with_active_printer_draw(unit, false, |_, hdc, ox, oy| {
            w32::MoveToEx(hdc, ox + x1, oy + y1, ptr::null_mut());
            w32::LineTo(hdc, ox + x2, oy + y2);
        });
    }
    #[cfg(not(windows))]
    let _ = (unit, x1, y1, x2, y2);
}

/// `[314]` 画椭圆 (`ellipse`)
pub(crate) fn prt_ellipse(unit: UnitRef, x1: i32, y1: i32, x2: i32, y2: i32) {
    #[cfg(windows)]
    unsafe {
        with_active_printer_draw(unit, false, |_, hdc, ox, oy| {
            let rc = normalize_rect(ox + x1, oy + y1, ox + x2, oy + y2);
            gdi::Ellipse(hdc, rc.left, rc.top, rc.right, rc.bottom);
        });
    }
    #[cfg(not(windows))]
    let _ = (unit, x1, y1, x2, y2);
}

/// `[315]` 画弧线 (`ArcTo`)
#[allow(clippy::too_many_arguments)]
pub(crate) fn prt_arc_to(
    unit: UnitRef,
    x1: i32,
    y1: i32,
    x2: i32,
    y2: i32,
    x3: i32,
    y3: i32,
    x4: i32,
    y4: i32,
) {
    #[cfg(windows)]
    unsafe {
        with_active_printer_draw(unit, false, |_, hdc, ox, oy| {
            let rc = normalize_rect(ox + x1, oy + y1, ox + x2, oy + y2);
            gdi::Arc(
                hdc,
                rc.left,
                rc.top,
                rc.right,
                rc.bottom,
                ox + x3,
                oy + y3,
                ox + x4,
                oy + y4,
            );
        });
    }
    #[cfg(not(windows))]
    let _ = (unit, x1, y1, x2, y2, x3, y3, x4, y4);
}

/// `[316]` 画弦 (`chord`)
#[allow(clippy::too_many_arguments)]
pub(crate) fn prt_chord(
    unit: UnitRef,
    x1: i32,
    y1: i32,
    x2: i32,
    y2: i32,
    x3: i32,
    y3: i32,
    x4: i32,
    y4: i32,
) {
    #[cfg(windows)]
    unsafe {
        with_active_printer_draw(unit, false, |_, hdc, ox, oy| {
            let rc = normalize_rect(ox + x1, oy + y1, ox + x2, oy + y2);
            gdi::Chord(
                hdc,
                rc.left,
                rc.top,
                rc.right,
                rc.bottom,
                ox + x3,
                oy + y3,
                ox + x4,
                oy + y4,
            );
        });
    }
    #[cfg(not(windows))]
    let _ = (unit, x1, y1, x2, y2, x3, y3, x4, y4);
}

/// `[317]` 画饼 (`pie`)
#[allow(clippy::too_many_arguments)]
pub(crate) fn prt_pie(
    unit: UnitRef,
    x1: i32,
    y1: i32,
    x2: i32,
    y2: i32,
    x3: i32,
    y3: i32,
    x4: i32,
    y4: i32,
) {
    #[cfg(windows)]
    unsafe {
        with_active_printer_draw(unit, false, |_, hdc, ox, oy| {
            let rc = normalize_rect(ox + x1, oy + y1, ox + x2, oy + y2);
            gdi::Pie(
                hdc,
                rc.left,
                rc.top,
                rc.right,
                rc.bottom,
                ox + x3,
                oy + y3,
                ox + x4,
                oy + y4,
            );
        });
    }
    #[cfg(not(windows))]
    let _ = (unit, x1, y1, x2, y2, x3, y3, x4, y4);
}

/// `[318]` 画矩形 (`DrawRect`)
pub(crate) fn prt_draw_rect(unit: UnitRef, x1: i32, y1: i32, x2: i32, y2: i32) {
    #[cfg(windows)]
    unsafe {
        with_active_printer_draw(unit, false, |_, hdc, ox, oy| {
            let rc = normalize_rect(ox + x1, oy + y1, ox + x2, oy + y2);
            gdi::Rectangle(hdc, rc.left, rc.top, rc.right, rc.bottom);
        });
    }
    #[cfg(not(windows))]
    let _ = (unit, x1, y1, x2, y2);
}

/// `[319]` 画渐变矩形 (`DrawJBRect`)
#[allow(clippy::too_many_arguments)]
pub(crate) fn prt_draw_jb_rect(
    unit: UnitRef,
    left: i32,
    top: i32,
    width: i32,
    height: i32,
    dir: Option<i32>,
    first_color: i32,
    extra_colors: &[i32],
) {
    #[cfg(windows)]
    unsafe {
        let mode = dir.unwrap_or(2).clamp(1, 8);
        let mut colors = Vec::with_capacity(1 + extra_colors.len());
        colors.push((first_color as u32) & 0x00FF_FFFF);
        for &c in extra_colors {
            colors.push((c as u32) & 0x00FF_FFFF);
        }
        if colors.len() < 2 {
            return;
        }
        with_active_printer_draw(unit, false, |_, hdc, ox, oy| {
            let mut p0 = w32::POINT {
                x: ox + left,
                y: oy + top,
            };
            let mut p1 = w32::POINT {
                x: ox + left + width,
                y: oy + top + height,
            };
            gdi::LPtoDP(hdc, &mut p0, 1);
            gdi::LPtoDP(hdc, &mut p1, 1);
            let saved = w32::SaveDC(hdc);
            gdi::SetMapMode(hdc, gdi::MM_TEXT);
            let rc = normalize_rect(p0.x, p0.y, p1.x, p1.y);
            if w32::IsRectEmpty(&rc) == 0 {
                fill_gradient_rect(hdc, rc, None, mode, &colors, w32::SRCCOPY);
            }
            if saved != 0 {
                w32::RestoreDC(hdc, saved);
            }
        });
    }
    #[cfg(not(windows))]
    let _ = (unit, left, top, width, height, dir, first_color, extra_colors);
}

/// `[320]` 填充矩形 (`FillRect`)
pub(crate) fn prt_fill_rect(unit: UnitRef, x1: i32, y1: i32, x2: i32, y2: i32) {
    #[cfg(windows)]
    unsafe {
        with_active_printer_draw(unit, false, |_, hdc, ox, oy| {
            let rc = normalize_rect(ox + x1, oy + y1, ox + x2, oy + y2);
            let mut pts = [
                w32::POINT {
                    x: rc.left,
                    y: rc.top,
                },
                w32::POINT {
                    x: rc.right,
                    y: rc.bottom,
                },
            ];
            gdi::LPtoDP(hdc, pts.as_mut_ptr(), 2);
            if pts[1].x == pts[0].x {
                pts[1].x = pts[0].x + 1;
            }
            if pts[1].y == pts[0].y {
                pts[1].y = pts[0].y + 1;
            }
            gdi::DPtoLP(hdc, pts.as_mut_ptr(), 2);
            let frc = w32::RECT {
                left: pts[0].x,
                top: pts[0].y,
                right: pts[1].x,
                bottom: pts[1].y,
            };
            let hbr = gdi::GetCurrentObject(hdc, gdi::OBJ_BRUSH);
            w32::FillRect(hdc, &frc, hbr);
        });
    }
    #[cfg(not(windows))]
    let _ = (unit, x1, y1, x2, y2);
}

/// `[321]` 画圆角矩形 (`RoundRect`)
pub(crate) fn prt_round_rect(
    unit: UnitRef,
    x1: i32,
    y1: i32,
    x2: i32,
    y2: i32,
    rw: i32,
    rh_opt: Option<i32>,
) {
    #[cfg(windows)]
    unsafe {
        let rh = rh_opt.unwrap_or(rw);
        with_active_printer_draw(unit, false, |_, hdc, ox, oy| {
            let rc = normalize_rect(ox + x1, oy + y1, ox + x2, oy + y2);
            w32::RoundRect(hdc, rc.left, rc.top, rc.right, rc.bottom, rw, rh);
        });
    }
    #[cfg(not(windows))]
    let _ = (unit, x1, y1, x2, y2, rw, rh_opt);
}

/// `[322]` 画多边形 (`polygon`)
pub(crate) fn prt_polygon(unit: UnitRef, coords: &[i32], count_opt: Option<i32>) {
    #[cfg(windows)]
    unsafe {
        let mut n_pts = coords.len() / 2;
        if let Some(c) = count_opt {
            if c <= 0 {
                n_pts = 0;
            } else {
                n_pts = n_pts.min(c as usize);
            }
        }
        if n_pts <= 1 {
            return;
        }
        with_active_printer_draw(unit, false, |_, hdc, ox, oy| {
            let mut pts = Vec::with_capacity(n_pts);
            for i in 0..n_pts {
                pts.push(w32::POINT {
                    x: coords[i * 2] + ox,
                    y: coords[i * 2 + 1] + oy,
                });
            }
            gdi::Polygon(hdc, pts.as_ptr(), n_pts as i32);
        });
    }
    #[cfg(not(windows))]
    let _ = (unit, coords, count_opt);
}

/// `[323]` 置写出位置 (`SetWritePos`)
pub(crate) fn prt_set_write_pos(unit: UnitRef, x_opt: Option<i32>, y_opt: Option<i32>) {
    #[cfg(windows)]
    unsafe {
        let st_ptr = find_printer_ptr_from_unit(unit);
        if st_ptr.is_null() {
            return;
        }
        let st = &mut *st_ptr;
        if !st.print_dc.is_valid() {
            return;
        }
        let mut pt = w32::POINT {
            x: x_opt.unwrap_or(0),
            y: y_opt.unwrap_or(0),
        };
        let hdc = st.print_dc.get();
        let saved = w32::SaveDC(hdc);
        st.apply_map_mode();
        gdi::LPtoDP(hdc, &mut pt, 1);
        if saved != 0 {
            w32::RestoreDC(hdc, saved);
        }
        if x_opt.is_some() {
            st.write_x = pt.x;
        }
        if y_opt.is_some() {
            st.write_y = pt.y;
        }
    }
    #[cfg(not(windows))]
    let _ = (unit, x_opt, y_opt);
}

/// `[324]` 写文本行 (`mode = 0`), `[325]` 写出 (`mode = 1`), `[326]` 定位写出 (`mode = 2`).
pub(crate) fn prt_text_output_raw(args: &[MDataInf], mode: u8) {
    #[cfg(windows)]
    unsafe {
        let st_ptr = find_printer_ptr_from_args(args, 0);
        if st_ptr.is_null() {
            return;
        }
        let _ = edk::host::notify(NotifySys::NRS_DO_EVENTS, 0, 0);
        let st = &mut *st_ptr;
        if !st.print_dc.is_valid() {
            return;
        }
        st.apply_map_mode();
        if !st.ensure_page_started() {
            return;
        }
        st.begin_draw(true);

        let is_print = mode == 0;
        let is_say = mode == 2;
        let ox = st.props.left_space;
        let oy = st.props.top_space;
        let max_h = st.printable_height_units();

        let mut pt = w32::POINT {
            x: st.write_x,
            y: st.write_y,
        };
        gdi::DPtoLP(st.print_dc.get(), &mut pt, 1);
        if is_say {
            if args.len() > 1 {
                let s1 = value::copy_slot(&args[1]);
                if s1.dt_data_type != SDT_NULL && s1.value.int_val != i32::MAX {
                    pt.x = s1.value.int_val;
                }
            }
            if args.len() > 2 {
                let s2 = value::copy_slot(&args[2]);
                if s2.dt_data_type != SDT_NULL && s2.value.int_val != i32::MAX {
                    pt.y = s2.value.int_val;
                }
            }
        }

        let mut sz_w = w32::SIZE::default();
        let w_ch = ['W' as u16];
        gdi::GetTextExtentPoint32W(st.print_dc.get(), w_ch.as_ptr(), 1, &mut sz_w);

        let first = if is_say { 3 } else { 1 };

        let emit_one = |st: &mut PrinterState, pt: &mut w32::POINT, text: &str| {
            let bytes = text.as_bytes();
            let mut pos = 0usize;
            let mut first_iter = true;
            while pos < bytes.len() || (first_iter && is_print) {
                first_iter = false;
                let mut nl = pos;
                while nl < bytes.len() && bytes[nl] != b'\r' && bytes[nl] != b'\n' {
                    nl += 1;
                }
                let seg = &text[pos..nl];
                let wseg: Vec<u16> = seg.encode_utf16().collect();
                let mut ext = w32::SIZE { cx: 0, cy: sz_w.cy };
                if !wseg.is_empty() {
                    gdi::GetTextExtentPoint32W(
                        st.print_dc.get(),
                        wseg.as_ptr(),
                        wseg.len() as i32,
                        &mut ext,
                    );
                }
                if is_print && max_h > 0 && pt.y + ext.cy > max_h {
                    st.end_draw();
                    if !st.new_page() || !st.ensure_page_started() {
                        return;
                    }
                    st.begin_draw(true);
                    pt.x = 0;
                    pt.y = 0;
                }
                if !wseg.is_empty() {
                    gdi::TextOutW(
                        st.print_dc.get(),
                        ox + pt.x,
                        oy + pt.y,
                        wseg.as_ptr(),
                        wseg.len() as i32,
                    );
                }
                if nl < bytes.len() || is_print {
                    pt.x = 0;
                    pt.y += ext.cy;
                    gdi::LPtoDP(st.print_dc.get(), pt, 1);
                    pt.y += 2;
                    gdi::DPtoLP(st.print_dc.get(), pt, 1);
                } else {
                    pt.x += ext.cx;
                }
                if nl >= bytes.len() {
                    break;
                }
                pos = nl + 1;
                if bytes[nl] == b'\r' && pos < bytes.len() && bytes[pos] == b'\n' {
                    pos += 1;
                }
            }
        };

        if args.len() <= first && is_print {
            emit_one(st, &mut pt, "");
        } else {
            for arg in args.iter().skip(first) {
                if let Some(formatted) = format_printable_arg(arg) {
                    emit_one(st, &mut pt, &formatted);
                    if !st.print_dc.is_valid() {
                        break;
                    }
                }
            }
        }

        if !is_say && st.print_dc.is_valid() {
            gdi::LPtoDP(st.print_dc.get(), &mut pt, 1);
            st.write_x = pt.x;
            st.write_y = pt.y;
        }
        st.end_draw();
    }
    #[cfg(not(windows))]
    let _ = (args, mode);
}

/// `[327]` 取宽度 (`GetWidth`) & `[328]` 取高度 (`GetHeight`)
pub(crate) fn prt_measure_text_raw(ret: *mut MDataInf, args: &[MDataInf], want_width: bool) {
    crate::runtime::value::write_int(ret, 0);
    #[cfg(windows)]
    unsafe {
        let st_ptr = find_printer_ptr_from_args(args, 0);
        if st_ptr.is_null() || args.len() < 2 {
            return;
        }
        let st = &*st_ptr;
        if !st.print_dc.is_valid() {
            return;
        }
        let Some(text) = format_printable_arg(&args[1]) else {
            return;
        };
        if text.is_empty() {
            return;
        }
        let wtext: Vec<u16> = text.encode_utf16().collect();
        if wtext.is_empty() {
            return;
        }
        let hdc = st.print_dc.get();
        let saved = w32::SaveDC(hdc);
        st.apply_map_mode();
        st.begin_draw(true);
        let mut sz = w32::SIZE::default();
        if gdi::GetTextExtentPoint32W(hdc, wtext.as_ptr(), wtext.len() as i32, &mut sz) != 0 {
            crate::runtime::value::write_int(ret, if want_width { sz.cx } else { sz.cy });
        }
        st.end_draw();
        if saved != 0 {
            w32::RestoreDC(hdc, saved);
        }
    }
    #[cfg(not(windows))]
    let _ = (args, want_width);
}

/// `[329]` 画图片 (`DrawPic`)
#[allow(clippy::too_many_arguments)]
pub(crate) fn prt_draw_pic(
    unit: UnitRef,
    pic_handle: edk::IntPtr,
    left: i32,
    top: i32,
    width: Option<i32>,
    height: Option<i32>,
    draw_mode: Option<i32>,
    allow_alpha: Option<bool>,
) {
    #[cfg(windows)]
    unsafe {
        let handle = pic_handle.0 as usize;
        if handle == 0 {
            return;
        }
        let mode = draw_mode.unwrap_or(1);
        let alpha = allow_alpha.unwrap_or(false);
        with_active_printer_draw(unit, false, |_, hdc, ox, oy| {
            let mut origin = w32::POINT {
                x: ox + left,
                y: oy + top,
            };
            let mut end_pt = w32::POINT {
                x: ox + left + width.unwrap_or(0),
                y: oy + top + height.unwrap_or(0),
            };
            gdi::LPtoDP(hdc, &mut origin, 1);
            gdi::LPtoDP(hdc, &mut end_pt, 1);
            let saved = w32::SaveDC(hdc);
            gdi::SetMapMode(hdc, gdi::MM_TEXT);
            let dst_w = if width.is_some() {
                end_pt.x - origin.x
            } else {
                -1
            };
            let dst_h = if height.is_some() {
                end_pt.y - origin.y
            } else {
                -1
            };
            draw_picture_handle(hdc, handle, origin.x, origin.y, dst_w, dst_h, mode, alpha);
            if saved != 0 {
                w32::RestoreDC(hdc, saved);
            }
        });
    }
    #[cfg(not(windows))]
    let _ = (
        unit,
        pic_handle,
        left,
        top,
        width,
        height,
        draw_mode,
        allow_alpha,
    );
}

/// `[330]` 取图片宽度 (`GetPicWidth`) & `[331]` 取图片高度 (`GetPicHeight`)
pub(crate) fn prt_measure_pic(unit: UnitRef, pic_handle: edk::IntPtr, want_width: bool) -> i32 {
    #[cfg(windows)]
    unsafe {
        let Some((w, h)) = query_picture_handle_size(pic_handle.0 as usize) else {
            return 0;
        };
        let mut pt = w32::POINT { x: w, y: h };
        let st_ptr = find_printer_ptr_from_unit(unit);
        if !st_ptr.is_null() && (*st_ptr).print_dc.is_valid() {
            let st = &*st_ptr;
            let hdc = st.print_dc.get();
            let saved = w32::SaveDC(hdc);
            st.apply_map_mode();
            gdi::DPtoLP(hdc, &mut pt, 1);
            if saved != 0 {
                w32::RestoreDC(hdc, saved);
            }
        }
        return if want_width { pt.x } else { pt.y };
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, pic_handle, want_width);
        0
    }
}

#[cfg(windows)]
unsafe fn open_printer_for_forms(unit: UnitRef, want_admin: bool) -> Option<Handle> {
    let ws = dyn_print::winspool();
    let open_p = ws.open_printer_w?;
    let st_ptr = find_printer_ptr_from_unit(unit);
    let mut dev_w = if !st_ptr.is_null() {
        (*st_ptr).resolve_active_or_default_device_wide_z()
    } else {
        dyn_print::get_default_printer_wide_z()
    };
    if dev_w.is_empty() {
        return None;
    }
    let mut h_printer: Handle = ptr::null_mut();
    let mut pd = dyn_print::PRINTER_DEFAULTSW {
        pDatatype: ptr::null_mut(),
        pDevMode: ptr::null_mut(),
        DesiredAccess: if want_admin {
            dyn_print::PRINTER_ALL_ACCESS
        } else {
            dyn_print::PRINTER_ACCESS_USE
        },
    };
    if open_p(dev_w.as_mut_ptr(), &mut h_printer, &mut pd) == 0 {
        if open_p(dev_w.as_mut_ptr(), &mut h_printer, ptr::null_mut()) == 0 {
            return None;
        }
    }
    if h_printer.is_null() {
        None
    } else {
        Some(h_printer)
    }
}

/// `[634]` 置自定义纸张类型 (`SetCustomPaperType`)
#[allow(clippy::too_many_arguments)]
pub(crate) fn prt_set_custom_paper_type(
    unit: UnitRef,
    name: &str,
    width_01mm: i32,
    height_01mm: i32,
    top_01mm: Option<i32>,
    bottom_01mm: Option<i32>,
    left_01mm: Option<i32>,
    right_01mm: Option<i32>,
) -> bool {
    #[cfg(windows)]
    unsafe {
        if name.is_empty() {
            return false;
        }
        let ws = dyn_print::winspool();
        let (Some(add_f), Some(set_f), Some(close_p)) =
            (ws.add_form_w, ws.set_form_w, ws.close_printer)
        else {
            return false;
        };
        let Some(h_printer) = open_printer_for_forms(unit, true) else {
            return false;
        };
        let mut form_w = to_utf16(name);
        let w = width_01mm.saturating_mul(100);
        let h = height_01mm.saturating_mul(100);
        let top = top_01mm.unwrap_or(0).saturating_mul(100);
        let bottom_m = bottom_01mm.unwrap_or(0).saturating_mul(100);
        let left = left_01mm.unwrap_or(0).saturating_mul(100);
        let right_m = right_01mm.unwrap_or(0).saturating_mul(100);

        let mut fi = dyn_print::FORM_INFO_1W {
            Flags: dyn_print::FORM_USER,
            pName: form_w.as_mut_ptr(),
            Size: w32::SIZE { cx: w, cy: h },
            ImageableArea: w32::RECT {
                left,
                top,
                right: w.saturating_sub(right_m),
                bottom: h.saturating_sub(bottom_m),
            },
        };
        let mut ok = add_f(h_printer, 1, (&mut fi as *mut dyn_print::FORM_INFO_1W) as *mut u8) != 0;
        if !ok {
            ok = set_f(
                h_printer,
                form_w.as_mut_ptr(),
                1,
                (&mut fi as *mut dyn_print::FORM_INFO_1W) as *mut u8,
            ) != 0;
        }
        let _ = close_p(h_printer);
        return ok;
    }
    #[cfg(not(windows))]
    {
        let _ = (
            unit,
            name,
            width_01mm,
            height_01mm,
            top_01mm,
            bottom_01mm,
            left_01mm,
            right_01mm,
        );
        false
    }
}

/// `[635]` 删除自定义纸张类型 (`DeleteCustomPaperType`)
pub(crate) fn prt_delete_custom_paper_type(unit: UnitRef, name: &str) -> bool {
    #[cfg(windows)]
    unsafe {
        if name.is_empty() {
            return false;
        }
        let ws = dyn_print::winspool();
        let (Some(del_f), Some(close_p)) = (ws.delete_form_w, ws.close_printer) else {
            return false;
        };
        let Some(h_printer) = open_printer_for_forms(unit, true) else {
            return false;
        };
        let mut form_w = to_utf16(name);
        let ok = del_f(h_printer, form_w.as_mut_ptr()) != 0;
        let _ = close_p(h_printer);
        return ok;
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, name);
        false
    }
}

/// `[636]` 取自定义纸张大小 (`GetCustomPaperType`) -> `Some((w, h, top, bottom, left, right))` in 0.1mm.
pub(crate) fn prt_get_custom_paper_type_size(
    unit: UnitRef,
    name: &str,
) -> Option<(i32, i32, i32, i32, i32, i32)> {
    #[cfg(windows)]
    unsafe {
        if name.is_empty() {
            return None;
        }
        let ws = dyn_print::winspool();
        let (Some(get_f), Some(close_p)) = (ws.get_form_w, ws.close_printer) else {
            return None;
        };
        let h_printer = open_printer_for_forms(unit, false)?;
        let mut form_w = to_utf16(name);
        let mut needed: u32 = 0;
        let _ = get_f(h_printer, form_w.as_mut_ptr(), 1, ptr::null_mut(), 0, &mut needed);
        let mut result = None;
        if needed >= size_of::<dyn_print::FORM_INFO_1W>() as u32 {
            let mut buf = vec![0u8; needed as usize];
            if get_f(
                h_printer,
                form_w.as_mut_ptr(),
                1,
                buf.as_mut_ptr(),
                needed,
                &mut needed,
            ) != 0
            {
                let fi = &*(buf.as_ptr() as *const dyn_print::FORM_INFO_1W);
                let w = fi.Size.cx / 100;
                let h = fi.Size.cy / 100;
                let top = fi.ImageableArea.top / 100;
                let bottom = (fi.Size.cy - fi.ImageableArea.bottom) / 100;
                let left = fi.ImageableArea.left / 100;
                let right = (fi.Size.cx - fi.ImageableArea.right) / 100;
                result = Some((w, h, top, bottom, left, right));
            }
        }
        let _ = close_p(h_printer);
        return result;
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, name);
        None
    }
}

/// `[637]` 取所有纸张类型 (`SetCustomPaperType` / returns 1D text array)
pub(crate) fn prt_get_custom_paper_types(unit: UnitRef) -> Vec<String> {
    #[cfg(windows)]
    unsafe {
        let ws = dyn_print::winspool();
        let (Some(enum_f), Some(close_p)) = (ws.enum_forms_w, ws.close_printer) else {
            return Vec::new();
        };
        let Some(h_printer) = open_printer_for_forms(unit, false) else {
            return Vec::new();
        };
        let mut needed: u32 = 0;
        let mut returned: u32 = 0;
        let _ = enum_f(h_printer, 1, ptr::null_mut(), 0, &mut needed, &mut returned);
        let mut names = Vec::new();
        if needed > 0 {
            let mut buf = vec![0u8; needed as usize];
            if enum_f(
                h_printer,
                1,
                buf.as_mut_ptr(),
                needed,
                &mut needed,
                &mut returned,
            ) != 0
                && returned > 0
            {
                let forms = buf.as_ptr() as *const dyn_print::FORM_INFO_1W;
                let max_count = (buf.len() / size_of::<dyn_print::FORM_INFO_1W>()) as u32;
                let count = returned.min(max_count);
                names.reserve(count as usize);
                for i in 0..count {
                    let fi = &*forms.add(i as usize);
                    names.push(dyn_print::string_from_wide_ptr(fi.pName));
                }
            }
        }
        let _ = close_p(h_printer);
        return names;
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
        Vec::new()
    }
}

/// `[649]` 单位转换 (`UnitCnv`)
pub(crate) fn prt_unit_cnv(unit: UnitRef, coord: i32, mode: i32) -> i32 {
    #[cfg(windows)]
    unsafe {
        let st_ptr = find_printer_ptr_from_unit(unit);
        if st_ptr.is_null() || !(*st_ptr).print_dc.is_valid() {
            return 0;
        }
        let st = &*st_ptr;
        let mut pt = w32::POINT::default();
        if mode == 2 || mode == 4 {
            pt.y = coord;
        } else {
            pt.x = coord;
        }
        let hdc = st.print_dc.get();
        let saved = w32::SaveDC(hdc);
        st.apply_map_mode();
        if mode == 3 || mode == 4 {
            gdi::DPtoLP(hdc, &mut pt, 1);
        } else {
            gdi::LPtoDP(hdc, &mut pt, 1);
        }
        if saved != 0 {
            w32::RestoreDC(hdc, saved);
        }
        return if mode == 2 || mode == 4 { pt.y } else { pt.x };
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, coord, mode);
        0
    }
}

/// `[657]` 取设备名称 (`GetPrinterDeviceName`)
pub(crate) fn prt_get_device_name(unit: UnitRef) -> String {
    #[cfg(windows)]
    unsafe {
        let st_ptr = find_printer_ptr_from_unit(unit);
        if !st_ptr.is_null() {
            let st = &*st_ptr;
            if !st.device_name_u8.is_empty() {
                return st.device_name_u8.clone();
            }
        }
        let def_w = dyn_print::get_default_printer_wide_z();
        if def_w.is_empty() {
            String::new()
        } else {
            from_utf16(&def_w)
        }
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
        String::new()
    }
}

// 6. Unit Tests

#[cfg(all(test, windows))]
mod tests {
    use super::*;
    use crate::runtime::ui_common::{create_hbitmap_premul, ScopedHBitmap};

    #[test]
    fn printer_abi_struct_sizes() {
        #[cfg(target_pointer_width = "32")]
        {
            assert_eq!(size_of::<dyn_print::PRINTDLGW>(), 66);
            assert_eq!(size_of::<dyn_print::OPENFILENAMEW>(), 88);
            assert_eq!(size_of::<dyn_print::PRINTER_DEFAULTSW>(), 12);
            assert_eq!(size_of::<dyn_print::FORM_INFO_1W>(), 32);
        }
        #[cfg(target_pointer_width = "64")]
        {
            assert_eq!(size_of::<dyn_print::PRINTDLGW>(), 120);
            assert_eq!(size_of::<dyn_print::OPENFILENAMEW>(), 152);
            assert_eq!(size_of::<dyn_print::PRINTER_DEFAULTSW>(), 24);
            assert_eq!(size_of::<dyn_print::FORM_INFO_1W>(), 40);
        }
        assert_eq!(size_of::<dyn_print::DEVNAMES>(), 8);
        assert_eq!(size_of::<dyn_print::DEVMODEW>(), 220);
    }

    #[test]
    fn printer_dynamic_loaders_and_live_memory_dc_pipeline() {
        unsafe {
            // Verify dynamic library resolution (ZERO static imports of comdlg32 / winspool).
            let cd = dyn_print::comdlg();
            assert!(cd.print_dlg_w.is_some());
            assert!(cd.get_save_file_name_w.is_some());
            let ws = dyn_print::winspool();
            assert!(ws.get_default_printer_w.is_some());
            assert!(ws.open_printer_w.is_some());
            assert!(ws.close_printer.is_some());
            assert!(ws.document_properties_w.is_some());
            assert!(ws.add_form_w.is_some());
            assert!(ws.set_form_w.is_some());
            assert!(ws.delete_form_w.is_some());
            assert!(ws.get_form_w.is_some());
            assert!(ws.enum_forms_w.is_some());

            // Create live runtime Printer unit via ITF_CREATE_UNIT.
            let hunit = create_unit(
                ptr::null_mut(),
                0,
                0,
                ptr::null_mut(),
                1001,
                ptr::null_mut(),
                0,
                0,
                32,
                32,
                1,
                2,
                ptr::null_mut(),
                0,
            );
            assert_ne!(hunit, 0);

            // Mutate properties and read back via NotifyPropertyChanged / GetPropertyData.
            let mut title_bytes = *b"InvoiceJob\0";
            let mut pv = UnitPropertyValue::zeroed();
            pv.text = title_bytes.as_mut_ptr() as *mut c_char;
            notify_property_changed(hunit, 10, &mut pv, ptr::null_mut());

            let mut out = UnitPropertyValue::zeroed();
            assert_ne!(get_property_data(hunit, 10, &mut out), 0);
            assert!(!out.text.is_null());
            assert_eq!(CStr::from_ptr(out.text).to_str().unwrap(), "InvoiceJob");

            // Set unit = 0 (pixels) and left_space = 4, top_space = 4.
            pv = UnitPropertyValue::zeroed();
            pv.int_val = 0;
            notify_property_changed(hunit, 0, &mut pv, ptr::null_mut());
            pv.int_val = 4;
            notify_property_changed(hunit, 18, &mut pv, ptr::null_mut());
            notify_property_changed(hunit, 19, &mut pv, ptr::null_mut());

            // Attach an in-memory compatible DC (no physical printer dialog) to verify GDI draw path.
            let screen_dc = w32::GetDC(ptr::null_mut());
            let mem_dc = w32::CreateCompatibleDC(screen_dc);
            let bmp = ScopedHBitmap::new(gdi::CreateCompatibleBitmap(screen_dc, 64, 64));
            w32::ReleaseDC(ptr::null_mut(), screen_dc);
            let old_bmp = w32::SelectObject(mem_dc, bmp.get());

            let st_ptr = find_printer_ptr(hunit);
            assert!(!st_ptr.is_null());
            let hwnd = (*st_ptr).hwnd;
            {
                let st = &mut *st_ptr;
                st.print_dc.reset(mem_dc);
                st.page_active = true;
                st.recreate_pen();
                st.recreate_brush();
                st.recreate_font();
                st.apply_map_mode();
                st.begin_draw(false);
                w32::SetPixelV(st.print_dc.get(), 10, 12, 0x0000_00FF);
                let px = gdi::GetPixel(st.print_dc.get(), 10, 12);
                assert_eq!(px & 0x00FF_FFFF, 0x0000_00FF);

                // Verify picture blit via draw_common on printer DC.
                let img = crate::runtime::image::ImageRgba {
                    width: 4,
                    height: 4,
                    rgba: vec![0, 255, 0, 255].repeat(16),
                    format: crate::runtime::image::ImageFormat::Bmp,
                    has_alpha: false,
                    hotspot_x: 0,
                    hotspot_y: 0,
                };
                let hb = ScopedHBitmap::new(create_hbitmap_premul(&img));
                assert!(draw_picture_handle(
                    st.print_dc.get(),
                    hb.get() as usize,
                    20,
                    20,
                    -1,
                    -1,
                    1,
                    false,
                ));
                let gpx = gdi::GetPixel(st.print_dc.get(), 21, 21);
                assert_eq!(gpx & 0x00FF_FFFF, 0x0000_FF00);
                st.end_draw();

                // Detach bitmap cleanly before ScopedHDC deletes mem_dc.
                w32::SelectObject(st.print_dc.get(), old_bmp);
                st.page_active = false;
                st.print_dc.reset(ptr::null_mut());
            }

            // GetAllPropertyData round-trip
            let hmem = get_all_property_data(hunit);
            assert!(!hmem.is_null());
            w32::GlobalFree(hmem);

            w32::DestroyWindow(hwnd);
        }
    }
}
