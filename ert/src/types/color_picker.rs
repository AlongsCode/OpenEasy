//! 数据类型 27「颜色选择器」 (ColorPicker) — Pure-Win32 `BS_OWNERDRAW` Button + `_EL_ColourPopup`

use core::ffi::{c_char, c_void};
use core::mem::{size_of, transmute, zeroed};
use core::ptr;
#[cfg(windows)]
use std::sync::{Mutex, OnceLock};

use edk::abi::*;

#[cfg(windows)]
use crate::runtime::ui_common::{
    self, create_window_utf8, fire_unit_event_full, mark_reflected_handled, reflect_msg, w32,
    PropReader, PropWriter, ScopedHBrush, ScopedHFont, ScopedHPen, CLR_DEFAULT, CLR_INVALID,
};
#[cfg(windows)]
use crate::runtime::ui_host;

static PROPERTIES: [UnitProperty; 10] = edk::edk_host_public_props![
    edk::edk_unit_prop!("颜色", "color", PropertyKind::COLOR_TRANS, PropertyState::OS_WINDOWS, "颜色数值为红绿蓝颜色值或“#透明”常量值"),
    edk::edk_unit_prop!("允许透明", "AllowTransparent", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "指定是否允许透明色"),
];

static EVENTS: [EventInfo2; 1] = [
    edk::edk_event2!("颜色被改变", ""),
];

/// Component kind tag for `颜色选择器` (type_id = 27).
#[cfg(windows)]
pub(crate) const COLOR_PICKER_KIND_TAG: u32 = 0x4B00_001B;

// 1. Private Win32 FFI & Dynamic `comdlg32.dll!ChooseColorW` Loader

#[cfg(windows)]
#[allow(dead_code, non_camel_case_types, non_snake_case)]
mod cp_w32 {
    use super::w32;
    use core::ffi::c_void;
    use core::mem::transmute;
    use std::sync::OnceLock;

    pub const BS_OWNERDRAW: u32 = 0x0000_000B;

    pub const ODS_SELECTED: u32 = 0x0001;
    pub const ODS_DISABLED: u32 = 0x0004;
    pub const ODS_FOCUS: u32 = 0x0010;

    pub const DFC_SCROLL: u32 = 3;
    pub const DFCS_SCROLLDOWN: u32 = 0x0001;
    pub const DFCS_INACTIVE: u32 = 0x0100;
    pub const DFCS_PUSHED: u32 = 0x0200;

    pub const SM_CXVSCROLL: i32 = 2;
    pub const SM_CYHSCROLL: i32 = 3;
    pub const SM_CXEDGE: i32 = 45;
    pub const SM_CYEDGE: i32 = 46;

    pub const CS_SAVEBITS: u32 = 0x0800;

    pub const WM_ACTIVATEAPP: u32 = 0x001C;
    pub const WM_NCCREATE: u32 = 0x0081;
    pub const WM_CAPTURECHANGED: u32 = 0x0215;

    pub const VK_SPACE: usize = 0x20;

    pub const COLOR_BTNSHADOW: i32 = 16;
    pub const COLOR_BTNHIGHLIGHT: i32 = 20;
    pub const COLOR_3DLIGHT: i32 = 22;

    pub const WHITE_BRUSH: i32 = 0;
    pub const PS_SOLID: i32 = 0;

    pub const SPI_GETNONCLIENTMETRICS: u32 = 0x0029;

    pub const CC_RGBINIT: u32 = 0x0000_0001;
    pub const CC_ANYCOLOR: u32 = 0x0000_0100;

    pub const K_MSG_COLOR_SEL_CHANGE: u32 = 0x83E9;
    pub const K_MSG_COLOR_DROP_DOWN: u32 = 0x83EA;
    pub const K_MSG_COLOR_CLOSE_UP: u32 = 0x83EB;
    pub const K_MSG_COLOR_SEL_END_OK: u32 = 0x83EC;
    pub const K_MSG_COLOR_SEL_END_CANCEL: u32 = 0x83ED;

    #[repr(C)]
    #[derive(Copy, Clone)]
    pub struct CREATESTRUCTW {
        pub lpCreateParams: *mut c_void,
        pub hInstance: w32::HINSTANCE,
        pub hMenu: w32::HMENU,
        pub hwndParent: w32::HWND,
        pub cy: i32,
        pub cx: i32,
        pub y: i32,
        pub x: i32,
        pub style: i32,
        pub lpszName: *const u16,
        pub lpszClass: *const u16,
        pub dwExStyle: w32::DWORD,
    }

    #[repr(C)]
    #[derive(Copy, Clone)]
    pub struct NONCLIENTMETRICSW {
        pub cbSize: w32::UINT,
        pub iBorderWidth: i32,
        pub iScrollWidth: i32,
        pub iScrollHeight: i32,
        pub iCaptionWidth: i32,
        pub iCaptionHeight: i32,
        pub lfCaptionFont: w32::LOGFONTW,
        pub iSmCaptionWidth: i32,
        pub iSmCaptionHeight: i32,
        pub lfSmCaptionFont: w32::LOGFONTW,
        pub iMenuWidth: i32,
        pub iMenuHeight: i32,
        pub lfMenuFont: w32::LOGFONTW,
        pub lfStatusFont: w32::LOGFONTW,
        pub lfMessageFont: w32::LOGFONTW,
        pub iPaddedBorderWidth: i32,
    }

    /// Exact `<commdlg.h>` `CHOOSECOLORW` layout (`pshpack1` on x86, natural alignment on x64).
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

