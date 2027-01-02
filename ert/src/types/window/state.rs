use core::ffi::c_void;
use core::mem::size_of;
use core::ptr;

use edk::abi::Handle;

use crate::runtime::image;
use crate::runtime::ui_common::{
    create_hbitmap_premul, create_hicon_from_bytes, draw_image_mode, ensure_hide_owner_window,
    modify_ex_style, modify_style, resolve_back_color, w32, ScopedHBitmap, ScopedHIcon,
    K_MSG_TRAY_CALLBACK,
};

use super::helpers::apply_window_shape_for_hwnd;
use super::props::WinFormProps;

// WinFormState & Painting / Styling / Shape Methods

pub(super) struct WinFormState {
    pub(super) hwnd: Handle,
    pub(super) form_id: u32,
    pub(super) unit_id: u32,
    pub(super) in_design_mode: bool,
    pub(super) props: WinFormProps,
    pub(super) design_wnd: Handle,
    pub(super) user_parent_wnd: Handle,
    pub(super) has_activated: bool,
    pub(super) has_tray_icon: bool,
    pub(super) icon_big: ScopedHIcon,
    pub(super) icon_small: ScopedHIcon,
    pub(super) tray_icon: ScopedHIcon,
    pub(super) back_pic_bmp: ScopedHBitmap,
    pub(super) back_pic_w: i32,
    pub(super) back_pic_h: i32,
    pub(super) back_pic_has_alpha: bool,
    pub(super) title_cache: Vec<u8>,
    pub(super) help_file_cache: Vec<u8>,
    pub(super) window_class_cache: Vec<u8>,
}

impl WinFormState {
    pub(super) fn new(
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

    pub(super) fn rebuild_back_pic(&mut self) {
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

    pub(super) unsafe fn set_tray_icon(&mut self, icon: Handle, tip_utf8: &str) {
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

    pub(super) unsafe fn apply_show_in_taskbar(&self) {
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

    pub(super) unsafe fn apply_win_box_type(&self) {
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

    pub(super) unsafe fn apply_border(&self) {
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

    pub(super) unsafe fn apply_window_shape(&self) {
        apply_window_shape_for_hwnd(self.hwnd, self.props.shape);
    }

    pub(super) unsafe fn apply_icon(&mut self) {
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

    pub(super) unsafe fn apply_movable(&self) {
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

    pub(super) unsafe fn invalidate_form(&self) {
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

    pub(super) unsafe fn sync_title_from_hwnd(&mut self) {
        if !self.hwnd.is_null() && w32::IsWindow(self.hwnd) != 0 {
            self.props.title = edk::ui::win32::get_window_text_utf8(self.hwnd);
        }
    }
}

pub(super) unsafe fn paint_winform_surface(
    state_raw: *mut c_void,
    hwnd: Handle,
    hdc: Handle,
    dirty: w32::RECT,
) {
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
        // Designer 8x8 dot-grid callback (0x83E8) handled by the host IDE.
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
