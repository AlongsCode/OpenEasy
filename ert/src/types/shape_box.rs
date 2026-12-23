//! 数据类型 6「外形框」 (ShapeBox)
//! exact `CPIShapeBox v1` wire parity, double-buffered GDI shapes (rect, square,
//! ellipse, circle, round-rect, round-square, H/V line), 2-pass sunken/raised bevels,
//! `WM_PAINT` + `WM_PRINTCLIENT`, `handle_container_reflect`, and 12 automatic common events.

use core::ffi::{c_char, c_void};
use core::ptr;

use edk::abi::*;

#[cfg(windows)]
use crate::runtime::ui_common::{self, w32, PropReader, PropWriter, CLR_DEFAULT};
#[cfg(windows)]
use crate::runtime::ui_host;

#[cfg(windows)]
pub(crate) const SHAPE_BOX_KIND_TAG: u32 = 0x4B00_0006;

#[cfg(windows)]
const PS_DASH: i32 = 1;
#[cfg(windows)]
const PS_DOT: i32 = 2;
#[cfg(windows)]
const PS_DASHDOT: i32 = 3;
#[cfg(windows)]
const PS_DASHDOTDOT: i32 = 4;
#[cfg(windows)]
const PS_NULL: i32 = 5;
#[cfg(windows)]
const PS_INSIDEFRAME: i32 = 6;
#[cfg(windows)]
const NULL_PEN: i32 = 8;

#[cfg(windows)]
#[allow(clashing_extern_declarations)]
#[link(name = "gdi32")]
extern "system" {
    fn CreateCompatibleBitmap(hdc: w32::HDC, cx: i32, cy: i32) -> w32::HBITMAP;
    fn Rectangle(hdc: w32::HDC, left: i32, top: i32, right: i32, bottom: i32) -> w32::BOOL;
    fn Ellipse(hdc: w32::HDC, left: i32, top: i32, right: i32, bottom: i32) -> w32::BOOL;
}

#[cfg(windows)]
#[allow(clashing_extern_declarations)]
#[link(name = "user32")]
extern "system" {
    fn OffsetRect(lprc: *mut w32::RECT, dx: i32, dy: i32) -> w32::BOOL;
}

static PROPERTIES: [UnitProperty; 15] = edk::edk_host_public_props![
    edk::edk_unit_prop!("背景颜色", "BackColor", PropertyKind::COLOR_BACK, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("外形", "shape", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "", "矩形\0正方形\0椭圆\0圆\0圆角矩形\0圆角正方形\0横向线\0纵向线\0"),
    edk::edk_unit_prop!("线条效果", "effect", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "", "通常\0凹入\0凸出\0"),
    edk::edk_unit_prop!("线型", "LineStyle", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "", "无\0直线\0划线\0点线\0点划线\0双点划线\0"),
    edk::edk_unit_prop!("线宽", "LineWidth", PropertyKind::INT, PropertyState::OS_WINDOWS, "注意：仅在线条效果为“通常”且线型为“直线”时才有效"),
    edk::edk_unit_prop!("线条颜色", "LineColor", PropertyKind::COLOR, PropertyState::OS_WINDOWS, "注意：仅在线条效果为“通常”时才有效"),
    edk::edk_unit_prop!("填充颜色", "FillColor", PropertyKind::COLOR_TRANS, PropertyState::OS_WINDOWS, "注意：仅在外形不为线条时才有效"),
];

/// Exact `CPIShapeBox v1` wire layout (`krnl2.cpp:2220-2250`).
#[cfg(windows)]
#[derive(Clone, Debug, PartialEq, Eq)]
struct ShapeBoxProps {
    background: u32,
    shape: i32,
    line_effect: i32,
    line_style: i32,
    line_width: i32,
    line_color: u32,
    fill_color: u32,
}

#[cfg(windows)]
impl Default for ShapeBoxProps {
    fn default() -> Self {
        Self {
            background: CLR_DEFAULT,
            shape: 0,
            line_effect: 0,
            line_style: 1,
            line_width: 1,
            line_color: 0,
            fill_color: CLR_DEFAULT,
        }
    }
}

#[cfg(windows)]
impl ShapeBoxProps {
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
            self.background = v;
        }
        if let Some(v) = rd.read_i32() {
            self.shape = v;
        }
        if let Some(v) = rd.read_i32() {
            self.line_effect = v;
        }
        if let Some(v) = rd.read_i32() {
            self.line_style = v;
        }
        if let Some(v) = rd.read_i32() {
            self.line_width = v;
        }
        if let Some(v) = rd.read_u32() {
            self.line_color = v;
        }
        if let Some(v) = rd.read_u32() {
            self.fill_color = v;
        }
        if !rd.is_ok() {
            self.reset();
            return false;
        }
        true
    }

    fn save(&self, wr: &mut PropWriter) {
        wr.write_u32(1);
        wr.write_u32(self.background);
        wr.write_i32(self.shape);
        wr.write_i32(self.line_effect);
        wr.write_i32(self.line_style);
        wr.write_i32(self.line_width);
        wr.write_u32(self.line_color);
        wr.write_u32(self.fill_color);
    }
}

