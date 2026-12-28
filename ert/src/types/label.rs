//! 数据类型 9「标签」 (Label)
//! custom background/border/PNG-Alpha `底图`/shadow/alignment/wordwrap painting,
//! `WM_PRINTCLIENT` offscreen capture, `0x8075` (`32885`) DLL feedback event,
//! 12 automatic common events via `ui_host`, and exact `CPILabel v2` wire parity.

use core::ffi::{c_char, c_void};
use core::ptr;

use edk::abi::*;

use crate::runtime::image;
use crate::runtime::ui_common::{self, kind_tag, PropReader, PropWriter, CLR_DEFAULT};
#[cfg(windows)]
use crate::runtime::ui_common::{ScopedHBitmap, ScopedHFont};
use crate::runtime::ui_host;

#[cfg(windows)]
use crate::runtime::ui_common::w32;

#[cfg(windows)]
const SS_NOTIFY: u32 = 0x0100;
#[cfg(windows)]
const WM_ENABLE: u32 = 0x000A;
#[cfg(windows)]
const WM_SETTEXT: u32 = 0x000C;
#[cfg(windows)]
pub(crate) const K_MSG_LABEL_FEEDBACK: u32 = 0x8075; // 32885

#[cfg(windows)]
#[link(name = "gdi32")]
extern "system" {
    fn IntersectClipRect(hdc: w32::HDC, left: i32, top: i32, right: i32, bottom: i32) -> i32;
}

static PROPERTIES: [UnitProperty; 29] = edk::edk_host_public_props![
    edk::edk_unit_prop!("标题", "caption", PropertyKind::TEXT, PropertyState::OS_WINDOWS, "如果希望某一字符成为本标签后可停留焦点组件的访问键，可以在该字符前面加上一个 & 字符"),
    edk::edk_unit_prop!("效果", "effect", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "如果将本属性值设置为\"透明\"(在设计模式下无效果,不支持在运行时修改),则标签的背景将为透明,此时\"背景颜色\"属性将不起作用.", "通常\0凹入\0凸出\0阴影\0透明\0"),
    edk::edk_unit_prop!("边框", "border", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "", "无边框\0凹入式\0凸出式\0浅凹入式\0镜框式\0单线边框式\0渐变镜框式\0"),
    edk::edk_unit_prop!("渐变边框宽度", "", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::OS_WINDOWS.raw()), ""),
    edk::edk_unit_prop!("渐变边框颜色1", "", PropertyKind::COLOR_TRANS, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::OS_WINDOWS.raw()), ""),
    edk::edk_unit_prop!("渐变边框颜色2", "", PropertyKind::COLOR_TRANS, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::OS_WINDOWS.raw()), ""),
    edk::edk_unit_prop!("渐变边框颜色3", "", PropertyKind::COLOR_TRANS, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::OS_WINDOWS.raw()), ""),
    edk::edk_unit_prop!("字体", "font", PropertyKind::FONT, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("文本颜色", "TextColor", PropertyKind::COLOR, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("背景颜色", "BackColor", PropertyKind::COLOR_BACK, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("底图", "BackPic", PropertyKind::PIC, PropertyState::OS_WINDOWS, "本属性指定显示在标签背景上的图片"),
    edk::edk_unit_prop!("底图方式", "BackPicMode", PropertyKind::PICK_INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::OS_WINDOWS.raw()), "如果设定了底图，本属性指定标签背景上底图的显示方式", "图片居左上\0图片平铺\0图片居中\0"),
    edk::edk_unit_prop!("渐变背景方式", "", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "本属性只有在未设定底图的前提下才有效", "无渐变背景\0从上到下\0从左到右\0从左上到右下\0从右上到左下\0从下到上\0从右到左\0从右下到左上\0从左下到右上\0"),
    edk::edk_unit_prop!("渐变背景颜色1", "", PropertyKind::COLOR_TRANS, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::OS_WINDOWS.raw()), ""),
    edk::edk_unit_prop!("渐变背景颜色2", "", PropertyKind::COLOR_TRANS, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::OS_WINDOWS.raw()), ""),
    edk::edk_unit_prop!("渐变背景颜色3", "", PropertyKind::COLOR_TRANS, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::OS_WINDOWS.raw()), ""),
    edk::edk_unit_prop!("横向对齐方式", "HorzAlignMode", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "", "左对齐\0居中\0右对齐\0"),
    edk::edk_unit_prop!("是否自动折行", "", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "本属性设定当文本内容超出右界后是否自动转到下一行显示"),
    edk::edk_unit_prop!("纵向对齐方式", "VertAlignMode", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "如果选用自动折行则本属性无效", "顶对齐\0居中\0底对齐\0"),
    edk::edk_unit_prop!("数据源", "DataSource", PropertyKind::DATA_SOURCE, PropertyState::OS_WINDOWS, "指定提供数据的数据源组件名"),
    edk::edk_unit_prop!("数据列", "DataCol", PropertyKind::DATA_COLUMN, PropertyState::OS_WINDOWS, "指定数据源中的数据列，可以是列名或以1开始的列序号文本"),
];

