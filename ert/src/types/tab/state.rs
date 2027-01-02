use core::ffi::c_void;
use core::mem::zeroed;
use core::ptr;

use edk::abi::{Handle, NotifySys};

use crate::runtime::ui_common::{
    create_font_from_bytes, fire_unit_event_full, handle_container_reflect, mark_reflected_handled,
    reflect_msg, resolve_back_color, w32, ScopedHFont,
};
use crate::runtime::ui_host;

use super::props::TabProps;
use super::tab_w32;

// Win32 残留滚动按钮清理

/// 延时清理消息：comctl32 在自身的 WM_SIZE 里才创建/显示滚动按钮，因此清理必须
/// 排在其后执行（PostMessage 回到消息队列，等默认过程返回后才处理）。
const K_MSG_PRUNE_TAB_UPDOWN: u32 = 0x8000 + 220; // WM_APP + 220

/// Win32 的 `SysTabControl32` 在表头溢出且控件尺寸被反复改变时，会重复创建
/// `msctls_updown32`（表头左右滚动按钮）子窗口而不销毁旧的，表现为设计期把
/// 窗体拉宽再缩窄后，表头右侧出现两组调节按钮。这里只保留一个（优先保留仍
/// 位于当前控件区域内、且可见的那个，即系统正在使用的那一个），其余全部隐藏。
struct TabUpdownPrune {
    parent: Handle,
    tab: w32::RECT,
    // (窗口, 左边屏幕坐标, 是否可见, 是否完全位于选择夹区域内)
    items: Vec<(Handle, i32, bool, bool)>,
}

unsafe extern "system" fn tab_updown_prune_cb(hwnd: w32::HWND, lparam: w32::LPARAM) -> w32::BOOL {
    let ctx = &mut *(lparam as *mut TabUpdownPrune);
    if w32::GetParent(hwnd) != ctx.parent as w32::HWND {
        return 1;
    }
    let mut buf = [0u16; 64];
    let n = w32::GetClassNameW(hwnd, buf.as_mut_ptr(), buf.len() as i32);
    if n <= 0 {
        return 1;
    }
    let cls = buf[..n as usize]
        .iter()
        .map(|c| *c as u8)
        .eq(b"msctls_updown32".iter().copied());
    if !cls {
        return 1;
    }
    let mut rc: w32::RECT = zeroed();
    if w32::GetWindowRect(hwnd, &mut rc) == 0 {
        return 1;
    }
    // 残留按钮会停留在控件变窄之前的旧位置（已被裁掉），据此区分「系统正在用的」和「残留的」。
    let t = &ctx.tab;
    let inside = rc.left >= t.left - 2
        && rc.top >= t.top - 2
        && rc.right <= t.right + 2
        && rc.bottom <= t.bottom + 2;
    let visible = w32::IsWindowVisible(hwnd) != 0 && rc.left > -10000;
    ctx.items
        .push((hwnd as *mut c_void as Handle, rc.left, visible, inside));
    1
}

unsafe fn prune_extra_tab_updowns(hwnd: Handle) {
    if hwnd.is_null() || w32::IsWindow(hwnd) == 0 {
        return;
    }
    let mut tab_rect: w32::RECT = zeroed();
    if w32::GetWindowRect(hwnd as w32::HWND, &mut tab_rect) == 0 {
        return;
    }
    let mut ctx = TabUpdownPrune {
        parent: hwnd,
        tab: tab_rect,
        items: Vec::new(),
    };
    w32::EnumChildWindows(
        hwnd as w32::HWND,
        tab_updown_prune_cb,
        &mut ctx as *mut TabUpdownPrune as w32::LPARAM,
    );
    if ctx.items.len() <= 1 {
        return;
    }
    // 选择优先级：① 可见且在当前控件区域内 ② 在当前控件区域内 ③ 全部。
    // 同一优先级内取最右侧那个（表头滚动按钮固定在表头右端）。
    let mut keep: Option<usize> = None;
    for pass in 0..3 {
        let need_visible = pass == 0;
        let need_inside = pass < 2;
        keep = None;
        for (i, (_, left, visible, inside)) in ctx.items.iter().enumerate() {
            if need_visible && !*visible {
                continue;
            }
            if need_inside && !*inside {
                continue;
            }
            keep = Some(match keep {
                Some(k) if ctx.items[k].1 >= *left => k,
                _ => i,
            });
        }
        if keep.is_some() {
            break;
        }
    }
    let keep = keep.unwrap_or(0);
    for (i, (h, _, _, _)) in ctx.items.iter().enumerate() {
        if i != keep && w32::IsWindowVisible(*h as w32::HWND) != 0 {
            w32::ShowWindow(*h as w32::HWND, w32::SW_HIDE);
        }
    }
}

