//! 数据类型 5「图片框」 (PicBox)
//! `CPIPicBox v2` wire parity, 7-format image decoding (`BMP`/`JPG`/`PNG-Alpha`/
//! `ICO`/`CUR`/`GIF`/`PCX`) via `crate::runtime::image`, double-buffered `WM_PAINT`
//! & `WM_PRINTCLIENT`, `handle_container_reflect`, `LangCnv`, and 12 automatic common events.

use core::ffi::{c_char, c_void};
use core::ptr;

use edk::abi::*;

#[cfg(windows)]
use crate::runtime::image::{self, ImageFormat};
#[cfg(windows)]
use crate::runtime::ui_common::{
    self, w32, PropReader, PropWriter, ScopedHBitmap, ScopedHIcon, CLR_DEFAULT,
};
#[cfg(windows)]
use crate::runtime::ui_host;

#[cfg(windows)]
pub(crate) const PIC_BOX_KIND_TAG: u32 = 0x4B00_0005;

#[cfg(windows)]
#[allow(clashing_extern_declarations)]
#[link(name = "user32")]
extern "system" {
    fn DrawIconEx(
        hdc: w32::HDC,
        x_left: i32,
        y_top: i32,
        h_icon: w32::HICON,
        cx_width: i32,
        cy_width: i32,
        istep_if_ani_cur: u32,
        hbr_flicker_free_draw: w32::HBRUSH,
        di_flags: u32,
    ) -> w32::BOOL;
    fn GetIconInfo(h_icon: w32::HICON, piconinfo: *mut w32::ICONINFO) -> w32::BOOL;
}

#[cfg(windows)]
#[allow(clashing_extern_declarations)]
#[link(name = "gdi32")]
extern "system" {
    fn CreateCompatibleBitmap(hdc: w32::HDC, cx: i32, cy: i32) -> w32::HBITMAP;
    fn GetObjectW(h: w32::HGDIOBJ, c: i32, pv: *mut c_void) -> i32;
}

#[cfg(windows)]
#[repr(C)]
#[derive(Copy, Clone, Default)]
struct BitmapInfoObj {
    bm_type: i32,
    bm_width: i32,
    bm_height: i32,
    bm_width_bytes: i32,
    bm_planes: u16,
    bm_bits_pixel: u16,
    bm_bits: *mut c_void,
}

#[cfg(windows)]
const DI_NORMAL: u32 = 0x0003;

static PROPERTIES: [UnitProperty; 15] = edk::edk_host_public_props![
    edk::edk_unit_prop!("边框", "border", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "", "无边框\0凹入式\0凸出式\0浅凹入式\0镜框式\0单线边框式\0"),
    edk::edk_unit_prop!("背景颜色", "BackColor", PropertyKind::COLOR_BACK, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("图片", "pic", PropertyKind::PIC, PropertyState::OS_WINDOWS, "本属性指定显示在图片框上的图片"),
    edk::edk_unit_prop!("显示方式", "PicDrawMode", PropertyKind::PICK_INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::OS_WINDOWS.raw()), "如果设定了图片，本属性指定图片框上图片的显示方式", "图片居左上\0缩放图片\0图片居中\0"),
    edk::edk_unit_prop!("播放动画", "PlayGif", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "当图片为 GIF 动画格式时，通过改变此属性可控制其播放或停止。如在设计时置本属性为真，运行时动画在图片框被创建后即自动开始播放"),
    edk::edk_unit_prop!("数据源", "DataSource", PropertyKind::DATA_SOURCE, PropertyState::OS_WINDOWS, "指定提供数据的数据源组件名"),
    edk::edk_unit_prop!("数据列", "DataCol", PropertyKind::DATA_COLUMN, PropertyState::OS_WINDOWS, "指定数据源中的字节集或图片数据列，可以是列名或以1开始的列序号文本"),
];

/// Exact `CPIPicBox v2` wire layout (`krnl2.cpp:1620-1656`).
#[cfg(windows)]
#[derive(Clone, Debug, PartialEq, Eq)]
struct PicBoxProps {
    border: i32,
    background: u32,
    mode: i32, // 0=TopLeft, 1=Stretch, 2=CenterFit
    animate_gif: i32,
    picture: Vec<u8>,
    source: String,
    column: String,
}

#[cfg(windows)]
impl Default for PicBoxProps {
    fn default() -> Self {
        Self {
            border: 0,
            background: CLR_DEFAULT,
            mode: 0,
            animate_gif: 1,
            picture: Vec::new(),
            source: String::new(),
            column: String::new(),
        }
    }
}

