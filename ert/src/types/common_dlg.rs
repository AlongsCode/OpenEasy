//! 数据类型 30「通用对话框」 (CommonDlg) — Pure-Win32 Dynamic `comdlg32.dll` Dialog Provider
//!   and lightweight hidden/message-only runtime window
//!   `ChooseFontW`, `PrintDlgW`) via `LoadLibraryW` + `GetProcAddress`

use core::ffi::{c_char, c_void};
use core::mem::{size_of, transmute, zeroed};
use core::ptr;

use edk::abi::*;

#[cfg(windows)]
use crate::runtime::ui_common::{
    apply_lang_cnv_string, create_window_utf8, cstr_to_string,
    ensure_window_class_registered, w32, write_cstring_cache, PropReader, PropWriter,
};
#[cfg(windows)]
use crate::runtime::ui_host;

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

// 1. Private Win32 FFI & Dynamic `comdlg32.dll` Loader (0 Static Import!)

#[cfg(windows)]
#[allow(dead_code, non_camel_case_types, non_snake_case)]
mod cdlg_w32 {
    use super::w32;
    use core::ffi::c_void;
    use core::mem::transmute;
    use std::sync::OnceLock;

    pub const LOGPIXELSY: i32 = 90;
    pub const FW_BOLD: i32 = 700;
    pub const INVALID_FILE_ATTRIBUTES: u32 = 0xFFFF_FFFF;

    pub const SRCAND: u32 = 0x0088_00C6;
    pub const SRCPAINT: u32 = 0x00EE_0086;
    pub const ROP_DSNA: u32 = 0x0022_0326;

    pub const OFN_OVERWRITEPROMPT: u32 = 0x0000_0002;
    pub const OFN_HIDEREADONLY: u32 = 0x0000_0004;
    pub const OFN_NOCHANGEDIR: u32 = 0x0000_0008;
    pub const OFN_PATHMUSTEXIST: u32 = 0x0000_0800;
    pub const OFN_FILEMUSTEXIST: u32 = 0x0000_1000;
    pub const OFN_CREATEPROMPT: u32 = 0x0000_2000;
    pub const OFN_EXPLORER: u32 = 0x0008_0000;

    pub const CF_SCREENFONTS: u32 = 0x0000_0001;
    pub const CF_INITTOLOGFONTSTRUCT: u32 = 0x0000_0040;
    pub const CF_EFFECTS: u32 = 0x0000_0100;

    pub const HELP_CONTEXT: u32 = 0x0001;
    pub const HELP_QUIT: u32 = 0x0002;
    pub const HELP_HELPONHELP: u32 = 0x0004;
    pub const HELP_CONTEXTPOPUP: u32 = 0x0008;
    pub const HELP_FORCEFILE: u32 = 0x0009;
    pub const HELP_FINDER: u32 = 0x000B;

    #[repr(C)]
    #[derive(Copy, Clone)]
    pub struct BITMAP {
        pub bmType: i32,
        pub bmWidth: i32,
        pub bmHeight: i32,
        pub bmWidthBytes: i32,
        pub bmPlanes: u16,
        pub bmBitsPixel: u16,
        pub bmBits: *mut c_void,
    }

    /// Exact `<commdlg.h>` `OPENFILENAMEW` (`pshpack1` on x86, natural alignment on x64).
    #[cfg_attr(target_pointer_width = "32", repr(C, packed(1)))]
    #[cfg_attr(target_pointer_width = "64", repr(C))]
    #[derive(Copy, Clone)]
    pub struct OPENFILENAMEW {
        pub lStructSize: w32::DWORD,
        pub hwndOwner: w32::HWND,
        pub hInstance: w32::HINSTANCE,
        pub lpstrFilter: *const u16,
        pub lpstrCustomFilter: *mut u16,
        pub nMaxCustFilter: w32::DWORD,
        pub nFilterIndex: w32::DWORD,
        pub lpstrFile: *mut u16,
        pub nMaxFile: w32::DWORD,
        pub lpstrFileTitle: *mut u16,
        pub nMaxFileTitle: w32::DWORD,
        pub lpstrInitialDir: *const u16,
        pub lpstrTitle: *const u16,
        pub Flags: w32::DWORD,
        pub nFileOffset: u16,
        pub nFileExtension: u16,
        pub lpstrDefExt: *const u16,
        pub lCustData: w32::LPARAM,
        pub lpfnHook: *const c_void,
        pub lpTemplateName: *const u16,
        pub pvReserved: *mut c_void,
        pub dwReserved: w32::DWORD,
        pub FlagsEx: w32::DWORD,
    }

    /// Exact `<commdlg.h>` `CHOOSECOLORW` (`pshpack1` on x86, natural alignment on x64).
    #[cfg_attr(target_pointer_width = "32", repr(C, packed(1)))]
    #[cfg_attr(target_pointer_width = "64", repr(C))]
    #[derive(Copy, Clone)]
    pub struct CHOOSECOLORW {
        pub lStructSize: w32::DWORD,
        pub hwndOwner: w32::HWND,
        pub hInstance: w32::HWND,
        pub rgbResult: w32::COLORREF,
        pub lpCustColors: *mut w32::COLORREF,
        pub Flags: w32::DWORD,
        pub lCustData: w32::LPARAM,
        pub lpfnHook: *const c_void,
        pub lpTemplateName: *const u16,
    }

