//! Win32 runtime implementation (`CreateWindowExW`, subclassing, and property callbacks)
//! for `RustEditBox`.

use core::ffi::{c_char, c_void, CStr};
use core::ptr;
use std::ffi::CString;

use edk::abi::{Bool, Byte, Dword, HUnit, Handle, PfnCnv, UnitPropertyValue, UnitRef, Word};
use edk::host;
use edk::props::lang_cnv_string;
use edk::ui::win32::{self, *};
use edk::ui::{default_registry, to_wide_nul, wrap_hwnd_or_fallback_with_id};

use super::{RustEditProps, PASSWORD_BULLET_CHAR};

const EDIT_KIND_TAG: u32 = 0x5253_4544; // 'RSED'
const EDIT_SUBCLASS_ID: UINT_PTR = 0x5253_4544; // 'RSED'

pub struct RustEditState {
    pub hwnd: HWND,
    pub form_id: Dword,
    pub unit_id: Dword,
    pub in_design_mode: bool,
    pub initializing: bool,
    pub props: RustEditProps,
    pub text_cstr: CString,
    pub placeholder_cstr: CString,
    pub _font: ScopedGdiObj,
    pub bg_brush: ScopedGdiObj,
    pub reflection: Option<ChildReflectionGuard>,
}

impl RustEditState {
    fn new(
        hwnd: HWND,
        form_id: Dword,
        unit_id: Dword,
        in_design_mode: bool,
        props: RustEditProps,
        font: ScopedGdiObj,
    ) -> Self {
        let text_cstr = make_cstring(&props.text);
        let placeholder_cstr = make_cstring(&props.placeholder);
        let bg_brush = make_bg_brush(props.bg_color);
        Self {
            hwnd,
            form_id,
            unit_id,
            in_design_mode,
            initializing: true,
            props,
            text_cstr,
            placeholder_cstr,
            _font: font,
            bg_brush,
            reflection: None,
        }
    }

    fn sync_text_from_hwnd(&mut self) {
        if !self.hwnd.is_null() && unsafe { IsWindow(self.hwnd) } != 0 {
            let live = unsafe { get_window_text_utf8(self.hwnd) };
            self.text_cstr = make_cstring(&live);
            self.props.text = live;
        }
    }

    fn set_text(&mut self, text: String) {
        self.text_cstr = make_cstring(&text);
        self.props.text = text;
        if !self.hwnd.is_null() && unsafe { IsWindow(self.hwnd) } != 0 {
            unsafe {
                let _ = set_window_text_utf8(self.hwnd, &self.props.text);
            }
        }
    }

    fn set_placeholder(&mut self, placeholder: String) {
        self.placeholder_cstr = make_cstring(&placeholder);
        self.props.placeholder = placeholder;
        self.apply_placeholder();
    }

    fn apply_placeholder(&self) {
        if !self.hwnd.is_null() && unsafe { IsWindow(self.hwnd) } != 0 {
            let wide = to_wide_nul(&self.props.placeholder);
            unsafe {
                let _ = SendMessageW(
                    self.hwnd,
                    EM_SETCUEBANNER,
                    1, // show cue banner even when focused
                    wide.as_ptr() as LPARAM,
                );
            }
        }
    }

    fn set_bg_color(&mut self, clr: u32) {
        self.props.bg_color = clr;
        self.bg_brush = make_bg_brush(clr);
        if !self.hwnd.is_null() && unsafe { IsWindow(self.hwnd) } != 0 {
            unsafe {
                InvalidateRect(self.hwnd, ptr::null(), 1);
            }
        }
    }

    fn apply_runtime_edit_props(&self) {
        if self.hwnd.is_null() || unsafe { IsWindow(self.hwnd) } == 0 {
            return;
        }
        unsafe {
            let _ = SendMessageW(
                self.hwnd,
                EM_SETREADONLY,
                usize::from(self.props.read_only),
                0,
            );
            let pwd_ch = if self.props.password_mode && !self.props.multiline {
                PASSWORD_BULLET_CHAR
            } else {
                0
            };
            let _ = SendMessageW(self.hwnd, EM_SETPASSWORDCHAR, pwd_ch, 0);
            let _ = SendMessageW(
                self.hwnd,
                EM_LIMITTEXT,
                self.props.max_length.max(0) as WPARAM,
                0,
            );
            self.apply_placeholder();
            InvalidateRect(self.hwnd, ptr::null(), 1);
        }
    }

