//! 数据类型 44「图形按钮」 (PicBtn)
//! x86+x64 safe, exact `CPIRgnButton v1` wire parity, 4 image slots (normal/hover/pressed/
//! disabled) supporting BMP/JPG/PNG-Alpha/GIF/PCX via `crate::runtime::image`,
//! `ExtCreateRegion` shaped `HRGN` from color-key or alpha channel, push & toggle modes,
//! `WM_PAINT` + `WM_PRINTCLIENT`, `Event[0] 被单击`, and 12 automatic common events.

use core::ffi::{c_char, c_void};
use core::ptr;

use edk::abi::*;

#[cfg(windows)]
use crate::runtime::image::{self, ImageFormat, ImageRgba};
#[cfg(windows)]
use crate::runtime::ui_common::{
    self, w32, PropReader, PropWriter, ScopedHBitmap, CLR_DEFAULT, CLR_INVALID,
};
#[cfg(windows)]
use crate::runtime::ui_host;

#[cfg(windows)]
pub(crate) const PIC_BTN_KIND_TAG: u32 = 0x4B00_002C;

#[cfg(windows)]
const WM_ENABLE: u32 = 0x000A;
#[cfg(windows)]
const WM_CAPTURECHANGED: u32 = 0x0215;
#[cfg(windows)]
const MK_LBUTTON: usize = 0x0001;

#[cfg(windows)]
#[allow(clashing_extern_declarations)]
#[link(name = "user32")]
extern "system" {
    fn PtInRect(lprc: *const w32::RECT, pt: w32::POINT) -> w32::BOOL;
    fn GetCapture() -> w32::HWND;
    fn SetCapture(hwnd: w32::HWND) -> w32::HWND;
    fn ReleaseCapture() -> w32::BOOL;
    fn ClientToScreen(hwnd: w32::HWND, lp_point: *mut w32::POINT) -> w32::BOOL;
    fn WindowFromPoint(pt: w32::POINT) -> w32::HWND;
}

#[cfg(windows)]
#[allow(clashing_extern_declarations)]
#[link(name = "gdi32")]
extern "system" {
    fn CreateCompatibleBitmap(hdc: w32::HDC, cx: i32, cy: i32) -> w32::HBITMAP;
}

static PROPERTIES: [UnitProperty; 15] = edk::edk_host_public_props![
    edk::edk_unit_prop!("类型", "type", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "", "按钮\0选择框\0"),
    edk::edk_unit_prop!("选中", "Checked", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "当类型为选择框时，本属性为当前选中状态"),
    edk::edk_unit_prop!("正常图片", "npic", PropertyKind::PIC, PropertyState::OS_WINDOWS, "本属性指定在正常情况下所显示图片(不支持ICO或CUR图片数据)"),
    edk::edk_unit_prop!("点燃图片", "apic", PropertyKind::PIC, PropertyState::OS_WINDOWS, "当类型为按钮时，本属性指定当鼠标移动到按钮上时所显示图片(不支持ICO或CUR图片数据)"),
    edk::edk_unit_prop!("按下图片", "ppic", PropertyKind::PIC, PropertyState::OS_WINDOWS, "本属性指定当选择框被选中或者按钮被按下后所显示图片(不支持ICO或CUR图片数据)"),
    edk::edk_unit_prop!("禁止图片", "dpic", PropertyKind::PIC, PropertyState::OS_WINDOWS, "本属性指定当按钮被禁止后所显示图片(不支持ICO或CUR图片数据)"),
    edk::edk_unit_prop!("透明颜色", "tclr", PropertyKind::COLOR_BACK, PropertyState::OS_WINDOWS, "指定所有图片中透明部分的颜色。如果为“#默认色”常量值，则表示无透明色"),
];

static EVENTS: [EventInfo2; 1] = [
    edk::edk_event2!("被单击", "当单击按钮后即产生此事件"),
];

/// Exact `CPIRgnButton v1` wire layout (`krnl2.cpp:14923-14963`).
#[cfg(windows)]
#[derive(Clone, Debug, PartialEq, Eq)]
struct PicBtnProps {
    mode: i32, // 0=按钮, 1=选择框
    pressed: i32,
    transparent: u32,
    images: [Vec<u8>; 4], // 0=normal, 1=hover, 2=pressed, 3=disabled
}

