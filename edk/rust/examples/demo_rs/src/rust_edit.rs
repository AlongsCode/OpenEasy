//! 原生 Win32 `"Edit"` 组件包装示例："Rust编辑框"（`RustEditBox`）。
//! 使用 `wrap_hwnd_or_fallback_with_id`、`SetWindowSubclass` 与自适应消息反射。

use core::ffi::{c_char, c_void, CStr};
use core::ptr;
use std::ffi::CString;

use edk::abi::{
    Bool, Byte, DataTypeState, Dword, EventInfo2, HUnit, Handle, InterfaceId, LibDataTypeInfo,
    PfnCnv, PfnInterface, PropertyKind, UnitProperty, UnitPropertyValue, UnitRef, Word,
};
use edk::props::{lang_cnv_string, PropReader, PropWriter};
use edk::ui::HOST_PUBLIC_PROPS;
use edk::{cstr, edk_cmd, edk_event2, edk_unit_interface, edk_unit_prop};

pub const RUST_EDIT_BMP_ID: Dword = 1002;
const PROP_ARCHIVE_VERSION: u32 = 1;
pub const CLR_DEFAULT: u32 = 0xFF00_0000;
const DEFAULT_PLACEHOLDER: &str = "请输入内容...";
const PASSWORD_BULLET_CHAR: usize = 0x25CF; // Unicode '●'

/// Serializable property block for `RustEditBox`.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct RustEditProps {
    pub text: String,
    pub placeholder: String,
    pub text_color: u32,
    pub bg_color: u32,
    pub read_only: bool,
    pub password_mode: bool,
    pub max_length: i32,
    pub multiline: bool,
}

impl Default for RustEditProps {
    fn default() -> Self {
        Self {
            text: String::new(),
            placeholder: DEFAULT_PLACEHOLDER.to_string(),
            text_color: CLR_DEFAULT,
            bg_color: CLR_DEFAULT,
            read_only: false,
            password_mode: false,
            max_length: 0,
            multiline: false,
        }
    }
}

impl RustEditProps {
    pub fn from_bytes(bytes: &[u8]) -> Self {
        if bytes.is_empty() {
            return Self::default();
        }
        let mut r = PropReader::new(bytes);
        match r.read_u32() {
            Some(v) if v >= 1 => {}
            _ => return Self::default(),
        }
        let text = r.read_utf8_string().unwrap_or_default();
        let placeholder = r
            .read_utf8_string()
            .unwrap_or_else(|| DEFAULT_PLACEHOLDER.to_string());
        let text_color = r.read_u32().unwrap_or(CLR_DEFAULT);
        let bg_color = r.read_u32().unwrap_or(CLR_DEFAULT);
        let read_only = r.read_u8().unwrap_or(0) != 0;
        let password_mode = r.read_u8().unwrap_or(0) != 0;
        let max_length = r.read_i32().unwrap_or(0).max(0);
        let multiline = r.read_u8().unwrap_or(0) != 0;
        Self {
            text,
            placeholder,
            text_color,
            bg_color,
            read_only,
            password_mode,
            max_length,
            multiline,
        }
    }

    pub fn to_writer(&self) -> PropWriter {
        let mut w = PropWriter::with_capacity(64 + self.text.len() + self.placeholder.len());
        w.write_u32(PROP_ARCHIVE_VERSION);
        w.write_utf8_string(&self.text);
        w.write_utf8_string(&self.placeholder);
        w.write_u32(self.text_color);
        w.write_u32(self.bg_color);
        w.write_u8(u8::from(self.read_only));
        w.write_u8(u8::from(self.password_mode));
        w.write_i32(self.max_length.max(0));
        w.write_u8(u8::from(self.multiline));
        w
    }
}

