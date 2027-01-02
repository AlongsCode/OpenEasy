use core::ffi::c_void;
use core::mem::{size_of, zeroed};
use core::ptr;
use std::sync::{Mutex, OnceLock};

use edk::abi::Handle;

use crate::runtime::ui_common::{
    self, w32, ScopedHBrush, ScopedHFont, ScopedHPen, CLR_DEFAULT, CLR_INVALID,
};

use super::cp_w32;

// Pure-Win32 `_EL_ColourPopup` 32-Color Palette Window

const K_POPUP_COLORS: [u32; 32] = [
    0x000000, 0x800000, 0x008000, 0x808000, 0x000080, 0x800080, 0x008080, 0xC0C0C0,
    0x808080, 0xFF0000, 0x00FF00, 0xFFFF00, 0x0000FF, 0xFF00FF, 0x00FFFF, 0xFFFFFF,
    0xFF8080, 0xE03058, 0x00E080, 0x80E000, 0x0060C0, 0xFFA8FF, 0x00D8D8, 0xECECEC,
    0xFF0090, 0xFF8800, 0x80A080, 0xC06000, 0x0080FF, 0x8050FF, 0xC080FF, 0x606060,
];

const K_POPUP_COLUMNS: i32 = 7;
const K_POPUP_COUNT: i32 = 32;
const K_POPUP_ROWS: i32 = (K_POPUP_COUNT + K_POPUP_COLUMNS - 1) / K_POPUP_COLUMNS;
const K_IDX_TRANS: i32 = -3;
const K_IDX_CUSTOM: i32 = -2;

fn custom_colors_store() -> &'static Mutex<[u32; 16]> {
    static STORE: OnceLock<Mutex<[u32; 16]>> = OnceLock::new();
    STORE.get_or_init(|| Mutex::new([0u32; 16]))
}

pub(super) struct ColorPopupWindow {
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

    pub(super) unsafe fn open(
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
            cp_w32::GetTextExtentPoint32W(
                hdc,
                w_trans.as_ptr(),
                (w_trans.len() - 1) as i32,
                &mut s1,
            );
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
