//! 数据类型 28「超级链接框」 (HyperLinker) — Pure-Win32 `_EL_HyperLinker`
//!   visited state, border styles, custom font, and `WM_PRINTCLIENT` offscreen capture support

use core::ffi::{c_char, c_void};
use core::mem::{size_of, transmute, zeroed};
use core::ptr;
#[cfg(windows)]
use std::sync::OnceLock;

use edk::abi::*;

#[cfg(windows)]
use crate::runtime::ui_common::{
    self, apply_control_border, apply_lang_cnv_font, apply_lang_cnv_string,
    create_font_from_bytes, create_window_utf8, cstr_to_string, fire_unit_event_full,
    resolve_back_color, set_blob_from_prop, w32, write_cstring_cache, PropReader, PropWriter,
    ScopedHFont, CLR_DEFAULT,
};
#[cfg(windows)]
use crate::runtime::ui_host;

static PROPERTIES: [UnitProperty; 18] = edk::edk_host_public_props![
    edk::edk_unit_prop!("标题", "caption", PropertyKind::TEXT, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("类型", "type", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "", "电子信箱地址\0Internet地址\0"),
    edk::edk_unit_prop!("电子信箱地址", "email", PropertyKind::TEXT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::OS_WINDOWS.raw()), ""),
    edk::edk_unit_prop!("Internet地址", "url", PropertyKind::TEXT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::OS_WINDOWS.raw()), ""),
    edk::edk_unit_prop!("文本颜色", "TextColor", PropertyKind::COLOR, PropertyState::OS_WINDOWS, "正常情况下时的文本显示颜色"),
    edk::edk_unit_prop!("访问后的颜色", "VisitedColor", PropertyKind::COLOR, PropertyState::OS_WINDOWS, "被访问过后的文本显示颜色"),
    edk::edk_unit_prop!("热点颜色", "HotColor", PropertyKind::COLOR, PropertyState::OS_WINDOWS, "鼠标移动到组件上时的文本显示颜色"),
    edk::edk_unit_prop!("背景颜色", "BackColor", PropertyKind::COLOR_BACK, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("边框", "border", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "", "无边框\0凹入式\0凸出式\0浅凹入式\0镜框式\0单线边框式\0"),
    edk::edk_unit_prop!("字体", "font", PropertyKind::FONT, PropertyState::OS_WINDOWS, ""),
];

/// Component kind tag for `超级链接框` (type_id = 28).
#[cfg(windows)]
pub(crate) const HYPER_LINKER_KIND_TAG: u32 = 0x4B00_001C;

// 1. Private Win32 FFI & Dynamic `shell32.dll!ShellExecuteW` Loader

#[cfg(windows)]
#[allow(dead_code, non_camel_case_types, non_snake_case)]
mod hl_w32 {
    use super::w32;
    use core::ffi::c_void;
    use core::mem::transmute;
    use std::sync::OnceLock;

    pub const COLOR_HIGHLIGHT: i32 = 13;
    pub const DT_NOCLIP: u32 = 0x0000_0100;
    pub const WM_MOUSELEAVE: u32 = 0x02A3;
    pub const TME_LEAVE: u32 = 0x0000_0002;

    #[repr(C)]
    #[derive(Copy, Clone)]
    pub struct TRACKMOUSEEVENT {
        pub cbSize: w32::DWORD,
        pub dwFlags: w32::DWORD,
        pub hwndTrack: w32::HWND,
        pub dwHoverTime: w32::DWORD,
    }

    #[link(name = "user32")]
    extern "system" {
        pub fn TrackMouseEvent(lp_event_track: *mut TRACKMOUSEEVENT) -> w32::BOOL;
    }

    type ShellExecuteWFn = unsafe extern "system" fn(
        hwnd: w32::HWND,
        lp_operation: *const u16,
        lp_file: *const u16,
        lp_parameters: *const u16,
        lp_directory: *const u16,
        n_show_cmd: i32,
    ) -> w32::HINSTANCE;

    fn resolve_shell_execute_w() -> Option<ShellExecuteWFn> {
        static FN_PTR: OnceLock<Option<ShellExecuteWFn>> = OnceLock::new();
        *FN_PTR.get_or_init(|| unsafe {
            let dll = edk::ui::to_wide_nul("shell32.dll");
            let mut hmod = w32::GetModuleHandleW(dll.as_ptr());
            if hmod.is_null() {
                hmod = w32::LoadLibraryW(dll.as_ptr());
            }
            if hmod.is_null() {
                return None;
            }
            let p = w32::GetProcAddress(hmod, b"ShellExecuteW\0".as_ptr());
            if p.is_null() {
                None
            } else {
                Some(transmute::<*mut c_void, ShellExecuteWFn>(p))
            }
        })
    }