#[cfg(windows)]
impl Default for PicBtnProps {
    fn default() -> Self {
        Self {
            mode: 0,
            pressed: 0,
            transparent: CLR_DEFAULT,
            images: [Vec::new(), Vec::new(), Vec::new(), Vec::new()],
        }
    }
}

#[cfg(windows)]
impl PicBtnProps {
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
            self.mode = v;
        }
        if let Some(v) = rd.read_i32() {
            self.pressed = v;
        }
        if let Some(v) = rd.read_u32() {
            self.transparent = v;
        }
        for slot in 0..4 {
            if let Some(b) = rd.read_blob() {
                self.images[slot] = b;
            }
        }
        if !rd.is_ok() {
            self.reset();
            return false;
        }
        true
    }

    fn save(&self, wr: &mut PropWriter) {
        wr.write_u32(1);
        wr.write_i32(self.mode);
        wr.write_i32(self.pressed);
        wr.write_u32(self.transparent);
        for img in &self.images {
            wr.write_blob(img);
        }
    }
}

#[cfg(windows)]
#[derive(Default)]
struct DecodedSlot {
    rgba: ImageRgba,
    bmp: ScopedHBitmap,
    w: i32,
    h: i32,
    has_alpha: bool,
}

#[cfg(windows)]
impl DecodedSlot {
    fn clear(&mut self) {
        self.rgba = ImageRgba::default();
        self.bmp.reset(ptr::null_mut());
        self.w = 0;
        self.h = 0;
        self.has_alpha = false;
    }
}

#[cfg(windows)]
struct PicBtnState {
    hwnd: Handle,
    form_id: u32,
    unit_id: u32,
    in_design_mode: bool,
    props: PicBtnProps,
    slots: [DecodedSlot; 4],
    toggle: bool,
    pressed: bool,
    visual_state: i32, // 0=normal, 1=hover, 2=pressed
}

#[cfg(windows)]
impl PicBtnState {
    fn new(form_id: u32, unit_id: u32, in_design_mode: bool, props: PicBtnProps) -> Self {
        Self {
            hwnd: ptr::null_mut(),
            form_id,
            unit_id,
            in_design_mode,
            props,
            slots: [
                DecodedSlot::default(),
                DecodedSlot::default(),
                DecodedSlot::default(),
                DecodedSlot::default(),
            ],
            toggle: false,
            pressed: false,
            visual_state: 0,
        }
    }

    fn decode_slot(&mut self, slot: usize) {
        if slot >= 4 {
            return;
        }
        self.slots[slot].clear();
        let raw = &self.props.images[slot];
        if raw.is_empty() {
            return;
        }
        let fmt = image::sniff_format(raw);
        if matches!(fmt, ImageFormat::Ico | ImageFormat::Cur) {
            return;
        }
        let Some(img) = image::decode(raw, 0) else {
            return;
        };
        if img.is_empty() {
            return;
        }
        let hb = ui_common::create_hbitmap_premul(&img);
        if hb.is_null() {
            return;
        }
        self.slots[slot].w = img.width as i32;
        self.slots[slot].h = img.height as i32;
        self.slots[slot].has_alpha = img.has_alpha;
        self.slots[slot].bmp.reset(hb);
        self.slots[slot].rgba = img;
    }

    fn active_slot_index(&self) -> Option<usize> {
        let mut pick: Option<usize> = None;
        if self.visual_state == 1 && self.slots[1].bmp.is_valid() {
            pick = Some(1);
        }
        if self.visual_state == 2 && self.slots[2].bmp.is_valid() {
            pick = Some(2);
        }
        if !self.hwnd.is_null()
            && unsafe { w32::IsWindowEnabled(self.hwnd) } == 0
            && self.slots[3].bmp.is_valid()
        {
            pick = Some(3);
        }
        if pick.is_none() && self.slots[0].bmp.is_valid() {
            pick = Some(0);
        }
        pick
    }