#[cfg(windows)]
impl PicBoxProps {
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
        if version > 2 {
            self.reset();
            return false;
        }
        if let Some(v) = rd.read_i32() {
            self.border = v;
        }
        if let Some(v) = rd.read_u32() {
            self.background = v;
        }
        if let Some(v) = rd.read_i32() {
            self.mode = v;
        }
        if let Some(v) = rd.read_i32() {
            self.animate_gif = v;
        }
        if let Some(b) = rd.read_blob() {
            self.picture = b;
        }
        if version == 2 {
            if let Some(s) = rd.read_string(false) {
                self.source = s;
            }
            if let Some(s) = rd.read_string(false) {
                self.column = s;
            }
        }
        if !rd.is_ok() {
            self.reset();
            return false;
        }
        true
    }

    fn save(&self, wr: &mut PropWriter) {
        wr.write_u32(2);
        wr.write_i32(self.border);
        wr.write_u32(self.background);
        wr.write_i32(self.mode);
        wr.write_i32(self.animate_gif);
        wr.write_blob(&self.picture);
        wr.write_string(&self.source);
        wr.write_string(&self.column);
    }
}

#[cfg(windows)]
use crate::types::data_src::{self, RecordBinding};

#[cfg(windows)]
struct PicBoxState {
    binding: RecordBinding,
    hwnd: Handle,
    props: PicBoxProps,
    icon: ScopedHIcon,
    bmp: ScopedHBitmap,
    pic_w: i32,
    pic_h: i32,
    has_alpha: bool,
    source_cache: Vec<u8>,
    column_cache: Vec<u8>,
}

#[cfg(windows)]
impl PicBoxState {
    fn new(props: PicBoxProps) -> Self {
        Self {
            hwnd: ptr::null_mut(),
            props,
            icon: ScopedHIcon::default(),
            bmp: ScopedHBitmap::default(),
            pic_w: 0,
            pic_h: 0,
            has_alpha: false,
            binding: RecordBinding::default(),
        source_cache: Vec::new(),
            column_cache: Vec::new(),
        }
    }

    fn clear_media(&mut self) {
        self.icon.reset(ptr::null_mut());
        self.bmp.reset(ptr::null_mut());
        self.pic_w = 0;
        self.pic_h = 0;
        self.has_alpha = false;
    }

    fn rebuild_media(&mut self) {
        self.clear_media();
        if self.props.picture.is_empty() {
            self.redraw();
            return;
        }
        let fmt = image::sniff_format(&self.props.picture);
        if matches!(fmt, ImageFormat::Ico | ImageFormat::Cur) {
            let hi = ui_common::create_hicon_from_bytes(&self.props.picture, 0);
            if !hi.is_null() {
                self.icon.reset(hi);
                unsafe {
                    let mut ii = w32::ICONINFO {
                        fIcon: 0,
                        xHotspot: 0,
                        yHotspot: 0,
                        hbmMask: ptr::null_mut(),
                        hbmColor: ptr::null_mut(),
                    };
                    if GetIconInfo(hi, &mut ii) != 0 {
                        let mut bm = BitmapInfoObj::default();
                        let bm_sz = core::mem::size_of::<BitmapInfoObj>() as i32;
                        if !ii.hbmColor.is_null()
                            && GetObjectW(
                                ii.hbmColor,
                                bm_sz,
                                (&mut bm as *mut BitmapInfoObj) as *mut c_void,
                            ) == bm_sz
                        {
                            self.pic_w = bm.bm_width;
                            self.pic_h = bm.bm_height;
                        } else if !ii.hbmMask.is_null()
                            && GetObjectW(
                                ii.hbmMask,
                                bm_sz,
                                (&mut bm as *mut BitmapInfoObj) as *mut c_void,
                            ) == bm_sz
                        {
                            self.pic_w = bm.bm_width;
                            self.pic_h = bm.bm_height / 2;
                        }
                        if !ii.hbmColor.is_null() {
                            w32::DeleteObject(ii.hbmColor);
                        }
                        if !ii.hbmMask.is_null() {
                            w32::DeleteObject(ii.hbmMask);
                        }
                    }
                }
                self.redraw();
                return;
            }
        }

        if let Some(img) = image::decode(&self.props.picture, 0) {
            if !img.is_empty() {
                let hb = ui_common::create_hbitmap_premul(&img);
                if !hb.is_null() {
                    self.bmp.reset(hb);
                    self.pic_w = img.width as i32;
                    self.pic_h = img.height as i32;
                    self.has_alpha = img.has_alpha;
                }
            }
        }
        self.redraw();
    }

    fn redraw(&self) {
        if !self.hwnd.is_null() && unsafe { w32::IsWindow(self.hwnd) } != 0 {
            unsafe {
                w32::InvalidateRect(self.hwnd, ptr::null(), 0);
            }
        }
    }