    #[link(name = "user32")]
    extern "system" {
        pub fn DrawFrameControl(
            hdc: w32::HDC,
            lprc: *mut w32::RECT,
            u_type: w32::UINT,
            u_state: w32::UINT,
        ) -> w32::BOOL;
        pub fn DrawFocusRect(hdc: w32::HDC, lprc: *const w32::RECT) -> w32::BOOL;
        pub fn InflateRect(lprc: *mut w32::RECT, dx: i32, dy: i32) -> w32::BOOL;
        pub fn OffsetRect(lprc: *mut w32::RECT, dx: i32, dy: i32) -> w32::BOOL;
        pub fn PtInRect(lprc: *const w32::RECT, pt: w32::POINT) -> w32::BOOL;
        pub fn SetCapture(hwnd: w32::HWND) -> w32::HWND;
        pub fn ReleaseCapture() -> w32::BOOL;
        pub fn GetMessagePos() -> w32::DWORD;
        pub fn GetDlgCtrlID(hwnd: w32::HWND) -> i32;
        pub fn SystemParametersInfoW(
            ui_action: w32::UINT,
            ui_param: w32::UINT,
            pv_param: *mut c_void,
            f_win_ini: w32::UINT,
        ) -> w32::BOOL;
    }

    #[link(name = "gdi32")]
    extern "system" {
        pub fn Rectangle(
            hdc: w32::HDC,
            left: i32,
            top: i32,
            right: i32,
            bottom: i32,
        ) -> w32::BOOL;
        pub fn GetTextExtentPoint32W(
            hdc: w32::HDC,
            lp_string: *const u16,
            c: i32,
            psizl: *mut w32::SIZE,
        ) -> w32::BOOL;
    }

    type ChooseColorWFn = unsafe extern "system" fn(*mut CHOOSECOLORW) -> w32::BOOL;

    fn resolve_choose_color_w() -> Option<ChooseColorWFn> {
        static FN_PTR: OnceLock<Option<ChooseColorWFn>> = OnceLock::new();
        *FN_PTR.get_or_init(|| unsafe {
            let dll = edk::ui::to_wide_nul("comdlg32.dll");
            let mut hmod = w32::GetModuleHandleW(dll.as_ptr());
            if hmod.is_null() {
                hmod = w32::LoadLibraryW(dll.as_ptr());
            }
            if hmod.is_null() {
                return None;
            }
            let p = w32::GetProcAddress(hmod, b"ChooseColorW\0".as_ptr());
            if p.is_null() {
                None
            } else {
                Some(transmute::<*mut c_void, ChooseColorWFn>(p))
            }
        })
    }

    pub fn has_choose_color_w() -> bool {
        resolve_choose_color_w().is_some()
    }

    /// Dynamically calls `comdlg32.dll!ChooseColorW` without any static `comdlg32` import.
    pub unsafe fn choose_color_w(cc: *mut CHOOSECOLORW) -> bool {
        match resolve_choose_color_w() {
            Some(f) => f(cc) != 0,
            None => false,
        }
    }
}

// 2. Exact `CPIColorPicker` v1 Binary Wire Layout

#[cfg(windows)]
#[derive(Clone, Debug, Default, PartialEq, Eq)]
struct ColorPickerProps {
    color: u32,
    allow_transparent: i32,
}

#[cfg(windows)]
impl ColorPickerProps {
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
        if version > 1 {
            self.reset();
            return false;
        }
        if let Some(c) = rd.read_u32() {
            self.color = c;
        }
        if let Some(a) = rd.read_i32() {
            self.allow_transparent = a;
        }
        if !rd.is_ok() {
            self.reset();
            return false;
        }
        true
    }

    fn save(&self, wr: &mut PropWriter) {
        wr.write_u32(1);
        wr.write_u32(self.color);
        wr.write_i32(self.allow_transparent);
    }
}

// 3. Pure-Win32 `_EL_ColourPopup` 32-Color Palette Window

#[cfg(windows)]
const K_POPUP_COLORS: [u32; 32] = [
    0x000000, 0x800000, 0x008000, 0x808000, 0x000080, 0x800080, 0x008080, 0xC0C0C0,
    0x808080, 0xFF0000, 0x00FF00, 0xFFFF00, 0x0000FF, 0xFF00FF, 0x00FFFF, 0xFFFFFF,
    0xFF8080, 0xE03058, 0x00E080, 0x80E000, 0x0060C0, 0xFFA8FF, 0x00D8D8, 0xECECEC,
    0xFF0090, 0xFF8800, 0x80A080, 0xC06000, 0x0080FF, 0x8050FF, 0xC080FF, 0x606060,
];

#[cfg(windows)]
const K_POPUP_COLUMNS: i32 = 7;
#[cfg(windows)]
const K_POPUP_COUNT: i32 = 32;
#[cfg(windows)]
const K_POPUP_ROWS: i32 = (K_POPUP_COUNT + K_POPUP_COLUMNS - 1) / K_POPUP_COLUMNS;
#[cfg(windows)]
const K_IDX_TRANS: i32 = -3;
#[cfg(windows)]
const K_IDX_CUSTOM: i32 = -2;

#[cfg(windows)]
fn custom_colors_store() -> &'static Mutex<[u32; 16]> {
    static STORE: OnceLock<Mutex<[u32; 16]>> = OnceLock::new();
    STORE.get_or_init(|| Mutex::new([0u32; 16]))
}

#[cfg(windows)]
struct ColorPopupWindow {
    hwnd: Handle,
    owner: Handle,
    initial_color: u32,
    current_color: u32,
    has_trans: bool,
    ending: bool,
    margin: i32,
    cell_size: i32,
    hover_idx: i32,
    chosen_idx: i32,
    trans_rect: w32::RECT,
    custom_rect: w32::RECT,
    window_rect: w32::RECT,
    font: ScopedHFont,
}

