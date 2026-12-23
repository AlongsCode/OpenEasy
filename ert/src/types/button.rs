//! 数据类型 10「按钮」 (Button)
//! 7-format `图片` (`BMP`/`JPG`/`PNG-Alpha`/`GIF`/`PCX` -> `BS_BITMAP`,
//! `ICO`/`CUR` -> `BS_ICON`), `BS_DEFPUSHBUTTON`, `Event[0] 被单击`,
//! 12 automatic common events via `ui_host`, and exact `CPIButton v1` wire parity.

use core::ffi::{c_char, c_void};
use core::ptr;

use edk::abi::*;

use crate::runtime::image::{self, ImageFormat};
use crate::runtime::ui_common::{self, kind_tag, PropReader, PropWriter};
#[cfg(windows)]
use crate::runtime::ui_common::{ScopedHBitmap, ScopedHFont, ScopedHIcon};
use crate::runtime::ui_host;

#[cfg(windows)]
use crate::runtime::ui_common::w32;

static PROPERTIES: [UnitProperty; 14] = edk::edk_host_public_props![
    edk::edk_unit_prop!("图片", "pic", PropertyKind::PIC, PropertyState::OS_WINDOWS, "本属性指定显示在按钮上的图片"),
    edk::edk_unit_prop!("类型", "style", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "当在窗口上按下Enter键时，如果没有将窗口的“回车下移输入点”属性设置为真，则等同于按下了具有“默认”类型的按钮。因此具有“默认”类型的按钮在同一窗口上应当只有一个。“通常”类型的按钮无对应的操作默认键", "通常\0默认\0"),
    edk::edk_unit_prop!("标题", "caption", PropertyKind::TEXT, PropertyState::OS_WINDOWS, "标题只有在图片为空时才有效，如果希望某一字符成为此按钮的访问键，可以在该字符前面加上一个 & 字符"),
    edk::edk_unit_prop!("横向对齐方式", "HorzAlign", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "", "左边\0居中\0右边\0"),
    edk::edk_unit_prop!("纵向对齐方式", "VertAlign", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "", "顶边\0居中\0底边\0"),
    edk::edk_unit_prop!("字体", "font", PropertyKind::FONT, PropertyState::OS_WINDOWS, ""),
];

static EVENTS: [EventInfo2; 1] = [
    edk::edk_event2!("被单击", "当单击按钮后即产生此事件"),
];

/// Exact `CPIButton v1` wire layout (`krnl2.cpp:1355-1388`).
#[derive(Clone, Debug)]
struct ButtonProps {
    picture: Vec<u8>,
    picture_mode: u32, // 0=通常, 1=默认
    caption: String,
    horizontal: u32, // 0=左, 1=中, 2=右
    vertical: u32,   // 0=顶, 1=中, 2=底
    font: Vec<u8>,
}

impl Default for ButtonProps {
    fn default() -> Self {
        Self {
            picture: Vec::new(),
            picture_mode: 0,
            caption: "按钮".to_owned(),
            horizontal: 1,
            vertical: 1,
            font: Vec::new(),
        }
    }
}

impl ButtonProps {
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
        if let Some(v) = rd.read_u32() {
            self.picture_mode = v;
        }
        if let Some(v) = rd.read_u32() {
            self.horizontal = v;
        }
        if let Some(v) = rd.read_u32() {
            self.vertical = v;
        }
        if let Some(b) = rd.read_blob() {
            self.picture = b;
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
        wr.write_u32(self.picture_mode);
        wr.write_u32(self.horizontal);
        wr.write_u32(self.vertical);
        wr.write_blob(&self.picture);
        wr.write_blob(&self.font);
        wr.write_string(&self.caption);
    }
}

#[cfg(windows)]
#[inline]
fn button_horz_style(v: u32) -> u32 {
    match v {
        0 => w32::BS_LEFT,
        1 => w32::BS_CENTER,
        _ => w32::BS_RIGHT,
    }
}

#[cfg(windows)]
#[inline]
fn button_vert_style(v: u32) -> u32 {
    match v {
        0 => w32::BS_TOP,
        1 => w32::BS_VCENTER,
        _ => w32::BS_BOTTOM,
    }
}