    unsafe fn paint_client(&self, hdc: Handle) {
        if hdc.is_null() || self.hwnd.is_null() {
            return;
        }
        let mut rc = w32::RECT::default();
        w32::GetClientRect(self.hwnd, &mut rc);
        let cw = rc.right - rc.left;
        let ch = rc.bottom - rc.top;
        if cw <= 0 || ch <= 0 {
            return;
        }

        let bg_clr = ui_common::resolve_back_color(self.props.background);

        let mem_dc = w32::CreateCompatibleDC(hdc);
        let mem_bmp = if !mem_dc.is_null() {
            CreateCompatibleBitmap(hdc, cw, ch)
        } else {
            ptr::null_mut()
        };
        let mut draw_dc = hdc;
        let mut old_bmp: Handle = ptr::null_mut();
        if !mem_dc.is_null() && !mem_bmp.is_null() {
            old_bmp = w32::SelectObject(mem_dc, mem_bmp);
            draw_dc = mem_dc;
        }

        let bg_br = w32::CreateSolidBrush(bg_clr);
        if !bg_br.is_null() {
            w32::FillRect(draw_dc, &rc, bg_br);
            w32::DeleteObject(bg_br);
        }

        if self.icon.is_valid() {
            let iw = if self.pic_w > 0 { self.pic_w } else { 32 };
            let ih = if self.pic_h > 0 { self.pic_h } else { 32 };
            let (mut dx, mut dy, mut dw, mut dh) = (0, 0, iw, ih);
            if self.props.mode == 1 {
                dw = cw;
                dh = ch;
            } else if self.props.mode == 2 {
                let scale = 1.0_f64.min(
                    ((cw as f64) / (iw as f64)).min((ch as f64) / (ih as f64)),
                );
                dw = 1.max(((iw as f64) * scale).floor() as i32);
                dh = 1.max(((ih as f64) * scale).floor() as i32);
                dx = (cw - dw) / 2;
                dy = (ch - dh) / 2;
            }
            let _ = DrawIconEx(draw_dc, dx, dy, self.icon.get(), dw, dh, 0, ptr::null_mut(), DI_NORMAL);
        } else if self.bmp.is_valid() && self.pic_w > 0 && self.pic_h > 0 {
            // PicBox props.mode: 0=TopLeft, 1=Stretch -> draw_image_mode 3, 2=CenterFit -> 2
            let draw_mode = match self.props.mode {
                1 => 3,
                2 => 2,
                _ => 0,
            };
            ui_common::draw_image_mode(
                draw_dc,
                self.bmp.get(),
                self.pic_w,
                self.pic_h,
                self.has_alpha,
                rc,
                Some(rc),
                draw_mode,
                bg_clr,
                false,
            );
        }

        if draw_dc != hdc {
            w32::BitBlt(hdc, 0, 0, cw, ch, draw_dc, 0, 0, w32::SRCCOPY);
            w32::SelectObject(mem_dc, old_bmp);
        }
        if !mem_bmp.is_null() {
            w32::DeleteObject(mem_bmp);
        }
        if !mem_dc.is_null() {
            w32::DeleteDC(mem_dc);
        }
    }
}