#[cfg(windows)]
struct ShapeBoxState {
    hwnd: Handle,
    props: ShapeBoxProps,
}

#[cfg(windows)]
impl ShapeBoxState {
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
        let mut client = w32::RECT::default();
        w32::GetClientRect(self.hwnd, &mut client);
        let cw = client.right - client.left;
        let ch = client.bottom - client.top;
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

        let bg_br = w32::CreateSolidBrush(ui_common::resolve_back_color(self.props.background));
        if !bg_br.is_null() {
            w32::FillRect(dc, &client, bg_br);
            w32::DeleteObject(bg_br);
        }

        const PEN_STYLES: [i32; 6] = [
            PS_NULL,
            PS_INSIDEFRAME,
            PS_DASH,
            PS_DOT,
            PS_DASHDOT,
            PS_DASHDOTDOT,
        ];
        let pen_style = if (0..6).contains(&self.props.line_style) {
            PEN_STYLES[self.props.line_style as usize]
        } else {
            PS_DASHDOTDOT
        };
        let bevel = self.props.line_effect != 0;
        let width = if !bevel && self.props.line_style == 1 && self.props.line_width != 1 {
            self.props.line_width
        } else {
            0
        };
        let first_clr = if bevel {
            if self.props.line_effect == 1 {
                0x00FF_FFFF
            } else {
                0x0000_0000
            }
        } else {
            self.props.line_color & 0x00FF_FFFF
        };

        let pen1 = w32::CreatePen(pen_style, width, first_clr);
        let mut pen2: Handle = ptr::null_mut();
        let mut rect = client;
        if bevel {
            let second_clr = if self.props.line_effect == 1 {
                0x0000_0000
            } else {
                0x00FF_FFFF
            };
            pen2 = w32::CreatePen(pen_style, 0, second_clr);
            if self.props.shape != 6 {
                rect.left += 1;
            }
            if self.props.shape != 7 {
                rect.top += 1;
            }
        }

        let rw = (rect.right - rect.left) / 5;
        let rh = (rect.bottom - rect.top) / 5;
        if matches!(self.props.shape, 1 | 3 | 5) {
            let w = rect.right - rect.left;
            let h = rect.bottom - rect.top;
            if h > w {
                rect.top += (h - w) / 2;
                rect.bottom = rect.top + w;
            } else {
                rect.left += (w - h) / 2;
                rect.right = rect.left + h;
            }
        }

        let fill_br = if self.props.fill_color != CLR_DEFAULT {
            w32::CreateSolidBrush(self.props.fill_color & 0x00FF_FFFF)
        } else {
            ptr::null_mut()
        };

