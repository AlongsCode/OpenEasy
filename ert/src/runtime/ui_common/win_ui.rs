//! RAII GDI/Icon guards, Pure-Win32 window/style/font/color helpers,
//! and hidden `_EL_HideOwner` owner window management.

use core::ffi::c_void;
use core::mem::size_of;
use core::ptr;
use std::collections::HashSet;
use std::sync::{Mutex, OnceLock};

use edk::abi::Handle;

use super::archive::decode_utf8_or_gbk;
use super::{w32, CLR_DEFAULT};

macro_rules! define_scoped_gdi {
    ($name:ident, $free_fn:path) => {
        pub struct $name(pub Handle);
        unsafe impl Send for $name {}
        impl Default for $name {
            fn default() -> Self {
                Self(ptr::null_mut())
            }
        }
        impl $name {
            #[inline]
            pub const fn new(h: Handle) -> Self {
                Self(h)
            }
            #[inline]
            pub fn get(&self) -> Handle {
                self.0
            }
            #[inline]
            pub fn is_valid(&self) -> bool {
                !self.0.is_null()
            }
            #[inline]
            pub fn reset(&mut self, next: Handle) {
                if !self.0.is_null() {
                    unsafe {
                        let _ = $free_fn(self.0);
                    }
                }
                self.0 = next;
            }
            #[inline]
            pub fn release(&mut self) -> Handle {
                let h = self.0;
                self.0 = ptr::null_mut();
                h
            }
        }
        impl Drop for $name {
            fn drop(&mut self) {
                self.reset(ptr::null_mut());
            }
        }
    };
}

define_scoped_gdi!(ScopedHBitmap, w32::DeleteObject);
define_scoped_gdi!(ScopedHFont, w32::DeleteObject);
define_scoped_gdi!(ScopedHBrush, w32::DeleteObject);
define_scoped_gdi!(ScopedHPen, w32::DeleteObject);
define_scoped_gdi!(ScopedHRgn, w32::DeleteObject);
define_scoped_gdi!(ScopedHIcon, w32::DestroyIcon);
define_scoped_gdi!(ScopedHDC, w32::DeleteDC);

pub fn current_hmodule() -> Handle {
    unsafe { edk::ui::win32::current_module_from_addr(current_hmodule as *const c_void) }
}

pub fn ensure_common_controls() {
    let icex = w32::INITCOMMONCONTROLSEX {
        dw_size: size_of::<w32::INITCOMMONCONTROLSEX>() as u32,
        dw_icc: w32::ICC_WIN95_CLASSES
            | w32::ICC_STANDARD_CLASSES
            | w32::ICC_UPDOWN_CLASS
            | w32::ICC_DATE_CLASSES
            | w32::ICC_TAB_CLASSES
            | w32::ICC_PROGRESS_CLASS
            | w32::ICC_BAR_CLASSES
            | w32::ICC_LISTVIEW_CLASSES
            | w32::ICC_TREEVIEW_CLASSES,
    };
    unsafe {
        let _ = w32::InitCommonControlsEx(&icex);
    }
}

fn registered_classes() -> &'static Mutex<HashSet<String>> {
    static SET: OnceLock<Mutex<HashSet<String>>> = OnceLock::new();
    SET.get_or_init(|| Mutex::new(HashSet::new()))
}

pub fn ensure_window_class_registered(class_name: &str, style: u32, hbr_bg: Handle) -> bool {
    let mut set = registered_classes().lock().unwrap_or_else(|e| e.into_inner());
    if set.contains(class_name) {
        return true;
    }
    let wname = edk::ui::to_wide_nul(class_name);
    let hinst = current_hmodule();
    let wc = w32::WNDCLASSEXW {
        cb_size: size_of::<w32::WNDCLASSEXW>() as u32,
        style,
        lpfn_wnd_proc: Some(w32::DefWindowProcW),
        cb_cls_extra: 0,
        cb_wnd_extra: 0,
        h_instance: hinst,
        h_icon: ptr::null_mut(),
        h_cursor: unsafe {
            w32::LoadCursorW(ptr::null_mut(), edk::ui::win32::IDC_ARROW_ID as *const u16)
        },
        hbr_background: hbr_bg,
        lpsz_menu_name: ptr::null(),
        lpsz_class_name: wname.as_ptr(),
        h_icon_sm: ptr::null_mut(),
    };
    let atom = unsafe { w32::RegisterClassExW(&wc) };
    let ok = atom != 0
        || unsafe { w32::GetLastError() } == edk::ui::win32::ERROR_CLASS_ALREADY_EXISTS;
    if ok {
        set.insert(class_name.to_owned());
    }
    ok
}

