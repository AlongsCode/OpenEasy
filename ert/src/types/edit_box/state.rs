use core::ffi::c_void;
use core::ptr;

use edk::abi::Handle;
use edk::ui::win32::ChildReflectionGuard;

use crate::runtime::ui_common::{self, w32, ScopedHBrush, ScopedHFont};
use crate::runtime::value;
use crate::types::data_src::{self, RecordBinding};

use super::props::{convert_text_for_mode, EditBoxProps};

pub(super) const EM_SCROLLCARET: u32 = 0x00B7;
const WM_ENABLE: u32 = 0x000A;
const WM_WINDOWPOSCHANGED: u32 = 0x0047;
const EDIT_SPIN_SUBCLASS_ID: usize = 0x4544_5350; // 'EDSP'

pub(super) struct SendSpinGuard(ChildReflectionGuard);

unsafe impl Send for SendSpinGuard {}

pub(super) struct EditBoxState {
    pub(super) binding: RecordBinding,
    pub(super) hwnd: Handle,
    pub(super) form_id: u32,
    pub(super) unit_id: u32,
    pub(super) in_design_mode: bool,
    pub(super) props: EditBoxProps,
    pub(super) font_handle: ScopedHFont,
    pub(super) back_brush: ScopedHBrush,
    pub(super) spin_hwnd: Handle,
    pub(super) spin_automatic: bool,
    pub(super) spin_reflect: Option<SendSpinGuard>,
    pub(super) text_cache: Vec<u8>,
    pub(super) source_cache: Vec<u8>,
    pub(super) column_cache: Vec<u8>,
    pub(super) selected_cache: Vec<u8>,
    pub(super) pwd_cache: Vec<u8>,
    pub(super) refreshing: bool,
    pub(super) adjusting_z_order: bool,
}

impl EditBoxState {
    pub(super) fn new(
        form_id: u32,
        unit_id: u32,
        in_design_mode: bool,
        props: EditBoxProps,
    ) -> Self {
        Self {
            hwnd: ptr::null_mut(),
            form_id,
            unit_id,
            in_design_mode,
            props,
            font_handle: ScopedHFont::default(),
            back_brush: ScopedHBrush::default(),
            spin_hwnd: ptr::null_mut(),
            spin_automatic: false,
            spin_reflect: None,
            text_cache: Vec::new(),
            binding: RecordBinding::default(),
            source_cache: Vec::new(),
            column_cache: Vec::new(),
            selected_cache: Vec::new(),
            pwd_cache: Vec::new(),
            refreshing: false,
            adjusting_z_order: false,
        }
    }

    pub(super) fn rebuild_back_brush(&mut self) {
        let color = ui_common::resolve_back_color(self.props.values[3]);
        self.back_brush
            .reset(unsafe { w32::CreateSolidBrush(color) });
    }

    pub(super) fn apply_font(&mut self) {
        if self.hwnd.is_null() || unsafe { w32::IsWindow(self.hwnd) } == 0 {
            return;
        }
        unsafe {
            let mut chosen = w32::GetStockObject(w32::DEFAULT_GUI_FONT);
            self.font_handle
                .reset(ui_common::create_font_from_bytes(&self.props.font));
            if self.font_handle.is_valid() {
                chosen = self.font_handle.get();
            }
            let _ = w32::SendMessageW(self.hwnd, w32::WM_SETFONT, chosen as usize, 1);
        }
    }

    pub(super) fn sync_text_from_hwnd(&mut self) {
        if !self.hwnd.is_null() && unsafe { w32::IsWindow(self.hwnd) } != 0 {
            self.props.text = unsafe { edk::ui::win32::get_window_text_utf8(self.hwnd) };
        }
    }

    #[inline]
    pub(super) fn spin_range(&self) -> (i32, i32) {
        let mut low = self.props.values[14] as i32;
        let mut high = self.props.values[15] as i32;
        if low > high {
            core::mem::swap(&mut low, &mut high);
        }
        (low, high)
    }

    pub(super) fn sync_spin_range(&self) {
        if self.spin_hwnd.is_null() || unsafe { w32::IsWindow(self.spin_hwnd) } == 0 {
            return;
        }
        let (low, high) = self.spin_range();
        unsafe {
            let _ = w32::SendMessageW(
                self.spin_hwnd,
                w32::UDM_SETRANGE32,
                (low as isize) as usize,
                high as isize,
            );
        }
    }

    pub(super) fn destroy_spin(&mut self) {
        self.spin_reflect = None;
        let h_spin = self.spin_hwnd;
        self.spin_hwnd = ptr::null_mut();
        if !h_spin.is_null() && unsafe { w32::IsWindow(h_spin) } != 0 {
            unsafe {
                let _ =
                    w32::RemoveWindowSubclass(h_spin, spin_subclass_proc, EDIT_SPIN_SUBCLASS_ID);
                let _ = w32::DestroyWindow(h_spin);
            }
        }
    }