    /// Exact `<commdlg.h>` `CHOOSEFONTW` (`pshpack1` on x86, natural alignment on x64).
    #[cfg_attr(target_pointer_width = "32", repr(C, packed(1)))]
    #[cfg_attr(target_pointer_width = "64", repr(C))]
    #[derive(Copy, Clone)]
    pub struct CHOOSEFONTW {
        pub lStructSize: w32::DWORD,
        pub hwndOwner: w32::HWND,
        pub hDC: w32::HDC,
        pub lpLogFont: *mut w32::LOGFONTW,
        pub iPointSize: i32,
        pub Flags: w32::DWORD,
        pub rgbColors: w32::COLORREF,
        pub lCustData: w32::LPARAM,
        pub lpfnHook: *const c_void,
        pub lpTemplateName: *const u16,
        pub hInstance: w32::HINSTANCE,
        pub lpszStyle: *mut u16,
        pub nFontType: u16,
        pub ___MISSING_ALIGNMENT__: u16,
        pub nSizeMin: i32,
        pub nSizeMax: i32,
    }

    /// Exact `<commdlg.h>` `PRINTDLGW` (`pshpack1` on x86, natural alignment on x64).
    #[cfg_attr(target_pointer_width = "32", repr(C, packed(1)))]
    #[cfg_attr(target_pointer_width = "64", repr(C))]
    #[derive(Copy, Clone)]
    pub struct PRINTDLGW {
        pub lStructSize: w32::DWORD,
        pub hwndOwner: w32::HWND,
        pub hDevMode: w32::HGLOBAL,
        pub hDevNames: w32::HGLOBAL,
        pub hDC: w32::HDC,
        pub Flags: w32::DWORD,
        pub nFromPage: u16,
        pub nToPage: u16,
        pub nMinPage: u16,
        pub nMaxPage: u16,
        pub nCopies: u16,
        pub hInstance: w32::HINSTANCE,
        pub lCustData: w32::LPARAM,
        pub lpfnPrintHook: *const c_void,
        pub lpfnSetupHook: *const c_void,
        pub lpPrintTemplateName: *const u16,
        pub lpSetupTemplateName: *const u16,
        pub hPrintTemplate: w32::HGLOBAL,
        pub hSetupTemplate: w32::HGLOBAL,
    }

    #[link(name = "kernel32")]
    extern "system" {
        pub fn GetFileAttributesW(lp_file_name: *const u16) -> w32::DWORD;
    }

    #[link(name = "user32")]
    extern "system" {
        pub fn WinHelpW(
            hwnd_main: w32::HWND,
            lpsz_help: *const u16,
            u_command: w32::UINT,
            dw_data: usize,
        ) -> w32::BOOL;
        pub fn LoadImageW(
            h_inst: w32::HINSTANCE,
            name: *const u16,
            img_type: w32::UINT,
            cx: i32,
            cy: i32,
            fu_load: w32::UINT,
        ) -> w32::HGDIOBJ;
    }

    #[link(name = "gdi32")]
    extern "system" {
        pub fn GetDeviceCaps(hdc: w32::HDC, index: i32) -> i32;
        pub fn GetObjectW(h: w32::HGDIOBJ, c: i32, pv: *mut c_void) -> i32;
        pub fn GetPixel(hdc: w32::HDC, x: i32, y: i32) -> w32::COLORREF;
        pub fn CreateCompatibleBitmap(hdc: w32::HDC, cx: i32, cy: i32) -> w32::HBITMAP;
    }

    pub type GetOpenFileNameWFn = unsafe extern "system" fn(*mut OPENFILENAMEW) -> w32::BOOL;
    pub type GetSaveFileNameWFn = unsafe extern "system" fn(*mut OPENFILENAMEW) -> w32::BOOL;
    pub type ChooseColorWFn = unsafe extern "system" fn(*mut CHOOSECOLORW) -> w32::BOOL;
    pub type ChooseFontWFn = unsafe extern "system" fn(*mut CHOOSEFONTW) -> w32::BOOL;
    pub type PrintDlgWFn = unsafe extern "system" fn(*mut PRINTDLGW) -> w32::BOOL;

    #[derive(Copy, Clone)]
    pub struct ComDlgApi {
        pub get_open_file_name_w: Option<GetOpenFileNameWFn>,
        pub get_save_file_name_w: Option<GetSaveFileNameWFn>,
        pub choose_color_w: Option<ChooseColorWFn>,
        pub choose_font_w: Option<ChooseFontWFn>,
        pub print_dlg_w: Option<PrintDlgWFn>,
    }