static EVENTS: [EventInfo2; 1] = [
    edk::edk_event2!("反馈事件", "本事件用作与外部DLL交互或者其它场合，事件子程序处理完毕后可以根据需要决定是否返回值（注：信息值为32885）", EventState(EventState::RETURN_INT.raw() | EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()), [
        edk::edk_event_arg2!("参数一", "反馈事件所带过来的第一个参数", EventArgState::NONE, SDT_INT),
        edk::edk_event_arg2!("参数二", "反馈事件所带过来的第二个参数", EventArgState::NONE, SDT_INT),
    ], SDT_INT),
];

/// Exact `CPILabel v2` wire layout (`krnl2.cpp:142-191`).
#[derive(Clone, Debug)]
struct LabelProps {
    caption: String,
    source: String,
    column: String,
    font: Vec<u8>,
    picture: Vec<u8>,
    values: [u32; 19],
}

impl Default for LabelProps {
    fn default() -> Self {
        let mut p = Self {
            caption: "标签".to_owned(),
            source: String::new(),
            column: String::new(),
            font: Vec::new(),
            picture: Vec::new(),
            values: [0u32; 19],
        };
        p.values[3] = 8;
        p.values[4] = 0x0080_8080;
        p.values[6] = 0x0080_8080;
        p.values[13] = 0x0080_8080;
        p.values[15] = 0x0080_8080;
        p.values[5] = 0x00FF_FFFF;
        p.values[14] = 0x00FF_FFFF;
        p.values[9] = CLR_DEFAULT;
        p.values[11] = 1;
        p.values[18] = 1;
        p
    }
}

impl LabelProps {
    const WIRE_ORDER: [usize; 16] = [1, 3, 2, 4, 5, 6, 8, 9, 11, 12, 13, 14, 15, 16, 18, 17];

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
        for &idx in &Self::WIRE_ORDER {
            if let Some(v) = rd.read_u32() {
                self.values[idx] = v;
            }
        }
        if let Some(b) = rd.read_blob() {
            self.font = b;
        }
        if let Some(b) = rd.read_blob() {
            self.picture = b;
        }
        if let Some(s) = rd.read_string(false) {
            self.caption = s;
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
        for &idx in &Self::WIRE_ORDER {
            wr.write_u32(self.values[idx]);
        }
        wr.write_blob(&self.font);
        wr.write_blob(&self.picture);
        wr.write_string(&self.caption);
        wr.write_string(&self.source);
        wr.write_string(&self.column);
    }
}

#[cfg(windows)]
use crate::types::data_src::{self, RecordBinding};