static RUST_EDIT_PROPS: [UnitProperty; 16] = [
    HOST_PUBLIC_PROPS[0],
    HOST_PUBLIC_PROPS[1],
    HOST_PUBLIC_PROPS[2],
    HOST_PUBLIC_PROPS[3],
    HOST_PUBLIC_PROPS[4],
    HOST_PUBLIC_PROPS[5],
    HOST_PUBLIC_PROPS[6],
    HOST_PUBLIC_PROPS[7],
    edk_unit_prop!(
        "内容",
        "Text",
        "编辑框当前 UTF-8 文本内容（支持 Emoji）",
        PropertyKind::TEXT
    ),
    edk_unit_prop!(
        "提示文本",
        "Placeholder",
        "内容为空时显示的占位提示文本（EM_SETCUEBANNER）",
        PropertyKind::TEXT
    ),
    edk_unit_prop!(
        "文本颜色",
        "TextColor",
        "前景文字颜色（支持可编辑与只读状态）",
        PropertyKind::COLOR
    ),
    edk_unit_prop!(
        "背景颜色",
        "BackColor",
        "背景填充颜色（支持可编辑与只读状态）",
        PropertyKind::COLOR_BACK
    ),
    edk_unit_prop!(
        "是否只读",
        "ReadOnly",
        "为真时禁止用户编辑内容（EM_SETREADONLY）",
        PropertyKind::BOOL
    ),
    edk_unit_prop!(
        "密码模式",
        "PasswordMode",
        "为真时以 Unicode 圆点 '●' (U+25CF) 掩码显示内容",
        PropertyKind::BOOL
    ),
    edk_unit_prop!(
        "最大长度",
        "MaxLength",
        "允许输入的最大字符数（0 表示使用系统默认上限）",
        PropertyKind::INT
    ),
    edk_unit_prop!(
        "多行模式",
        "MultiLine",
        "为真时启用多行编辑与垂直滚动条（修改后重建窗口）",
        PropertyKind::BOOL
    ),
];

static RUST_EDIT_EVENTS: [EventInfo2; 2] = [
    edk_event2!("内容被改变", "当编辑框内的文本内容发生变化时触发（EN_CHANGE）"),
    edk_event2!("回车被按下", "单行运行模式下按下回车键（VK_RETURN）时触发"),
];

/// Command indices in `demo_rs` belonging to type `3` (`Rust编辑框`):
/// `[8]` = `追加文本` (`demo_rs_fnEditAppend`), `[9]` = `清空内容` (`demo_rs_fnEditClear`).
static RUST_EDIT_CMD_INDICES: [i32; 2] = [8, 9];

#[cfg(windows)]
mod win_impl {
    use super::*;
    use edk::host;
    use edk::ui::win32::{self, *};
    use edk::ui::{default_registry, to_wide_nul, wrap_hwnd_or_fallback_with_id};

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

            if SetWindowSubclass(hwnd, edit_subclass_proc, EDIT_SUBCLASS_ID, state_ptr as DWORD_PTR)
                == 0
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
                    let _ = SendMessageW(st.hwnd, EM_SETREADONLY, usize::from(st.props.read_only), 0);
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
}

// ============================================================================
// Member Methods (Slots [8] and [9], bound to local type index 3 `Rust编辑框`)
// ============================================================================

/// [8] `Rust编辑框.追加文本 (append_text)` — appends UTF-8 text via `EM_SETSEL` + `EM_REPLACESEL`.
#[edk_cmd(
    name = "追加文本",
    eg = "append_text",
    explain = "向 Rust 编辑框末尾追加指定 UTF-8 文本并触发内容被改变事件",
    symbol = "demo_rs_fnEditAppend",
    owner_type = 3
)]
pub fn edit_append(
    unit: UnitRef,
    #[arg(name = "欲追加文本", explain = "要追加到编辑框末尾的 UTF-8 文本")] text: &str,
) {
    #[cfg(windows)]
    win_impl::append_text_impl(unit, text);
    #[cfg(not(windows))]
    let _ = (unit, text);
}