    pub fn comdlg_api() -> &'static ComDlgApi {
        static API: OnceLock<ComDlgApi> = OnceLock::new();
        API.get_or_init(|| unsafe {
            let dll = edk::ui::to_wide_nul("comdlg32.dll");
            let mut hmod = w32::GetModuleHandleW(dll.as_ptr());
            if hmod.is_null() {
                hmod = w32::LoadLibraryW(dll.as_ptr());
            }
            if hmod.is_null() {
                return ComDlgApi {
                    get_open_file_name_w: None,
                    get_save_file_name_w: None,
                    choose_color_w: None,
                    choose_font_w: None,
                    print_dlg_w: None,
                };
            }
            let load = |name: &[u8]| -> *mut c_void { w32::GetProcAddress(hmod, name.as_ptr()) };
            let p_open = load(b"GetOpenFileNameW\0");
            let p_save = load(b"GetSaveFileNameW\0");
            let p_color = load(b"ChooseColorW\0");
            let p_font = load(b"ChooseFontW\0");
            let p_print = load(b"PrintDlgW\0");
            ComDlgApi {
                get_open_file_name_w: if p_open.is_null() {
                    None
                } else {
                    Some(transmute::<*mut c_void, GetOpenFileNameWFn>(p_open))
                },
                get_save_file_name_w: if p_save.is_null() {
                    None
                } else {
                    Some(transmute::<*mut c_void, GetSaveFileNameWFn>(p_save))
                },
                choose_color_w: if p_color.is_null() {
                    None
                } else {
                    Some(transmute::<*mut c_void, ChooseColorWFn>(p_color))
                },
                choose_font_w: if p_font.is_null() {
                    None
                } else {
                    Some(transmute::<*mut c_void, ChooseFontWFn>(p_font))
                },
                print_dlg_w: if p_print.is_null() {
                    None
                } else {
                    Some(transmute::<*mut c_void, PrintDlgWFn>(p_print))
                },
            }
        })
    }

    pub unsafe fn get_open_file_name_w(ofn: *mut OPENFILENAMEW) -> bool {
        match comdlg_api().get_open_file_name_w {
            Some(f) => f(ofn) != 0,
            None => false,
        }
    }

    pub unsafe fn get_save_file_name_w(ofn: *mut OPENFILENAMEW) -> bool {
        match comdlg_api().get_save_file_name_w {
            Some(f) => f(ofn) != 0,
            None => false,
        }
    }

    pub unsafe fn choose_color_w(cc: *mut CHOOSECOLORW) -> bool {
        match comdlg_api().choose_color_w {
            Some(f) => f(cc) != 0,
            None => false,
        }
    }

    pub unsafe fn choose_font_w(cf: *mut CHOOSEFONTW) -> bool {
        match comdlg_api().choose_font_w {
            Some(f) => f(cf) != 0,
            None => false,
        }
    }

    pub unsafe fn print_dlg_w(pd: *mut PRINTDLGW) -> bool {
        match comdlg_api().print_dlg_w {
            Some(f) => f(pd) != 0,
            None => false,
        }
    }
}

// 2. Exact `CPICommonDlg` v1 Binary Wire Layout

#[cfg(windows)]
#[derive(Clone, Debug, PartialEq, Eq)]
struct CommonDlgProps {
    style: i32,
    filter_index: i32,
    create_prompt: i32,
    file_must_exist: i32,
    overwrite_prompt: i32,
    path_must_exist: i32,
    no_change_dir: i32,
    font_color: u32,
    font_bold: i32,
    font_italic: i32,
    strike_out: i32,
    underline: i32,
    font_size: i32,
    help_command: i32,
    help_context: i32,
    caption: String,
    file_name: String,
    filter: String,
    initial_dir: String,
    def_ext: String,
    font_name: String,
    help_file: String,
}

#[cfg(windows)]
impl Default for CommonDlgProps {
    fn default() -> Self {
        Self {
            style: 0,
            filter_index: 0,
            create_prompt: 0,
            file_must_exist: 1,
            overwrite_prompt: 1,
            path_must_exist: 1,
            no_change_dir: 0,
            font_color: 0,
            font_bold: 0,
            font_italic: 0,
            strike_out: 0,
            underline: 0,
            font_size: 0,
            help_command: 0,
            help_context: 0,
            caption: String::new(),
            file_name: String::new(),
            filter: String::new(),
            initial_dir: String::new(),
            def_ext: String::new(),
            font_name: String::new(),
            help_file: String::new(),
        }
    }
}

#[cfg(windows)]
impl CommonDlgProps {
    fn reset(&mut self) {
        *self = Self::default();
    }

    fn load(&mut self, data: *const u8, size: i32) -> bool {
        self.reset();
        if data.is_null() || size <= 0 {
            return true;
        }
        let mut rd = unsafe { PropReader::from_raw(data, size) };
        let Some(ver) = rd.read_u32() else {
            self.reset();
            return false;
        };
        if ver > 1 {
            self.reset();
            return false;
        }
        if let Some(v) = rd.read_i32() { self.style = v; }
        if let Some(v) = rd.read_i32() { self.filter_index = v; }
        if let Some(v) = rd.read_i32() { self.create_prompt = v; }
        if let Some(v) = rd.read_i32() { self.file_must_exist = v; }
        if let Some(v) = rd.read_i32() { self.overwrite_prompt = v; }
        if let Some(v) = rd.read_i32() { self.path_must_exist = v; }
        if let Some(v) = rd.read_i32() { self.no_change_dir = v; }
        if let Some(v) = rd.read_u32() { self.font_color = v; }
        if let Some(v) = rd.read_i32() { self.font_bold = v; }
        if let Some(v) = rd.read_i32() { self.font_italic = v; }
        if let Some(v) = rd.read_i32() { self.strike_out = v; }
        if let Some(v) = rd.read_i32() { self.underline = v; }
        if let Some(v) = rd.read_i32() { self.font_size = v; }
        if let Some(v) = rd.read_i32() { self.help_command = v; }
        if let Some(v) = rd.read_i32() { self.help_context = v; }
        if let Some(s) = rd.read_string(false) { self.caption = s; }
        if let Some(s) = rd.read_string(false) { self.file_name = s; }
        if let Some(s) = rd.read_string(false) { self.filter = s; }
        if let Some(s) = rd.read_string(false) { self.initial_dir = s; }
        if let Some(s) = rd.read_string(false) { self.def_ext = s; }
        if let Some(s) = rd.read_string(false) { self.font_name = s; }
        if let Some(s) = rd.read_string(false) { self.help_file = s; }
        if !rd.is_ok() {
            self.reset();
            return false;
        }
        true
    }

