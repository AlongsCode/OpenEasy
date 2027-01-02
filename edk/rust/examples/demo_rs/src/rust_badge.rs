//! Win32 自绘组件示例："Rust徽章"（`RustBadge`，直接调用 Win32 GDI）。

#[cfg(windows)]
use core::ffi::{c_char, c_void, CStr};
use core::ptr;
#[cfg(windows)]
use std::ffi::CString;

#[cfg(windows)]
use edk::abi::{
    Bool, Byte, HUnit, Handle, InterfaceId, PfnCnv, PfnInterface, UnitPropertyValue,
};
use edk::abi::{DataTypeState, Dword, EventInfo2, LibDataTypeInfo, PropertyKind, UnitProperty};
#[cfg(windows)]
use edk::props::lang_cnv_string;
use edk::props::{PropReader, PropWriter};
use edk::ui::HOST_PUBLIC_PROPS;
use edk::{cstr, edk_event2, edk_unit_interface, edk_unit_prop};

pub const RUST_BADGE_BMP_ID: Dword = 1001;
const PROP_ARCHIVE_VERSION: u32 = 1;
const DEFAULT_CAPTION: &str = "Rust徽章 🦀";
const DEFAULT_BG_COLOR: u32 = 0x0024_58E4; // RGB(228, 88, 36) Rust orange
const DEFAULT_TEXT_COLOR: u32 = 0x00FF_FFFF; // White
const DEFAULT_CORNER_RADIUS: i32 = 10;

/// Serializable property block for `RustBadge`.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct RustBadgeProps {
    pub caption: String,
    pub bg_color: u32,
    pub text_color: u32,
    pub corner_radius: i32,
}

impl Default for RustBadgeProps {
    fn default() -> Self {
        Self {
            caption: DEFAULT_CAPTION.to_string(),
            bg_color: DEFAULT_BG_COLOR,
            text_color: DEFAULT_TEXT_COLOR,
            corner_radius: DEFAULT_CORNER_RADIUS,
        }
    }
}

impl RustBadgeProps {
    pub fn from_bytes(bytes: &[u8]) -> Self {
        if bytes.is_empty() {
            return Self::default();
        }
        let mut r = PropReader::new(bytes);
        let ver = match r.read_u32() {
            Some(v) if v >= 1 => v,
            _ => return Self::default(),
        };
        let _ = ver;
        let caption = r.read_utf8_string().unwrap_or_else(|| DEFAULT_CAPTION.to_string());
        let bg_color = r.read_u32().unwrap_or(DEFAULT_BG_COLOR);
        let text_color = r.read_u32().unwrap_or(DEFAULT_TEXT_COLOR);
        let corner_radius = r.read_i32().unwrap_or(DEFAULT_CORNER_RADIUS).clamp(0, 64);
        Self {
            caption,
            bg_color,
            text_color,
            corner_radius,
        }
    }

    pub fn to_writer(&self) -> PropWriter {
        let mut w = PropWriter::with_capacity(64 + self.caption.len());
        w.write_u32(PROP_ARCHIVE_VERSION);
        w.write_utf8_string(&self.caption);
        w.write_u32(self.bg_color);
        w.write_u32(self.text_color);
        w.write_i32(self.corner_radius);
        w
    }
}

static RUST_BADGE_PROPS: [UnitProperty; 12] = [
    HOST_PUBLIC_PROPS[0],
    HOST_PUBLIC_PROPS[1],
    HOST_PUBLIC_PROPS[2],
    HOST_PUBLIC_PROPS[3],
    HOST_PUBLIC_PROPS[4],
    HOST_PUBLIC_PROPS[5],
    HOST_PUBLIC_PROPS[6],
    HOST_PUBLIC_PROPS[7],
    edk_unit_prop!(
        "标题",
        "Caption",
        "显示在徽章中央的 UTF-8 文本（支持 Emoji）",
        PropertyKind::TEXT
    ),
    edk_unit_prop!(
        "背景颜色",
        "BackColor",
        "徽章背景填充颜色",
        PropertyKind::COLOR_BACK
    ),
    edk_unit_prop!(
        "文本颜色",
        "TextColor",
        "徽章前景文字颜色",
        PropertyKind::COLOR
    ),
    edk_unit_prop!(
        "圆角半径",
        "CornerRadius",
        "徽章矩形圆角像素半径（0..64）",
        PropertyKind::INT
    ),
];

static RUST_BADGE_EVENTS: [EventInfo2; 1] = [edk_event2!(
    "被单击",
    "当用户在运行期单击该 Rust 徽章组件时触发"
)];

#[cfg(windows)]
mod win_impl {
    use super::*;
    use edk::host;
    use edk::ui::win32::{self, *};
    use edk::ui::{default_registry, to_wide_nul};
    use std::sync::Once;