// `TabState`, Painting, & Child-Tab Visibility Switching

pub(super) struct TabState {
    pub(super) hwnd: Handle,
    pub(super) form_id: u32,
    pub(super) unit_id: u32,
    pub(super) in_design_mode: bool,
    pub(super) design_host: Handle,
    pub(super) props: TabProps,
    pub(super) font_handle: ScopedHFont,
    pub(super) caption_archive_cache: Vec<u8>,
}

impl TabState {
    pub(super) fn new(
        props: TabProps,
        form_id: u32,
        unit_id: u32,
        design_host: Handle,
        in_design_mode: bool,
    ) -> Self {
        Self {
            hwnd: ptr::null_mut(),
            form_id,
            unit_id,
            in_design_mode,
            design_host: if in_design_mode {
                design_host
            } else {
                ptr::null_mut()
            },
            props,
            font_handle: ScopedHFont::default(),
            caption_archive_cache: Vec::new(),
        }
    }

    #[inline]
    pub(super) fn is_native_tab(&self) -> bool {
        self.in_design_mode || self.props.hidden == 0
    }

    pub(super) unsafe fn apply_font(&mut self) {
        if self.hwnd.is_null() || w32::IsWindow(self.hwnd) == 0 {
            return;
        }
        w32::SendMessageW(
            self.hwnd,
            w32::WM_SETFONT,
            w32::GetStockObject(w32::DEFAULT_GUI_FONT) as usize,
            0,
        );
        self.font_handle
            .reset(create_font_from_bytes(&self.props.font));
        if self.font_handle.is_valid() {
            w32::SendMessageW(
                self.hwnd,
                w32::WM_SETFONT,
                self.font_handle.get() as usize,
                0,
            );
        }
        w32::InvalidateRect(self.hwnd, ptr::null(), 1);
    }

    pub(super) unsafe fn rebuild_native_tab_items(&mut self) {
        if !self.is_native_tab() || self.hwnd.is_null() || w32::IsWindow(self.hwnd) == 0 {
            return;
        }
        w32::SendMessageW(self.hwnd, tab_w32::TCM_DELETEALLITEMS, 0, 0);
        for (i, cap) in self.props.captions.iter().enumerate() {
            let mut wcap = edk::ui::to_wide_nul(cap);
            let item = tab_w32::TCITEMW {
                mask: tab_w32::TCIF_TEXT,
                pszText: wcap.as_mut_ptr(),
                ..Default::default()
            };
            w32::SendMessageW(
                self.hwnd,
                tab_w32::TCM_INSERTITEMW,
                i,
                (&item as *const tab_w32::TCITEMW) as isize,
            );
        }
        let cnt = w32::SendMessageW(self.hwnd, tab_w32::TCM_GETITEMCOUNT, 0, 0) as i32;
        if cnt > 0 {
            let sel = self.props.current.clamp(0, cnt - 1);
            self.props.current = sel;
            w32::SendMessageW(self.hwnd, tab_w32::TCM_SETCURSEL, sel as usize, 0);
        } else {
            self.props.current = 0;
        }
        w32::InvalidateRect(self.hwnd, ptr::null(), 1);
    }

    pub(super) unsafe fn get_cur_tab(&self) -> i32 {
        if !self.in_design_mode && self.props.hidden == 1 {
            return self.props.current;
        }
        if self.hwnd.is_null() || w32::IsWindow(self.hwnd) == 0 {
            return self.props.current;
        }
        w32::SendMessageW(self.hwnd, tab_w32::TCM_GETCURSEL, 0, 0) as i32
    }