    fn save(&self, wr: &mut PropWriter) {
        wr.write_u32(1);
        wr.write_i32(self.style);
        wr.write_i32(self.filter_index);
        wr.write_i32(self.create_prompt);
        wr.write_i32(self.file_must_exist);
        wr.write_i32(self.overwrite_prompt);
        wr.write_i32(self.path_must_exist);
        wr.write_i32(self.no_change_dir);
        wr.write_u32(self.font_color);
        wr.write_i32(self.font_bold);
        wr.write_i32(self.font_italic);
        wr.write_i32(self.strike_out);
        wr.write_i32(self.underline);
        wr.write_i32(self.font_size);
        wr.write_i32(self.help_command);
        wr.write_i32(self.help_context);
        wr.write_string(&self.caption);
        wr.write_string(&self.file_name);
        wr.write_string(&self.filter);
        wr.write_string(&self.initial_dir);
        wr.write_string(&self.def_ext);
        wr.write_string(&self.font_name);
        wr.write_string(&self.help_file);
    }

    fn compute_ofn_flags(&self) -> u32 {
        let mut flags = cdlg_w32::OFN_HIDEREADONLY | cdlg_w32::OFN_EXPLORER;
        if self.create_prompt != 0 {
            flags |= cdlg_w32::OFN_CREATEPROMPT;
        }
        if self.file_must_exist != 0 {
            flags |= cdlg_w32::OFN_FILEMUSTEXIST;
        }
        if self.overwrite_prompt != 0 {
            flags |= cdlg_w32::OFN_OVERWRITEPROMPT;
        }
        if self.path_must_exist != 0 {
            flags |= cdlg_w32::OFN_PATHMUSTEXIST;
        }
        if self.no_change_dir != 0 {
            flags |= cdlg_w32::OFN_NOCHANGEDIR;
        }
        flags
    }
}

// 3. Helper Utilities (DPI, Filter Formatting, Design-Mode Icon Painting)

#[cfg(windows)]
unsafe fn screen_dpi_y() -> i32 {
    let mut dpi = 96i32;
    let hdc = w32::GetDC(ptr::null_mut());
    if !hdc.is_null() {
        let d = cdlg_w32::GetDeviceCaps(hdc, cdlg_w32::LOGPIXELSY);
        if d > 0 {
            dpi = d;
        }
        w32::ReleaseDC(ptr::null_mut(), hdc);
    }
    dpi
}

/// Formats Easy Language `"desc|pattern|..."` filter text into Win32 double-NUL UTF-16 filter buffer.
#[cfg(windows)]
fn build_ofn_filter(mut utf8_filter: &str) -> Vec<u16> {
    utf8_filter = utf8_filter.trim_end_matches([' ', '\t', '\r', '\n']);
    utf8_filter = utf8_filter.trim_end_matches('|');
    if utf8_filter.trim().is_empty() {
        return Vec::new();
    }
    let mut out = Vec::with_capacity(utf8_filter.len() + 6);
    let mut bars = 0usize;
    for ch in utf8_filter.encode_utf16() {
        if ch == (b'|' as u16) {
            out.push(0);
            bars += 1;
        } else {
            out.push(ch);
        }
    }
    out.push(0);
    // Ensure even number of filter segments (description + pattern pair).
    if (bars & 1) == 0 {
        out.push(b'*' as u16);
        out.push(b'.' as u16);
        out.push(b'*' as u16);
        out.push(0);
    }
    out.push(0);
    out
}

#[cfg(windows)]
unsafe fn paint_centered_bmp_resource(hdc: Handle, client: &w32::RECT, res_id: u32) {
    crate::types::timer::paint_centered_bmp_resource_ex(hdc, *client, res_id, true);
}

// 4. `CommonDlgState`, Modal Execution & Subclass Handler

#[cfg(windows)]
struct CommonDlgState {
    hwnd: Handle,
    form_id: u32,
    in_design_mode: bool,
    props: CommonDlgProps,
    caption_cache: Vec<u8>,
    file_name_cache: Vec<u8>,
    filter_cache: Vec<u8>,
    initial_dir_cache: Vec<u8>,
    def_ext_cache: Vec<u8>,
    font_name_cache: Vec<u8>,
    help_file_cache: Vec<u8>,
}

#[cfg(windows)]
impl CommonDlgState {
    unsafe fn resolve_owner_hwnd(&self) -> Handle {
        if self.form_id != 0 {
            let h = ui_host::resolve_unit_hwnd(self.form_id, 0, false);
            if !h.is_null() && w32::IsWindow(h) != 0 {
                return h;
            }
        }
        if !self.hwnd.is_null() && w32::IsWindow(self.hwnd) != 0 {
            let root = w32::GetAncestor(self.hwnd, w32::GA_ROOT);
            if !root.is_null() && w32::IsWindow(root) != 0 {
                return root;
            }
        }
        ptr::null_mut()
    }
}