    const BADGE_CLASS_NAME: &str = "_EDK_RS_RustBadge";
    const BADGE_KIND_TAG: u32 = 0x5253_4244; // 'RSBD'
    static REGISTER_CLASS_ONCE: Once = Once::new();

    struct RustBadgeState {
        hwnd: HWND,
        form_id: Dword,
        unit_id: Dword,
        in_design_mode: bool,
        props: RustBadgeProps,
        caption_cstr: CString,
    }

    impl RustBadgeState {
        fn new(
            hwnd: HWND,
            form_id: Dword,
            unit_id: Dword,
            in_design_mode: bool,
            props: RustBadgeProps,
        ) -> Self {
            let caption_cstr = make_cstring(&props.caption);
            Self {
                hwnd,
                form_id,
                unit_id,
                in_design_mode,
                props,
                caption_cstr,
            }
        }

        fn set_caption(&mut self, text: String) {
            self.caption_cstr = make_cstring(&text);
            self.props.caption = text;
        }
    }

    fn make_cstring(s: &str) -> CString {
        let clean: String = s.chars().filter(|&c| c != '\0').collect();
        CString::new(clean).unwrap_or_else(|_| CString::new("").unwrap())
    }

    fn darken_color(clr: COLORREF) -> COLORREF {
        let r = ((clr & 0xFF) * 3) / 4;
        let g = (((clr >> 8) & 0xFF) * 3) / 4;
        let b = (((clr >> 16) & 0xFF) * 3) / 4;
        (r & 0xFF) | ((g & 0xFF) << 8) | ((b & 0xFF) << 16)
    }

    fn ensure_badge_class() -> HMODULE {
        let hinst = unsafe { current_module_from_addr(rust_badge_wnd_proc as *const c_void) };
        REGISTER_CLASS_ONCE.call_once(|| unsafe {
            let class_w = to_wide_nul(BADGE_CLASS_NAME);
            let wc = WNDCLASSEXW {
                cb_size: core::mem::size_of::<WNDCLASSEXW>() as UINT,
                style: CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS,
                lpfn_wnd_proc: Some(rust_badge_wnd_proc),
                cb_cls_extra: 0,
                cb_wnd_extra: 0,
                h_instance: hinst,
                h_icon: ptr::null_mut(),
                h_cursor: LoadCursorW(ptr::null_mut(), IDC_HAND_ID as *const u16),
                hbr_background: ptr::null_mut(),
                lpsz_menu_name: ptr::null(),
                lpsz_class_name: class_w.as_ptr(),
                h_icon_sm: ptr::null_mut(),
            };
            let _ = RegisterClassExW(&wc);
        });
        hinst
    }