    pub(super) unsafe fn pick_tab(&mut self, index: i32) {
        let last = (self.props.captions.len() as i32) - 1;
        self.props.current = index.clamp(0, last.max(0));
        if self.is_native_tab() && !self.hwnd.is_null() && w32::IsWindow(self.hwnd) != 0 {
            w32::SendMessageW(
                self.hwnd,
                tab_w32::TCM_SETCURSEL,
                self.props.current as usize,
                0,
            );
            w32::InvalidateRect(self.hwnd, ptr::null(), 1);
        }
    }

    pub(super) fn notify_tab_visible_params(&self) -> (Handle, Handle, bool, u32, u32) {
        (
            self.hwnd,
            self.design_host,
            self.in_design_mode,
            self.form_id,
            self.unit_id,
        )
    }
}

pub(super) unsafe fn chk_cur_child_tab_detached(
    hwnd: Handle,
    design_host: Handle,
    in_design_mode: bool,
    form_id: u32,
    unit_id: u32,
) {
    if in_design_mode {
        if !design_host.is_null() && w32::IsWindow(design_host) != 0 {
            w32::SendMessageW(
                design_host,
                tab_w32::WM_DESIGNER_CHK_TAB_VISIBLE,
                hwnd as usize,
                0,
            );
        }
    } else if form_id != 0 && unit_id != 0 {
        let _ = edk::host::notify(
            NotifySys::NRS_CHK_TAB_VISIBLE,
            form_id as usize,
            unit_id as usize,
        );
    }
}

unsafe fn fill_tab_background(hwnd: Handle, hdc: Handle, bg_color: u32) {
    if hdc.is_null() || hwnd.is_null() {
        return;
    }
    let mut clip = w32::RECT::default();
    let mut bounds = w32::RECT::default();
    let mut area = w32::RECT::default();
    w32::GetClipBox(hdc, &mut clip);
    w32::GetClientRect(hwnd, &mut bounds);
    if tab_w32::IntersectRect(&mut area, &clip, &bounds) != 0 {
        let hbr = w32::CreateSolidBrush(resolve_back_color(bg_color));
        if !hbr.is_null() {
            w32::FillRect(hdc, &area, hbr);
            w32::DeleteObject(hbr);
        }
    }
}

// Subclass Message Handler (Container Reflection + Reflected WM_NOTIFY)

