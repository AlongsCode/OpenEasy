//! 数据类型 8「分组框」 (GroupBox)
//! x86+x64 safe, exact `CPIGroupBox v1` wire parity, UTF-8 `*W` caption, reflected
//! `WM_CTLCOLOR*`, custom background erase, `handle_container_reflect`, `LangCnv`,
//! and 12 automatic common events via `ui_host`.

use core::ffi::{c_char, c_void};
use core::ptr;

use edk::abi::*;

#[cfg(windows)]
use crate::runtime::ui_common::{
    self, w32, PropReader, PropWriter, ScopedHBrush, ScopedHFont, CLR_DEFAULT,
};
#[cfg(windows)]
use crate::runtime::ui_host;

#[cfg(windows)]
pub(crate) const GROUP_BOX_KIND_TAG: u32 = 0x4B00_0008;
#[cfg(windows)]
const BS_GROUPBOX: u32 = 0x0000_0007;

static PROPERTIES: [UnitProperty; 13] = edk::edk_host_public_props![
    edk::edk_unit_prop!("标题", "caption", PropertyKind::TEXT, PropertyState::OS_WINDOWS, "如果希望某一字符成为本分组框中第一个可停留焦点组件的访问键，可以在该字符前面加上一个 & 字符"),
    edk::edk_unit_prop!("对齐方式", "AlignMode", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "", "左边\0居中\0右边\0"),
    edk::edk_unit_prop!("文本颜色", "TextColor", PropertyKind::COLOR, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("背景颜色", "BackColor", PropertyKind::COLOR_BACK, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("字体", "font", PropertyKind::FONT, PropertyState::OS_WINDOWS, ""),
];

/// Exact `CPIGroupBox v1` wire layout (`krnl2.cpp:1987-2018`).
#[cfg(windows)]
#[derive(Clone, Debug, PartialEq, Eq)]
struct GroupBoxProps {
    alignment: i32,
    foreground: u32,
    background: u32,
    font: Vec<u8>,
    caption: String,
}

#[cfg(windows)]
impl Default for GroupBoxProps {
    fn default() -> Self {
        Self {
            alignment: 0,
            foreground: 0,
            background: CLR_DEFAULT,
            font: Vec::new(),
            caption: String::new(),
        }
    }
}

#[cfg(windows)]
impl GroupBoxProps {
    fn reset(&mut self) {
        *self = Self::default();
    }

    unsafe fn load_raw(&mut self, data: *const u8, size: i32) -> bool {
        self.reset();
        if data.is_null() || size <= 0 {
            return true;
        }
        let mut rd = PropReader::from_raw(data, size);
        let Some(version) = rd.read_u32() else {
            self.reset();
            return false;
        };
        if version > 1 {
            self.reset();
            return false;
        }
        if let Some(v) = rd.read_i32() {
            self.alignment = v;
        }
        if let Some(v) = rd.read_u32() {
            self.foreground = v;
        }
        if let Some(v) = rd.read_u32() {
            self.background = v;
        }
        if let Some(b) = rd.read_blob() {
            self.font = b;
        }
        if let Some(s) = rd.read_string(false) {
            self.caption = s;
        }
        if !rd.is_ok() {
            self.reset();
            return false;
        }
        true
    }

    fn save(&self, wr: &mut PropWriter) {
        wr.write_u32(1);
        wr.write_i32(self.alignment);
        wr.write_u32(self.foreground);
        wr.write_u32(self.background);
        wr.write_blob(&self.font);
        wr.write_string(&self.caption);
    }
}

#[cfg(windows)]
#[inline]
const fn horz_group_style(align: i32) -> u32 {
    match align {
        1 => w32::BS_CENTER,
        2 => w32::BS_RIGHT,
        _ => w32::BS_LEFT,
    }
}

#[cfg(windows)]
struct GroupBoxState {
    hwnd: Handle,
    props: GroupBoxProps,
    caption_cache: Vec<u8>,
    font_handle: ScopedHFont,
    bg_brush: ScopedHBrush,
}

#[cfg(windows)]
impl GroupBoxState {
    fn rebuild_bg_brush(&mut self) {
        let clr = ui_common::resolve_back_color(self.props.background);
        self.bg_brush.reset(unsafe { w32::CreateSolidBrush(clr) });
    }

    fn apply_font(&mut self) {
        if self.hwnd.is_null() || unsafe { w32::IsWindow(self.hwnd) } == 0 {
            return;
        }
        unsafe {
            let def_font = w32::GetStockObject(w32::DEFAULT_GUI_FONT);
            w32::SendMessageW(self.hwnd, w32::WM_SETFONT, def_font as usize, 0);
        }
        let hf = ui_common::create_font_from_bytes(&self.props.font);
        self.font_handle.reset(hf);
        if self.font_handle.is_valid() {
            unsafe {
                w32::SendMessageW(
                    self.hwnd,
                    w32::WM_SETFONT,
                    self.font_handle.get() as usize,
                    1,
                );
            }
        }
        unsafe {
            w32::InvalidateRect(self.hwnd, ptr::null(), 1);
        }
    }
}

#[cfg(windows)]
unsafe fn group_box_msg_handler(
    state_ptr: *mut c_void,
    hwnd: Handle,
    msg: u32,
    wparam: usize,
    lparam: isize,
) -> Option<isize> {
    // Container reflection for children hosted inside this GroupBox
    if let Some(lr) = ui_common::handle_container_reflect(hwnd, msg, wparam, lparam) {
        return Some(lr);
    }
    if state_ptr.is_null() {
        return None;
    }
    if ui_common::is_reflected_msg(msg) {
        let orig = ui_common::unreflect_msg(msg);
        if (w32::WM_CTLCOLORMSGBOX..=w32::WM_CTLCOLORSTATIC).contains(&orig) {
            let s = &*(state_ptr as *const GroupBoxState);
            if !s.bg_brush.is_valid() {
                return None;
            }
            let hdc = wparam as Handle;
            if !hdc.is_null() {
                w32::SetTextColor(hdc, s.props.foreground & 0x00FF_FFFF);
                w32::SetBkColor(hdc, ui_common::resolve_back_color(s.props.background));
            }
            return Some(s.bg_brush.get() as isize);
        }
        return None;
    }
    if msg == w32::WM_ERASEBKGND && wparam != 0 {
        let brush = (*(state_ptr as *const GroupBoxState)).bg_brush.get();
        if !brush.is_null() {
            let mut rc = w32::RECT::default();
            w32::GetClientRect(hwnd, &mut rc);
            w32::FillRect(wparam as Handle, &rc, brush);
        }
        return Some(w32::DefSubclassProc(hwnd, msg, wparam, lparam));
    }
    if msg == w32::WM_PRINTCLIENT && wparam != 0 {
        // ComCtl32 v6 Button_Paint resets the DC font to SYSTEM_FONT before returning.
        // When a nested BS_GROUPBOX invokes DrawThemeParentBackground during its own
        // paint (after selecting its own HFONT into hdc), preserve the caller's DC state
        // so the child GroupBox caption does not fall back to bold SYSTEM_FONT.
        let hdc = wparam as Handle;
        let saved = w32::SaveDC(hdc);
        let lr = w32::DefSubclassProc(hwnd, msg, wparam, lparam);
        if saved != 0 {
            w32::RestoreDC(hdc, saved);
        }
        return Some(lr);
    }
    None
}

#[cfg(windows)]
#[allow(clippy::too_many_arguments)]
unsafe extern "system" fn create_unit(
    all_data: *mut Byte,
    all_data_size: i32,
    dw_style: Dword,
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
    let mut props = GroupBoxProps::default();
    if !props.load_raw(all_data, all_data_size) {
        return 0;
    }
    let style = dw_style
        | w32::WS_CHILD
        | w32::WS_CLIPSIBLINGS
        | BS_GROUPBOX
        | horz_group_style(props.alignment);
    let hwnd = ui_common::create_window_utf8(
        0,
        "Button",
        &props.caption,
        style,
        x,
        y,
        cx,
        cy,
        parent_wnd,
        (id as usize) as Handle,
    );
    if hwnd.is_null() {
        return 0;
    }
    let mut state = Box::new(GroupBoxState {
        hwnd,
        props,
        caption_cache: Vec::new(),
        font_handle: ScopedHFont::default(),
        bg_brush: ScopedHBrush::default(),
    });
    state.rebuild_bg_brush();
    state.apply_font();

    let hunit = ui_host::register_native_unit(
        hwnd,
        parent_wnd,
        win_form_id,
        unit_id,
        in_design_mode != 0,
        GROUP_BOX_KIND_TAG,
        state,
        Some(group_box_msg_handler),
        None,
        None,
    );
    if hunit == 0 {
        w32::DestroyWindow(hwnd);
        return 0;
    }
    hunit
}

#[cfg(windows)]
unsafe extern "system" fn notify_property_changed(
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
    let state_ptr = ui_host::find_unit_state_ptr(h_unit, GROUP_BOX_KIND_TAG) as *mut GroupBoxState;
    if state_ptr.is_null() {
        return 0;
    }
    let val = &*value;
    match index {
        0 => {
            let text = ui_common::cstr_to_string(val.text);
            let hwnd = {
                let s = &mut *state_ptr;
                s.props.caption = text.clone();
                s.hwnd
            };
            let _ = edk::ui::win32::set_window_text_utf8(hwnd, &text);
            return 0;
        }
        1 => {
            let align = val.int_val.clamp(0, 2);
            let hwnd = {
                let s = &mut *state_ptr;
                s.props.alignment = align;
                s.hwnd
            };
            ui_common::modify_style(
                hwnd,
                w32::BS_CENTER,
                horz_group_style(align),
                w32::SWP_FRAMECHANGED | w32::SWP_DRAWFRAME,
            );
        }
        2 => {
            (*state_ptr).props.foreground = val.color;
        }
        3 => {
            let s = &mut *state_ptr;
            s.props.background = val.color;
            s.rebuild_bg_brush();
        }
        4 => {
            let ok = {
                let s = &mut *state_ptr;
                ui_common::set_blob_from_prop(&mut s.props.font, val)
            };
            if !ok {
                return 0;
            }
            (*state_ptr).apply_font();
            return 0;
        }
        _ => return 0,
    }
    let hwnd = (*state_ptr).hwnd;
    if !hwnd.is_null() && w32::IsWindow(hwnd) != 0 {
        w32::InvalidateRect(hwnd, ptr::null(), 1);
    }
    0
}

#[cfg(windows)]
unsafe extern "system" fn get_property_data(
    h_unit: HUnit,
    index: i32,
    out: *mut UnitPropertyValue,
) -> Bool {
    if out.is_null() {
        return 0;
    }
    let ok = ui_host::with_unit_state::<GroupBoxState, bool>(h_unit, GROUP_BOX_KIND_TAG, |s| {
        let out_ref = &mut *out;
        match index {
            0 => {
                out_ref.text =
                    ui_common::write_cstring_cache(&mut s.caption_cache, &s.props.caption);
            }
            1 => out_ref.int_val = s.props.alignment,
            2 => out_ref.color = s.props.foreground,
            3 => out_ref.color = s.props.background,
            4 => {
                out_ref.data = UnitPropertyBinary {
                    data: if s.props.font.is_empty() {
                        ptr::null_mut()
                    } else {
                        s.props.font.as_mut_ptr()
                    },
                    data_size: s.props.font.len() as i32,
                };
            }
            _ => return false,
        }
        true
    })
    .unwrap_or(false);
    i32::from(ok)
}

#[cfg(windows)]
unsafe extern "system" fn get_all_property_data(h_unit: HUnit) -> Handle {
    ui_host::with_unit_state::<GroupBoxState, Handle>(h_unit, GROUP_BOX_KIND_TAG, |s| {
        let mut wr = PropWriter::with_capacity(32 + s.props.font.len() + s.props.caption.len());
        s.props.save(&mut wr);
        wr.to_hglobal(None)
    })
    .unwrap_or(ptr::null_mut())
}

#[cfg(windows)]
unsafe extern "system" fn lang_cnv(
    all_data: *mut Byte,
    all_data_size: *mut i32,
    fn_cnv: Option<PfnCnv>,
    param: isize,
) -> Handle {
    if all_data_size.is_null() || fn_cnv.is_none() {
        return ptr::null_mut();
    }
    let mut p = GroupBoxProps::default();
    if !p.load_raw(all_data, *all_data_size) {
        return ptr::null_mut();
    }
    ui_common::apply_lang_cnv_string(&mut p.caption, fn_cnv, param);
    ui_common::apply_lang_cnv_font(&mut p.font, fn_cnv, param);
    let mut wr = PropWriter::with_capacity(32 + p.font.len() + p.caption.len());
    p.save(&mut wr);
    wr.to_hglobal(Some(&mut *all_data_size))
}

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = GroupBox,
    |id| {
        #[cfg(windows)]
        {
            match id {
                InterfaceId::CREATE_UNIT => Some(core::mem::transmute::<PfnCreateUnit, PfnInterface>(create_unit)),
                InterfaceId::NOTIFY_PROPERTY_CHANGED => Some(core::mem::transmute::<PfnNotifyPropertyChanged, PfnInterface>(notify_property_changed)),
                InterfaceId::GET_ALL_PROPERTY_DATA => Some(core::mem::transmute::<PfnGetAllPropertyData, PfnInterface>(get_all_property_data)),
                InterfaceId::GET_PROPERTY_DATA => Some(core::mem::transmute::<PfnGetPropertyData, PfnInterface>(get_property_data)),
                InterfaceId::LANG_CNV => Some(core::mem::transmute::<PfnLangCnv, PfnInterface>(lang_cnv)),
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

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(8);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("分组框"),
    eg_name: edk::cstr!("GroupBox"),
    explain: core::ptr::null(),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::CONTAINER.raw() | DataTypeState::CANNOT_GET_FOCUS.raw() | DataTypeState::OS_WIN.raw() | 0x4004000u32),
    unit_bmp_id: 263,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 13,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};

#[cfg(all(test, windows))]
mod tests {
    use super::*;

    const WM_GETFONT: u32 = 0x0031;
    const PRF_CLIENT: isize = 0x0000_0004;
    const OBJ_FONT: u32 = 6;

    #[link(name = "gdi32")]
    extern "system" {
        fn CreateCompatibleBitmap(hdc: w32::HDC, cx: i32, cy: i32) -> w32::HBITMAP;
        fn GetCurrentObject(hdc: w32::HDC, obj_type: u32) -> w32::HGDIOBJ;
    }

    #[test]
    fn group_box_default_font_and_wm_printclient_preserves_caller_font() {
        unsafe {
            assert!(ui_common::ensure_window_class_registered(
                "_EL_TestGroupBoxHost",
                0,
                ptr::null_mut(),
            ));
            let host = ui_common::create_window_utf8(
                0,
                "_EL_TestGroupBoxHost",
                "",
                w32::WS_POPUP,
                0,
                0,
                320,
                240,
                ptr::null_mut(),
                ptr::null_mut(),
            );
            assert!(!host.is_null());

            let hunit_outer = create_unit(
                ptr::null_mut(),
                0,
                w32::WS_VISIBLE,
                host,
                101,
                ptr::null_mut(),
                10,
                10,
                260,
                180,
                1,
                101,
                host,
                1,
            );
            assert_ne!(hunit_outer, 0);
            let outer_hwnd = ui_host::get_hwnd_of_cwnd_object(hunit_outer);
            assert!(!outer_hwnd.is_null());

            let hunit_inner = create_unit(
                ptr::null_mut(),
                0,
                w32::WS_VISIBLE,
                outer_hwnd,
                102,
                ptr::null_mut(),
                12,
                24,
                220,
                120,
                1,
                102,
                host,
                1,
            );
            assert_ne!(hunit_inner, 0);
            let inner_hwnd = ui_host::get_hwnd_of_cwnd_object(hunit_inner);
            assert!(!inner_hwnd.is_null());

            let def_font = w32::GetStockObject(w32::DEFAULT_GUI_FONT);
            assert_eq!(w32::SendMessageW(outer_hwnd, WM_GETFONT, 0, 0) as Handle, def_font);
            assert_eq!(w32::SendMessageW(inner_hwnd, WM_GETFONT, 0, 0) as Handle, def_font);

            let hdc = w32::CreateCompatibleDC(ptr::null_mut());
            assert!(!hdc.is_null());
            let bmp = CreateCompatibleBitmap(hdc, 260, 180);
            assert!(!bmp.is_null());
            let old_bmp = w32::SelectObject(hdc, bmp);

            let prev_font = w32::SelectObject(hdc, def_font);
            assert_eq!(GetCurrentObject(hdc, OBJ_FONT), def_font);
            w32::SendMessageW(outer_hwnd, w32::WM_PRINTCLIENT, hdc as usize, PRF_CLIENT);
            assert_eq!(
                GetCurrentObject(hdc, OBJ_FONT),
                def_font,
                "GroupBox WM_PRINTCLIENT must preserve caller HFONT"
            );

            // Also verify with a custom non-stock HFONT selected by a child control.
            let mut lfa: w32::LOGFONTA = core::mem::zeroed();
            lfa.lfHeight = -15;
            lfa.lfWeight = 400;
            for (dst, &src) in lfa.lfFaceName.iter_mut().zip(b"SimSun".iter()) {
                *dst = src;
            }
            let raw_font = core::slice::from_raw_parts(
                (&lfa as *const w32::LOGFONTA) as *const u8,
                core::mem::size_of::<w32::LOGFONTA>(),
            );
            let custom_font = ui_common::create_font_from_bytes(raw_font);
            assert!(!custom_font.is_null());
            w32::SelectObject(hdc, custom_font);
            w32::SendMessageW(outer_hwnd, w32::WM_PRINTCLIENT, hdc as usize, PRF_CLIENT);
            assert_eq!(
                GetCurrentObject(hdc, OBJ_FONT),
                custom_font,
                "GroupBox WM_PRINTCLIENT must preserve custom caller HFONT"
            );

            w32::SelectObject(hdc, prev_font);
            w32::DeleteObject(custom_font);
            w32::SelectObject(hdc, old_bmp);
            w32::DeleteObject(bmp);
            w32::DeleteDC(hdc);
            w32::DestroyWindow(host);
        }
    }
}