    unsafe fn paint_badge(hwnd: HWND, hdc: HDC, state: Option<&RustBadgeState>) {
        let mut rc = RECT::default();
        GetClientRect(hwnd, &mut rc);
        if rc.right <= rc.left || rc.bottom <= rc.top {
            return;
        }

        let (caption, bg_raw, fg_raw, radius) = match state {
            Some(st) => (
                st.props.caption.as_str(),
                st.props.bg_color,
                st.props.text_color,
                st.props.corner_radius,
            ),
            None => (
                DEFAULT_CAPTION,
                DEFAULT_BG_COLOR,
                DEFAULT_TEXT_COLOR,
                DEFAULT_CORNER_RADIUS,
            ),
        };

        let bg = if (bg_raw & 0xFF00_0000) != 0 {
            DEFAULT_BG_COLOR
        } else {
            bg_raw & 0x00FF_FFFF
        };
        let fg = if (fg_raw & 0xFF00_0000) != 0 {
            DEFAULT_TEXT_COLOR
        } else {
            fg_raw & 0x00FF_FFFF
        };

        // Paint outer margin with neutral dialog face color
        let outer_brush = ScopedGdiObj(CreateSolidBrush(0x00F0_F0F0));
        FillRect(hdc, &rc, outer_brush.0);

        // Draw rounded badge pill
        let fill_brush = ScopedGdiObj(CreateSolidBrush(bg));
        let border_pen = ScopedGdiObj(CreatePen(PS_SOLID, 1, darken_color(bg)));
        let old_brush = SelectObject(hdc, fill_brush.0);
        let old_pen = SelectObject(hdc, border_pen.0);

        let diam = (radius.clamp(0, 64)) * 2;
        RoundRect(
            hdc,
            rc.left + 1,
            rc.top + 1,
            (rc.right - 1).max(rc.left + 2),
            (rc.bottom - 1).max(rc.top + 2),
            diam,
            diam,
        );

        // Draw centered UTF-8 / Emoji caption
        let face_w = to_wide_nul("Microsoft YaHei UI");
        let font = ScopedGdiObj(CreateFontW(
            -13,
            0,
            0,
            0,
            FW_SEMIBOLD,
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
        let old_font = if !font.0.is_null() {
            SelectObject(hdc, font.0)
        } else {
            ptr::null_mut()
        };

        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, fg);

        let mut text_rc = RECT {
            left: rc.left + 4,
            top: rc.top + 2,
            right: (rc.right - 4).max(rc.left + 4),
            bottom: (rc.bottom - 2).max(rc.top + 2),
        };
        let text_w = to_wide_nul(caption);
        DrawTextW(
            hdc,
            text_w.as_ptr(),
            (text_w.len().saturating_sub(1)) as i32,
            &mut text_rc,
            DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS,
        );

        if !old_font.is_null() {
            SelectObject(hdc, old_font);
        }
        SelectObject(hdc, old_pen);
        SelectObject(hdc, old_brush);
    }

    unsafe extern "system" fn rust_badge_wnd_proc(
        hwnd: HWND,
        msg: UINT,
        wparam: WPARAM,
        lparam: LPARAM,
    ) -> LRESULT {
        let res = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| match msg {
            WM_ERASEBKGND => 1,
            WM_PAINT => {
                let mut ps = PAINTSTRUCT::default();
                let hdc = BeginPaint(hwnd, &mut ps);
                if !hdc.is_null() {
                    let ptr = get_window_user_data(hwnd) as *const RustBadgeState;
                    paint_badge(hwnd, hdc, ptr.as_ref());
                }
                EndPaint(hwnd, &ps);
                0
            }
            WM_PRINTCLIENT => {
                let hdc = wparam as HDC;
                if !hdc.is_null() {
                    let ptr = get_window_user_data(hwnd) as *const RustBadgeState;
                    paint_badge(hwnd, hdc, ptr.as_ref());
                }
                0
            }
            WM_LBUTTONUP => {
                let ptr = get_window_user_data(hwnd) as *const RustBadgeState;
                if let Some(st) = ptr.as_ref() {
                    if !st.in_design_mode {
                        let _ = host::fire_unit_event(st.form_id, st.unit_id, 0);
                    }
                }
                DefWindowProcW(hwnd, msg, wparam, lparam)
            }
            WM_NCDESTROY => {
                let _ = default_registry().unregister_by_hwnd(hwnd);
                let raw = set_window_user_data(hwnd, 0) as *mut RustBadgeState;
                if !raw.is_null() {
                    let boxed = Box::from_raw(raw);
                    if !boxed.in_design_mode {
                        host::notify_unit_destroyed(boxed.form_id, boxed.unit_id);
                    }
                    drop(boxed);
                }
                DefWindowProcW(hwnd, msg, wparam, lparam)
            }
            _ => DefWindowProcW(hwnd, msg, wparam, lparam),
        }));
        res.unwrap_or_else(|_| DefWindowProcW(hwnd, msg, wparam, lparam))
    }

    fn state_mut<'a>(h_unit: HUnit) -> Option<&'a mut RustBadgeState> {
        let p = default_registry().find_unit(h_unit) as *mut RustBadgeState;
        if p.is_null() {
            None
        } else {
            Some(unsafe { &mut *p })
        }
    }

    pub unsafe extern "system" fn create_rust_badge(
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
            let hinst = ensure_badge_class();
            let props = if !all_data.is_null() && all_data_size > 0 {
                let slice = core::slice::from_raw_parts(all_data, all_data_size as usize);
                RustBadgeProps::from_bytes(slice)
            } else {
                RustBadgeProps::default()
            };

            let mut wnd_style = style | WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN;
            if in_design_mode != 0 {
                wnd_style |= WS_VISIBLE;
            }
            let class_w = to_wide_nul(BADGE_CLASS_NAME);
            let title_w = to_wide_nul(&props.caption);
            let hwnd = CreateWindowExW(
                0,
                class_w.as_ptr(),
                title_w.as_ptr(),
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

            let state = Box::new(RustBadgeState::new(
                hwnd,
                win_form_id,
                unit_id,
                in_design_mode != 0,
                props,
            ));
            let state_ptr = Box::into_raw(state);
            set_window_user_data(hwnd, state_ptr as isize);

            let hunit = default_registry().register_with_hwnd(
                hwnd,
                state_ptr as *mut c_void,
                BADGE_KIND_TAG,
            );
            if hunit == 0 {
                DestroyWindow(hwnd);
                return 0;
            }
            hunit
        }));
        res.unwrap_or(0)
    }

    pub unsafe extern "system" fn property_update_ui_rust_badge(
        h_unit: HUnit,
        property_index: i32,
    ) -> Bool {
        if state_mut(h_unit).is_some() && (0..=3).contains(&property_index) {
            1
        } else {
            0
        }
    }

    pub unsafe extern "system" fn notify_property_changed_rust_badge(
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
                let text = if val.text.is_null() {
                    String::new()
                } else {
                    CStr::from_ptr(val.text).to_string_lossy().into_owned()
                };
                st.set_caption(text);
            }
            1 => st.props.bg_color = val.color,
            2 => st.props.text_color = val.color,
            3 => st.props.corner_radius = val.int_val.clamp(0, 64),
            _ => return 0,
        }
        if !st.hwnd.is_null() && win32::IsWindow(st.hwnd) != 0 {
            InvalidateRect(st.hwnd, ptr::null(), 1);
        }
        0 // No window recreate required
    }

    pub unsafe extern "system" fn get_property_data_rust_badge(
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
                out.text = st.caption_cstr.as_ptr() as *mut c_char;
                1
            }
            1 => {
                out.color = st.props.bg_color;
                1
            }
            2 => {
                out.color = st.props.text_color;
                1
            }
            3 => {
                out.int_val = st.props.corner_radius;
                1
            }
            _ => 0,
        }
    }

    pub unsafe extern "system" fn get_all_property_data_rust_badge(h_unit: HUnit) -> Handle {
        let Some(st) = state_mut(h_unit) else {
            return ptr::null_mut();
        };
        st.props.to_writer().to_hglobal()
    }

    pub unsafe extern "system" fn lang_cnv_rust_badge(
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
        let mut props = RustBadgeProps::from_bytes(slice);
        lang_cnv_string(&mut props.caption, fn_cnv, param, 0);
        let writer = props.to_writer();
        if !all_data_size.is_null() {
            *all_data_size = writer.as_slice().len() as i32;
        }
        writer.to_hglobal()
    }
}