#[cfg(windows)]
impl ColorPopupWindow {
    fn ensure_class() -> bool {
        static REG: OnceLock<bool> = OnceLock::new();
        *REG.get_or_init(|| unsafe {
            let cls = edk::ui::to_wide_nul("_EL_ColourPopup");
            let wc = w32::WNDCLASSEXW {
                cb_size: size_of::<w32::WNDCLASSEXW>() as u32,
                style: w32::CS_HREDRAW | w32::CS_VREDRAW | w32::CS_DBLCLKS | cp_w32::CS_SAVEBITS,
                lpfn_wnd_proc: Some(Self::wnd_proc),
                cb_cls_extra: 0,
                cb_wnd_extra: 0,
                h_instance: ui_common::current_hmodule(),
                h_icon: ptr::null_mut(),
                h_cursor: w32::LoadCursorW(
                    ptr::null_mut(),
                    edk::ui::win32::IDC_ARROW_ID as *const u16,
                ),
                hbr_background: ((w32::COLOR_BTNFACE + 1) as usize) as Handle,
                lpsz_menu_name: ptr::null(),
                lpsz_class_name: cls.as_ptr(),
                h_icon_sm: ptr::null_mut(),
            };
            let atom = w32::RegisterClassExW(&wc);
            atom != 0 || w32::GetLastError() == edk::ui::win32::ERROR_CLASS_ALREADY_EXISTS
        })
    }

    unsafe fn open(
        pos: w32::POINT,
        initial: u32,
        owner: Handle,
        allow_transparent: bool,
    ) -> bool {
        if !Self::ensure_class() {
            return false;
        }
        let margin = 2.max(w32::GetSystemMetrics(cp_w32::SM_CXEDGE));
        let cell_size = 18.max(2 * margin + 7);

        let mut font = ScopedHFont::default();
        let mut ncm: cp_w32::NONCLIENTMETRICSW = zeroed();
        ncm.cbSize = size_of::<cp_w32::NONCLIENTMETRICSW>() as u32;
        if cp_w32::SystemParametersInfoW(
            cp_w32::SPI_GETNONCLIENTMETRICS,
            ncm.cbSize,
            (&mut ncm as *mut cp_w32::NONCLIENTMETRICSW) as *mut c_void,
            0,
        ) != 0
        {
            font.reset(w32::CreateFontIndirectW(&ncm.lfMessageFont));
        }

        let popup = Box::new(Self {
            hwnd: ptr::null_mut(),
            owner,
            initial_color: initial,
            current_color: initial,
            has_trans: allow_transparent,
            ending: false,
            margin,
            cell_size,
            hover_idx: -1,
            chosen_idx: -1,
            trans_rect: w32::RECT::default(),
            custom_rect: w32::RECT::default(),
            window_rect: w32::RECT::default(),
            font,
        });
        let mut create_ctx = Some(popup);

        let wcls = edk::ui::to_wide_nul("_EL_ColourPopup");
        let wempty = edk::ui::to_wide_nul("");
        let wnd = w32::CreateWindowExW(
            w32::WS_EX_TOPMOST | w32::WS_EX_TOOLWINDOW,
            wcls.as_ptr(),
            wempty.as_ptr(),
            w32::WS_POPUP | w32::WS_VISIBLE,
            pos.x,
            pos.y,
            100,
            100,
            owner,
            ptr::null_mut(),
            ui_common::current_hmodule(),
            (&mut create_ctx as *mut Option<Box<ColorPopupWindow>>) as *mut c_void,
        );
        if wnd.is_null() {
            // If WM_NCCREATE never ran, create_ctx still owns the Box and drops it here;
            // if WM_NCCREATE ran before failure, WM_NCDESTROY already freed it.
            return false;
        }
        let raw = w32::get_window_long_ptr(wnd, w32::GWLP_USERDATA) as *mut ColorPopupWindow;
        if raw.is_null() {
            w32::DestroyWindow(wnd);
            return false;
        }
        let self_ref = &mut *raw;
        self_ref.layout_window(pos);
        self_ref.find_initial_cell(initial);
        cp_w32::SetCapture(wnd);
        true
    }

    fn find_initial_cell(&mut self, clr: u32) {
        if clr == CLR_INVALID {
            self.chosen_idx = -1;
            return;
        }
        if clr == CLR_DEFAULT && self.has_trans {
            self.chosen_idx = K_IDX_TRANS;
            return;
        }
        for (i, &c) in K_POPUP_COLORS.iter().enumerate() {
            if c == clr {
                self.chosen_idx = i as i32;
                return;
            }
        }
        self.chosen_idx = K_IDX_CUSTOM;
    }

    unsafe fn layout_window(&mut self, origin: w32::POINT) {
        let mut label_w = 0i32;
        let mut label_h = 20i32;
        let hdc = w32::GetDC(self.hwnd);
        if !hdc.is_null() {
            let hf = if self.font.is_valid() {
                self.font.get()
            } else {
                w32::GetStockObject(w32::DEFAULT_GUI_FONT)
            };
            let old = w32::SelectObject(hdc, hf);
            let w_trans = edk::ui::to_wide_nul("透明");
            let w_custom = edk::ui::to_wide_nul("其它颜色...");
            let mut s1 = w32::SIZE::default();
            let mut s2 = w32::SIZE::default();
            cp_w32::GetTextExtentPoint32W(hdc, w_trans.as_ptr(), (w_trans.len() - 1) as i32, &mut s1);
            cp_w32::GetTextExtentPoint32W(
                hdc,
                w_custom.as_ptr(),
                (w_custom.len() - 1) as i32,
                &mut s2,
            );
            if !old.is_null() {
                w32::SelectObject(hdc, old);
            }
            w32::ReleaseDC(self.hwnd, hdc);
            label_w = s1.cx.max(s2.cx) + 4 * self.margin;
            label_h = s1.cy.max(s2.cy) + 4 * self.margin + 2;
        }

        let width = (K_POPUP_COLUMNS * self.cell_size + 2 * self.margin).max(label_w);
        let mut top_y = self.margin;
        if self.has_trans {
            self.trans_rect = w32::RECT {
                left: self.margin,
                top: top_y,
                right: width - self.margin,
                bottom: top_y + label_h,
            };
            top_y = self.trans_rect.bottom + self.margin;
        } else {
            self.trans_rect = w32::RECT::default();
        }

        let grid_bottom = top_y + K_POPUP_ROWS * self.cell_size + self.margin;
        self.custom_rect = w32::RECT {
            left: self.margin,
            top: grid_bottom,
            right: width - self.margin,
            bottom: grid_bottom + label_h,
        };
        let height = self.custom_rect.bottom + self.margin;

        let mut rc = w32::RECT {
            left: origin.x,
            top: origin.y,
            right: origin.x + width,
            bottom: origin.y + height,
        };
        let sw = w32::GetSystemMetrics(w32::SM_CXSCREEN);
        let sh = w32::GetSystemMetrics(w32::SM_CYSCREEN);
        if rc.right > sw {
            cp_w32::OffsetRect(&mut rc, sw - rc.right, 0);
        }
        if rc.left < 0 {
            cp_w32::OffsetRect(&mut rc, -rc.left, 0);
        }
        if rc.bottom > sh {
            cp_w32::OffsetRect(&mut rc, 0, sh - rc.bottom);
        }
        if rc.top < 0 {
            cp_w32::OffsetRect(&mut rc, 0, -rc.top);
        }
        self.window_rect = rc;
        w32::MoveWindow(
            self.hwnd,
            rc.left,
            rc.top,
            rc.right - rc.left,
            rc.bottom - rc.top,
            1,
        );
    }