#[allow(clippy::too_many_arguments)]
pub unsafe fn create_window_utf8(
    ex_style: u32,
    class_name: &str,
    title: &str,
    style: u32,
    x: i32,
    y: i32,
    cx: i32,
    cy: i32,
    parent: Handle,
    menu_or_id: Handle,
) -> Handle {
    let wcls = edk::ui::to_wide_nul(class_name);
    let wtitle = edk::ui::to_wide_nul(title);
    w32::CreateWindowExW(
        ex_style,
        wcls.as_ptr(),
        wtitle.as_ptr(),
        style,
        x,
        y,
        cx,
        cy,
        parent,
        menu_or_id,
        current_hmodule(),
        ptr::null_mut(),
    )
}

#[inline]
pub unsafe fn get_window_style(hwnd: Handle) -> u32 {
    if hwnd.is_null() || w32::IsWindow(hwnd) == 0 {
        return 0;
    }
    w32::get_window_long_ptr(hwnd, w32::GWL_STYLE) as u32
}

#[inline]
pub unsafe fn get_window_ex_style(hwnd: Handle) -> u32 {
    if hwnd.is_null() || w32::IsWindow(hwnd) == 0 {
        return 0;
    }
    w32::get_window_long_ptr(hwnd, w32::GWL_EXSTYLE) as u32
}

pub unsafe fn modify_window_style(
    hwnd: Handle,
    gwl_index: i32,
    remove_bits: u32,
    add_bits: u32,
    swp_flags: u32,
) -> bool {
    if hwnd.is_null() || w32::IsWindow(hwnd) == 0 {
        return false;
    }
    let old_style = w32::get_window_long_ptr(hwnd, gwl_index) as u32;
    let new_style = (old_style & !remove_bits) | add_bits;
    if new_style == old_style {
        return false;
    }
    w32::set_window_long_ptr(hwnd, gwl_index, new_style as isize);
    if swp_flags != 0 {
        w32::SetWindowPos(
            hwnd,
            ptr::null_mut(),
            0,
            0,
            0,
            0,
            w32::SWP_NOSIZE
                | w32::SWP_NOMOVE
                | w32::SWP_NOZORDER
                | w32::SWP_NOACTIVATE
                | swp_flags,
        );
    }
    true
}

#[inline]
pub unsafe fn modify_style(hwnd: Handle, remove_bits: u32, add_bits: u32, swp_flags: u32) -> bool {
    modify_window_style(hwnd, w32::GWL_STYLE, remove_bits, add_bits, swp_flags)
}

#[inline]
pub unsafe fn modify_ex_style(
    hwnd: Handle,
    remove_bits: u32,
    add_bits: u32,
    swp_flags: u32,
) -> bool {
    modify_window_style(hwnd, w32::GWL_EXSTYLE, remove_bits, add_bits, swp_flags)
}

/// Applies standard Easy Language control border (`0=无, 1=凹入, 2=凸出, 3=浅凹入, 4=镜框, 5=单线`).
pub unsafe fn apply_control_border(hwnd: Handle, border_type: i32) {
    if hwnd.is_null() || w32::IsWindow(hwnd) == 0 {
        return;
    }
    let (add_style, add_ex) = match border_type {
        1 => (0u32, w32::WS_EX_CLIENTEDGE),
        2 => (0u32, w32::WS_EX_DLGMODALFRAME),
        3 => (0u32, w32::WS_EX_STATICEDGE),
        4 => (0u32, w32::WS_EX_CLIENTEDGE | w32::WS_EX_DLGMODALFRAME),
        5 => (w32::WS_BORDER, 0u32),
        _ => (0u32, 0u32),
    };
    let flags = w32::SWP_FRAMECHANGED | w32::SWP_DRAWFRAME;
    modify_ex_style(
        hwnd,
        w32::WS_EX_STATICEDGE | w32::WS_EX_CLIENTEDGE | w32::WS_EX_DLGMODALFRAME,
        add_ex,
        flags,
    );
    modify_style(hwnd, w32::WS_BORDER, add_style, flags);
}

#[inline]
pub fn resolve_back_color(clr: u32) -> u32 {
    if clr == CLR_DEFAULT {
        unsafe { w32::GetSysColor(w32::COLOR_BTNFACE) }
    } else {
        clr & 0x00FF_FFFF
    }
}

#[inline]
pub fn resolve_color_or_sys(clr: u32, sys_color_index: i32) -> u32 {
    if clr == CLR_DEFAULT {
        unsafe { w32::GetSysColor(sys_color_index) }
    } else {
        clr & 0x00FF_FFFF
    }
}