    #[allow(clippy::too_many_arguments)]
    pub(super) unsafe fn attach_spin_buddy(
        state_ptr: *mut Self,
        h_parent: Handle,
        u_id: u32,
        x: i32,
        y: i32,
        cx: i32,
        cy: i32,
        edit_style: u32,
    ) {
        let (v1, v7, v13) = {
            let s = &*state_ptr;
            (s.props.values[1], s.props.values[7], s.props.values[13])
        };
        if v7 != 0 || v13 == 0 || h_parent.is_null() || w32::IsWindow(h_parent) == 0 {
            return;
        }
        ui_common::ensure_common_controls();
        let spin_ex = if v1 < 2 || v1 == 3 {
            w32::WS_EX_STATICEDGE
        } else {
            0
        };
        let mut spin_style = w32::WS_CHILD | w32::WS_CLIPSIBLINGS;
        if (edit_style & w32::WS_VISIBLE) != 0 {
            spin_style |= w32::WS_VISIBLE;
        }
        let h_spin = ui_common::create_window_utf8(
            spin_ex,
            "msctls_updown32",
            "",
            spin_style,
            x + cx,
            y,
            18,
            cy,
            h_parent,
            (u_id.wrapping_add(1)) as usize as Handle,
        );
        if h_spin.is_null() {
            (*state_ptr).props.values[13] = 0;
            return;
        }
        if w32::SetWindowSubclass(
            h_spin,
            spin_subclass_proc,
            EDIT_SPIN_SUBCLASS_ID,
            state_ptr as usize,
        ) == 0
        {
            let _ = w32::DestroyWindow(h_spin);
            (*state_ptr).props.values[13] = 0;
            return;
        }
        let guard = SendSpinGuard(ChildReflectionGuard::attach(h_spin, h_parent));
        {
            let s = &mut *state_ptr;
            s.spin_hwnd = h_spin;
            s.spin_automatic = v13 == 1;
            s.spin_reflect = Some(guard);
            s.sync_spin_range();
        }
        if (edit_style & w32::WS_DISABLED) != 0 {
            let _ = w32::EnableWindow(h_spin, 0);
        }
        adjust_spin_pos_raw(state_ptr);
    }
}

impl Drop for EditBoxState {
    fn drop(&mut self) {
        self.destroy_spin();
    }
}

unsafe fn apply_ctlcolor_raw(state_ptr: *mut EditBoxState, hdc: Handle) -> Option<isize> {
    if state_ptr.is_null() || hdc.is_null() {
        return None;
    }
    let s = &*state_ptr;
    if !s.back_brush.is_valid() {
        return None;
    }
    let text_color = s.props.values[2] & 0x00FF_FFFF;
    let back_color = ui_common::resolve_back_color(s.props.values[3]);
    let brush = s.back_brush.get();
    let _ = w32::SetTextColor(hdc, text_color);
    let _ = w32::SetBkColor(hdc, back_color);
    Some(brush as isize)
}

pub(super) unsafe fn adjust_spin_pos_raw(state_ptr: *mut EditBoxState) {
    if state_ptr.is_null() {
        return;
    }
    let (h_edit, h_spin) = {
        let s = &*state_ptr;
        (s.hwnd, s.spin_hwnd)
    };
    if h_spin.is_null()
        || h_edit.is_null()
        || w32::IsWindow(h_spin) == 0
        || w32::IsWindow(h_edit) == 0
    {
        return;
    }
    let h_parent = w32::GetParent(h_edit);
    if h_parent.is_null() || w32::IsWindow(h_parent) == 0 {
        return;
    }
    if w32::GetParent(h_spin) != h_parent {
        let _ = w32::SetParent(h_spin, h_parent);
        if let Some(ref mut g) = (*state_ptr).spin_reflect {
            g.0.check_parent_change();
        }
    }
    let mut rc = w32::RECT::default();
    if w32::GetWindowRect(h_edit, &mut rc) == 0 {
        return;
    }
    let _ = w32::MapWindowPoints(
        ptr::null_mut(),
        h_parent,
        (&mut rc as *mut w32::RECT) as *mut w32::POINT,
        2,
    );
    let _ = w32::MoveWindow(h_spin, rc.right, rc.top, 18, rc.bottom - rc.top, 1);
}