/// [9] `Rust编辑框.清空内容 (clear_text)` — clears all text inside the `Rust编辑框`.
#[edk_cmd(
    name = "清空内容",
    eg = "clear_text",
    explain = "清空 Rust 编辑框中的全部文本内容",
    symbol = "demo_rs_fnEditClear",
    owner_type = 3
)]
pub fn edit_clear(unit: UnitRef) {
    #[cfg(windows)]
    win_impl::clear_text_impl(unit);
    #[cfg(not(windows))]
    let _ = unit;
}

// ============================================================================
// Component Interface & Descriptor (`_demo_rs_GetInterface_RustEditBox@4` / x64)
// ============================================================================

edk_unit_interface! {
    pub fn get_interface_rust_edit,
    stem = demo_rs,
    eg = RustEditBox,
    |id| {
        #[cfg(windows)]
        {
            match id {
                InterfaceId::CREATE_UNIT => Some(core::mem::transmute::<
                    edk::abi::PfnCreateUnit,
                    PfnInterface,
                >(win_impl::create_rust_edit)),
                InterfaceId::PROPERTY_UPDATE_UI => Some(core::mem::transmute::<
                    edk::abi::PfnPropertyUpdateUi,
                    PfnInterface,
                >(win_impl::property_update_ui_rust_edit)),
                InterfaceId::NOTIFY_PROPERTY_CHANGED => Some(core::mem::transmute::<
                    edk::abi::PfnNotifyPropertyChanged,
                    PfnInterface,
                >(win_impl::notify_property_changed_rust_edit)),
                InterfaceId::GET_ALL_PROPERTY_DATA => Some(core::mem::transmute::<
                    edk::abi::PfnGetAllPropertyData,
                    PfnInterface,
                >(win_impl::get_all_property_data_rust_edit)),
                InterfaceId::GET_PROPERTY_DATA => Some(core::mem::transmute::<
                    edk::abi::PfnGetPropertyData,
                    PfnInterface,
                >(win_impl::get_property_data_rust_edit)),
                InterfaceId::IS_NEED_THIS_KEY => Some(core::mem::transmute::<
                    edk::abi::PfnIsNeedThisKey,
                    PfnInterface,
                >(win_impl::is_need_this_key_rust_edit)),
                InterfaceId::LANG_CNV => Some(core::mem::transmute::<
                    edk::abi::PfnLangCnv,
                    PfnInterface,
                >(win_impl::lang_cnv_rust_edit)),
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

#[cfg(windows)]
const RUST_EDIT_STATE: DataTypeState =
    DataTypeState(DataTypeState::OS_WIN.raw() | DataTypeState::WINDOW_UNIT.raw());

#[cfg(not(windows))]
const RUST_EDIT_STATE: DataTypeState = DataTypeState(
    DataTypeState::OS_WIN.raw() | DataTypeState::WINDOW_UNIT.raw() | DataTypeState::HIDDEN.raw(),
);

/// `LIB_DATA_TYPE_INFO` descriptor for `"Rust编辑框"` (`RustEditBox`, local type index 3).
pub const RUST_EDIT_TYPE: LibDataTypeInfo = LibDataTypeInfo {
    name: cstr!("Rust编辑框"),
    eg_name: cstr!("RustEditBox"),
    explain: cstr!("基于原生 Win32 Edit + SetWindowSubclass + 自适应消息反射封装的 Rust 编辑框组件"),
    cmd_count: RUST_EDIT_CMD_INDICES.len() as i32,
    cmds_index: RUST_EDIT_CMD_INDICES.as_ptr(),
    state: RUST_EDIT_STATE,
    unit_bmp_id: RUST_EDIT_BMP_ID,
    event_count: RUST_EDIT_EVENTS.len() as i32,
    event_begin: RUST_EDIT_EVENTS.as_ptr(),
    property_count: RUST_EDIT_PROPS.len() as i32,
    property_begin: RUST_EDIT_PROPS.as_ptr(),
    get_interface: Some(get_interface_rust_edit),
    element_count: 0,
    element_begin: ptr::null(),
};