/// Switch to the stock font before replacing the HFONT selected by the control.
pub(crate) unsafe fn apply_control_font(hwnd: w32::HWND, font: &mut ScopedHFont, bytes: &[u8]) {
    if hwnd.is_null() || w32::IsWindow(hwnd) == 0 {
        return;
    }
    let stock = w32::GetStockObject(w32::DEFAULT_GUI_FONT);
    w32::SendMessageW(hwnd, w32::WM_SETFONT, stock as usize, 0);
    font.reset(create_font_from_bytes(bytes));
    if font.is_valid() {
        w32::SendMessageW(hwnd, w32::WM_SETFONT, font.get() as usize, 1);
    }
}

/// Converts a 60-byte wire `LOGFONTA` property payload into a pure-Win32 `HFONT` (`CreateFontIndirectW`).
pub fn create_font_from_bytes(font_bytes: &[u8]) -> Handle {
    if font_bytes.len() != size_of::<w32::LOGFONTA>() {
        return ptr::null_mut();
    }
    let lfa: w32::LOGFONTA =
        unsafe { ptr::read_unaligned(font_bytes.as_ptr() as *const w32::LOGFONTA) };
    let face_len = lfa.lfFaceName.iter().position(|&b| b == 0).unwrap_or(32);
    if face_len == 0
        && lfa.lfHeight == 0
        && lfa.lfWidth == 0
        && lfa.lfWeight == 0
        && lfa.lfItalic == 0
        && lfa.lfUnderline == 0
        && lfa.lfStrikeOut == 0
    {
        return ptr::null_mut();
    }
    let mut lfw = w32::LOGFONTW {
        lfHeight: lfa.lfHeight,
        lfWidth: lfa.lfWidth,
        lfEscapement: lfa.lfEscapement,
        lfOrientation: lfa.lfOrientation,
        lfWeight: lfa.lfWeight,
        lfItalic: lfa.lfItalic,
        lfUnderline: lfa.lfUnderline,
        lfStrikeOut: lfa.lfStrikeOut,
        lfCharSet: w32::DEFAULT_CHARSET,
        lfOutPrecision: w32::OUT_DEFAULT_PRECIS,
        lfClipPrecision: w32::CLIP_DEFAULT_PRECIS,
        lfQuality: w32::PROOF_QUALITY,
        lfPitchAndFamily: w32::DEFAULT_PITCH,
        lfFaceName: [0u16; 32],
    };
    let face_str = decode_utf8_or_gbk(&lfa.lfFaceName[..face_len]);
    let wface: Vec<u16> = face_str.encode_utf16().collect();
    let copy_n = wface.len().min(31);
    lfw.lfFaceName[..copy_n].copy_from_slice(&wface[..copy_n]);
    lfw.lfFaceName[copy_n] = 0;
    unsafe { w32::CreateFontIndirectW(&lfw) }
}

/// Returns current keyboard modifier bitmask: Ctrl=1, Shift=2, Alt=4.
#[inline]
pub fn current_key_modifiers() -> i32 {
    unsafe {
        let ctrl = if w32::GetKeyState(w32::VK_CONTROL) < 0 { 1 } else { 0 };
        let shift = if w32::GetKeyState(w32::VK_SHIFT) < 0 { 2 } else { 0 };
        let alt = if w32::GetKeyState(w32::VK_MENU) < 0 { 4 } else { 0 };
        ctrl | shift | alt
    }
}

// Hidden `_EL_HideOwner` Owner Window (`ShowInTaskBar == 0`)

fn hide_owner_slot() -> &'static Mutex<usize> {
    static OWNER: OnceLock<Mutex<usize>> = OnceLock::new();
    OWNER.get_or_init(|| Mutex::new(0))
}

pub fn ensure_hide_owner_window() -> Handle {
    let mut guard = hide_owner_slot().lock().unwrap_or_else(|e| e.into_inner());
    let cur = *guard as Handle;
    if !cur.is_null() && unsafe { w32::IsWindow(cur) } != 0 {
        return cur;
    }
    ensure_window_class_registered("_EL_HideOwner", 0, ptr::null_mut());
    let hwnd = unsafe {
        create_window_utf8(
            w32::WS_EX_TOOLWINDOW,
            "_EL_HideOwner",
            "",
            w32::WS_POPUP,
            0,
            0,
            0,
            0,
            ptr::null_mut(),
            ptr::null_mut(),
        )
    };
    *guard = hwnd as usize;
    hwnd
}

pub fn destroy_hide_owner_window() {
    let hwnd = {
        let mut guard = hide_owner_slot().lock().unwrap_or_else(|e| e.into_inner());
        let h = *guard as Handle;
        *guard = 0;
        h
    };
    if !hwnd.is_null() && unsafe { w32::IsWindow(hwnd) } != 0 {
        unsafe { w32::DestroyWindow(hwnd) };
    }
}