#[cfg(windows)]
struct LabelState {
    binding: RecordBinding,
    hwnd: Handle,
    form_id: u32,
    unit_id: u32,
    in_design_mode: bool,
    props: LabelProps,
    caption_cache: Vec<u8>,
    source_cache: Vec<u8>,
    column_cache: Vec<u8>,
    font_handle: ScopedHFont,
    back_pic_bmp: ScopedHBitmap,
    back_pic_w: i32,
    back_pic_h: i32,
    back_pic_has_alpha: bool,
}

#[cfg(windows)]
impl LabelState {
    fn rebuild_font(&mut self) {
        let hf = ui_common::create_font_from_bytes(&self.props.font);
        self.font_handle.reset(hf);
    }

    fn rebuild_back_pic(&mut self) {
        self.back_pic_bmp.reset(ptr::null_mut());
        self.back_pic_w = 0;
        self.back_pic_h = 0;
        self.back_pic_has_alpha = false;
        if self.props.picture.is_empty() {
            return;
        }
        let Some(img) = image::decode(&self.props.picture, 32) else {
            return;
        };
        let hb = ui_common::create_hbitmap_premul(&img);
        if hb.is_null() {
            return;
        }
        self.back_pic_bmp.reset(hb);
        self.back_pic_w = img.width as i32;
        self.back_pic_h = img.height as i32;
        self.back_pic_has_alpha = img.has_alpha;
    }

    fn is_transparent(&self) -> bool {
        !self.in_design_mode && self.props.values[1] == 4
    }

    fn redraw(&self) {
        if self.hwnd.is_null() || unsafe { w32::IsWindow(self.hwnd) } == 0 {
            return;
        }
        unsafe {
            if self.is_transparent() {
                let parent = w32::GetParent(self.hwnd);
                if !parent.is_null() && w32::IsWindow(parent) != 0 {
                    let mut rc = w32::RECT::default();
                    if w32::GetWindowRect(self.hwnd, &mut rc) != 0 {
                        w32::MapWindowPoints(
                            ptr::null_mut(),
                            parent,
                            (&mut rc as *mut w32::RECT).cast::<w32::POINT>(),
                            2,
                        );
                        w32::RedrawWindow(
                            parent,
                            &rc,
                            ptr::null_mut(),
                            w32::RDW_INVALIDATE | w32::RDW_ERASE | w32::RDW_ALLCHILDREN,
                        );
                    }
                }
            }
            w32::InvalidateRect(self.hwnd, ptr::null(), 0);
        }
    }