        let saved = w32::SaveDC(dc);
        if saved != 0 {
            w32::SetBkMode(dc, w32::TRANSPARENT);
            let passes = if bevel { 2 } else { 1 };
            for pass in 0..passes {
                let hp = if pass != 0 { pen2 } else { pen1 };
                w32::SelectObject(
                    dc,
                    if !hp.is_null() {
                        hp
                    } else {
                        w32::GetStockObject(NULL_PEN)
                    },
                );
                if pass == 0 && !fill_br.is_null() {
                    w32::SelectObject(dc, fill_br);
                } else {
                    w32::SelectObject(dc, w32::GetStockObject(w32::NULL_BRUSH));
                }

                match self.props.shape {
                    0 | 1 => {
                        Rectangle(dc, rect.left, rect.top, rect.right, rect.bottom);
                        OffsetRect(&mut rect, -1, -1);
                    }
                    2 | 3 => {
                        Ellipse(dc, rect.left, rect.top, rect.right, rect.bottom);
                        OffsetRect(&mut rect, -1, -1);
                    }
                    4 | 5 => {
                        w32::RoundRect(dc, rect.left, rect.top, rect.right, rect.bottom, rw, rh);
                        OffsetRect(&mut rect, -1, -1);
                    }
                    6 => {
                        w32::MoveToEx(dc, rect.left, rect.top, ptr::null_mut());
                        w32::LineTo(dc, rect.right, rect.top);
                        rect.top -= 1;
                    }
                    7 => {
                        w32::MoveToEx(dc, rect.left, rect.top, ptr::null_mut());
                        w32::LineTo(dc, rect.left, rect.bottom);
                        rect.left -= 1;
                    }
                    _ => {}
                }
            }
            w32::RestoreDC(dc, saved);
        }

        if !fill_br.is_null() {
            w32::DeleteObject(fill_br);
        }
        if !pen2.is_null() {
            w32::DeleteObject(pen2);
        }
        if !pen1.is_null() {
            w32::DeleteObject(pen1);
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
unsafe fn shape_box_msg_handler(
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
    let state = &*(state_ptr as *const ShapeBoxState);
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
    let mut props = ShapeBoxProps::default();
    if !props.load_raw(all_data, all_data_size) {
        return 0;
    }
    let null_brush = w32::GetStockObject(w32::NULL_BRUSH);
    ui_common::ensure_window_class_registered(
        "_EL_ShapeBox",
        w32::CS_HREDRAW | w32::CS_VREDRAW | w32::CS_DBLCLKS,
        null_brush,
    );

    let style = dw_style | w32::WS_CHILD | w32::WS_CLIPSIBLINGS;
    let hwnd = ui_common::create_window_utf8(
        0,
        "_EL_ShapeBox",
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
    let state = Box::new(ShapeBoxState { hwnd, props });
    let hunit = ui_host::register_native_unit(
        hwnd,
        parent_wnd,
        win_form_id,
        unit_id,
        in_design_mode != 0,
        SHAPE_BOX_KIND_TAG,
        state,
        Some(shape_box_msg_handler),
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
    let _ = ui_host::with_unit_state::<ShapeBoxState, ()>(h_unit, SHAPE_BOX_KIND_TAG, |s| {
        let val = &*value;
        match index {
            0 => s.props.background = val.color,
            1 => s.props.shape = val.int_val.clamp(0, 7),
            2 => s.props.line_effect = val.int_val.clamp(0, 2),
            3 => s.props.line_style = val.int_val.clamp(0, 5),
            4 => s.props.line_width = val.int_val.max(0),
            5 => s.props.line_color = val.color,
            6 => s.props.fill_color = val.color,
            _ => return,
        }
        s.redraw();
    });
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
    let ok = ui_host::with_unit_state::<ShapeBoxState, bool>(h_unit, SHAPE_BOX_KIND_TAG, |s| {
        let out_ref = &mut *out;
        match index {
            0 => out_ref.color = s.props.background,
            1 => out_ref.int_val = s.props.shape,
            2 => out_ref.int_val = s.props.line_effect,
            3 => out_ref.int_val = s.props.line_style,
            4 => out_ref.int_val = s.props.line_width,
            5 => out_ref.color = s.props.line_color,
            6 => out_ref.color = s.props.fill_color,
            _ => return false,
        }
        true
    })
    .unwrap_or(false);
    i32::from(ok)
}

#[cfg(windows)]
unsafe extern "system" fn get_all_property_data(h_unit: HUnit) -> Handle {
    ui_host::with_unit_state::<ShapeBoxState, Handle>(h_unit, SHAPE_BOX_KIND_TAG, |s| {
        let mut wr = PropWriter::with_capacity(32);
        s.props.save(&mut wr);
        wr.to_hglobal(None)
    })
    .unwrap_or(ptr::null_mut())
}

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = ShapeBox,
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

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(6);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("外形框"),
    eg_name: edk::cstr!("ShapeBox"),
    explain: core::ptr::null(),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::CONTAINER.raw() | DataTypeState::CANNOT_GET_FOCUS.raw() | DataTypeState::OS_WIN.raw() | 0x4000000u32),
    unit_bmp_id: 1002,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 15,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