    unsafe fn handle_ctlcolor(&self, hdc: HDC) -> LRESULT {
        let custom_fg = (self.props.text_color & 0xFF00_0000) == 0;
        let custom_bg = (self.props.bg_color & 0xFF00_0000) == 0;
        if !custom_fg && !custom_bg {
            return 0;
        }
        let fg = if custom_fg {
            self.props.text_color & 0x00FF_FFFF
        } else {
            GetSysColor(COLOR_WINDOWTEXT)
        };
        SetTextColor(hdc, fg);
        SetBkMode(hdc, OPAQUE);
        if custom_bg && !self.bg_brush.0.is_null() {
            SetBkColor(hdc, self.props.bg_color & 0x00FF_FFFF);
            self.bg_brush.0 as LRESULT
        } else {
            let sys_idx = if self.props.read_only {
                COLOR_BTNFACE
            } else {
                COLOR_WINDOW
            };
            SetBkColor(hdc, GetSysColor(sys_idx));
            GetSysColorBrush(sys_idx) as LRESULT
        }
    }
}

fn make_cstring(s: &str) -> CString {
    let clean: String = s.chars().filter(|&c| c != '\0').collect();
    CString::new(clean).unwrap_or_else(|_| CString::new("").unwrap())
}

fn make_bg_brush(clr: u32) -> ScopedGdiObj {
    if (clr & 0xFF00_0000) == 0 {
        ScopedGdiObj(unsafe { CreateSolidBrush(clr & 0x00FF_FFFF) })
    } else {
        ScopedGdiObj(ptr::null_mut())
    }
}

unsafe extern "system" fn edit_subclass_proc(
    hwnd: HWND,
    msg: UINT,
    wparam: WPARAM,
    lparam: LPARAM,
    u_id_subclass: UINT_PTR,
    dw_ref_data: DWORD_PTR,
) -> LRESULT {
    let res = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        let state_ptr = dw_ref_data as *mut RustEditState;
        if state_ptr.is_null() {
            return DefSubclassProc(hwnd, msg, wparam, lparam);
        }
        let st = &mut *state_ptr;

        match msg {
            WM_SHOWWINDOW => {
                if let Some(ref mut refl) = st.reflection {
                    refl.check_parent_change();
                }
                DefSubclassProc(hwnd, msg, wparam, lparam)
            }
            WM_KEYDOWN if wparam == VK_RETURN => {
                if !st.in_design_mode && !st.props.multiline {
                    let _ = host::fire_unit_event(st.form_id, st.unit_id, 1);
                    return 0;
                }
                DefSubclassProc(hwnd, msg, wparam, lparam)
            }
            WM_CHAR if wparam == VK_RETURN => {
                if !st.in_design_mode && !st.props.multiline {
                    return 0; // suppress beep after single-line Enter event
                }
                DefSubclassProc(hwnd, msg, wparam, lparam)
            }
            m if m == reflect_msg(WM_COMMAND) => {
                if hiword(wparam) == EN_CHANGE && !st.initializing && !st.in_design_mode {
                    let _ = host::fire_unit_event(st.form_id, st.unit_id, 0);
                    return 1;
                }
                0
            }
            m if m == reflect_msg(WM_CTLCOLOREDIT) || m == reflect_msg(WM_CTLCOLORSTATIC) => {
                st.handle_ctlcolor(wparam as HDC)
            }
            WM_NCDESTROY => {
                if let Some(mut refl) = st.reflection.take() {
                    refl.detach();
                }
                RemoveWindowSubclass(hwnd, edit_subclass_proc, u_id_subclass);
                let _ = default_registry().unregister_by_hwnd(hwnd);
                let boxed = Box::from_raw(state_ptr);
                if !boxed.in_design_mode {
                    host::notify_unit_destroyed(boxed.form_id, boxed.unit_id);
                }
                drop(boxed);
                DefSubclassProc(hwnd, msg, wparam, lparam)
            }
            _ => DefSubclassProc(hwnd, msg, wparam, lparam),
        }
    }));
    res.unwrap_or_else(|_| DefSubclassProc(hwnd, msg, wparam, lparam))
}

fn state_mut<'a>(h_unit: HUnit) -> Option<&'a mut RustEditState> {
    let p = default_registry().find_unit(h_unit) as *mut RustEditState;
    if p.is_null() {
        None
    } else {
        Some(unsafe { &mut *p })
    }
}