    pub fn has_shell_execute_w() -> bool {
        resolve_shell_execute_w().is_some()
    }

    /// Dynamically calls `shell32.dll!ShellExecuteW` without any static `shell32` import.
    pub unsafe fn shell_execute_open(target: &str, show_cmd: i32) -> bool {
        let Some(f) = resolve_shell_execute_w() else {
            return false;
        };
        let wop = edk::ui::to_wide_nul("open");
        let wtarget = edk::ui::to_wide_nul(target);
        let r = f(
            core::ptr::null_mut(),
            wop.as_ptr(),
            wtarget.as_ptr(),
            core::ptr::null(),
            core::ptr::null(),
            show_cmd,
        );
        (r as usize) > 32
    }
}

// 2. Exact `CPIHyperLinker` v1 Binary Wire Layout

#[cfg(windows)]
#[derive(Clone, Debug, PartialEq, Eq)]
struct HyperLinkerProps {
    link_type: i32,     // 0=email, 1=url
    text_color: u32,    // RGB(0, 0, 255) = 0x00FF0000
    visited_color: u32, // RGB(128, 0, 0) = 0x00000080
    hot_color: u32,
    background: u32,
    border: i32,
    font: Vec<u8>,
    caption: String,
    email: String,
    url: String,
}

#[cfg(windows)]
impl Default for HyperLinkerProps {
    fn default() -> Self {
        Self {
            link_type: 0,
            text_color: 0x00FF_0000,
            visited_color: 0x0000_0080,
            hot_color: unsafe { w32::GetSysColor(hl_w32::COLOR_HIGHLIGHT) },
            background: CLR_DEFAULT,
            border: 0,
            font: Vec::new(),
            caption: String::new(),
            email: String::new(),
            url: String::new(),
        }
    }
}

#[cfg(windows)]
impl HyperLinkerProps {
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
        if let Some(v) = rd.read_i32() {
            self.link_type = v;
        }
        if let Some(v) = rd.read_u32() {
            self.text_color = v;
        }
        if let Some(v) = rd.read_u32() {
            self.visited_color = v;
        }
        if let Some(v) = rd.read_u32() {
            self.hot_color = v;
        }
        if let Some(v) = rd.read_u32() {
            self.background = v;
        }
        if let Some(v) = rd.read_i32() {
            self.border = v;
        }
        if let Some(b) = rd.read_blob() {
            self.font = b;
        }
        if let Some(s) = rd.read_string(false) {
            self.caption = s;
        }
        if let Some(s) = rd.read_string(false) {
            self.email = s;
        }
        if let Some(s) = rd.read_string(false) {
            self.url = s;
        }
        if !rd.is_ok() {
            self.reset();
            return false;
        }
        true
    }

    fn save(&self, wr: &mut PropWriter) {
        wr.write_u32(1);
        wr.write_i32(self.link_type);
        wr.write_u32(self.text_color);
        wr.write_u32(self.visited_color);
        wr.write_u32(self.hot_color);
        wr.write_u32(self.background);
        wr.write_i32(self.border);
        wr.write_blob(&self.font);
        wr.write_string(&self.caption);
        wr.write_string(&self.email);
        wr.write_string(&self.url);
    }

    fn target_url(&self) -> Option<String> {
        if self.link_type == 0 {
            if self.email.is_empty() {
                None
            } else {
                Some(format!("mailto:{}", self.email))
            }
        } else if self.url.is_empty() {
            None
        } else {
            Some(self.url.clone())
        }
    }
}

// 3. `_EL_HyperLinker` Window Class, State & Message Handler