#[cfg(windows)]
unsafe fn run_common_dlg_modal(owner: Handle, props: &mut CommonDlgProps) -> bool {
    if props.style == 3 {
        // 打开帮助
        if owner.is_null() {
            return false;
        }
        if props.help_command == 4 || props.help_command == 5 {
            let cmd = if props.help_command == 4 {
                cdlg_w32::HELP_HELPONHELP
            } else {
                cdlg_w32::HELP_QUIT
            };
            cdlg_w32::WinHelpW(owner, ptr::null(), cmd, 0);
            return true;
        }
        let whelp: Vec<u16> = if !props.help_file.is_empty() {
            edk::ui::to_wide_nul(&props.help_file)
        } else {
            let raw = edk::host::notify(NotifySys::NRS_GET_EXE_NAME, 0, 0);
            if raw != 0 {
                let mut exe = cstr_to_string(raw as *const c_char);
                let dot = exe.rfind('.');
                let sep = exe.rfind(['\\', '/']);
                if let Some(d) = dot {
                    if sep.map_or(true, |s| d > s) {
                        exe.truncate(d);
                    }
                }
                exe.push_str(".hlp");
                edk::ui::to_wide_nul(&exe)
            } else {
                Vec::new()
            }
        };
        if whelp.len() <= 1
            || cdlg_w32::GetFileAttributesW(whelp.as_ptr()) == cdlg_w32::INVALID_FILE_ATTRIBUTES
        {
            return false;
        }
        if props.help_command == 0 || props.help_command == 3 || props.help_context == 0 {
            let cmd = if props.help_command == 3 {
                cdlg_w32::HELP_FORCEFILE
            } else {
                cdlg_w32::HELP_FINDER
            };
            cdlg_w32::WinHelpW(owner, whelp.as_ptr(), cmd, 0);
        } else if props.help_command <= 3 {
            let cmd = if props.help_command == 1 {
                cdlg_w32::HELP_CONTEXT
            } else {
                cdlg_w32::HELP_CONTEXTPOPUP
            };
            cdlg_w32::WinHelpW(
                owner,
                whelp.as_ptr(),
                cmd,
                (props.help_context as u32) as usize,
            );
        }
        return true;
    }

    if props.style == 2 {
        // 字体选择
        let mut lf: w32::LOGFONTW = zeroed();
        if props.font_bold != 0 {
            lf.lfWeight = cdlg_w32::FW_BOLD;
        }
        lf.lfItalic = if props.font_italic != 0 { 1 } else { 0 };
        lf.lfStrikeOut = if props.strike_out != 0 { 1 } else { 0 };
        lf.lfUnderline = if props.underline != 0 { 1 } else { 0 };
        lf.lfCharSet = w32::DEFAULT_CHARSET;

        if !props.font_name.is_empty() {
            let wface: Vec<u16> = props.font_name.encode_utf16().collect();
            let n = wface.len().min(31);
            lf.lfFaceName[..n].copy_from_slice(&wface[..n]);
            lf.lfFaceName[n] = 0;
        }
        let dpi = screen_dpi_y();
        if props.font_size != 0 {
            lf.lfHeight = -w32::MulDiv(props.font_size, dpi, 72);
        }

        let mut cf: cdlg_w32::CHOOSEFONTW = zeroed();
        cf.lStructSize = size_of::<cdlg_w32::CHOOSEFONTW>() as u32;
        cf.hwndOwner = owner;
        cf.lpLogFont = &mut lf;
        cf.Flags = cdlg_w32::CF_SCREENFONTS
            | cdlg_w32::CF_EFFECTS
            | cdlg_w32::CF_INITTOLOGFONTSTRUCT;
        cf.rgbColors = props.font_color & 0x00FF_FFFF;

        if !cdlg_w32::choose_font_w(&mut cf) {
            return false;
        }

        let rgb = cf.rgbColors;
        props.font_color = rgb & 0x00FF_FFFF;
        props.font_bold = if lf.lfWeight >= cdlg_w32::FW_BOLD {
            1
        } else {
            0
        };
        props.font_italic = if lf.lfItalic != 0 { 1 } else { 0 };
        props.strike_out = if lf.lfStrikeOut != 0 { 1 } else { 0 };
        props.underline = if lf.lfUnderline != 0 { 1 } else { 0 };
        props.font_name = edk::ui::from_wide(&lf.lfFaceName);
        let abs_h = lf.lfHeight.unsigned_abs() as i32;
        props.font_size = w32::MulDiv(abs_h, 72, dpi);
        return true;
    }

    if props.style != 0 && props.style != 1 {
        return false;
    }

    // 打开文件 (0) / 保存文件 (1)
    let flags = props.compute_ofn_flags();
    let wfilter = build_ofn_filter(&props.filter);
    let wcaption = edk::ui::to_wide_nul(&props.caption);
    let winitdir = edk::ui::to_wide_nul(&props.initial_dir);
    let wdefext = edk::ui::to_wide_nul(&props.def_ext);

    let mut file_buf = vec![0u16; 32768];
    if !props.file_name.is_empty() {
        let winitfn: Vec<u16> = props.file_name.encode_utf16().collect();
        let n = winitfn.len().min(file_buf.len() - 1);
        file_buf[..n].copy_from_slice(&winitfn[..n]);
        file_buf[n] = 0;
    }

    let mut ofn: cdlg_w32::OPENFILENAMEW = zeroed();
    ofn.lStructSize = size_of::<cdlg_w32::OPENFILENAMEW>() as u32;
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = if wfilter.is_empty() {
        ptr::null()
    } else {
        wfilter.as_ptr()
    };
    ofn.nFilterIndex = if wfilter.is_empty() {
        0
    } else {
        (props.filter_index.max(0) as u32) + 1
    };
    ofn.lpstrFile = file_buf.as_mut_ptr();
    ofn.nMaxFile = file_buf.len() as u32;
    ofn.lpstrInitialDir = if props.initial_dir.is_empty() {
        ptr::null()
    } else {
        winitdir.as_ptr()
    };
    ofn.lpstrTitle = if props.caption.is_empty() {
        ptr::null()
    } else {
        wcaption.as_ptr()
    };
    ofn.lpstrDefExt = if props.def_ext.is_empty() {
        ptr::null()
    } else {
        wdefext.as_ptr()
    };
    ofn.Flags = flags;

    let ok = if props.style == 0 {
        cdlg_w32::get_open_file_name_w(&mut ofn)
    } else {
        cdlg_w32::get_save_file_name_w(&mut ofn)
    };
    if !ok {
        return false;
    }
    props.file_name = edk::ui::from_wide(&file_buf);
    true
}