    unsafe fn paint_client(&self, hdc: Handle) {
        if hdc.is_null() || self.hwnd.is_null() {
            return;
        }
        let mut bounds = w32::RECT::default();
        w32::GetClientRect(self.hwnd, &mut bounds);
        let saved = w32::SaveDC(hdc);
        if saved == 0 {
            return;
        }

        IntersectClipRect(hdc, bounds.left, bounds.top, bounds.right, bounds.bottom);

        // Concentric 3-stop gradient mirror frame for border mode 6 (渐变镜框式)
        if self.props.values[2] == 6 && (self.props.values[3] as i32) > 0 {
            let bw = self.props.values[3] as i32;
            let mut fstops = [0u32; 3];
            let mut fcount = 0usize;
            for &raw in &self.props.values[4..=6] {
                if raw != CLR_DEFAULT && raw != ui_common::CLR_INVALID {
                    fstops[fcount] = raw & 0x00FF_FFFF;
                    fcount += 1;
                }
            }
            if fcount == 0 {
                fstops[0] = 0x0080_8080;
                fcount = 1;
            }
            let max_ring = bw.min((bounds.right - bounds.left + 1) / 2)
                .min((bounds.bottom - bounds.top + 1) / 2);
            for step in 0..max_ring {
                let clr = if fcount == 1 || bw <= 1 {
                    fstops[0]
                } else {
                    let segs = (fcount - 1) as f64;
                    let scaled = (step as f64) * segs / ((bw - 1) as f64);
                    let seg = (scaled as usize).min(fcount - 2);
                    let frac = (scaled - (seg as f64)).clamp(0.0, 1.0);
                    let c0 = fstops[seg];
                    let c1 = fstops[seg + 1];
                    let lerp = |a: u32, b: u32| -> u32 {
                        ((a as i32) + (((b as i32) - (a as i32)) as f64 * frac) as i32)
                            .clamp(0, 255) as u32
                    };
                    lerp(c0 & 0xFF, c1 & 0xFF)
                        | (lerp((c0 >> 8) & 0xFF, (c1 >> 8) & 0xFF) << 8)
                        | (lerp((c0 >> 16) & 0xFF, (c1 >> 16) & 0xFF) << 16)
                };
                let fbr = w32::CreateSolidBrush(clr);
                if !fbr.is_null() {
                    let l = bounds.left + step;
                    let t = bounds.top + step;
                    let r = bounds.right - step;
                    let b = bounds.bottom - step;
                    let strips = [
                        w32::RECT { left: l, top: t, right: r, bottom: (t + 1).min(b) },
                        w32::RECT { left: l, top: (b - 1).max(t), right: r, bottom: b },
                        w32::RECT { left: l, top: t, right: (l + 1).min(r), bottom: b },
                        w32::RECT { left: (r - 1).max(l), top: t, right: r, bottom: b },
                    ];
                    for strip in &strips {
                        if strip.right > strip.left && strip.bottom > strip.top {
                            w32::FillRect(hdc, strip, fbr);
                        }
                    }
                    w32::DeleteObject(fbr);
                }
            }
            if bw * 2 < (bounds.right - bounds.left) && bw * 2 < (bounds.bottom - bounds.top) {
                bounds.left += bw;
                bounds.top += bw;
                bounds.right -= bw;
                bounds.bottom -= bw;
                IntersectClipRect(hdc, bounds.left, bounds.top, bounds.right, bounds.bottom);
            } else {
                bounds = w32::RECT::default();
            }
        }

        let is_non_empty = bounds.right > bounds.left && bounds.bottom > bounds.top;
        let has_back_pic = self.back_pic_bmp.is_valid()
            && self.back_pic_w > 0
            && self.back_pic_h > 0;
        let opaque = self.in_design_mode || self.props.values[1] != 4;
        if opaque && is_non_empty {
            let mut painted_gradient = false;
            let grad_mode = self.props.values[12] as i32;
            if !has_back_pic && (1..=8).contains(&grad_mode) {
                let mut stops = [0u32; 3];
                let mut stop_count = 0usize;
                for &raw in &self.props.values[13..=15] {
                    if raw != CLR_DEFAULT && raw != ui_common::CLR_INVALID {
                        stops[stop_count] = raw & 0x00FF_FFFF;
                        stop_count += 1;
                    }
                }
                if stop_count >= 2 {
                    painted_gradient = crate::types::draw_panel::draw_common::fill_gradient_rect(
                        hdc,
                        bounds,
                        Some(bounds),
                        grad_mode,
                        &stops[..stop_count],
                        w32::SRCCOPY,
                    );
                } else if stop_count == 1 {
                    let bg = w32::CreateSolidBrush(stops[0]);
                    if !bg.is_null() {
                        w32::FillRect(hdc, &bounds, bg);
                        w32::DeleteObject(bg);
                        painted_gradient = true;
                    }
                }
            }
            if !painted_gradient {
                let bg = w32::CreateSolidBrush(ui_common::resolve_back_color(self.props.values[9]));
                if !bg.is_null() {
                    w32::FillRect(hdc, &bounds, bg);
                    w32::DeleteObject(bg);
                }
            }
        }

        if has_back_pic && is_non_empty {
            ui_common::draw_image_mode(
                hdc,
                self.back_pic_bmp.get(),
                self.back_pic_w,
                self.back_pic_h,
                self.back_pic_has_alpha,
                bounds,
                Some(bounds),
                self.props.values[11] as i32,
                ui_common::resolve_back_color(self.props.values[9]),
                false,
            );
        }

        let text_u8 = edk::ui::win32::get_window_text_utf8(self.hwnd);
        if !text_u8.is_empty() && is_non_empty {
            let hfont = if self.font_handle.is_valid() {
                self.font_handle.get()
            } else {
                w32::GetStockObject(w32::DEFAULT_GUI_FONT)
            };
            w32::SelectObject(hdc, hfont);

            let mut flags = w32::DT_NOPREFIX;
            if self.props.values[16] == 1 {
                flags |= w32::DT_CENTER;
            } else if self.props.values[16] == 2 {
                flags |= w32::DT_RIGHT;
            }
            if self.props.values[17] == 1 {
                flags |= w32::DT_WORDBREAK | w32::DT_VCENTER;
            } else {
                flags |= w32::DT_SINGLELINE;
                if self.props.values[18] == 1 {
                    flags |= w32::DT_VCENTER;
                } else if self.props.values[18] == 2 {
                    flags |= w32::DT_BOTTOM;
                }
            }

            w32::SetBkMode(hdc, w32::TRANSPARENT);
            let wcap: Vec<u16> = text_u8.encode_utf16().collect();
            let wlen = wcap.len() as i32;

            let effect = self.props.values[1];
            if (1..=3).contains(&effect) {
                let mut shadow = bounds;
                if effect != 2 {
                    let d = if effect == 3 { 2 } else { 1 };
                    shadow.left += d;
                    shadow.right += d;
                    shadow.top += d;
                    shadow.bottom += d;
                }
                w32::SetTextColor(hdc, if effect == 3 { 0x0000_0000 } else { 0x00FF_FFFF });
                w32::DrawTextW(hdc, wcap.as_ptr(), wlen, &mut shadow, flags);
                if effect == 2 {
                    bounds.left += 1;
                    bounds.right += 1;
                    bounds.top += 1;
                    bounds.bottom += 1;
                }
            }
            w32::SetTextColor(hdc, self.props.values[8] & 0x00FF_FFFF);
            w32::DrawTextW(hdc, wcap.as_ptr(), wlen, &mut bounds, flags);
        }

        w32::RestoreDC(hdc, saved);
    }
}