#[cfg(windows)]
fn ensure_hyperlinker_class() -> bool {
    static REG: OnceLock<bool> = OnceLock::new();
    *REG.get_or_init(|| unsafe {
        let hinst = ui_common::current_hmodule();
        let mut hand = w32::LoadCursorW(hinst, 1032usize as *const u16);
        if hand.is_null() {
            hand = w32::LoadCursorW(ptr::null_mut(), edk::ui::win32::IDC_HAND_ID as *const u16);
        }
        let cls = edk::ui::to_wide_nul("_EL_HyperLinker");
        let wc = w32::WNDCLASSEXW {
            cb_size: size_of::<w32::WNDCLASSEXW>() as u32,
            style: w32::CS_VREDRAW | w32::CS_HREDRAW | w32::CS_DBLCLKS,
            lpfn_wnd_proc: Some(w32::DefWindowProcW),
            cb_cls_extra: 0,
            cb_wnd_extra: 0,
            h_instance: hinst,
            h_icon: ptr::null_mut(),
            h_cursor: hand,
            hbr_background: w32::GetStockObject(w32::NULL_BRUSH),
            lpsz_menu_name: ptr::null(),
            lpsz_class_name: cls.as_ptr(),
            h_icon_sm: ptr::null_mut(),
        };
        let atom = w32::RegisterClassExW(&wc);
        atom != 0 || w32::GetLastError() == edk::ui::win32::ERROR_CLASS_ALREADY_EXISTS
    })
}

#[cfg(windows)]
struct HyperLinkerState {
    hwnd: Handle,
    form_id: u32,
    unit_id: u32,
    in_design_mode: bool,
    props: HyperLinkerProps,
    font_handle: ScopedHFont,
    hot: bool,
    visited: bool,
    tracking: bool,
    caption_cache: Vec<u8>,
    email_cache: Vec<u8>,
    url_cache: Vec<u8>,
}

#[cfg(windows)]
impl HyperLinkerState {
    fn rebuild_font(&mut self) {
        self.font_handle.reset(create_font_from_bytes(&self.props.font));
    }

    unsafe fn get_window_text(&self) -> String {
        if self.hwnd.is_null() || w32::IsWindow(self.hwnd) == 0 {
            return self.props.caption.clone();
        }
        let len = w32::GetWindowTextLengthW(self.hwnd);
        if len <= 0 {
            return String::new();
        }
        let mut buf = vec![0u16; (len as usize) + 1];
        let got = w32::GetWindowTextW(self.hwnd, buf.as_mut_ptr(), buf.len() as i32);
        if got <= 0 {
            String::new()
        } else {
            edk::ui::from_wide(&buf[..got as usize])
        }
    }

    unsafe fn set_window_text(&self, s: &str) {
        if !self.hwnd.is_null() && w32::IsWindow(self.hwnd) != 0 {
            let ws = edk::ui::to_wide_nul(s);
            w32::SetWindowTextW(self.hwnd, ws.as_ptr());
        }
    }

    unsafe fn paint_to_dc(&self, hwnd: Handle, hdc: Handle, clip: &w32::RECT) {
        if hdc.is_null() || w32::IsRectEmpty(clip) != 0 {
            return;
        }
        let hbr = w32::CreateSolidBrush(resolve_back_color(self.props.background));
        if !hbr.is_null() {
            w32::FillRect(hdc, clip, hbr);
            w32::DeleteObject(hbr);
        }

        let mut label = self.get_window_text();
        if label.is_empty() {
            label = if self.props.link_type != 0 {
                self.props.url.clone()
            } else {
                self.props.email.clone()
            };
        }
        let wlabel = edk::ui::to_wide_nul(&label);

        let fg = if self.hot {
            self.props.hot_color & 0x00FF_FFFF
        } else if self.visited {
            self.props.visited_color & 0x00FF_FFFF
        } else {
            self.props.text_color & 0x00FF_FFFF
        };

        let hf = if self.font_handle.is_valid() {
            self.font_handle.get()
        } else {
            w32::GetStockObject(w32::DEFAULT_GUI_FONT)
        };
        let old_font = w32::SelectObject(hdc, hf);
        let old_bk = w32::SetBkMode(hdc, w32::TRANSPARENT);
        let old_fg = w32::SetTextColor(hdc, fg);

        let mut bounds = w32::RECT::default();
        w32::GetClientRect(hwnd, &mut bounds);
        w32::DrawTextW(
            hdc,
            wlabel.as_ptr(),
            -1,
            &mut bounds,
            w32::DT_CENTER
                | w32::DT_VCENTER
                | w32::DT_SINGLELINE
                | hl_w32::DT_NOCLIP
                | w32::DT_NOPREFIX,
        );

        w32::SetTextColor(hdc, old_fg);
        w32::SetBkMode(hdc, old_bk);
        if !old_font.is_null() {
            w32::SelectObject(hdc, old_font);
        }
    }
}