#[cfg(windows)]
unsafe fn common_dlg_msg_handler(
    state_raw: *mut c_void,
    hwnd: Handle,
    msg: u32,
    wparam: usize,
    _lparam: isize,
) -> Option<isize> {
    if state_raw.is_null() {
        return None;
    }
    let in_design = (*(state_raw as *const CommonDlgState)).in_design_mode;
    if in_design {
        match msg {
            w32::WM_ERASEBKGND => return Some(1),
            w32::WM_PAINT => {
                let mut ps: w32::PAINTSTRUCT = zeroed();
                let hdc = w32::BeginPaint(hwnd, &mut ps);
                if !hdc.is_null() {
                    let mut rc = w32::RECT::default();
                    w32::GetClientRect(hwnd, &mut rc);
                    paint_centered_bmp_resource(hdc, &rc, 1027);
                }
                w32::EndPaint(hwnd, &ps);
                return Some(0);
            }
            w32::WM_PRINTCLIENT => {
                if wparam != 0 {
                    let mut rc = w32::RECT::default();
                    w32::GetClientRect(hwnd, &mut rc);
                    paint_centered_bmp_resource(wparam as Handle, &rc, 1027);
                }
                return Some(0);
            }
            _ => {}
        }
    }
    if msg == 0x806F || msg == 0x8076 {
        return Some(0);
    }
    None
}

#[cfg(windows)]
unsafe fn common_dlg_on_nc_destroy(state_raw: *mut c_void, _hwnd: Handle) {
    if !state_raw.is_null() {
        let st = &mut *(state_raw as *mut CommonDlgState);
        st.hwnd = ptr::null_mut();
    }
}

// 5. `ITF_*` Component Callbacks

#[cfg(windows)]
#[allow(clippy::too_many_arguments)]
unsafe extern "system" fn create_common_dlg(
    all_data: *mut Byte,
    all_data_size: i32,
    dw_style: Dword,
    h_parent_raw: Handle,
    u_id: u32,
    _h_menu_raw: Handle,
    x: i32,
    y: i32,
    cx: i32,
    cy: i32,
    win_form_id: Dword,
    unit_id: Dword,
    _h_design_raw: Handle,
    bl_in_design_mode: Bool,
) -> HUnit {
    let mut props = CommonDlgProps::default();
    if !props.load(all_data, all_data_size) {
        return 0;
    }

    let null_brush = w32::GetStockObject(w32::NULL_BRUSH);
    if !ensure_window_class_registered("_EL_CommonDlg", w32::CS_DBLCLKS, null_brush) {
        return 0;
    }

    let in_design = bl_in_design_mode != 0;
    let has_parent = !h_parent_raw.is_null() && w32::IsWindow(h_parent_raw) != 0;

    let (hwnd, parent_for_reflect) = if in_design {
        let style = dw_style | w32::WS_CHILD | w32::WS_CLIPSIBLINGS | w32::WS_BORDER;
        let w = if cx > 0 { cx } else { 28 };
        let h = if cy > 0 { cy } else { 28 };
        let h_wnd = create_window_utf8(
            0,
            "_EL_CommonDlg",
            "",
            style,
            x,
            y,
            w,
            h,
            h_parent_raw,
            (u_id as usize) as Handle,
        );
        (h_wnd, h_parent_raw)
    } else if has_parent {
        let style = (dw_style & !w32::WS_VISIBLE) | w32::WS_CHILD | w32::WS_CLIPSIBLINGS;
        let h_wnd = create_window_utf8(
            0,
            "_EL_CommonDlg",
            "",
            style,
            0,
            0,
            0,
            0,
            h_parent_raw,
            (u_id as usize) as Handle,
        );
        (h_wnd, h_parent_raw)
    } else {
        let h_wnd = create_window_utf8(
            0,
            "_EL_CommonDlg",
            "",
            w32::WS_POPUP,
            0,
            0,
            0,
            0,
            w32::HWND_MESSAGE,
            ptr::null_mut(),
        );
        (h_wnd, ptr::null_mut())
    };
    if hwnd.is_null() {
        return 0;
    }

    let state = Box::new(CommonDlgState {
        hwnd,
        form_id: win_form_id,
        in_design_mode: in_design,
        props,
        caption_cache: Vec::new(),
        file_name_cache: Vec::new(),
        filter_cache: Vec::new(),
        initial_dir_cache: Vec::new(),
        def_ext_cache: Vec::new(),
        font_name_cache: Vec::new(),
        help_file_cache: Vec::new(),
    });

    let hunit = ui_host::register_native_unit(
        hwnd,
        parent_for_reflect,
        win_form_id,
        unit_id,
        in_design,
        COMMON_DLG_KIND_TAG,
        state,
        Some(common_dlg_msg_handler),
        None,
        Some(common_dlg_on_nc_destroy),
    );
    if hunit == 0 {
        w32::DestroyWindow(hwnd);
        return 0;
    }
    hunit
}