unsafe extern "system" fn spin_subclass_proc(
    h_spin: w32::HWND,
    msg: w32::UINT,
    wparam: w32::WPARAM,
    lparam: w32::LPARAM,
    u_id_subclass: w32::UINT_PTR,
    dw_ref_data: w32::DWORD_PTR,
) -> w32::LRESULT {
    if msg == w32::WM_NCDESTROY {
        let _ = w32::RemoveWindowSubclass(h_spin, spin_subclass_proc, u_id_subclass);
        return w32::DefSubclassProc(h_spin, msg, wparam, lparam);
    }

    let owner_ptr = dw_ref_data as *mut EditBoxState;
    if owner_ptr.is_null() {
        return w32::DefSubclassProc(h_spin, msg, wparam, lparam);
    }

    if msg == ui_common::reflect_msg(w32::WM_NOTIFY) && lparam != 0 {
        let nm = &*(lparam as *const w32::NMHDR);
        if nm.code == w32::UDN_DELTAPOS {
            ui_common::mark_reflected_handled(h_spin, msg);
            let (buddy_hwnd, automatic, in_design, form_id, unit_id, low, high) = {
                let s = &*owner_ptr;
                let (lo, hi) = s.spin_range();
                (
                    s.hwnd,
                    s.spin_automatic,
                    s.in_design_mode,
                    s.form_id,
                    s.unit_id,
                    lo,
                    hi,
                )
            };
            if buddy_hwnd.is_null()
                || w32::IsWindow(buddy_hwnd) == 0
                || w32::IsWindowEnabled(buddy_hwnd) == 0
                || ((w32::get_window_long_ptr(buddy_hwnd, w32::GWL_STYLE) as u32)
                    & w32::WS_VISIBLE)
                    == 0
            {
                return 0;
            }
            let ud = &*(lparam as *const w32::NMUPDOWN);
            let step: i32 = if ud.iDelta >= 0 { 1 } else { -1 };

            if !automatic {
                if !in_design {
                    let _ = ui_common::fire_unit_event_full(form_id, unit_id, 1, &[step]);
                }
                return 0;
            }

            let cur_text = edk::ui::win32::get_window_text_utf8(buddy_hwnd);
            let mut next = value::parse_text_to_i64(&cur_text).saturating_add(step as i64);
            if next < (low as i64) || next > (high as i64) {
                next = if step > 0 { low as i64 } else { high as i64 };
            }
            let new_text = next.to_string();
            (*owner_ptr).props.text = new_text.clone();
            let _ = edk::ui::win32::set_window_text_utf8(buddy_hwnd, &new_text);
            if w32::IsWindow(buddy_hwnd) != 0 {
                let _ = w32::SendMessageW(buddy_hwnd, w32::EM_SETSEL, 0, -1);
                let _ = w32::SendMessageW(buddy_hwnd, EM_SCROLLCARET, 0, 0);
                let _ = w32::SetFocus(buddy_hwnd);
            }
            return 0;
        }
    }

    if ui_common::is_reflected_msg(msg) {
        let orig = ui_common::unreflect_msg(msg);
        if (w32::WM_CTLCOLORMSGBOX..=w32::WM_CTLCOLORSTATIC).contains(&orig) {
            if let Some(lr) = apply_ctlcolor_raw(owner_ptr, wparam as Handle) {
                ui_common::mark_reflected_handled(h_spin, msg);
                return lr;
            }
        }
    }

    w32::DefSubclassProc(h_spin, msg, wparam, lparam)
}