    fn get_cell_rect(&self, idx: i32) -> Option<w32::RECT> {
        if idx == K_IDX_TRANS {
            return if self.has_trans {
                Some(self.trans_rect)
            } else {
                None
            };
        }
        if idx == K_IDX_CUSTOM {
            return Some(self.custom_rect);
        }
        if !(0..K_POPUP_COUNT).contains(&idx) {
            return None;
        }
        let row = idx / K_POPUP_COLUMNS;
        let col = idx % K_POPUP_COLUMNS;
        let x = self.margin + col * self.cell_size;
        let y = (if self.has_trans {
            self.trans_rect.bottom + self.margin
        } else {
            self.margin
        }) + row * self.cell_size;
        Some(w32::RECT {
            left: x,
            top: y,
            right: x + self.cell_size,
            bottom: y + self.cell_size,
        })
    }

    unsafe fn hit_test(&self, pt: w32::POINT) -> i32 {
        if self.has_trans && cp_w32::PtInRect(&self.trans_rect, pt) != 0 {
            return K_IDX_TRANS;
        }
        if cp_w32::PtInRect(&self.custom_rect, pt) != 0 {
            return K_IDX_CUSTOM;
        }
        let gx = pt.x - self.margin;
        let gy = pt.y
            - if self.has_trans {
                self.trans_rect.bottom + self.margin
            } else {
                self.margin
            };
        if gx >= 0 && gy >= 0 {
            let col = gx / self.cell_size;
            let row = gy / self.cell_size;
            if (0..K_POPUP_COLUMNS).contains(&col) && (0..K_POPUP_ROWS).contains(&row) {
                let idx = row * K_POPUP_COLUMNS + col;
                if idx < K_POPUP_COUNT {
                    return idx;
                }
            }
        }
        -1
    }

    unsafe fn draw_cell(&self, hdc: Handle, idx: i32) {
        let Some(mut rc) = self.get_cell_rect(idx) else {
            return;
        };
        let active = idx == self.hover_idx;
        let chosen = idx == self.chosen_idx;

        if idx < 0 {
            let bg = w32::GetSysColorBrush(if active {
                cp_w32::COLOR_3DLIGHT
            } else {
                w32::COLOR_BTNFACE
            });
            w32::FillRect(hdc, &rc, bg);
            if active || chosen {
                w32::DrawEdge(
                    hdc,
                    &mut rc,
                    if active {
                        w32::EDGE_RAISED
                    } else {
                        w32::EDGE_SUNKEN
                    },
                    w32::BF_RECT,
                );
            }
            let label = edk::ui::to_wide_nul(if idx == K_IDX_TRANS {
                "透明"
            } else {
                "其它颜色..."
            });
            let hf = if self.font.is_valid() {
                self.font.get()
            } else {
                w32::GetStockObject(w32::DEFAULT_GUI_FONT)
            };
            let old_font = w32::SelectObject(hdc, hf);
            let old_bk = w32::SetBkMode(hdc, w32::TRANSPARENT);
            let old_fg = w32::SetTextColor(hdc, w32::GetSysColor(w32::COLOR_BTNTEXT));
            w32::DrawTextW(
                hdc,
                label.as_ptr(),
                -1,
                &mut rc,
                w32::DT_SINGLELINE | w32::DT_CENTER | w32::DT_VCENTER,
            );
            w32::SetTextColor(hdc, old_fg);
            w32::SetBkMode(hdc, old_bk);
            if !old_font.is_null() {
                w32::SelectObject(hdc, old_font);
            }
        } else {
            let bg = w32::GetSysColorBrush(if chosen && !active {
                cp_w32::COLOR_BTNHIGHLIGHT
            } else {
                w32::COLOR_BTNFACE
            });
            w32::FillRect(hdc, &rc, bg);
            if active {
                w32::DrawEdge(hdc, &mut rc, w32::BDR_RAISEDINNER, w32::BF_RECT);
            } else if chosen {
                w32::DrawEdge(hdc, &mut rc, w32::BDR_SUNKENOUTER, w32::BF_RECT);
            }

            cp_w32::InflateRect(&mut rc, -(self.margin + 1), -(self.margin + 1));
            let fill = ScopedHBrush::new(w32::CreateSolidBrush(K_POPUP_COLORS[idx as usize]));
            let border = ScopedHPen::new(w32::CreatePen(
                cp_w32::PS_SOLID,
                1,
                w32::GetSysColor(cp_w32::COLOR_BTNSHADOW),
            ));
            let old_b = w32::SelectObject(hdc, fill.get());
            let old_p = w32::SelectObject(hdc, border.get());
            cp_w32::Rectangle(hdc, rc.left, rc.top, rc.right, rc.bottom);
            if !old_p.is_null() {
                w32::SelectObject(hdc, old_p);
            }
            if !old_b.is_null() {
                w32::SelectObject(hdc, old_b);
            }
        }
    }