#[cfg(windows)]
unsafe fn hyper_linker_msg_handler(
    state_raw: *mut c_void,
    hwnd: Handle,
    msg: u32,
    wparam: usize,
    lparam: isize,
) -> Option<isize> {
    if state_raw.is_null() {
        return None;
    }

    match msg {
        w32::WM_ERASEBKGND => Some(1),

        w32::WM_PAINT => {
            let mut ps: w32::PAINTSTRUCT = zeroed();
            let hdc = w32::BeginPaint(hwnd, &mut ps);
            if !hdc.is_null() {
                let st = &*(state_raw as *const HyperLinkerState);
                st.paint_to_dc(hwnd, hdc, &ps.rc_paint);
                w32::EndPaint(hwnd, &ps);
            }
            Some(0)
        }

        w32::WM_PRINTCLIENT => {
            if wparam != 0 {
                let mut rc = w32::RECT::default();
                w32::GetClientRect(hwnd, &mut rc);
                let st = &*(state_raw as *const HyperLinkerState);
                st.paint_to_dc(hwnd, wparam as Handle, &rc);
            }
            Some(0)
        }

        w32::WM_MOUSEMOVE => {
            let (in_design, form_id, unit_id) = {
                let st = &*(state_raw as *const HyperLinkerState);
                (st.in_design_mode, st.form_id, st.unit_id)
            };
            // Dispatch common event -6 (鼠标位置被移动) with veto support.
            if !in_design && form_id != 0 {
                let x = ((lparam as u16) as i16) as i32;
                let y = ((((lparam as usize) >> 16) as u16) as i16) as i32;
                let (handled, has_ret, ret) = fire_unit_event_full(
                    form_id,
                    unit_id,
                    -6,
                    &[x, y, ui_common::current_key_modifiers()],
                );
                if w32::IsWindow(hwnd) == 0 || (handled && has_ret && ret == 0) {
                    return Some(0);
                }
            }
            if !in_design {
                let st = &mut *(state_raw as *mut HyperLinkerState);
                if !st.hot {
                    st.hot = true;
                    w32::InvalidateRect(hwnd, ptr::null(), 0);
                }
                if !st.tracking {
                    let mut tme = hl_w32::TRACKMOUSEEVENT {
                        cbSize: size_of::<hl_w32::TRACKMOUSEEVENT>() as u32,
                        dwFlags: hl_w32::TME_LEAVE,
                        hwndTrack: hwnd,
                        dwHoverTime: 0,
                    };
                    st.tracking = hl_w32::TrackMouseEvent(&mut tme) != 0;
                }
            }
            Some(0)
        }

        hl_w32::WM_MOUSELEAVE => {
            let st = &mut *(state_raw as *mut HyperLinkerState);
            st.tracking = false;
            if st.hot {
                st.hot = false;
                w32::InvalidateRect(hwnd, ptr::null(), 0);
            }
            Some(0)
        }

        w32::WM_LBUTTONDOWN => {
            let (in_design, form_id, unit_id) = {
                let st = &*(state_raw as *const HyperLinkerState);
                (st.in_design_mode, st.form_id, st.unit_id)
            };
            // Dispatch common event -1 (鼠标左键被按下) with veto support.
            if !in_design && form_id != 0 {
                let x = ((lparam as u16) as i16) as i32;
                let y = ((((lparam as usize) >> 16) as u16) as i16) as i32;
                let (handled, has_ret, ret) = fire_unit_event_full(
                    form_id,
                    unit_id,
                    -1,
                    &[x, y, ui_common::current_key_modifiers()],
                );
                if w32::IsWindow(hwnd) == 0 || (handled && has_ret && ret == 0) {
                    return Some(0);
                }
            }
            if !in_design {
                let target = {
                    let st = &*(state_raw as *const HyperLinkerState);
                    st.props.target_url()
                };
                if let Some(t) = target {
                    if hl_w32::shell_execute_open(&t, w32::SW_SHOW)
                        && w32::IsWindow(hwnd) != 0
                        && ui_host::find_hunit_by_hwnd(hwnd) != 0
                    {
                        let st = &mut *(state_raw as *mut HyperLinkerState);
                        st.visited = true;
                        w32::InvalidateRect(hwnd, ptr::null(), 0);
                    }
                }
            }
            Some(0)
        }

        0x806F | 0x8076 => Some(0),
        _ => None,
    }
}

#[cfg(windows)]
unsafe fn hyper_linker_on_nc_destroy(state_raw: *mut c_void, _hwnd: Handle) {
    if !state_raw.is_null() {
        let st = &mut *(state_raw as *mut HyperLinkerState);
        st.hwnd = ptr::null_mut();
    }
}

// 4. `ITF_*` Component Callbacks