    unsafe fn update_shape_and_redraw(&self, force_update: bool) {
        if self.hwnd.is_null() || w32::IsWindow(self.hwnd) == 0 {
            return;
        }
        let mut rgn: Handle = ptr::null_mut();
        if let Some(idx) = self.active_slot_index() {
            let active = &self.slots[idx];
            if !active.rgba.is_empty() {
                let has_key = self.props.transparent != CLR_DEFAULT;
                if has_key || active.has_alpha {
                    let key = if has_key {
                        self.props.transparent & 0x00FF_FFFF
                    } else {
                        CLR_INVALID
                    };
                    rgn = ui_common::create_region_from_image(&active.rgba, key);
                }
            }
        }
        if w32::SetWindowRgn(self.hwnd, rgn, 1) == 0 && !rgn.is_null() {
            w32::DeleteObject(rgn);
        }
        w32::InvalidateRect(self.hwnd, ptr::null(), 1);
        if force_update {
            w32::UpdateWindow(self.hwnd);
        }
    }

    unsafe fn set_visual_state(&mut self, state: i32) {
        if state == self.visual_state {
            return;
        }
        self.visual_state = state;
        self.update_shape_and_redraw(true);
    }

    unsafe fn set_press_state(&mut self, pressed: bool) {
        if self.toggle {
            self.pressed = pressed;
            self.set_visual_state(if pressed { 2 } else { 0 });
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

        let mem_dc = w32::CreateCompatibleDC(hdc);
        let mem_bmp = if !mem_dc.is_null() {
            CreateCompatibleBitmap(hdc, cw, ch)
        } else {
            ptr::null_mut()
        };
        let mut dc = hdc;
        let mut old_bmp: Handle = ptr::null_mut();
        if !mem_dc.is_null() && !mem_bmp.is_null() {
            old_bmp = w32::SelectObject(mem_dc, mem_bmp);
            dc = mem_dc;
        }

        let bg = w32::GetSysColor(w32::COLOR_BTNFACE);
        let bg_br = w32::CreateSolidBrush(bg);
        if !bg_br.is_null() {
            w32::FillRect(dc, &rc, bg_br);
            w32::DeleteObject(bg_br);
        }

        if let Some(idx) = self.active_slot_index() {
            let active = &self.slots[idx];
            if active.bmp.is_valid() && active.w > 0 && active.h > 0 {
                ui_common::draw_image_mode(
                    dc,
                    active.bmp.get(),
                    active.w,
                    active.h,
                    active.has_alpha,
                    rc,
                    Some(rc),
                    0,
                    bg,
                    false,
                );
            }
        } else if self.in_design_mode {
            let mut edge_rc = rc;
            w32::DrawEdge(dc, &mut edge_rc, w32::EDGE_RAISED, w32::BF_RECT);
        }

        if dc != hdc {
            w32::BitBlt(hdc, 0, 0, cw, ch, dc, 0, 0, w32::SRCCOPY);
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
unsafe fn pic_btn_msg_handler(
    state_ptr: *mut c_void,
    hwnd: Handle,
    msg: u32,
    wparam: usize,
    lparam: isize,
) -> Option<isize> {
    if state_ptr.is_null() {
        return None;
    }
    let state_raw = state_ptr as *mut PicBtnState;
    match msg {
        w32::WM_ERASEBKGND => Some(1),
        w32::WM_PAINT => {
            let mut ps = w32::PAINTSTRUCT::default();
            let hdc = w32::BeginPaint(hwnd, &mut ps);
            if !hdc.is_null() {
                (*state_raw).paint_client(hdc);
            }
            w32::EndPaint(hwnd, &ps);
            Some(0)
        }
        w32::WM_PRINTCLIENT => {
            if wparam != 0 {
                (*state_raw).paint_client(wparam as Handle);
            }
            Some(0)
        }
        WM_ENABLE => {
            let lr = w32::DefSubclassProc(hwnd, msg, wparam, lparam);
            (*state_raw).update_shape_and_redraw(true);
            Some(lr)
        }
        w32::WM_LBUTTONDOWN => {
            let (in_design, toggle) = {
                let s = &*state_raw;
                (s.in_design_mode, s.toggle)
            };
            if !in_design {
                let mut rc = w32::RECT::default();
                w32::GetClientRect(hwnd, &mut rc);
                let pt = w32::POINT {
                    x: (lparam as i16) as i32,
                    y: ((lparam >> 16) as i16) as i32,
                };
                if PtInRect(&rc, pt) != 0 && w32::IsWindowEnabled(hwnd) != 0 && !toggle {
                    (*state_raw).set_visual_state(2);
                    if GetCapture() != hwnd {
                        SetCapture(hwnd);
                    }
                }
            }
            None
        }
        w32::WM_LBUTTONUP => {
            let (in_design, toggle, pressed, form_id, unit_id) = {
                let s = &*state_raw;
                (s.in_design_mode, s.toggle, s.pressed, s.form_id, s.unit_id)
            };
            if !in_design {
                if GetCapture() == hwnd {
                    ReleaseCapture();
                }
                let mut rc = w32::RECT::default();
                w32::GetClientRect(hwnd, &mut rc);
                let pt = w32::POINT {
                    x: (lparam as i16) as i32,
                    y: ((lparam >> 16) as i16) as i32,
                };
                if PtInRect(&rc, pt) != 0 && w32::IsWindowEnabled(hwnd) != 0 {
                    if toggle {
                        (*state_raw).set_press_state(!pressed);
                    } else {
                        (*state_raw).set_visual_state(0);
                    }
                    let _ = ui_common::fire_unit_event_full(form_id, unit_id, 0, &[]);
                }
            }
            None
        }
        w32::WM_MOUSEMOVE => {
            let (in_design, toggle) = {
                let s = &*state_raw;
                (s.in_design_mode, s.toggle)
            };
            if !in_design {
                if toggle || w32::IsWindowEnabled(hwnd) == 0 {
                    if GetCapture() == hwnd {
                        ReleaseCapture();
                    }
                    return None;
                }
                let mut rc = w32::RECT::default();
                w32::GetClientRect(hwnd, &mut rc);
                let pt = w32::POINT {
                    x: (lparam as i16) as i32,
                    y: ((lparam >> 16) as i16) as i32,
                };
                let inside = PtInRect(&rc, pt) != 0;
                let mut screen_pt = pt;
                ClientToScreen(hwnd, &mut screen_pt);
                let hit = WindowFromPoint(screen_pt);
                if hit == hwnd || (hit.is_null() && inside) {
                    if GetCapture() != hwnd {
                        SetCapture(hwnd);
                    }
                    (*state_raw).set_visual_state(if (wparam & MK_LBUTTON) != 0 { 2 } else { 1 });
                } else {
                    if (wparam & MK_LBUTTON) == 0 && GetCapture() == hwnd {
                        ReleaseCapture();
                    }
                    (*state_raw).set_visual_state(0);
                }
            }
            None
        }
        WM_CAPTURECHANGED => {
            let (in_design, toggle) = {
                let s = &*state_raw;
                (s.in_design_mode, s.toggle)
            };
            if !in_design && !toggle {
                (*state_raw).set_visual_state(0);
            }
            None
        }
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
    let mut props = PicBtnProps::default();
    if !props.load_raw(all_data, all_data_size) {
        return 0;
    }
    let null_brush = w32::GetStockObject(w32::NULL_BRUSH);
    ui_common::ensure_window_class_registered(
        "_EL_PicBtn",
        w32::CS_HREDRAW | w32::CS_VREDRAW | w32::CS_DBLCLKS,
        null_brush,
    );

    let style = dw_style | w32::WS_CHILD | w32::WS_CLIPSIBLINGS;
    let hwnd = ui_common::create_window_utf8(
        0,
        "_EL_PicBtn",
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

    let mut state = Box::new(PicBtnState::new(
        win_form_id,
        unit_id,
        in_design_mode != 0,
        props,
    ));
    state.hwnd = hwnd;
    state.toggle = state.props.mode == 1;
    state.pressed = state.props.pressed != 0;
    for slot in 0..4 {
        state.decode_slot(slot);
    }
    state.update_shape_and_redraw(false);
    let init_pressed = state.pressed;
    state.set_press_state(init_pressed);

    let hunit = ui_host::register_native_unit(
        hwnd,
        parent_wnd,
        win_form_id,
        unit_id,
        in_design_mode != 0,
        PIC_BTN_KIND_TAG,
        state,
        Some(pic_btn_msg_handler),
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
    let state_ptr = ui_host::find_unit_state_ptr(h_unit, PIC_BTN_KIND_TAG) as *mut PicBtnState;
    if state_ptr.is_null() {
        return 0;
    }
    let val = &*value;
    let s = &mut *state_ptr;
    match index {
        0 => {
            s.props.mode = if val.int_val > 0 { 1 } else { 0 };
            s.toggle = s.props.mode == 1;
        }
        1 => {
            s.props.pressed = if val.bool_val != 0 { 1 } else { 0 };
            s.set_press_state(s.props.pressed != 0);
        }
        2..=5 => {
            let slot = (index - 2) as usize;
            if !ui_common::set_blob_from_prop(&mut s.props.images[slot], val) {
                return 0;
            }
            s.decode_slot(slot);
            if (slot == 1 && s.visual_state != 1)
                || (slot == 2 && s.visual_state != 2)
                || (slot == 3 && !s.hwnd.is_null() && w32::IsWindowEnabled(s.hwnd) != 0)
            {
                return 0;
            }
            s.update_shape_and_redraw(true);
        }
        6 => {
            if val.color != s.props.transparent {
                s.props.transparent = val.color;
                s.update_shape_and_redraw(true);
            }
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
    let ok = ui_host::with_unit_state::<PicBtnState, bool>(h_unit, PIC_BTN_KIND_TAG, |s| {
        let out_ref = &mut *out;
        match index {
            0 => out_ref.int_val = s.props.mode,
            1 => {
                out_ref.bool_val = if s.in_design_mode {
                    s.props.pressed
                } else if s.pressed {
                    1
                } else {
                    0
                };
            }
            2..=5 => {
                let img = &mut s.props.images[(index - 2) as usize];
                out_ref.data = UnitPropertyBinary {
                    data: if img.is_empty() {
                        ptr::null_mut()
                    } else {
                        img.as_mut_ptr()
                    },
                    data_size: img.len() as i32,
                };
            }
            6 => out_ref.color = s.props.transparent,
            _ => return false,
        }
        true
    })
    .unwrap_or(false);
    i32::from(ok)
}

#[cfg(windows)]
unsafe extern "system" fn get_all_property_data(h_unit: HUnit) -> Handle {
    ui_host::with_unit_state::<PicBtnState, Handle>(h_unit, PIC_BTN_KIND_TAG, |s| {
        let total: usize = 32 + s.props.images.iter().map(Vec::len).sum::<usize>();
        let mut wr = PropWriter::with_capacity(total);
        s.props.save(&mut wr);
        wr.to_hglobal(None)
    })
    .unwrap_or(ptr::null_mut())
}

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = PicBtn,
    |id| {
        #[cfg(windows)]
        {
            match id {
                InterfaceId::CREATE_UNIT => Some(core::mem::transmute::<PfnCreateUnit, PfnInterface>(create_unit)),
                InterfaceId::NOTIFY_PROPERTY_CHANGED => Some(core::mem::transmute::<PfnNotifyPropertyChanged, PfnInterface>(notify_property_changed)),
                InterfaceId::GET_ALL_PROPERTY_DATA => Some(core::mem::transmute::<PfnGetAllPropertyData, PfnInterface>(get_all_property_data)),
                InterfaceId::GET_PROPERTY_DATA => Some(core::mem::transmute::<PfnGetPropertyData, PfnInterface>(get_property_data)),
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

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(44);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("图形按钮"),
    eg_name: edk::cstr!("PicBtn"),
    explain: core::ptr::null(),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::CANNOT_GET_FOCUS.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 271,
    event_count: 1,
    event_begin: EVENTS.as_ptr(),
    property_count: 15,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