    unsafe fn change_selection(&mut self, idx: i32) {
        if idx == self.hover_idx {
            return;
        }
        let prev = self.hover_idx;
        self.hover_idx = idx;
        let hdc = w32::GetDC(self.hwnd);
        if !hdc.is_null() {
            if prev != -1 {
                self.draw_cell(hdc, prev);
            }
            if self.hover_idx != -1 {
                self.draw_cell(hdc, self.hover_idx);
            }
            w32::ReleaseDC(self.hwnd, hdc);
        }
        if idx == K_IDX_TRANS {
            self.current_color = CLR_DEFAULT;
        } else if (0..K_POPUP_COUNT).contains(&idx) {
            self.current_color = K_POPUP_COLORS[idx as usize];
        }
        if !self.owner.is_null() && w32::IsWindow(self.owner) != 0 {
            w32::SendMessageW(
                self.owner,
                cp_w32::K_MSG_COLOR_SEL_CHANGE,
                self.current_color as usize,
                0,
            );
        }
    }

    unsafe fn end_selection(&mut self, mut msg: u32) {
        if self.ending {
            return;
        }
        self.ending = true;
        let self_hwnd = self.hwnd;
        cp_w32::ReleaseCapture();

        if msg != cp_w32::K_MSG_COLOR_SEL_END_CANCEL && self.hover_idx == K_IDX_CUSTOM {
            let mut cust_buf = *custom_colors_store()
                .lock()
                .unwrap_or_else(|e| e.into_inner());
            let mut cc: cp_w32::CHOOSECOLORW = zeroed();
            cc.lStructSize = size_of::<cp_w32::CHOOSECOLORW>() as u32;
            cc.hwndOwner = if !self.owner.is_null() {
                self.owner
            } else {
                self_hwnd
            };
            cc.rgbResult = if self.initial_color == CLR_DEFAULT {
                0
            } else {
                self.initial_color & 0x00FF_FFFF
            };
            cc.lpCustColors = cust_buf.as_mut_ptr();
            cc.Flags = cp_w32::CC_RGBINIT | cp_w32::CC_ANYCOLOR;
            w32::ShowWindow(self_hwnd, w32::SW_HIDE);
            if cp_w32::choose_color_w(&mut cc) {
                self.current_color = cc.rgbResult;
                *custom_colors_store()
                    .lock()
                    .unwrap_or_else(|e| e.into_inner()) = cust_buf;
            } else {
                msg = cp_w32::K_MSG_COLOR_SEL_END_CANCEL;
            }
        }
        if msg == cp_w32::K_MSG_COLOR_SEL_END_CANCEL {
            self.current_color = self.initial_color;
        }
        if !self.owner.is_null() && w32::IsWindow(self.owner) != 0 {
            w32::SendMessageW(self.owner, msg, self.current_color as usize, 0);
        }
        if !self_hwnd.is_null() && w32::IsWindow(self_hwnd) != 0 {
            w32::DestroyWindow(self_hwnd);
        }
    }