#[cfg(windows)]
#[allow(clippy::too_many_arguments)]
unsafe extern "system" fn create_hyper_linker(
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
    if !ensure_hyperlinker_class() {
        return 0;
    }
    let mut props = HyperLinkerProps::default();
    if !props.load(all_data, all_data_size) {
        return 0;
    }
    let in_design = bl_in_design_mode != 0;
    let border = props.border;
    let style = dw_style | w32::WS_CHILD | w32::WS_CLIPSIBLINGS;

    let hwnd = create_window_utf8(
        0,
        "_EL_HyperLinker",
        &props.caption,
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
    apply_control_border(hwnd, border);

    let mut state = Box::new(HyperLinkerState {
        hwnd,
        form_id: win_form_id,
        unit_id,
        in_design_mode: in_design,
        props,
        font_handle: ScopedHFont::default(),
        hot: false,
        visited: false,
        tracking: false,
        caption_cache: Vec::new(),
        email_cache: Vec::new(),
        url_cache: Vec::new(),
    });
    state.rebuild_font();

    let hunit = ui_host::register_native_unit(
        hwnd,
        h_parent_raw,
        win_form_id,
        unit_id,
        in_design,
        HYPER_LINKER_KIND_TAG,
        state,
        Some(hyper_linker_msg_handler),
        None,
        Some(hyper_linker_on_nc_destroy),
    );
    if hunit == 0 {
        w32::DestroyWindow(hwnd);
        return 0;
    }
    hunit
}

#[cfg(windows)]
unsafe extern "system" fn notify_property_changed_hyper_linker(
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
    ui_host::with_unit_state::<HyperLinkerState, Bool>(h_unit, HYPER_LINKER_KIND_TAG, |st| {
        match index {
            0 => {
                st.props.caption = cstr_to_string(val.text);
                st.set_window_text(&st.props.caption);
            }
            1 => st.props.link_type = val.int_val.clamp(0, 1),
            2 => {
                st.props.email = cstr_to_string(val.text);
                if !st.props.caption.is_empty() {
                    return 0;
                }
            }
            3 => {
                st.props.url = cstr_to_string(val.text);
                if !st.props.caption.is_empty() {
                    return 0;
                }
            }
            4 => st.props.text_color = val.color,
            5 => st.props.visited_color = val.color,
            6 => st.props.hot_color = val.color,
            7 => st.props.background = val.color,
            8 => {
                st.props.border = val.int_val.clamp(0, 5);
                apply_control_border(st.hwnd, st.props.border);
                return 0;
            }
            9 => {
                if !set_blob_from_prop(&mut st.props.font, val) {
                    return 0;
                }
                st.rebuild_font();
            }
            _ => return 0,
        }
        if !st.hwnd.is_null() && w32::IsWindow(st.hwnd) != 0 {
            w32::InvalidateRect(st.hwnd, ptr::null(), 0);
        }
        0
    })
    .unwrap_or(0)
}

#[cfg(windows)]
unsafe extern "system" fn get_property_data_hyper_linker(
    h_unit: HUnit,
    index: i32,
    out: *mut UnitPropertyValue,
) -> Bool {
    if out.is_null() {
        return 0;
    }
    let out_ref = &mut *out;
    ui_host::with_unit_state::<HyperLinkerState, Bool>(h_unit, HYPER_LINKER_KIND_TAG, |st| {
        match index {
            0 => out_ref.text = write_cstring_cache(&mut st.caption_cache, &st.props.caption),
            1 => out_ref.int_val = st.props.link_type,
            2 => out_ref.text = write_cstring_cache(&mut st.email_cache, &st.props.email),
            3 => out_ref.text = write_cstring_cache(&mut st.url_cache, &st.props.url),
            4 => out_ref.color = st.props.text_color,
            5 => out_ref.color = st.props.visited_color,
            6 => out_ref.color = st.props.hot_color,
            7 => out_ref.color = st.props.background,
            8 => out_ref.int_val = st.props.border,
            9 => {
                out_ref.data = UnitPropertyBinary {
                    data: if st.props.font.is_empty() {
                        ptr::null_mut()
                    } else {
                        st.props.font.as_mut_ptr()
                    },
                    data_size: st.props.font.len() as i32,
                };
            }
            _ => return 0,
        }
        1
    })
    .unwrap_or(0)
}

#[cfg(windows)]
unsafe extern "system" fn get_all_property_data_hyper_linker(h_unit: HUnit) -> Handle {
    ui_host::with_unit_state::<HyperLinkerState, Handle>(h_unit, HYPER_LINKER_KIND_TAG, |st| {
        let mut wr = PropWriter::with_capacity(
            64 + st.props.font.len()
                + st.props.caption.len()
                + st.props.email.len()
                + st.props.url.len(),
        );
        st.props.save(&mut wr);
        wr.to_hglobal(None)
    })
    .unwrap_or(ptr::null_mut())
}

#[cfg(windows)]
unsafe extern "system" fn lang_cnv_hyper_linker(
    all_data: *mut Byte,
    all_data_size: *mut i32,
    fn_cnv: Option<PfnCnv>,
    param: isize,
) -> Handle {
    if all_data_size.is_null() || fn_cnv.is_none() {
        return ptr::null_mut();
    }
    let mut p = HyperLinkerProps::default();
    if !p.load(all_data, *all_data_size) {
        return ptr::null_mut();
    }
    apply_lang_cnv_string(&mut p.caption, fn_cnv, param);
    apply_lang_cnv_string(&mut p.email, fn_cnv, param);
    apply_lang_cnv_string(&mut p.url, fn_cnv, param);
    apply_lang_cnv_font(&mut p.font, fn_cnv, param);
    let mut wr = PropWriter::with_capacity(
        64 + p.font.len() + p.caption.len() + p.email.len() + p.url.len(),
    );
    p.save(&mut wr);
    wr.to_hglobal(Some(&mut *all_data_size))
}

// 5. Member Method Helper (`[429] 超级链接框.跳转` / `goto`)

#[cfg(windows)]
unsafe fn with_hyper_linker_state<R>(
    unit: UnitRef,
    f: impl FnOnce(&mut HyperLinkerState) -> R,
) -> Option<R> {
    let hunit = ui_host::resolve_unit_handle(unit.form_id, unit.unit_id, true);
    if hunit != 0 {
        return ui_host::with_unit_state::<HyperLinkerState, R>(hunit, HYPER_LINKER_KIND_TAG, f);
    }
    #[cfg(target_pointer_width = "64")]
    let raw_hwnd = ((unit.form_id as usize) | ((unit.unit_id as usize) << 32)) as Handle;
    #[cfg(target_pointer_width = "32")]
    let raw_hwnd = (unit.form_id as usize) as Handle;
    if !raw_hwnd.is_null() && w32::IsWindow(raw_hwnd) != 0 {
        let h2 = ui_host::find_hunit_by_hwnd(raw_hwnd);
        if h2 != 0 {
            return ui_host::with_unit_state::<HyperLinkerState, R>(h2, HYPER_LINKER_KIND_TAG, f);
        }
    }
    None
}

pub(crate) fn hyper_linker_goto(unit: UnitRef) {
    #[cfg(windows)]
    unsafe {
        let target = with_hyper_linker_state(unit, |st| st.props.target_url()).flatten();
        let Some(t) = target else {
            return;
        };
        if hl_w32::shell_execute_open(&t, w32::SW_SHOW) {
            let _ = with_hyper_linker_state(unit, |st| {
                st.visited = true;
                if !st.hwnd.is_null() && w32::IsWindow(st.hwnd) != 0 {
                    w32::InvalidateRect(st.hwnd, ptr::null(), 0);
                }
            });
        }
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
    }
}

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = HyperLinker,
    |id| {
        #[cfg(windows)]
        {
            match id {
                InterfaceId::CREATE_UNIT => {
                    Some(transmute::<PfnCreateUnit, PfnInterface>(create_hyper_linker))
                }
                InterfaceId::NOTIFY_PROPERTY_CHANGED => {
                    Some(transmute::<PfnNotifyPropertyChanged, PfnInterface>(
                        notify_property_changed_hyper_linker,
                    ))
                }
                InterfaceId::GET_PROPERTY_DATA => {
                    Some(transmute::<PfnGetPropertyData, PfnInterface>(
                        get_property_data_hyper_linker,
                    ))
                }
                InterfaceId::GET_ALL_PROPERTY_DATA => {
                    Some(transmute::<PfnGetAllPropertyData, PfnInterface>(
                        get_all_property_data_hyper_linker,
                    ))
                }
                InterfaceId::LANG_CNV => {
                    Some(transmute::<PfnLangCnv, PfnInterface>(lang_cnv_hyper_linker))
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

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(28);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("超级链接框"),
    eg_name: edk::cstr!("HyperLinker"),
    explain: core::ptr::null(),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::CANNOT_GET_FOCUS.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 1024,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 18,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