edk_unit_interface! {
    pub fn get_interface_rust_badge,
    stem = demo_rs,
    eg = RustBadge,
    |id| {
        #[cfg(windows)]
        {
            match id {
                InterfaceId::CREATE_UNIT => Some(core::mem::transmute::<
                    edk::abi::PfnCreateUnit,
                    PfnInterface,
                >(win_impl::create_rust_badge)),
                InterfaceId::PROPERTY_UPDATE_UI => Some(core::mem::transmute::<
                    edk::abi::PfnPropertyUpdateUi,
                    PfnInterface,
                >(win_impl::property_update_ui_rust_badge)),
                InterfaceId::NOTIFY_PROPERTY_CHANGED => Some(core::mem::transmute::<
                    edk::abi::PfnNotifyPropertyChanged,
                    PfnInterface,
                >(win_impl::notify_property_changed_rust_badge)),
                InterfaceId::GET_ALL_PROPERTY_DATA => Some(core::mem::transmute::<
                    edk::abi::PfnGetAllPropertyData,
                    PfnInterface,
                >(win_impl::get_all_property_data_rust_badge)),
                InterfaceId::GET_PROPERTY_DATA => Some(core::mem::transmute::<
                    edk::abi::PfnGetPropertyData,
                    PfnInterface,
                >(win_impl::get_property_data_rust_badge)),
                InterfaceId::LANG_CNV => Some(core::mem::transmute::<
                    edk::abi::PfnLangCnv,
                    PfnInterface,
                >(win_impl::lang_cnv_rust_badge)),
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
const RUST_BADGE_STATE: DataTypeState =
    DataTypeState(DataTypeState::OS_WIN.raw() | DataTypeState::WINDOW_UNIT.raw());

#[cfg(not(windows))]
const RUST_BADGE_STATE: DataTypeState = DataTypeState(
    DataTypeState::OS_WIN.raw() | DataTypeState::WINDOW_UNIT.raw() | DataTypeState::HIDDEN.raw(),
);

/// `LIB_DATA_TYPE_INFO` descriptor for `"Rust徽章"` (`RustBadge`, local type index 2).
pub const RUST_BADGE_TYPE: LibDataTypeInfo = LibDataTypeInfo {
    name: cstr!("Rust徽章"),
    eg_name: cstr!("RustBadge"),
    explain: cstr!("基于 Rust + Win32 GDI 实现的可视化圆角徽章组件（支持 UTF-8/Emoji 与单击事件）"),
    cmd_count: 0,
    cmds_index: ptr::null(),
    state: RUST_BADGE_STATE,
    unit_bmp_id: RUST_BADGE_BMP_ID,
    event_count: RUST_BADGE_EVENTS.len() as i32,
    event_begin: RUST_BADGE_EVENTS.as_ptr(),
    property_count: RUST_BADGE_PROPS.len() as i32,
    property_begin: RUST_BADGE_PROPS.as_ptr(),
    get_interface: Some(get_interface_rust_badge),
    element_count: 0,
    element_begin: ptr::null(),
};