#[cfg(windows)]
unsafe fn pic_box_msg_handler(
    state_ptr: *mut c_void,
    hwnd: Handle,
    msg: u32,
    wparam: usize,
    lparam: isize,
) -> Option<isize> {
    if let Some(lr) = ui_common::handle_container_reflect(hwnd, msg, wparam, lparam) {
        return Some(lr);
    }
    if state_ptr.is_null() {
        return None;
    }

    if msg == data_src::WM_BOUND_RECORD_CHANGED {
        let state = &mut *(state_ptr as *mut PicBoxState);
        if let Some(data) = state.binding.data(&state.props.column) {
            state.props.picture = data;
            state.rebuild_media();
        }
        return Some(0);
    }
    let state = &*(state_ptr as *const PicBoxState);
    match msg {
        w32::WM_ERASEBKGND => Some(1),
        w32::WM_PAINT => {
            let mut ps = w32::PAINTSTRUCT::default();
            let hdc = w32::BeginPaint(hwnd, &mut ps);
            if !hdc.is_null() {
                state.paint_client(hdc);
            }
            w32::EndPaint(hwnd, &ps);
            Some(0)
        }
        w32::WM_PRINTCLIENT => {
            if wparam != 0 {
                state.paint_client(wparam as Handle);
            }
            Some(0)
        }
        0x806F | 0x8070 => Some(0),
        _ => None,
    }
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
    let mut props = PicBoxProps::default();
    if !props.load_raw(all_data, all_data_size) {
        return 0;
    }
    let null_brush = w32::GetStockObject(w32::NULL_BRUSH);
    ui_common::ensure_window_class_registered(
        "_EL_PicBox",
        w32::CS_HREDRAW | w32::CS_VREDRAW | w32::CS_DBLCLKS,
        null_brush,
    );

    let border = props.border;
    let style = dw_style | w32::WS_CHILD | w32::WS_CLIPSIBLINGS;
    let hwnd = ui_common::create_window_utf8(
        0,
        "_EL_PicBox",
        "",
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

    let mut state = Box::new(PicBoxState::new(props));
    state.hwnd = hwnd;
    state.binding = RecordBinding::new(hwnd, win_form_id, in_design_mode != 0, &state.props.source);
    ui_common::apply_control_border(hwnd, border);
    state.rebuild_media();

    let hunit = ui_host::register_native_unit(
        hwnd,
        parent_wnd,
        win_form_id,
        unit_id,
        in_design_mode != 0,
        PIC_BOX_KIND_TAG,
        state,
        Some(pic_box_msg_handler),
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
    let state_ptr = ui_host::find_unit_state_ptr(h_unit, PIC_BOX_KIND_TAG) as *mut PicBoxState;
    if state_ptr.is_null() {
        return 0;
    }
    let val = &*value;
    match index {
        0 => {
            let b = val.int_val.clamp(0, 5);
            let hwnd = {
                let s = &mut *state_ptr;
                s.props.border = b;
                s.hwnd
            };
            ui_common::apply_control_border(hwnd, b);
            (*state_ptr).redraw();
        }
        1 => {
            let s = &mut *state_ptr;
            s.props.background = val.color;
            s.redraw();
        }
        2 => {
            let s = &mut *state_ptr;
            if !ui_common::set_blob_from_prop(&mut s.props.picture, val) {
                return 0;
            }
            s.rebuild_media();
        }
        3 => {
            let s = &mut *state_ptr;
            s.props.mode = val.int_val.clamp(0, 2);
            s.redraw();
        }
        4 => {
            let s = &mut *state_ptr;
            s.props.animate_gif = if val.bool_val != 0 { 1 } else { 0 };
        }
        5 => {
            (*state_ptr).props.source = ui_common::cstr_to_string(val.text);
            (*state_ptr).binding.set_source(&(*state_ptr).props.source);
        }
        6 => {
            (*state_ptr).props.column = ui_common::cstr_to_string(val.text);
            (*state_ptr).binding.refresh();
        }
        _ => {}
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
    let ok = ui_host::with_unit_state::<PicBoxState, bool>(h_unit, PIC_BOX_KIND_TAG, |s| {
        let out_ref = &mut *out;
        match index {
            0 => out_ref.int_val = s.props.border,
            1 => out_ref.color = s.props.background,
            2 => {
                out_ref.data = UnitPropertyBinary {
                    data: if s.props.picture.is_empty() {
                        ptr::null_mut()
                    } else {
                        s.props.picture.as_mut_ptr()
                    },
                    data_size: s.props.picture.len() as i32,
                };
            }
            3 => out_ref.int_val = s.props.mode,
            4 => out_ref.bool_val = s.props.animate_gif,
            5 => {
                out_ref.text =
                    ui_common::write_cstring_cache(&mut s.source_cache, &s.props.source);
            }
            6 => {
                out_ref.text =
                    ui_common::write_cstring_cache(&mut s.column_cache, &s.props.column);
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
    ui_host::with_unit_state::<PicBoxState, Handle>(h_unit, PIC_BOX_KIND_TAG, |s| {
        let mut wr = PropWriter::with_capacity(
            32 + s.props.picture.len() + s.props.source.len() + s.props.column.len(),
        );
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
    let mut p = PicBoxProps::default();
    if !p.load_raw(all_data, *all_data_size) {
        return ptr::null_mut();
    }
    ui_common::apply_lang_cnv_string(&mut p.source, fn_cnv, param);
    ui_common::apply_lang_cnv_string(&mut p.column, fn_cnv, param);
    let mut wr = PropWriter::with_capacity(32 + p.picture.len() + p.source.len() + p.column.len());
    p.save(&mut wr);
    wr.to_hglobal(Some(&mut *all_data_size))
}

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = PicBox,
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

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(5);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("图片框"),
    eg_name: edk::cstr!("PicBox"),
    explain: core::ptr::null(),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::CONTAINER.raw() | DataTypeState::CANNOT_GET_FOCUS.raw() | DataTypeState::OS_WIN.raw() | 0x4000000u32),
    unit_bmp_id: 264,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 15,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
