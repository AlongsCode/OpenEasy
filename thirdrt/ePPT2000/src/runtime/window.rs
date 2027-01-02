//! 设计期位图资源、Win32 非可视组件窗口类及属性文本缓冲区。

use core::cell::RefCell;
use core::ffi::{c_char, c_void, CStr};
use core::ptr;
use std::ffi::CString;
use std::sync::Once;

use edk::abi::UnitPropertyValue;
use edk::ui::win32 as win;

use super::UnitState;

const BMP_PPT_APP: &[u8] = include_bytes!("../../res/PPTApp.bmp");
const BMP_PPT_PRE: &[u8] = include_bytes!("../../res/PPTPresentations.bmp");
const BMP_PPT_PLAY: &[u8] = include_bytes!("../../res/PPTPlay.bmp");

#[derive(Copy, Clone, PartialEq, Eq)]
pub enum UnitKind {
    PptApp = 1,
    PptPresentations = 2,
    PptPlay = 3,
}

impl UnitKind {
    fn bmp_bytes(self) -> &'static [u8] {
        match self {
            UnitKind::PptApp => BMP_PPT_APP,
            UnitKind::PptPresentations => BMP_PPT_PRE,
            UnitKind::PptPlay => BMP_PPT_PLAY,
        }
    }
}

#[link(name = "gdi32")]
extern "system" {
    fn SetDIBitsToDevice(
        hdc: win::HDC,
        x_dest: i32,
        y_dest: i32,
        w: u32,
        h: u32,
        x_src: i32,
        y_src: i32,
        start_scan: u32,
        c_lines: u32,
        lpv_bits: *const c_void,
        lpbmi: *const c_void,
        color_use: u32,
    ) -> i32;
}

unsafe fn paint_unit_icon(hwnd: win::HWND, hdc: win::HDC, bmp: &'static [u8]) {
    let mut rc = win::RECT::default();
    win::GetClientRect(hwnd, &mut rc);
    let bg_color: win::COLORREF = 212u32 | (208u32 << 8) | (200u32 << 16);
    let brush = win::CreateSolidBrush(bg_color);
    if !brush.is_null() {
        win::FillRect(hdc, &rc, brush);
        win::DeleteObject(brush.cast());
    }
    if bmp.len() > 54 && bmp[0] == b'B' && bmp[1] == b'M' {
        let pixel_off = u32::from_le_bytes([bmp[10], bmp[11], bmp[12], bmp[13]]) as usize;
        let width = i32::from_le_bytes([bmp[18], bmp[19], bmp[20], bmp[21]]);
        let height = i32::from_le_bytes([bmp[22], bmp[23], bmp[24], bmp[25]]).abs();
        if pixel_off < bmp.len() && width > 0 && height > 0 {
            let x = ((rc.right - rc.left) - width) / 2;
            let y = ((rc.bottom - rc.top) - height) / 2;
            SetDIBitsToDevice(
                hdc,
                x,
                y,
                width as u32,
                height as u32,
                0,
                0,
                0,
                height as u32,
                bmp.as_ptr().add(pixel_off).cast(),
                bmp.as_ptr().add(14).cast(),
                0,
            );
        }
    }
}

pub(super) const UNIT_CLASS_NAME: &str = "_OE_ePPT2000_Unit";
static REGISTER_CLASS_ONCE: Once = Once::new();

pub(super) fn ensure_unit_window_class() {
    REGISTER_CLASS_ONCE.call_once(|| unsafe {
        let cls_w = edk::ui::to_wide_nul(UNIT_CLASS_NAME);
        let hinst = win::current_module_from_addr(unit_wnd_proc as *const c_void);
        let wc = win::WNDCLASSEXW {
            cb_size: core::mem::size_of::<win::WNDCLASSEXW>() as win::UINT,
            style: win::CS_DBLCLKS | win::CS_HREDRAW | win::CS_VREDRAW,
            lpfn_wnd_proc: Some(unit_wnd_proc),
            cb_cls_extra: 0,
            cb_wnd_extra: 0,
            h_instance: hinst,
            h_icon: ptr::null_mut(),
            h_cursor: win::LoadCursorW(ptr::null_mut(), win::IDC_ARROW_ID as *const u16),
            hbr_background: ptr::null_mut(),
            lpsz_menu_name: ptr::null(),
            lpsz_class_name: cls_w.as_ptr(),
            h_icon_sm: ptr::null_mut(),
        };
        let _ = win::RegisterClassExW(&wc);
    });
}

pub(super) unsafe extern "system" fn unit_wnd_proc(
    hwnd: win::HWND,
    msg: win::UINT,
    wparam: win::WPARAM,
    lparam: win::LPARAM,
) -> win::LRESULT {
    match msg {
        win::WM_PAINT => {
            let mut ps = win::PAINTSTRUCT::default();
            let hdc = win::BeginPaint(hwnd, &mut ps);
            let ptr = edk::ui::default_registry().find_unit_by_hwnd(hwnd) as *const UnitState;
            let bmp = if !ptr.is_null() {
                (*ptr).kind().bmp_bytes()
            } else {
                BMP_PPT_APP
            };
            paint_unit_icon(hwnd, hdc, bmp);
            win::EndPaint(hwnd, &ps);
            0
        }
        win::WM_PRINTCLIENT => {
            let hdc = wparam as win::HDC;
            let ptr = edk::ui::default_registry().find_unit_by_hwnd(hwnd) as *const UnitState;
            let bmp = if !ptr.is_null() {
                (*ptr).kind().bmp_bytes()
            } else {
                BMP_PPT_APP
            };
            if !hdc.is_null() {
                paint_unit_icon(hwnd, hdc, bmp);
            }
            0
        }
        win::WM_ERASEBKGND => 1,
        win::WM_NCDESTROY => {
            if let Some(raw) = edk::ui::default_registry().unregister_by_hwnd(hwnd) {
                if !raw.is_null() {
                    let state = Box::from_raw(raw as *mut UnitState);
                    let (form_id, unit_id) = state.ids();
                    drop(state);
                    edk::host::notify_unit_destroyed(form_id, unit_id);
                }
            }
            win::DefWindowProcW(hwnd, msg, wparam, lparam)
        }
        _ => win::DefWindowProcW(hwnd, msg, wparam, lparam),
    }
}

thread_local! {
    static PROP_TEXT_BUF: RefCell<CString> = RefCell::new(CString::new("").unwrap());
}

pub(super) fn store_prop_text(s: &str) -> *mut c_char {
    let clean: Vec<u8> = s.bytes().filter(|&b| b != 0).collect();
    let cs = CString::new(clean).unwrap_or_else(|_| CString::new("").unwrap());
    PROP_TEXT_BUF.with(|buf| {
        *buf.borrow_mut() = cs;
        buf.borrow().as_ptr() as *mut c_char
    })
}

pub(super) unsafe fn read_prop_text(val: *const UnitPropertyValue) -> String {
    if val.is_null() {
        return String::new();
    }
    let p = (*val).text;
    if p.is_null() {
        String::new()
    } else {
        CStr::from_ptr(p).to_string_lossy().into_owned()
    }
}

#[inline]
pub(super) fn tristate_to_ebool(v: i32) -> i32 {
    if v != 0 { 1 } else { 0 }
}