    unsafe extern "system" fn wnd_proc(
        hwnd: w32::HWND,
        msg: w32::UINT,
        wparam: w32::WPARAM,
        lparam: w32::LPARAM,
    ) -> w32::LRESULT {
        if msg == cp_w32::WM_NCCREATE {
            let cs = &*(lparam as *const cp_w32::CREATESTRUCTW);
            let ctx = cs.lpCreateParams as *mut Option<Box<ColorPopupWindow>>;
            if !ctx.is_null() {
                if let Some(mut b) = (*ctx).take() {
                    b.hwnd = hwnd;
                    let raw = Box::into_raw(b);
                    w32::set_window_long_ptr(hwnd, w32::GWLP_USERDATA, raw as isize);
                }
            }
            return w32::DefWindowProcW(hwnd, msg, wparam, lparam);
        }

        let raw = w32::get_window_long_ptr(hwnd, w32::GWLP_USERDATA) as *mut ColorPopupWindow;
        if raw.is_null() {
            return w32::DefWindowProcW(hwnd, msg, wparam, lparam);
        }
        let this = &mut *raw;

        match msg {
            w32::WM_PAINT => {
                let mut ps: w32::PAINTSTRUCT = zeroed();
                let hdc = w32::BeginPaint(hwnd, &mut ps);
                if !hdc.is_null() {
                    if this.has_trans {
                        this.draw_cell(hdc, K_IDX_TRANS);
                    }
                    this.draw_cell(hdc, K_IDX_CUSTOM);
                    for i in 0..K_POPUP_COUNT {
                        this.draw_cell(hdc, i);
                    }
                    let mut rc = w32::RECT::default();
                    w32::GetClientRect(hwnd, &mut rc);
                    w32::DrawEdge(hdc, &mut rc, w32::EDGE_RAISED, w32::BF_RECT);
                    w32::EndPaint(hwnd, &ps);
                }
                0
            }
            w32::WM_MOUSEMOVE => {
                let pt = w32::POINT {
                    x: ((lparam as u16) as i16) as i32,
                    y: ((((lparam as usize) >> 16) as u16) as i16) as i32,
                };
                let idx = this.hit_test(pt);
                if idx != -1 {
                    this.change_selection(idx);
                }
                0
            }
            w32::WM_LBUTTONUP => {
                let mpos = cp_w32::GetMessagePos();
                let spt = w32::POINT {
                    x: ((mpos & 0xFFFF) as u16 as i16) as i32,
                    y: (((mpos >> 16) & 0xFFFF) as u16 as i16) as i32,
                };
                let inside = cp_w32::PtInRect(&this.window_rect, spt) != 0;
                this.end_selection(if inside && this.hover_idx != -1 {
                    cp_w32::K_MSG_COLOR_SEL_END_OK
                } else {
                    cp_w32::K_MSG_COLOR_SEL_END_CANCEL
                });
                0
            }
            w32::WM_KEYDOWN => {
                if wparam == w32::VK_ESCAPE {
                    this.end_selection(cp_w32::K_MSG_COLOR_SEL_END_CANCEL);
                    return 0;
                }
                if wparam == w32::VK_RETURN || wparam == cp_w32::VK_SPACE {
                    this.end_selection(if this.hover_idx != -1 {
                        cp_w32::K_MSG_COLOR_SEL_END_OK
                    } else {
                        cp_w32::K_MSG_COLOR_SEL_END_CANCEL
                    });
                    return 0;
                }
                let mut next = this.hover_idx;
                if wparam == w32::VK_RIGHT {
                    next = if next < 0 {
                        0
                    } else if next + 1 < K_POPUP_COUNT {
                        next + 1
                    } else {
                        K_IDX_CUSTOM
                    };
                } else if wparam == w32::VK_LEFT {
                    next = if next <= 0 {
                        if this.has_trans {
                            K_IDX_TRANS
                        } else {
                            K_POPUP_COUNT - 1
                        }
                    } else {
                        next - 1
                    };
                } else if wparam == w32::VK_DOWN {
                    next = if next < 0 {
                        0
                    } else if next + K_POPUP_COLUMNS < K_POPUP_COUNT {
                        next + K_POPUP_COLUMNS
                    } else {
                        K_IDX_CUSTOM
                    };
                } else if wparam == w32::VK_UP {
                    next = if next < 0 {
                        K_POPUP_COUNT - 1
                    } else if next - K_POPUP_COLUMNS >= 0 {
                        next - K_POPUP_COLUMNS
                    } else if this.has_trans {
                        K_IDX_TRANS
                    } else {
                        K_IDX_CUSTOM
                    };
                }
                if next != this.hover_idx {
                    this.change_selection(next);
                }
                0
            }
            cp_w32::WM_ACTIVATEAPP => {
                if wparam == 0 {
                    this.end_selection(cp_w32::K_MSG_COLOR_SEL_END_CANCEL);
                }
                0
            }
            cp_w32::WM_CAPTURECHANGED => {
                if (lparam as Handle) != hwnd && !this.ending {
                    this.end_selection(cp_w32::K_MSG_COLOR_SEL_END_CANCEL);
                }
                0
            }
            w32::WM_NCDESTROY => {
                w32::set_window_long_ptr(hwnd, w32::GWLP_USERDATA, 0);
                drop(Box::from_raw(raw));
                0
            }
            _ => w32::DefWindowProcW(hwnd, msg, wparam, lparam),
        }
    }
}

// 4. `ColorPickerState`, Owner-Draw Painting & Subclass Handler

#[cfg(windows)]
struct ColorPickerState {
    hwnd: Handle,
    form_id: u32,
    unit_id: u32,
    in_design_mode: bool,
    props: ColorPickerProps,
    display_color: u32,
    popup_active: bool,
}

#[cfg(windows)]
impl ColorPickerState {
    unsafe fn set_display_color(&mut self, clr: u32) {
        self.display_color = clr;
        if !self.hwnd.is_null() && w32::IsWindow(self.hwnd) != 0 {
            w32::RedrawWindow(
                self.hwnd,
                ptr::null(),
                ptr::null_mut(),
                w32::RDW_INVALIDATE | w32::RDW_ERASE | w32::RDW_UPDATENOW,
            );
        }
    }

    unsafe fn paint_button(&self, hdc: Handle, item_rect: w32::RECT, state: u32) {
        if hdc.is_null() {
            return;
        }
        let mut bounds = item_rect;
        let disabled = (state & cp_w32::ODS_DISABLED) != 0;
        let pressed = (state & cp_w32::ODS_SELECTED) != 0 || self.popup_active;
        let edge_x = w32::GetSystemMetrics(cp_w32::SM_CXEDGE);
        let edge_y = w32::GetSystemMetrics(cp_w32::SM_CYEDGE);
        let arrow_w = w32::GetSystemMetrics(cp_w32::SM_CYHSCROLL)
            .max(5 * edge_x)
            .max(w32::GetSystemMetrics(cp_w32::SM_CXVSCROLL).max(5 * edge_y));

        w32::FillRect(hdc, &bounds, w32::GetStockObject(cp_w32::WHITE_BRUSH));

        let mut arrow = w32::RECT {
            left: bounds.right - edge_x - arrow_w,
            top: bounds.top + edge_y,
            right: bounds.right - edge_x,
            bottom: bounds.bottom - edge_y,
        };
        let mut dfc_flags = cp_w32::DFCS_SCROLLDOWN;
        if pressed {
            dfc_flags |= cp_w32::DFCS_PUSHED;
        }
        if disabled {
            dfc_flags |= cp_w32::DFCS_INACTIVE;
        }
        cp_w32::DrawFrameControl(hdc, &mut arrow, cp_w32::DFC_SCROLL, dfc_flags);
        w32::DrawEdge(hdc, &mut bounds, w32::EDGE_SUNKEN, w32::BF_RECT);

        cp_w32::InflateRect(&mut bounds, -(edge_x + 2), -(edge_y + 1));
        bounds.right -= arrow_w;
        if bounds.right > bounds.left && bounds.bottom > bounds.top {
            let fill = if disabled {
                w32::GetSysColor(w32::COLOR_BTNFACE)
            } else if self.display_color == CLR_DEFAULT {
                0x00FF_FFFF
            } else {
                self.display_color & 0x00FF_FFFF
            };
            let brush = ScopedHBrush::new(w32::CreateSolidBrush(fill));
            let old_b = w32::SelectObject(hdc, brush.get());
            w32::SetBkMode(hdc, w32::TRANSPARENT);
            cp_w32::Rectangle(hdc, bounds.left, bounds.top, bounds.right, bounds.bottom);
            if !old_b.is_null() {
                w32::SelectObject(hdc, old_b);
            }

            if self.display_color == CLR_DEFAULT && self.props.allow_transparent != 0 {
                let old_f = w32::SelectObject(hdc, w32::GetStockObject(w32::DEFAULT_GUI_FONT));
                w32::SetTextColor(
                    hdc,
                    if disabled {
                        w32::GetSysColor(cp_w32::COLOR_BTNSHADOW)
                    } else {
                        0
                    },
                );
                let w_trans = edk::ui::to_wide_nul("透明");
                w32::DrawTextW(
                    hdc,
                    w_trans.as_ptr(),
                    -1,
                    &mut bounds,
                    w32::DT_SINGLELINE | w32::DT_VCENTER | w32::DT_CENTER,
                );
                if !old_f.is_null() {
                    w32::SelectObject(hdc, old_f);
                }
            }
            if (state & cp_w32::ODS_FOCUS) != 0 {
                cp_w32::InflateRect(&mut bounds, -1, -1);
                cp_w32::DrawFocusRect(hdc, &bounds);
            }
        }
    }
}