#[cfg(windows)]
unsafe extern "system" fn notify_property_changed_common_dlg(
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
    ui_host::with_unit_state::<CommonDlgState, Bool>(h_unit, COMMON_DLG_KIND_TAG, |st| {
        let p = &mut st.props;
        match index {
            0 => p.style = val.int_val.clamp(0, 3),
            1 => p.caption = cstr_to_string(val.text),
            2 => p.file_name = cstr_to_string(val.text),
            3 => p.filter = cstr_to_string(val.text),
            4 => p.filter_index = val.int_val.max(0),
            5 => p.initial_dir = cstr_to_string(val.text),
            6 => p.def_ext = cstr_to_string(val.text),
            7 => p.create_prompt = if val.bool_val != 0 { 1 } else { 0 },
            8 => p.file_must_exist = if val.bool_val != 0 { 1 } else { 0 },
            9 => p.overwrite_prompt = if val.bool_val != 0 { 1 } else { 0 },
            10 => p.path_must_exist = if val.bool_val != 0 { 1 } else { 0 },
            11 => p.no_change_dir = if val.bool_val != 0 { 1 } else { 0 },
            12 => p.font_color = val.color,
            13 => p.font_bold = if val.bool_val != 0 { 1 } else { 0 },
            14 => p.font_italic = if val.bool_val != 0 { 1 } else { 0 },
            15 => p.strike_out = if val.bool_val != 0 { 1 } else { 0 },
            16 => p.underline = if val.bool_val != 0 { 1 } else { 0 },
            17 => p.font_name = cstr_to_string(val.text),
            18 => p.font_size = val.int_val.max(0),
            19 => p.help_file = cstr_to_string(val.text),
            20 => p.help_command = val.int_val.clamp(0, 5),
            21 => p.help_context = val.int_val,
            _ => {}
        }
        0
    })
    .unwrap_or(0)
}

#[cfg(windows)]
unsafe extern "system" fn get_property_data_common_dlg(
    h_unit: HUnit,
    index: i32,
    out: *mut UnitPropertyValue,
) -> Bool {
    if out.is_null() {
        return 0;
    }
    let out_ref = &mut *out;
    ui_host::with_unit_state::<CommonDlgState, Bool>(h_unit, COMMON_DLG_KIND_TAG, |st| {
        match index {
            0 => out_ref.int_val = st.props.style,
            1 => out_ref.text = write_cstring_cache(&mut st.caption_cache, &st.props.caption),
            2 => out_ref.text = write_cstring_cache(&mut st.file_name_cache, &st.props.file_name),
            3 => out_ref.text = write_cstring_cache(&mut st.filter_cache, &st.props.filter),
            4 => out_ref.int_val = st.props.filter_index,
            5 => out_ref.text = write_cstring_cache(&mut st.initial_dir_cache, &st.props.initial_dir),
            6 => out_ref.text = write_cstring_cache(&mut st.def_ext_cache, &st.props.def_ext),
            7 => out_ref.bool_val = st.props.create_prompt,
            8 => out_ref.bool_val = st.props.file_must_exist,
            9 => out_ref.bool_val = st.props.overwrite_prompt,
            10 => out_ref.bool_val = st.props.path_must_exist,
            11 => out_ref.bool_val = st.props.no_change_dir,
            12 => out_ref.color = st.props.font_color,
            13 => out_ref.bool_val = st.props.font_bold,
            14 => out_ref.bool_val = st.props.font_italic,
            15 => out_ref.bool_val = st.props.strike_out,
            16 => out_ref.bool_val = st.props.underline,
            17 => out_ref.text = write_cstring_cache(&mut st.font_name_cache, &st.props.font_name),
            18 => out_ref.int_val = st.props.font_size,
            19 => out_ref.text = write_cstring_cache(&mut st.help_file_cache, &st.props.help_file),
            20 => out_ref.int_val = st.props.help_command,
            21 => out_ref.int_val = st.props.help_context,
            _ => return 0,
        }
        1
    })
    .unwrap_or(0)
}