pub unsafe extern "system" fn create_rust_edit(
    all_data: *mut Byte,
    all_data_size: i32,
    style: Dword,
    parent_wnd: Handle,
    id: u32,
    _menu: Handle,
    x: i32,
    y: i32,
    cx: i32,
    cy: i32,
    win_form_id: Dword,
    unit_id: Dword,
    _design_wnd: Handle,
    in_design_mode: Bool,
) -> HUnit {
    let res = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        ensure_common_controls();
        let props = if !all_data.is_null() && all_data_size > 0 {
            let slice = core::slice::from_raw_parts(all_data, all_data_size as usize);
            RustEditProps::from_bytes(slice)
        } else {
            RustEditProps::default()
        };

        let mut wnd_style = style | WS_CHILD | WS_CLIPSIBLINGS | WS_TABSTOP | ES_LEFT | ES_NOHIDESEL;
        if in_design_mode != 0 {
            wnd_style |= WS_VISIBLE;
        }
        if props.multiline {
            wnd_style |= ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL | ES_WANTRETURN;
        } else {
            wnd_style |= ES_AUTOHSCROLL;
        }
        if props.read_only {
            wnd_style |= ES_READONLY;
        }

        let class_w = to_wide_nul("Edit");
        let text_w = to_wide_nul(&props.text);
        let hinst = current_module_from_addr(create_rust_edit as *const c_void);
        let hwnd = CreateWindowExW(
            WS_EX_CLIENTEDGE,
            class_w.as_ptr(),
            text_w.as_ptr(),
            wnd_style,
            x,
            y,
            cx.max(1),
            cy.max(1),
            parent_wnd,
            id as usize as HMENU,
            hinst,
            ptr::null_mut(),
        );
        if hwnd.is_null() {
            return 0;
        }

        let face_w = to_wide_nul("Microsoft YaHei UI");
        let font = ScopedGdiObj(CreateFontW(
            -13,
            0,
            0,
            0,
            FW_NORMAL,
            0,
            0,
            0,
            DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS,
            CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY,
            DEFAULT_PITCH | FF_DONTCARE,
            face_w.as_ptr(),
        ));
        if !font.0.is_null() {
            let _ = SendMessageW(hwnd, WM_SETFONT, font.0 as WPARAM, 1);
        }

        let state = Box::new(RustEditState::new(
            hwnd,
            win_form_id,
            unit_id,
            in_design_mode != 0,
            props,
            font,
        ));
        let state_ptr = Box::into_raw(state);

        if SetWindowSubclass(
            hwnd,
            edit_subclass_proc,
            EDIT_SUBCLASS_ID,
            state_ptr as DWORD_PTR,
        ) == 0
        {
            drop(Box::from_raw(state_ptr));
            DestroyWindow(hwnd);
            return 0;
        }

        (*state_ptr).reflection = Some(attach_child_reflection(hwnd, parent_wnd));
        (*state_ptr).apply_runtime_edit_props();
        (*state_ptr).initializing = false;

        let hunit = wrap_hwnd_or_fallback_with_id(
            hwnd,
            state_ptr as *mut c_void,
            EDIT_KIND_TAG,
            win_form_id,
            unit_id,
        );
        if hunit == 0 {
            DestroyWindow(hwnd);
            return 0;
        }
        hunit
    }));
    res.unwrap_or(0)
}

pub unsafe extern "system" fn property_update_ui_rust_edit(
    h_unit: HUnit,
    property_index: i32,
) -> Bool {
    if state_mut(h_unit).is_some() && (0..=7).contains(&property_index) {
        1
    } else {
        0
    }
}

pub unsafe extern "system" fn notify_property_changed_rust_edit(
    h_unit: HUnit,
    property_index: i32,
    property_value: *mut UnitPropertyValue,
    _tip_text: *mut *mut c_char,
) -> Bool {
    if property_value.is_null() {
        return 0;
    }
    let Some(st) = state_mut(h_unit) else {
        return 0;
    };
    let val = *property_value;
    match property_index {
        0 => {
            let s = if val.text.is_null() {
                String::new()
            } else {
                CStr::from_ptr(val.text).to_string_lossy().into_owned()
            };
            st.set_text(s);
            0
        }
        1 => {
            let s = if val.text.is_null() {
                String::new()
            } else {
                CStr::from_ptr(val.text).to_string_lossy().into_owned()
            };
            st.set_placeholder(s);
            0
        }
        2 => {
            st.props.text_color = val.color;
            if !st.hwnd.is_null() && win32::IsWindow(st.hwnd) != 0 {
                InvalidateRect(st.hwnd, ptr::null(), 1);
            }
            0
        }
        3 => {
            st.set_bg_color(val.color);
            0
        }
        4 => {
            st.props.read_only = val.bool_val != 0;
            if !st.hwnd.is_null() && win32::IsWindow(st.hwnd) != 0 {
                let _ = SendMessageW(
                    st.hwnd,
                    EM_SETREADONLY,
                    usize::from(st.props.read_only),
                    0,
                );
                InvalidateRect(st.hwnd, ptr::null(), 1);
            }
            0
        }
        5 => {
            st.props.password_mode = val.bool_val != 0;
            if !st.hwnd.is_null() && win32::IsWindow(st.hwnd) != 0 && !st.props.multiline {
                let ch = if st.props.password_mode {
                    PASSWORD_BULLET_CHAR
                } else {
                    0
                };
                let _ = SendMessageW(st.hwnd, EM_SETPASSWORDCHAR, ch, 0);
                InvalidateRect(st.hwnd, ptr::null(), 1);
            }
            0
        }
        6 => {
            st.props.max_length = val.int_val.max(0);
            if !st.hwnd.is_null() && win32::IsWindow(st.hwnd) != 0 {
                let _ = SendMessageW(
                    st.hwnd,
                    EM_LIMITTEXT,
                    st.props.max_length as WPARAM,
                    0,
                );
            }
            0
        }
        7 => {
            let new_multi = val.bool_val != 0;
            let changed = new_multi != st.props.multiline;
            st.props.multiline = new_multi;
            if changed { 1 } else { 0 } // Request window recreate when multiline changes
        }
        _ => 0,
    }
}