#[cfg(windows)]
unsafe fn color_picker_msg_handler(
    state_raw: *mut c_void,
    hwnd: Handle,
    msg: u32,
    wparam: usize,
    lparam: isize,
) -> Option<isize> {
    if state_raw.is_null() {
        return None;
    }

    // Reflected WM_DRAWITEM from parent
    if msg == reflect_msg(w32::WM_DRAWITEM) {
        if lparam == 0 {
            return None;
        }
        let dis = &*(lparam as *const w32::DRAWITEMSTRUCT);
        if dis.hdc.is_null() {
            return None;
        }
        mark_reflected_handled(hwnd, msg);
        let st = &*(state_raw as *const ColorPickerState);
        st.paint_button(dis.hdc, dis.rc_item, dis.item_state);
        return Some(1);
    }

    match msg {
        w32::WM_LBUTTONUP => {
            let (in_design, form_id, unit_id) = {
                let st = &*(state_raw as *const ColorPickerState);
                (st.in_design_mode, st.form_id, st.unit_id)
            };
            // Dispatch common event -2 (鼠标左键被放开) with veto support before opening popup.
            if !in_design && form_id != 0 {
                let x = ((lparam as u16) as i16) as i32;
                let y = ((((lparam as usize) >> 16) as u16) as i16) as i32;
                let (handled, has_ret, ret) = fire_unit_event_full(
                    form_id,
                    unit_id,
                    -2,
                    &[x, y, ui_common::current_key_modifiers()],
                );
                if w32::IsWindow(hwnd) == 0 || (handled && has_ret && ret == 0) {
                    return Some(0);
                }
            }
            if !in_design {
                let (should_open, display_color, allow_trans) = {
                    let st = &mut *(state_raw as *mut ColorPickerState);
                    if !st.popup_active {
                        st.popup_active = true;
                        (true, st.display_color, st.props.allow_transparent != 0)
                    } else {
                        (false, 0, false)
                    }
                };
                if should_open {
                    let mut rc = w32::RECT::default();
                    w32::GetWindowRect(hwnd, &mut rc);
                    w32::InvalidateRect(hwnd, ptr::null(), 0);
                    if !ColorPopupWindow::open(
                        w32::POINT {
                            x: rc.left,
                            y: rc.bottom,
                        },
                        display_color,
                        hwnd,
                        allow_trans,
                    ) {
                        if w32::IsWindow(hwnd) != 0 && ui_host::find_hunit_by_hwnd(hwnd) != 0 {
                            let st = &mut *(state_raw as *mut ColorPickerState);
                            st.popup_active = false;
                            w32::InvalidateRect(hwnd, ptr::null(), 0);
                        }
                    } else {
                        let parent = w32::GetParent(hwnd);
                        if !parent.is_null() {
                            w32::SendMessageW(
                                parent,
                                cp_w32::K_MSG_COLOR_DROP_DOWN,
                                display_color as usize,
                                cp_w32::GetDlgCtrlID(hwnd) as isize,
                            );
                        }
                    }
                }
            }
            Some(w32::DefSubclassProc(hwnd, msg, wparam, lparam))
        }

        cp_w32::K_MSG_COLOR_SEL_END_OK => {
            let selected = wparam as u32;
            let (in_design, form_id, unit_id) = {
                let st = &mut *(state_raw as *mut ColorPickerState);
                st.popup_active = false;
                st.set_display_color(selected);
                if !st.in_design_mode {
                    st.props.color = selected;
                }
                (st.in_design_mode, st.form_id, st.unit_id)
            };
            if !in_design {
                let _ = fire_unit_event_full(form_id, unit_id, 0, &[]); // 颜色被改变
            }
            if w32::IsWindow(hwnd) != 0 {
                let parent = w32::GetParent(hwnd);
                if !parent.is_null() {
                    let ctrl_id = cp_w32::GetDlgCtrlID(hwnd) as isize;
                    w32::SendMessageW(parent, cp_w32::K_MSG_COLOR_CLOSE_UP, selected as usize, ctrl_id);
                    w32::SendMessageW(
                        parent,
                        cp_w32::K_MSG_COLOR_SEL_END_OK,
                        selected as usize,
                        ctrl_id,
                    );
                }
            }
            Some(1)
        }

        cp_w32::K_MSG_COLOR_SEL_END_CANCEL => {
            let clr = wparam as u32;
            {
                let st = &mut *(state_raw as *mut ColorPickerState);
                st.popup_active = false;
                st.set_display_color(clr);
            }
            let parent = w32::GetParent(hwnd);
            if !parent.is_null() {
                let ctrl_id = cp_w32::GetDlgCtrlID(hwnd) as isize;
                w32::SendMessageW(parent, cp_w32::K_MSG_COLOR_CLOSE_UP, clr as usize, ctrl_id);
                w32::SendMessageW(
                    parent,
                    cp_w32::K_MSG_COLOR_SEL_END_CANCEL,
                    clr as usize,
                    ctrl_id,
                );
            }
            Some(1)
        }

        cp_w32::K_MSG_COLOR_SEL_CHANGE => Some(1),

        w32::WM_PRINTCLIENT => {
            if wparam != 0 {
                let mut rc = w32::RECT::default();
                w32::GetClientRect(hwnd, &mut rc);
                let state = if w32::IsWindowEnabled(hwnd) != 0 {
                    0
                } else {
                    cp_w32::ODS_DISABLED
                };
                let st = &*(state_raw as *const ColorPickerState);
                st.paint_button(wparam as Handle, rc, state);
            }
            Some(0)
        }

        0x806F | 0x8076 => Some(0),
        _ => None,
    }
}