#[cfg(windows)]
struct ButtonState {
    hwnd: Handle,
    form_id: u32,
    unit_id: u32,
    in_design_mode: bool,
    props: ButtonProps,
    caption_cache: Vec<u8>,
    font_handle: ScopedHFont,
    icon_handle: ScopedHIcon,
    bitmap_handle: ScopedHBitmap,
}

#[cfg(windows)]
impl ButtonState {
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
                    0,
                );
            }
        }
        unsafe {
            w32::InvalidateRect(self.hwnd, ptr::null(), 1);
        }
    }
}

#[cfg(windows)]
unsafe fn button_msg_handler(
    state_ptr: *mut c_void,
    _hwnd: Handle,
    msg: u32,
    wparam: usize,
    _lparam: isize,
) -> Option<isize> {
    if state_ptr.is_null() {
        return None;
    }
    if ui_common::is_reflected_msg(msg) {
        if ui_common::unreflect_msg(msg) == w32::WM_COMMAND {
            let notify_code = ((wparam >> 16) & 0xFFFF) as u16;
            if notify_code == w32::BN_CLICKED {
                let (in_design, form_id, unit_id) = {
                    let s = &*(state_ptr as *const ButtonState);
                    (s.in_design_mode, s.form_id, s.unit_id)
                };
                if !in_design {
                    let _ = ui_common::fire_unit_event_full(form_id, unit_id, 0, &[]);
                }
                return Some(0);
            }
        }
        return None;
    }
    if msg == 0x806F || msg == 0x8076 {
        return Some(0);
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
    let mut props = ButtonProps::default();
    if !props.load_raw(all_data, all_data_size) {
        return 0;
    }

    let mut style = dw_style
        | w32::WS_CHILD
        | w32::WS_CLIPSIBLINGS
        | w32::BS_MULTILINE
        | button_horz_style(props.horizontal)
        | button_vert_style(props.vertical);
    if props.picture_mode == 1 {
        style |= w32::BS_DEFPUSHBUTTON;
    }

    let mut icon_handle = ScopedHIcon::default();
    let mut bitmap_handle = ScopedHBitmap::default();
    if !props.picture.is_empty() {
        let fmt = image::sniff_format(&props.picture);
        if matches!(fmt, ImageFormat::Ico | ImageFormat::Cur) {
            let ic = ui_common::create_hicon_from_bytes(&props.picture, 32);
            if !ic.is_null() {
                icon_handle.reset(ic);
                style |= w32::BS_ICON;
            }
        } else if let Some(img) = image::decode(&props.picture, 32) {
            let bg = w32::GetSysColor(w32::COLOR_BTNFACE);
            let hb = ui_common::create_hbitmap_flattened(&img, bg);
            if !hb.is_null() {
                bitmap_handle.reset(hb);
                style |= w32::BS_BITMAP;
            }
        }
    }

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

    let mut state = Box::new(ButtonState {
        hwnd,
        form_id: win_form_id,
        unit_id,
        in_design_mode: in_design_mode != 0,
        props,
        caption_cache: Vec::new(),
        font_handle: ScopedHFont::default(),
        icon_handle,
        bitmap_handle,
    });
    state.apply_font();

    if state.icon_handle.is_valid() {
        w32::SendMessageW(
            hwnd,
            w32::BM_SETIMAGE,
            w32::IMAGE_ICON as usize,
            state.icon_handle.get() as isize,
        );
    } else if state.bitmap_handle.is_valid() {
        w32::SendMessageW(
            hwnd,
            w32::BM_SETIMAGE,
            w32::IMAGE_BITMAP as usize,
            state.bitmap_handle.get() as isize,
        );
    }

    let hunit = ui_host::register_native_unit(
        hwnd,
        parent_wnd,
        win_form_id,
        unit_id,
        in_design_mode != 0,
        kind_tag::BUTTON,
        state,
        Some(button_msg_handler),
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
unsafe extern "system" fn get_property_data(
    h_unit: HUnit,
    index: i32,
    out: *mut UnitPropertyValue,
) -> Bool {
    if out.is_null() {
        return 0;
    }
    let ok = ui_host::with_unit_state::<ButtonState, bool>(h_unit, kind_tag::BUTTON, |state| {
        let out_ref = &mut *out;
        match index {
            0 => {
                out_ref.data = UnitPropertyBinary {
                    data: if state.props.picture.is_empty() {
                        ptr::null_mut()
                    } else {
                        state.props.picture.as_mut_ptr()
                    },
                    data_size: state.props.picture.len() as i32,
                };
            }
            1 => out_ref.int_val = state.props.picture_mode as i32,
            2 => {
                out_ref.text =
                    ui_common::write_cstring_cache(&mut state.caption_cache, &state.props.caption);
            }
            3 => out_ref.int_val = state.props.horizontal as i32,
            4 => out_ref.int_val = state.props.vertical as i32,
            5 => {
                out_ref.data = UnitPropertyBinary {
                    data: if state.props.font.is_empty() {
                        ptr::null_mut()
                    } else {
                        state.props.font.as_mut_ptr()
                    },
                    data_size: state.props.font.len() as i32,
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
    ui_host::with_unit_state::<ButtonState, Bool>(h_unit, kind_tag::BUTTON, |state| {
        let val = &*value;
        match index {
            0 => {
                if !ui_common::set_blob_from_prop(&mut state.props.picture, val) {
                    return 0;
                }
                // Picture change requires control recreation (matches original krnln).
                return 1;
            }
            1 => {
                state.props.picture_mode = val.int_val.clamp(0, 1) as u32;
                let add = if state.props.picture_mode != 0 {
                    w32::BS_DEFPUSHBUTTON
                } else {
                    0
                };
                ui_common::modify_style(
                    state.hwnd,
                    w32::BS_DEFPUSHBUTTON,
                    add,
                    w32::SWP_FRAMECHANGED,
                );
            }
            2 => {
                state.props.caption = ui_common::cstr_to_string(val.text);
                let _ = edk::ui::win32::set_window_text_utf8(state.hwnd, &state.props.caption);
            }
            3 => {
                state.props.horizontal = val.int_val.clamp(0, 2) as u32;
                ui_common::modify_style(
                    state.hwnd,
                    w32::BS_CENTER,
                    button_horz_style(state.props.horizontal),
                    w32::SWP_FRAMECHANGED,
                );
            }
            4 => {
                state.props.vertical = val.int_val.clamp(0, 2) as u32;
                ui_common::modify_style(
                    state.hwnd,
                    w32::BS_VCENTER,
                    button_vert_style(state.props.vertical),
                    w32::SWP_FRAMECHANGED,
                );
            }
            5 => {
                if !ui_common::set_blob_from_prop(&mut state.props.font, val) {
                    return 0;
                }
                state.apply_font();
            }
            _ => return 0,
        }
        if !state.hwnd.is_null() && w32::IsWindow(state.hwnd) != 0 {
            w32::InvalidateRect(state.hwnd, ptr::null(), 1);
        }
        0
    })
    .unwrap_or(0)
}

#[cfg(windows)]
unsafe extern "system" fn get_all_property_data(h_unit: HUnit) -> Handle {
    ui_host::with_unit_state::<ButtonState, Handle>(h_unit, kind_tag::BUTTON, |state| {
        let mut wr = PropWriter::with_capacity(
            32 + state.props.picture.len() + state.props.font.len() + state.props.caption.len(),
        );
        state.props.save(&mut wr);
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
    let mut props = ButtonProps::default();
    if !props.load_raw(all_data, *all_data_size) {
        return ptr::null_mut();
    }
    ui_common::apply_lang_cnv_string(&mut props.caption, fn_cnv, param);
    ui_common::apply_lang_cnv_font(&mut props.font, fn_cnv, param);
    let mut wr =
        PropWriter::with_capacity(32 + props.picture.len() + props.font.len() + props.caption.len());
    props.save(&mut wr);
    wr.to_hglobal(Some(&mut *all_data_size))
}

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = Button,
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

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(10);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("按钮"),
    eg_name: edk::cstr!("Button"),
    explain: core::ptr::null(),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::OS_WIN.raw() | 0x800u32),
    unit_bmp_id: 265,
    event_count: 1,
    event_begin: EVENTS.as_ptr(),
    property_count: 14,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