pub(super) unsafe fn edit_msg_handler(
    state_ptr: *mut c_void,
    hwnd: Handle,
    msg: u32,
    wparam: usize,
    lparam: isize,
) -> Option<isize> {
    let state = state_ptr as *mut EditBoxState;
    if state.is_null() {
        return None;
    }

    if msg == data_src::WM_BOUND_RECORD_CHANGED {
        if let Some(text) = (*state).binding.text(&(*state).props.column) {
            let was_refreshing = (*state).refreshing;
            (*state).refreshing = true;
            edk::ui::win32::set_window_text_utf8(hwnd, &text);
            (*state).refreshing = was_refreshing;
        }
        return Some(0);
    }
    if msg == ui_common::reflect_msg(w32::WM_COMMAND) {
        let notify_code = edk::ui::win32::hiword(wparam);
        if notify_code == w32::EN_CHANGE {
            let (refreshing, in_design, form_id, unit_id) = {
                let s = &*state;
                (s.refreshing, s.in_design_mode, s.form_id, s.unit_id)
            };
            if !refreshing && !in_design {
                let _ = ui_common::fire_unit_event_full(form_id, unit_id, 0, &[]);
            }
            return Some(0);
        }
        if notify_code == w32::EN_KILLFOCUS {
            let (refreshing, in_design, mode) = {
                let s = &*state;
                (s.refreshing, s.in_design_mode, s.props.values[10])
            };
            if !in_design && !refreshing && !hwnd.is_null() && w32::IsWindow(hwnd) != 0 {
                let cur = edk::ui::win32::get_window_text_utf8(hwnd);
                if let Some(converted) = convert_text_for_mode(mode, &cur) {
                    let mut start: u32 = 0;
                    let _ = w32::SendMessageW(
                        hwnd,
                        w32::EM_GETSEL,
                        (&mut start as *mut u32) as usize,
                        0,
                    );
                    (*state).props.text = converted.clone();
                    let _ = edk::ui::win32::set_window_text_utf8(hwnd, &converted);
                    if w32::IsWindow(hwnd) != 0 {
                        let _ = w32::SendMessageW(
                            hwnd,
                            w32::EM_SETSEL,
                            start as usize,
                            start as isize,
                        );
                        let _ = w32::SendMessageW(hwnd, EM_SCROLLCARET, 0, 0);
                    }
                }
            }
            return Some(0);
        }
        return None;
    }

    if ui_common::is_reflected_msg(msg) {
        let orig = ui_common::unreflect_msg(msg);
        if (w32::WM_CTLCOLORMSGBOX..=w32::WM_CTLCOLORSTATIC).contains(&orig) {
            return apply_ctlcolor_raw(state, wparam as Handle);
        }
        return None;
    }

    match msg {
        w32::WM_CHAR => {
            let (in_design, mode) = {
                let s = &*state;
                (s.in_design_mode, s.props.values[10])
            };
            if !in_design {
                let ch = wparam as u32;
                if ch >= 0x20 {
                    let digit = (b'0' as u32..=b'9' as u32).contains(&ch);
                    if mode == 5 && !digit {
                        return Some(0);
                    }
                    if (mode == 3 || (6..=8).contains(&mode)) && !digit && ch != (b'-' as u32) {
                        return Some(0);
                    }
                    if (mode == 4 || mode == 9 || mode == 10)
                        && !digit
                        && ch != (b'-' as u32)
                        && ch != (b'.' as u32)
                    {
                        return Some(0);
                    }
                }
            }
            None
        }
        w32::WM_SIZE | w32::WM_MOVE => {
            let lr = w32::DefSubclassProc(hwnd, msg, wparam, lparam);
            adjust_spin_pos_raw(state);
            Some(lr)
        }
        WM_WINDOWPOSCHANGED => {
            let lr = w32::DefSubclassProc(hwnd, msg, wparam, lparam);
            let (h_spin, already) = {
                let s = &*state;
                (s.spin_hwnd, s.adjusting_z_order)
            };
            if !h_spin.is_null() && w32::IsWindow(h_spin) != 0 && !already {
                (*state).adjusting_z_order = true;
                let zflags = w32::SWP_NOSIZE | w32::SWP_NOMOVE | w32::SWP_NOACTIVATE;
                let _ = w32::SetWindowPos(h_spin, hwnd, 0, 0, 0, 0, zflags);
                let _ = w32::SetWindowPos(hwnd, h_spin, 0, 0, 0, 0, zflags);
                adjust_spin_pos_raw(state);
                (*state).adjusting_z_order = false;
            }
            Some(lr)
        }
        w32::WM_SHOWWINDOW => {
            let h_spin = (*state).spin_hwnd;
            if !h_spin.is_null() && w32::IsWindow(h_spin) != 0 {
                let _ = w32::ShowWindow(
                    h_spin,
                    if wparam != 0 {
                        w32::SW_SHOWNA
                    } else {
                        w32::SW_HIDE
                    },
                );
            }
            None
        }
        WM_ENABLE => {
            let h_spin = (*state).spin_hwnd;
            if !h_spin.is_null() && w32::IsWindow(h_spin) != 0 {
                let _ = w32::EnableWindow(h_spin, if wparam != 0 { 1 } else { 0 });
            }
            None
        }
        w32::WM_DESTROY => {
            (*state).destroy_spin();
            None
        }
        0x806F | 0x8076 => Some(0),
        _ => None,
    }
}

pub(super) unsafe fn edit_wants_dialog_key(state_ptr: *mut c_void, vk: u32) -> bool {
    if state_ptr.is_null() {
        return false;
    }
    let s = &*(state_ptr as *const EditBoxState);
    (vk as usize) == w32::VK_RETURN && s.props.values[7] == 1
}

pub(super) unsafe fn edit_on_nc_destroy(state_ptr: *mut c_void, _hwnd: Handle) {
    if !state_ptr.is_null() {
        (*(state_ptr as *mut EditBoxState)).destroy_spin();
    }
}