#[cfg(windows)]
unsafe fn color_picker_on_nc_destroy(state_raw: *mut c_void, _hwnd: Handle) {
    if !state_raw.is_null() {
        let st = &mut *(state_raw as *mut ColorPickerState);
        st.hwnd = ptr::null_mut();
    }
}

// 5. `ITF_*` Component Callbacks

#[cfg(windows)]
#[allow(clippy::too_many_arguments)]
unsafe extern "system" fn create_color_picker(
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
    let mut props = ColorPickerProps::default();
    if !props.load(all_data, all_data_size) {
        return 0;
    }
    if props.allow_transparent == 0 && props.color == CLR_DEFAULT {
        props.color = 0;
    }
    let display_color = props.color;
    let in_design = bl_in_design_mode != 0;

    let style = dw_style | w32::WS_CHILD | w32::WS_CLIPSIBLINGS | cp_w32::BS_OWNERDRAW;
    let hwnd = create_window_utf8(
        0,
        "Button",
        "",
        style,
        x,
        y,
        cx,
        cy,
        h_parent_raw,
        (u_id as usize) as Handle,
    );
    if hwnd.is_null() {
        return 0;
    }

    let state = Box::new(ColorPickerState {
        hwnd,
        form_id: win_form_id,
        unit_id,
        in_design_mode: in_design,
        props,
        display_color,
        popup_active: false,
    });

    let hunit = ui_host::register_native_unit(
        hwnd,
        h_parent_raw,
        win_form_id,
        unit_id,
        in_design,
        COLOR_PICKER_KIND_TAG,
        state,
        Some(color_picker_msg_handler),
        None,
        Some(color_picker_on_nc_destroy),
    );
    if hunit == 0 {
        w32::DestroyWindow(hwnd);
        return 0;
    }
    hunit
}

#[cfg(windows)]
unsafe extern "system" fn notify_property_changed_color_picker(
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
    ui_host::with_unit_state::<ColorPickerState, Bool>(h_unit, COLOR_PICKER_KIND_TAG, |st| {
        if index == 0 {
            st.props.color = val.color;
            let effective = if st.props.allow_transparent == 0 && val.color == CLR_DEFAULT {
                0
            } else {
                val.color
            };
            st.set_display_color(effective);
        } else if index == 1 {
            st.props.allow_transparent = if val.bool_val != 0 { 1 } else { 0 };
            if !st.hwnd.is_null() && w32::IsWindow(st.hwnd) != 0 {
                w32::InvalidateRect(st.hwnd, ptr::null(), 1);
            }
        }
        0
    })
    .unwrap_or(0)
}

#[cfg(windows)]
unsafe extern "system" fn get_property_data_color_picker(
    h_unit: HUnit,
    index: i32,
    out: *mut UnitPropertyValue,
) -> Bool {
    if out.is_null() {
        return 0;
    }
    let out_ref = &mut *out;
    ui_host::with_unit_state::<ColorPickerState, Bool>(h_unit, COLOR_PICKER_KIND_TAG, |st| {
        match index {
            0 => out_ref.color = st.props.color,
            1 => out_ref.bool_val = if st.props.allow_transparent != 0 { 1 } else { 0 },
            _ => return 0,
        }
        1
    })
    .unwrap_or(0)
}

#[cfg(windows)]
unsafe extern "system" fn get_all_property_data_color_picker(h_unit: HUnit) -> Handle {
    ui_host::with_unit_state::<ColorPickerState, Handle>(h_unit, COLOR_PICKER_KIND_TAG, |st| {
        let mut wr = PropWriter::with_capacity(16);
        st.props.save(&mut wr);
        wr.to_hglobal(None)
    })
    .unwrap_or(ptr::null_mut())
}

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = ColorPicker,
    |id| {
        #[cfg(windows)]
        {
            match id {
                InterfaceId::CREATE_UNIT => {
                    Some(transmute::<PfnCreateUnit, PfnInterface>(create_color_picker))
                }
                InterfaceId::NOTIFY_PROPERTY_CHANGED => {
                    Some(transmute::<PfnNotifyPropertyChanged, PfnInterface>(
                        notify_property_changed_color_picker,
                    ))
                }
                InterfaceId::GET_PROPERTY_DATA => {
                    Some(transmute::<PfnGetPropertyData, PfnInterface>(
                        get_property_data_color_picker,
                    ))
                }
                InterfaceId::GET_ALL_PROPERTY_DATA => {
                    Some(transmute::<PfnGetAllPropertyData, PfnInterface>(
                        get_all_property_data_color_picker,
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

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(27);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("颜色选择器"),
    eg_name: edk::cstr!("ColorPicker"),
    explain: core::ptr::null(),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 1025,
    event_count: 1,
    event_begin: EVENTS.as_ptr(),
    property_count: 10,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