#[cfg(windows)]
unsafe extern "system" fn get_all_property_data_common_dlg(h_unit: HUnit) -> Handle {
    ui_host::with_unit_state::<CommonDlgState, Handle>(h_unit, COMMON_DLG_KIND_TAG, |st| {
        let p = &st.props;
        let cap = 128
            + p.caption.len()
            + p.file_name.len()
            + p.filter.len()
            + p.initial_dir.len()
            + p.def_ext.len()
            + p.font_name.len()
            + p.help_file.len();
        let mut wr = PropWriter::with_capacity(cap);
        p.save(&mut wr);
        wr.to_hglobal(None)
    })
    .unwrap_or(ptr::null_mut())
}

#[cfg(windows)]
unsafe extern "system" fn lang_cnv_common_dlg(
    all_data: *mut Byte,
    all_data_size: *mut i32,
    fn_cnv: Option<PfnCnv>,
    param: isize,
) -> Handle {
    if all_data_size.is_null() || fn_cnv.is_none() {
        return ptr::null_mut();
    }
    let mut p = CommonDlgProps::default();
    if !p.load(all_data, *all_data_size) {
        return ptr::null_mut();
    }
    apply_lang_cnv_string(&mut p.caption, fn_cnv, param);
    apply_lang_cnv_string(&mut p.file_name, fn_cnv, param);
    apply_lang_cnv_string(&mut p.filter, fn_cnv, param);
    apply_lang_cnv_string(&mut p.initial_dir, fn_cnv, param);
    apply_lang_cnv_string(&mut p.def_ext, fn_cnv, param);
    apply_lang_cnv_string(&mut p.font_name, fn_cnv, param);
    apply_lang_cnv_string(&mut p.help_file, fn_cnv, param);
    let cap = 128
        + p.caption.len()
        + p.file_name.len()
        + p.filter.len()
        + p.initial_dir.len()
        + p.def_ext.len()
        + p.font_name.len()
        + p.help_file.len();
    let mut wr = PropWriter::with_capacity(cap);
    p.save(&mut wr);
    wr.to_hglobal(Some(&mut *all_data_size))
}

// 6. Member Method Helper (`[233] 通用对话框.打开` / `open`)

#[cfg(windows)]
unsafe fn with_common_dlg_state<R>(
    unit: UnitRef,
    f: impl FnOnce(&mut CommonDlgState) -> R,
) -> Option<R> {
    let hunit = ui_host::resolve_unit_handle(unit.form_id, unit.unit_id, true);
    if hunit != 0 {
        return ui_host::with_unit_state::<CommonDlgState, R>(hunit, COMMON_DLG_KIND_TAG, f);
    }
    #[cfg(target_pointer_width = "64")]
    let raw_hwnd = ((unit.form_id as usize) | ((unit.unit_id as usize) << 32)) as Handle;
    #[cfg(target_pointer_width = "32")]
    let raw_hwnd = (unit.form_id as usize) as Handle;
    if !raw_hwnd.is_null() && w32::IsWindow(raw_hwnd) != 0 {
        let h2 = ui_host::find_hunit_by_hwnd(raw_hwnd);
        if h2 != 0 {
            return ui_host::with_unit_state::<CommonDlgState, R>(h2, COMMON_DLG_KIND_TAG, f);
        }
    }
    None
}

pub(crate) fn common_dlg_open(unit: UnitRef) -> bool {
    #[cfg(windows)]
    unsafe {
        let snapshot = with_common_dlg_state(unit, |st| {
            (st.resolve_owner_hwnd(), st.props.clone())
        });
        let Some((owner, mut local_props)) = snapshot else {
            return false;
        };
        let ok = run_common_dlg_modal(owner, &mut local_props);
        if ok {
            let _ = with_common_dlg_state(unit, |st| {
                st.props.file_name = local_props.file_name;
                st.props.font_color = local_props.font_color;
                st.props.font_bold = local_props.font_bold;
                st.props.font_italic = local_props.font_italic;
                st.props.strike_out = local_props.strike_out;
                st.props.underline = local_props.underline;
                st.props.font_name = local_props.font_name;
                st.props.font_size = local_props.font_size;
            });
        }
        ok
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
        false
    }
}

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = CommonDlg,
    |id| {
        #[cfg(windows)]
        {
            match id {
                InterfaceId::CREATE_UNIT => {
                    Some(transmute::<PfnCreateUnit, PfnInterface>(create_common_dlg))
                }
                InterfaceId::NOTIFY_PROPERTY_CHANGED => {
                    Some(transmute::<PfnNotifyPropertyChanged, PfnInterface>(
                        notify_property_changed_common_dlg,
                    ))
                }
                InterfaceId::GET_PROPERTY_DATA => {
                    Some(transmute::<PfnGetPropertyData, PfnInterface>(
                        get_property_data_common_dlg,
                    ))
                }
                InterfaceId::GET_ALL_PROPERTY_DATA => {
                    Some(transmute::<PfnGetAllPropertyData, PfnInterface>(
                        get_all_property_data_common_dlg,
                    ))
                }
                InterfaceId::LANG_CNV => {
                    Some(transmute::<PfnLangCnv, PfnInterface>(lang_cnv_common_dlg))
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
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::FUNCTION_PROVIDER.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 1027,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 30,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