pub(super) unsafe fn tab_msg_handler(
    state_raw: *mut c_void,
    hwnd: Handle,
    msg: u32,
    wparam: usize,
    lparam: isize,
) -> Option<isize> {
    // 0. Win32 残留滚动按钮清理（放在反射之前，避免被反射路径提前 return 掉）。
    if msg == w32::WM_SIZE || msg == K_MSG_PRUNE_TAB_UPDOWN {
        prune_extra_tab_updowns(hwnd);
        if msg == w32::WM_SIZE {
            w32::PostMessageW(hwnd as w32::HWND, K_MSG_PRUNE_TAB_UPDOWN, 0, 0);
        }
    }

    // 1. Container reflection for child controls hosted inside Tab.
    if let Some(lr) = handle_container_reflect(hwnd, msg, wparam, lparam) {
        return Some(lr);
    }

    if state_raw.is_null() {
        return None;
    }

    // 2. Reflected WM_NOTIFY from parent (NM_CLICK, TCN_SELCHANGING, TCN_SELCHANGE).
    if msg == reflect_msg(w32::WM_NOTIFY) {
        if lparam == 0 {
            return None;
        }
        let code = (*(lparam as *const w32::NMHDR)).code;
        let (in_design, form_id, unit_id, design_host) = {
            let st = &*(state_raw as *const TabState);
            (st.in_design_mode, st.form_id, st.unit_id, st.design_host)
        };
        match code {
            tab_w32::NM_CLICK => {
                mark_reflected_handled(hwnd, msg);
                if !in_design {
                    let _ = fire_unit_event_full(form_id, unit_id, 0, &[]); // 被单击
                }
                return Some(0);
            }
            tab_w32::TCN_SELCHANGING => {
                mark_reflected_handled(hwnd, msg);
                if !in_design {
                    let (handled, has_ret, ret) = fire_unit_event_full(form_id, unit_id, 1, &[]); // 将改变子夹
                    return Some(if handled && has_ret && ret == 0 { 1 } else { 0 });
                }
                return Some(0);
            }
            tab_w32::TCN_SELCHANGE => {
                mark_reflected_handled(hwnd, msg);
                if !in_design {
                    let _ = fire_unit_event_full(form_id, unit_id, 2, &[]); // 子夹被改变
                }
                if w32::IsWindow(hwnd) != 0 && ui_host::find_hunit_by_hwnd(hwnd) != 0 {
                    let sel = w32::SendMessageW(hwnd, tab_w32::TCM_GETCURSEL, 0, 0) as i32;
                    if sel >= 0 {
                        let st = &mut *(state_raw as *mut TabState);
                        st.props.current = sel;
                    }
                    chk_cur_child_tab_detached(hwnd, design_host, in_design, form_id, unit_id);
                }
                return Some(0);
            }
            _ => return None,
        }
    }

    // 3. Hidden-mode background painting & designer init messages.
    match msg {
        K_MSG_PRUNE_TAB_UPDOWN => Some(0),
        w32::WM_PAINT => {
            prune_extra_tab_updowns(hwnd);
            let (should_fill, bg) = {
                let st = &*(state_raw as *const TabState);
                (
                    !st.in_design_mode && st.props.hidden == 1 && st.props.fill_background != 0,
                    st.props.background,
                )
            };
            if should_fill {
                let mut ps: w32::PAINTSTRUCT = zeroed();
                let hdc = w32::BeginPaint(hwnd, &mut ps);
                if !hdc.is_null() {
                    fill_tab_background(hwnd, hdc, bg);
                }
                w32::EndPaint(hwnd, &ps);
                return Some(0);
            }
            None
        }
        w32::WM_PRINTCLIENT => {
            let (should_fill, bg) = {
                let st = &*(state_raw as *const TabState);
                (
                    !st.in_design_mode && st.props.hidden == 1 && st.props.fill_background != 0,
                    st.props.background,
                )
            };
            if wparam != 0 {
                let hdc = wparam as Handle;
                if should_fill {
                    let saved = w32::SaveDC(hdc);
                    fill_tab_background(hwnd, hdc, bg);
                    if saved != 0 {
                        w32::RestoreDC(hdc, saved);
                    }
                    return Some(0);
                }
                // ComCtl32 v6 SysTabControl32 selects its own HFONT during WM_PRINTCLIENT
                // and never restores the caller's font, clobbering child GroupBox captions
                // during DrawThemeParentBackground.
                let saved = w32::SaveDC(hdc);
                let lr = w32::DefSubclassProc(hwnd, msg, wparam, lparam);
                if saved != 0 {
                    w32::RestoreDC(hdc, saved);
                }
                return Some(lr);
            }
            None
        }
        tab_w32::TCM_GETCURSEL => {
            let st = &*(state_raw as *const TabState);
            if !st.is_native_tab() {
                return Some(st.props.current as isize);
            }
            None
        }
        tab_w32::TCM_SETCURSEL => {
            let is_native = (*(state_raw as *const TabState)).is_native_tab();
            if !is_native {
                let st = &mut *(state_raw as *mut TabState);
                let prev = st.props.current;
                let count = st.props.captions.len() as i32;
                let idx = wparam as i32;
                if idx >= 0 && idx < count {
                    st.props.current = idx;
                    return Some(prev as isize);
                }
                return Some(-1);
            }
            None
        }
        tab_w32::TCM_GETITEMCOUNT => {
            let st = &*(state_raw as *const TabState);
            if !st.is_native_tab() {
                return Some(st.props.captions.len() as isize);
            }
            None
        }
        0x8076 => {
            let (h, dh, design, fid, uid) = {
                let st = &*(state_raw as *const TabState);
                st.notify_tab_visible_params()
            };
            chk_cur_child_tab_detached(h, dh, design, fid, uid);
            Some(0)
        }
        0x806F => Some(0),
        _ => None,
    }
}

pub(super) unsafe fn tab_on_nc_destroy(state_raw: *mut c_void, _hwnd: Handle) {
    if !state_raw.is_null() {
        let st = &mut *(state_raw as *mut TabState);
        st.hwnd = ptr::null_mut();
    }
}