#[cfg(windows)]
unsafe fn label_msg_handler(
    state_ptr: *mut c_void,
    hwnd: Handle,
    msg: u32,
    wparam: usize,
    lparam: isize,
) -> Option<isize> {
    if state_ptr.is_null() {
        return None;
    }

    if msg == data_src::WM_BOUND_RECORD_CHANGED {
        let state = state_ptr as *mut LabelState;
        if let Some(text) = (*state).binding.text(&(*state).props.column) {
            (*state).props.caption.clone_from(&text);
            edk::ui::win32::set_window_text_utf8(hwnd, &text);
            (*state).redraw();
        }
        return Some(0);
    }
    let state_raw = state_ptr as *const LabelState;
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
        WM_SETTEXT | WM_ENABLE => {
            // StaticWndProc 收到 WM_SETTEXT / WM_ENABLE 时会直接 GetDC 用默认 SYSTEM_FONT 绘制，
            // 绕过 WM_PAINT 并在透明标签上留下粗体叠影；改走 DefWindowProcW 仅更新窗口文本/启用态，
            // 再通过 redraw() 统一重绘（透明态同步标脏父窗口背景）。
            let lr = w32::DefWindowProcW(hwnd, msg, wparam, lparam);
            (*state_raw).redraw();
            Some(lr)
        }
        K_MSG_LABEL_FEEDBACK => {
            let (form_id, unit_id) = {
                let s = &*state_raw;
                (s.form_id, s.unit_id)
            };
            let (handled, has_ret, ret) = ui_common::fire_unit_event_full(
                form_id,
                unit_id,
                0,
                &[wparam as i32, lparam as i32],
            );
            Some(if handled && has_ret { ret as isize } else { 0 })
        }
        0x806F | 0x8076 => Some(0),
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
    let mut props = LabelProps::default();
    if !props.load_raw(all_data, all_data_size) {
        return 0;
    }

    let design = in_design_mode != 0;
    let ex_style = if !design && props.values[1] == 4 {
        w32::WS_EX_TRANSPARENT
    } else {
        0
    };
    let style = dw_style | w32::WS_CHILD | w32::WS_CLIPSIBLINGS | SS_NOTIFY;

    let hwnd = ui_common::create_window_utf8(
        ex_style,
        "Static",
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

    let border = props.values[2] as i32;
    let mut state = Box::new(LabelState {
        hwnd,
        form_id: win_form_id,
        unit_id,
        in_design_mode: design,
        props,
        caption_cache: Vec::new(),
        binding: RecordBinding::default(),
        source_cache: Vec::new(),
        column_cache: Vec::new(),
        font_handle: ScopedHFont::default(),
        back_pic_bmp: ScopedHBitmap::default(),
        back_pic_w: 0,
        back_pic_h: 0,
        back_pic_has_alpha: false,
    });
    state.binding = RecordBinding::new(hwnd, win_form_id, design, &state.props.source);
    state.rebuild_font();
    state.rebuild_back_pic();

    ui_common::apply_control_border(hwnd, border);

    let hunit = ui_host::register_native_unit(
        hwnd,
        parent_wnd,
        win_form_id,
        unit_id,
        design,
        kind_tag::LABEL,
        state,
        Some(label_msg_handler),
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
unsafe extern "system" fn property_update_ui(h_unit: HUnit, index: i32) -> Bool {
    let enabled = ui_host::with_unit_state::<LabelState, bool>(h_unit, kind_tag::LABEL, |state| {
        let v = &state.props.values;
        match index {
            3..=6 => v[2] == 6,
            11 => !state.props.picture.is_empty(),
            13..=15 => state.props.picture.is_empty() && v[12] != 0,
            18 => v[17] == 0,
            _ => true,
        }
    })
    .unwrap_or(false);
    i32::from(enabled)
}

#[cfg(windows)]
unsafe extern "system" fn get_property_data(
    h_unit: HUnit,
    index: i32,
    out: *mut UnitPropertyValue,
) -> Bool {
    if out.is_null() || !(0..=20).contains(&index) {
        return 0;
    }
    let ok = ui_host::with_unit_state::<LabelState, bool>(h_unit, kind_tag::LABEL, |state| {
        let out_ref = &mut *out;
        match index {
            0 => {
                out_ref.text =
                    ui_common::write_cstring_cache(&mut state.caption_cache, &state.props.caption);
            }
            19 => {
                out_ref.text =
                    ui_common::write_cstring_cache(&mut state.source_cache, &state.props.source);
            }
            20 => {
                out_ref.text =
                    ui_common::write_cstring_cache(&mut state.column_cache, &state.props.column);
            }
            7 => {
                out_ref.data = UnitPropertyBinary {
                    data: if state.props.font.is_empty() {
                        ptr::null_mut()
                    } else {
                        state.props.font.as_mut_ptr()
                    },
                    data_size: state.props.font.len() as i32,
                };
            }
            10 => {
                out_ref.data = UnitPropertyBinary {
                    data: if state.props.picture.is_empty() {
                        ptr::null_mut()
                    } else {
                        state.props.picture.as_mut_ptr()
                    },
                    data_size: state.props.picture.len() as i32,
                };
            }
            i if (1..=18).contains(&i) => {
                out_ref.int_val = state.props.values[i as usize] as i32;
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
    if value.is_null() || !(0..=20).contains(&index) {
        return 0;
    }
    ui_host::with_unit_state::<LabelState, Bool>(h_unit, kind_tag::LABEL, |state| {
        let val = &*value;
        match index {
            0 => {
                state.props.caption = ui_common::cstr_to_string(val.text);
                let _ = edk::ui::win32::set_window_text_utf8(state.hwnd, &state.props.caption);
            }
            7 => {
                if !ui_common::set_blob_from_prop(&mut state.props.font, val) {
                    return 0;
                }
                state.rebuild_font();
            }
            10 => {
                if !ui_common::set_blob_from_prop(&mut state.props.picture, val) {
                    return 0;
                }
                state.rebuild_back_pic();
            }
            19 => {
                state.props.source = ui_common::cstr_to_string(val.text);
                state.binding.set_source(&state.props.source);
            }
            20 => {
                state.props.column = ui_common::cstr_to_string(val.text);
                state.binding.refresh();
            }
            i if (1..=18).contains(&i) => {
                let mut n = val.int_val;
                let max_val = match i {
                    1 => Some(4),
                    2 => Some(6),
                    3 => {
                        n = n.max(5);
                        None
                    }
                    11 | 16 | 18 => Some(2),
                    12 => Some(8),
                    _ => None,
                };
                if let Some(m) = max_val {
                    n = n.clamp(0, m);
                }
                if i == 1 && !state.in_design_mode && ((state.props.values[1] == 4) != (n == 4)) {
                    let add = if n == 4 { w32::WS_EX_TRANSPARENT } else { 0 };
                    ui_common::modify_ex_style(state.hwnd, w32::WS_EX_TRANSPARENT, add, 0);
                }
                state.props.values[i as usize] = n as u32;
                if i == 2 {
                    ui_common::apply_control_border(state.hwnd, n);
                }
            }
            _ => return 0,
        }
        state.redraw();
        0
    })
    .unwrap_or(0)
}

#[cfg(windows)]
unsafe extern "system" fn get_all_property_data(h_unit: HUnit) -> Handle {
    ui_host::with_unit_state::<LabelState, Handle>(h_unit, kind_tag::LABEL, |state| {
        let mut wr = PropWriter::with_capacity(
            96 + state.props.font.len()
                + state.props.picture.len()
                + state.props.caption.len()
                + state.props.source.len()
                + state.props.column.len(),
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
    let mut props = LabelProps::default();
    if !props.load_raw(all_data, *all_data_size) {
        return ptr::null_mut();
    }
    ui_common::apply_lang_cnv_string(&mut props.caption, fn_cnv, param);
    ui_common::apply_lang_cnv_font(&mut props.font, fn_cnv, param);
    ui_common::apply_lang_cnv_string(&mut props.source, fn_cnv, param);
    ui_common::apply_lang_cnv_string(&mut props.column, fn_cnv, param);
    let mut wr = PropWriter::with_capacity(
        96 + props.font.len()
            + props.picture.len()
            + props.caption.len()
            + props.source.len()
            + props.column.len(),
    );
    props.save(&mut wr);
    wr.to_hglobal(Some(&mut *all_data_size))
}

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = Label,
    |id| {
        #[cfg(windows)]
        {
            match id {
                InterfaceId::CREATE_UNIT => Some(core::mem::transmute::<PfnCreateUnit, PfnInterface>(create_unit)),
                InterfaceId::PROPERTY_UPDATE_UI => Some(core::mem::transmute::<PfnPropertyUpdateUi, PfnInterface>(property_update_ui)),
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

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(9);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("标签"),
    eg_name: edk::cstr!("Label"),
    explain: core::ptr::null(),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::FORCE_TAB_STOP.raw() | DataTypeState::CANNOT_GET_FOCUS.raw() | DataTypeState::OS_WIN.raw() | 0x4000000u32),
    unit_bmp_id: 262,
    event_count: 1,
    event_begin: EVENTS.as_ptr(),
    property_count: 29,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