pub unsafe extern "system" fn get_property_data_rust_edit(
    h_unit: HUnit,
    property_index: i32,
    property_value: *mut UnitPropertyValue,
) -> Bool {
    if property_value.is_null() {
        return 0;
    }
    let Some(st) = state_mut(h_unit) else {
        return 0;
    };
    let out = &mut *property_value;
    match property_index {
        0 => {
            st.sync_text_from_hwnd();
            out.text = st.text_cstr.as_ptr() as *mut c_char;
            1
        }
        1 => {
            out.text = st.placeholder_cstr.as_ptr() as *mut c_char;
            1
        }
        2 => {
            out.color = st.props.text_color;
            1
        }
        3 => {
            out.color = st.props.bg_color;
            1
        }
        4 => {
            out.bool_val = i32::from(st.props.read_only);
            1
        }
        5 => {
            out.bool_val = i32::from(st.props.password_mode);
            1
        }
        6 => {
            out.int_val = st.props.max_length;
            1
        }
        7 => {
            out.bool_val = i32::from(st.props.multiline);
            1
        }
        _ => 0,
    }
}

pub unsafe extern "system" fn get_all_property_data_rust_edit(h_unit: HUnit) -> Handle {
    let Some(st) = state_mut(h_unit) else {
        return ptr::null_mut();
    };
    st.sync_text_from_hwnd();
    st.props.to_writer().to_hglobal()
}

pub unsafe extern "system" fn is_need_this_key_rust_edit(h_unit: HUnit, key: Word) -> Bool {
    let Some(st) = state_mut(h_unit) else {
        return 0;
    };
    if key as WPARAM == VK_RETURN && st.props.multiline {
        1
    } else {
        0
    }
}

pub unsafe extern "system" fn lang_cnv_rust_edit(
    all_data: *mut Byte,
    all_data_size: *mut i32,
    fn_cnv: Option<PfnCnv>,
    param: isize,
) -> Handle {
    let in_size = if all_data_size.is_null() {
        0
    } else {
        *all_data_size
    };
    let slice = if !all_data.is_null() && in_size > 0 {
        core::slice::from_raw_parts(all_data, in_size as usize)
    } else {
        &[]
    };
    let mut props = RustEditProps::from_bytes(slice);
    lang_cnv_string(&mut props.text, fn_cnv, param, 0);
    lang_cnv_string(&mut props.placeholder, fn_cnv, param, 0);
    let writer = props.to_writer();
    if !all_data_size.is_null() {
        *all_data_size = writer.as_slice().len() as i32;
    }
    writer.to_hglobal()
}

pub fn append_text_impl(unit: UnitRef, text: &str) {
    let hwnd = edk::ui::resolve_unit_hwnd(unit);
    if hwnd.is_null() || unsafe { IsWindow(hwnd) } == 0 {
        return;
    }
    let wide = to_wide_nul(text);
    unsafe {
        let len = GetWindowTextLengthW(hwnd).max(0) as WPARAM;
        let _ = SendMessageW(hwnd, EM_SETSEL, len, len as LPARAM);
        let _ = SendMessageW(hwnd, EM_REPLACESEL, 0, wide.as_ptr() as LPARAM);
    }
}

pub fn clear_text_impl(unit: UnitRef) {
    let hwnd = edk::ui::resolve_unit_hwnd(unit);
    if hwnd.is_null() || unsafe { IsWindow(hwnd) } == 0 {
        return;
    }
    unsafe {
        let _ = set_window_text_utf8(hwnd, "");
    }
}
