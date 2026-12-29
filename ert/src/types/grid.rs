//! 数据类型 40「表格」 (Grid, `type_id = 40 / 0x00010029`)
//! copy/paste, and Win32 GDI paginated printing & print preview.

use core::ffi::{c_char, c_void};
use core::mem::{size_of, transmute};
use core::ptr;
#[cfg(windows)]
use std::collections::HashSet;
use std::sync::{Arc, OnceLock};

use edk::abi::*;

use crate::types::data_src::{
    self, DataProvider, DsNotifyKind, NormalProvider, SharedDataSource, SharedProvider,
    CELL_PIC_DATA, CELL_PIC_FILE, CELL_TEXT, DEFAULT_COL_WIDTH, DEFAULT_FONT_SIZE,
    DEFAULT_ROW_HEIGHT, FONT_BOLD, FONT_ITALIC, FONT_STRIKEOUT, FONT_UNDERLINE, KIND_GRID,
    LINE_BOTTOM, LINE_CROSS, LINE_DOUBLE_SLASH, LINE_LEFT, LINE_RIGHT, LINE_SLASH, LINE_TOP,
    WM_EL_SET_UNIT_NAME,
};

#[cfg(windows)]
use crate::runtime::image;
#[cfg(windows)]
use crate::runtime::ui_common::{
    apply_lang_cnv_string, create_hbitmap_premul, cstr_to_string, draw_image_mode,
    ensure_window_class_registered, fire_unit_event_full, notify_unit_destroyed, w32,
    write_cstring_cache, PropReader, PropWriter, ScopedHFont, CLR_DEFAULT,
};
#[cfg(not(windows))]
use crate::runtime::ui_common::{PropReader, PropWriter};
#[cfg(windows)]
use crate::runtime::ui_host;
#[cfg(windows)]
use crate::types::data_src::ds_w32;

// 0. Static Metadata (Exact parity with E-Language krnln Grid)

static PROPERTIES: [UnitProperty; 18] = edk::edk_host_public_props![
    edk::edk_unit_prop!("数据源", "DataSource", PropertyKind::DATA_SOURCE, PropertyState::OS_WINDOWS, "指定提供数据的数据源组件名"),
    edk::edk_unit_prop!("表格线颜色", "LineColor", PropertyKind::COLOR, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("背景颜色", "BackColor", PropertyKind::COLOR, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("缩放比", "Scale", PropertyKind::INT, PropertyState::OS_WINDOWS, "指定显示表格时所使用的缩放百分比，值在 20 到 1000 之间"),
    edk::edk_unit_prop!("允许选择块", "EnableSelection", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "指定是否允许操作者选择表格单元格区域"),
    edk::edk_unit_prop!("显示标尺", "ShowRuler", PropertyKind::BOOL, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("显示空表格线", "ShowHide", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "指定是否用虚线显示空表格线"),
    edk::edk_unit_prop!("禁止调整行高", "DisableResizeRow", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "指定是否禁止操作者调整表格行高"),
    edk::edk_unit_prop!("禁止调整列宽", "DisableResizeCol", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "指定是否禁止操作者调整表格列宽"),
    edk::edk_unit_prop!("允许粘贴扩展", "AutoExtend", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "指定当粘贴表格数据时，如果现行表格尺寸无法容纳，是否允许自动扩展"),
];

static EVENTS: [EventInfo2; 6] = [
    edk::edk_event2!("光标位置改变", "当操作者改变了光标位置后会产生本事件"),
    edk::edk_event2!("选择行列数改变", "当操作者更改了当前被选择区域的行列数时会产生本事件"),
    edk::edk_event2!(
        "内容被改变",
        "当操作者修改了单元格内容时即产生此事件",
        EventState(EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()),
        [
            edk::edk_event_arg2!("行号", "参数值记录内容被改变的单元格区首行号", EventArgState::NONE, SDT_INT),
            edk::edk_event_arg2!("列号", "参数值记录内容被改变的单元格区首列号", EventArgState::NONE, SDT_INT),
            edk::edk_event_arg2!("行数", "参数值记录内容被改变的表格行数目", EventArgState::NONE, SDT_INT),
            edk::edk_event_arg2!("列数", "参数值记录内容被改变的表格列数目", EventArgState::NONE, SDT_INT),
        ],
        SDT_NULL
    ),
    edk::edk_event2!(
        "行高被改变",
        "当操作者调整了表格行行高时即产生此事件",
        EventState(EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()),
        [edk::edk_event_arg2!(
            "行号",
            "参数值记录行高被改变的表格行号",
            EventArgState::NONE,
            SDT_INT
        )],
        SDT_NULL
    ),
    edk::edk_event2!(
        "列宽被改变",
        "当操作者调整了表格列列宽时即产生此事件",
        EventState(EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()),
        [edk::edk_event_arg2!(
            "列号",
            "参数值记录列宽被改变的表格列号",
            EventArgState::NONE,
            SDT_INT
        )],
        SDT_NULL
    ),
    edk::edk_event2!("尺寸被扩展", "当操作者粘贴来自剪贴板的表格单元数据时，如果为了容纳该数据自动扩展了表格尺寸，即产生此事件"),
];

// 1. Exact CPIGrid v1 Binary Wire Layout

#[derive(Clone, Debug, PartialEq, Eq)]
struct GridProps {
    data_source_name: String,
    line_color: u32,
    back_color: u32,
    scale: i32,
    enable_sel: i32,
    show_ruler: i32,
    show_hide: i32,
    disable_resize_row: i32,
    disable_resize_col: i32,
    auto_extend: i32,
}

impl Default for GridProps {
    fn default() -> Self {
        Self {
            data_source_name: String::new(),
            line_color: 0x0000_0000,
            back_color: 0x00FF_FFFF,
            scale: 100,
            enable_sel: 1,
            show_ruler: 1,
            show_hide: 1,
            disable_resize_row: 0,
            disable_resize_col: 0,
            auto_extend: 1,
        }
    }
}

impl GridProps {
    fn reset(&mut self) {
        *self = Self::default();
    }

    fn load(&mut self, data: *const u8, size: i32) -> bool {
        self.reset();
        if data.is_null() || size <= 0 {
            return true;
        }
        let mut rd = unsafe { PropReader::from_raw(data, size) };
        let Some(ver) = rd.read_u32() else {
            self.reset();
            return false;
        };
        if ver > 1 {
            self.reset();
            return false;
        }
        let Some(lc) = rd.read_u32() else { self.reset(); return false; };
        let Some(bc) = rd.read_u32() else { self.reset(); return false; };
        let Some(sc) = rd.read_i32() else { self.reset(); return false; };
        let Some(es) = rd.read_i32() else { self.reset(); return false; };
        let Some(sr) = rd.read_i32() else { self.reset(); return false; };
        let Some(sh) = rd.read_i32() else { self.reset(); return false; };
        let Some(drr) = rd.read_i32() else { self.reset(); return false; };
        let Some(drc) = rd.read_i32() else { self.reset(); return false; };
        let Some(ae) = rd.read_i32() else { self.reset(); return false; };
        let Some(dsn) = rd.read_string(false) else { self.reset(); return false; };
        if !rd.is_ok() {
            self.reset();
            return false;
        }
        self.line_color = lc;
        self.back_color = bc;
        self.scale = sc.clamp(20, 1000);
        self.enable_sel = if es != 0 { 1 } else { 0 };
        self.show_ruler = if sr != 0 { 1 } else { 0 };
        self.show_hide = if sh != 0 { 1 } else { 0 };
        self.disable_resize_row = if drr != 0 { 1 } else { 0 };
        self.disable_resize_col = if drc != 0 { 1 } else { 0 };
        self.auto_extend = if ae != 0 { 1 } else { 0 };
        self.data_source_name = dsn;
        true
    }

    fn save(&self, wr: &mut PropWriter) {
        wr.write_u32(1);
        wr.write_u32(self.line_color);
        wr.write_u32(self.back_color);
        wr.write_i32(self.scale);
        wr.write_i32(self.enable_sel);
        wr.write_i32(self.show_ruler);
        wr.write_i32(self.show_hide);
        wr.write_i32(self.disable_resize_row);
        wr.write_i32(self.disable_resize_col);
        wr.write_i32(self.auto_extend);
        wr.write_string(&self.data_source_name);
    }
}

// 2. Win32 Geometry, Font, Cell Rendering & GridState

#[cfg(windows)]
const RULER_COL_W: i32 = 38;
#[cfg(windows)]
const RULER_ROW_H: i32 = 22;
#[cfg(windows)]
const INLINE_EDIT_ID: usize = 0x7001;
#[cfg(windows)]
const VK_SHIFT: i32 = 0x10;
#[cfg(windows)]
const VK_PRIOR: u32 = 0x21;
#[cfg(windows)]
const VK_NEXT: u32 = 0x22;
#[cfg(windows)]
const VK_END: u32 = 0x23;
#[cfg(windows)]
const VK_HOME: u32 = 0x24;
#[cfg(windows)]
const EMPTY_LINE_BODY_CLR: u32 = 0x00C0_C0C0;
#[cfg(windows)]
const EMPTY_LINE_FIXED_CLR: u32 = 0x0080_8080;

#[cfg(windows)]
fn grid_clipboard_format() -> u32 {
    static FMT: OnceLock<u32> = OnceLock::new();
    *FMT.get_or_init(|| {
        let w = edk::ui::to_wide_nul("EL_KRNLN_GRID_CELLS_V1");
        unsafe { ds_w32::RegisterClipboardFormatW(w.as_ptr()) }
    })
}

#[cfg(windows)]
#[inline]
fn mm01_to_px(val_01mm: i32, scale_pct: i32, dpi: i32) -> i32 {
    let num = (val_01mm as i64) * (scale_pct as i64) * (dpi as i64);
    (((num + 12700) / 25400) as i32).max(1)
}

#[cfg(windows)]
#[inline]
fn px_delta_to_mm01(delta_px: i32, scale_pct: i32, dpi: i32) -> i32 {
    if delta_px == 0 {
        return 0;
    }
    let den = (scale_pct as i64) * (dpi as i64);
    if den <= 0 {
        return 0;
    }
    let sign = if delta_px < 0 { -1i64 } else { 1i64 };
    let mag = ((delta_px.unsigned_abs() as i64) * 25400 + den / 2) / den;
    (sign * mag) as i32
}

#[cfg(windows)]
#[inline]
fn intersect_rect(a: &w32::RECT, b: &w32::RECT) -> w32::RECT {
    w32::RECT {
        left: a.left.max(b.left),
        top: a.top.max(b.top),
        right: a.right.min(b.right),
        bottom: a.bottom.min(b.bottom),
    }
}

#[cfg(windows)]
unsafe fn create_cell_font(
    face_utf8: &str,
    size_01mm: i32,
    attr: i32,
    scale_pct: i32,
    dpi_y: i32,
) -> w32::HFONT {
    let mut lf: w32::LOGFONTW = core::mem::zeroed();
    let sz = if size_01mm > 0 { size_01mm } else { DEFAULT_FONT_SIZE };
    lf.lfHeight = -mm01_to_px(sz, scale_pct, dpi_y);
    lf.lfWeight = if (attr & FONT_BOLD) != 0 {
        ds_w32::FW_BOLD
    } else {
        ds_w32::FW_NORMAL
    };
    lf.lfItalic = if (attr & FONT_ITALIC) != 0 { 1 } else { 0 };
    lf.lfUnderline = if (attr & FONT_UNDERLINE) != 0 { 1 } else { 0 };
    lf.lfStrikeOut = if (attr & FONT_STRIKEOUT) != 0 { 1 } else { 0 };
    lf.lfCharSet = ds_w32::DEFAULT_CHARSET;
    lf.lfQuality = ds_w32::DEFAULT_QUALITY;
    let face = if face_utf8.is_empty() { "宋体" } else { face_utf8 };
    let wface = edk::ui::to_wide_nul(face);
    let n = (wface.len().saturating_sub(1)).min(31);
    lf.lfFaceName[..n].copy_from_slice(&wface[..n]);
    lf.lfFaceName[n] = 0;
    w32::CreateFontIndirectW(&lf)
}

#[cfg(windows)]
#[allow(clippy::too_many_arguments)]
unsafe fn draw_cell_fill_and_body(
    hdc: w32::HDC,
    prov: &mut dyn DataProvider,
    r0: i32,
    c0: i32,
    rc: &w32::RECT,
    clip_rc: &w32::RECT,
    scale_pct: i32,
    dpi_x: i32,
    dpi_y: i32,
    default_bg: u32,
) {
    let vis = intersect_rect(rc, clip_rc);
    if vis.right <= vis.left || vis.bottom <= vis.top {
        return;
    }

    let bg = prov.get_background(r0, c0);
    if bg != CLR_DEFAULT {
        let br = w32::CreateSolidBrush(bg & 0x00FF_FFFF);
        if !br.is_null() {
            w32::FillRect(hdc, &vis, br);
            w32::DeleteObject(br);
        }
    }

    let margin = mm01_to_px(prov.get_extra(r0, c0), scale_pct, dpi_x);
    let mut inner = *rc;
    ds_w32::InflateRect(
        &mut inner,
        -margin.min((rc.right - rc.left) / 4),
        -margin.min((rc.bottom - rc.top) / 4),
    );
    if inner.right <= inner.left || inner.bottom <= inner.top {
        return;
    }

    let save = w32::SaveDC(hdc);
    ds_w32::IntersectClipRect(hdc, vis.left, vis.top, vis.right, vis.bottom);

    let cell_type = prov.get_type(r0, c0);
    if cell_type == CELL_TEXT {
        let mut txt = prov.get_text(r0, c0);
        if prov.get_pwd_mode(r0, c0) && !txt.is_empty() {
            txt = "*".repeat(txt.chars().count());
        }
        if !txt.is_empty() {
            let wtxt = edk::ui::to_wide_nul(&txt);
            let wlen = wtxt.len().saturating_sub(1) as i32;
            let hf = create_cell_font(
                &prov.get_font_name(r0, c0),
                prov.get_font_size(r0, c0),
                prov.get_font_attr(r0, c0),
                scale_pct,
                dpi_y,
            );
            let old_f = if !hf.is_null() {
                w32::SelectObject(hdc, hf)
            } else {
                ptr::null_mut()
            };
            w32::SetBkMode(hdc, w32::TRANSPARENT);
            w32::SetTextColor(hdc, prov.get_text_color(r0, c0) & 0x00FF_FFFF);

            let am = prov.get_align_mode(r0, c0);
            let mut dt_flags = ds_w32::DT_NOPREFIX | ds_w32::DT_WORDBREAK;
            let (h_idx, v_idx) = if (1..=9).contains(&am) {
                ((am - 1) % 3, (am - 1) / 3)
            } else {
                (0, 0)
            };
            dt_flags |= match h_idx {
                1 => ds_w32::DT_CENTER,
                2 => ds_w32::DT_RIGHT,
                _ => ds_w32::DT_LEFT,
            };

            let mut draw_rc = inner;
            if v_idx != 0 {
                let mut calc = inner;
                let th = ds_w32::DrawTextW(
                    hdc,
                    wtxt.as_ptr(),
                    wlen,
                    &mut calc,
                    dt_flags | ds_w32::DT_CALCRECT,
                );
                let avail = inner.bottom - inner.top;
                if th < avail {
                    if v_idx == 1 {
                        draw_rc.top += (avail - th) / 2;
                    } else {
                        draw_rc.top = inner.bottom - th;
                    }
                }
            }
            ds_w32::DrawTextW(hdc, wtxt.as_ptr(), wlen, &mut draw_rc, dt_flags);
            if !old_f.is_null() {
                w32::SelectObject(hdc, old_f);
            }
            if !hf.is_null() {
                w32::DeleteObject(hf);
            }
        }
    } else if cell_type == CELL_PIC_DATA || cell_type == CELL_PIC_FILE {
        let img_bytes = if cell_type == CELL_PIC_DATA {
            prov.get_data(r0, c0)
        } else {
            let p = prov.get_text(r0, c0);
            data_src::read_bytes_from_file(&p).unwrap_or_default()
        };
        if !img_bytes.is_empty() {
            if let Some(img) = image::decode(&img_bytes, 0) {
                let hb = create_hbitmap_premul(&img);
                if !hb.is_null() {
                    let am = prov.get_align_mode(r0, c0);
                    let mode = match am {
                        10 => 3,      // Stretch
                        13 | 14 => 1, // Tile
                        _ => 2,       // Center
                    };
                    draw_image_mode(
                        hdc,
                        hb,
                        img.width as i32,
                        img.height as i32,
                        img.has_alpha,
                        inner,
                        Some(vis),
                        mode,
                        default_bg,
                        false,
                    );
                    w32::DeleteObject(hb);
                }
            }
        }
    }

    w32::RestoreDC(hdc, save);
}

#[cfg(windows)]
#[allow(clippy::too_many_arguments)]
unsafe fn draw_cell_edges_pass(
    hdc: w32::HDC,
    prov: &dyn DataProvider,
    r0: i32,
    c0: i32,
    r1: i32,
    c1: i32,
    rc: &w32::RECT,
    scale_pct: i32,
    dpi_x: i32,
    dpi_y: i32,
    pen: Handle,
    solid_pass: bool,
    force_box_lines: bool,
) {
    if pen.is_null() {
        return;
    }
    let old_p = w32::SelectObject(hdc, pen);
    w32::SetBkMode(hdc, w32::TRANSPARENT);

    // Draw shared edges per sub-row / sub-column at exact overlapping 1px coordinates
    // (`rc.left`, `rc.top`, `rc.right`, `rc.bottom`) so adjacent borders never double up
    // and merged-cell edge flags stored on `(rr, c1)` / `(r1, cc)` render accurately.
    let mut y = rc.top;
    for rr in r0..=r1 {
        let rh = mm01_to_px(prov.get_row_height(rr), scale_pct, dpi_y);
        let y_next = if rr == r1 { rc.bottom } else { y + rh };
        let has_l = force_box_lines || prov.has_line(rr, c0, LINE_LEFT);
        if has_l == solid_pass {
            w32::MoveToEx(hdc, rc.left, y, ptr::null_mut());
            w32::LineTo(hdc, rc.left, y_next + 1);
        }
        let has_r = force_box_lines || prov.has_line(rr, c1, LINE_RIGHT);
        if has_r == solid_pass {
            w32::MoveToEx(hdc, rc.right, y, ptr::null_mut());
            w32::LineTo(hdc, rc.right, y_next + 1);
        }
        y = y_next;
    }

    let mut x = rc.left;
    for cc in c0..=c1 {
        let cw = mm01_to_px(prov.get_col_width(cc), scale_pct, dpi_x);
        let x_next = if cc == c1 { rc.right } else { x + cw };
        let has_t = force_box_lines || prov.has_line(r0, cc, LINE_TOP);
        if has_t == solid_pass {
            w32::MoveToEx(hdc, x, rc.top, ptr::null_mut());
            w32::LineTo(hdc, x_next + 1, rc.top);
        }
        let has_b = force_box_lines || prov.has_line(r1, cc, LINE_BOTTOM);
        if has_b == solid_pass {
            w32::MoveToEx(hdc, x, rc.bottom, ptr::null_mut());
            w32::LineTo(hdc, x_next + 1, rc.bottom);
        }
        x = x_next;
    }

    if solid_pass {
        if prov.has_line(r0, c0, LINE_SLASH) {
            w32::MoveToEx(hdc, rc.left, rc.top, ptr::null_mut());
            w32::LineTo(hdc, rc.right, rc.bottom);
        } else if prov.has_line(r0, c0, LINE_DOUBLE_SLASH) {
            w32::MoveToEx(hdc, rc.left, rc.top, ptr::null_mut());
            w32::LineTo(hdc, rc.right, (rc.top + rc.bottom) / 2);
            w32::MoveToEx(hdc, rc.left, rc.top, ptr::null_mut());
            w32::LineTo(hdc, (rc.left + rc.right) / 2, rc.bottom);
        } else if prov.has_line(r0, c0, LINE_CROSS) {
            w32::MoveToEx(hdc, rc.left, rc.top, ptr::null_mut());
            w32::LineTo(hdc, rc.right, rc.bottom);
            w32::MoveToEx(hdc, rc.right, rc.top, ptr::null_mut());
            w32::LineTo(hdc, rc.left, rc.bottom);
        }
    }

    w32::SelectObject(hdc, old_p);
}

#[cfg(windows)]
#[allow(clippy::too_many_arguments)]
unsafe fn draw_cell_content(
    hdc: w32::HDC,
    prov: &mut dyn DataProvider,
    r0: i32,
    c0: i32,
    rc: &w32::RECT,
    scale_pct: i32,
    dpi_x: i32,
    dpi_y: i32,
    line_clr: u32,
    default_bg: u32,
    show_empty_lines: bool,
    force_box_lines: bool,
) {
    let (mr0, mc0, mr1, mc1) = prov.get_merge_bounds(r0, c0);
    draw_cell_fill_and_body(hdc, prov, mr0, mc0, rc, rc, scale_pct, dpi_x, dpi_y, default_bg);

    if show_empty_lines {
        let dot_pen = ds_w32::CreatePen(ds_w32::PS_DOT, 1, EMPTY_LINE_BODY_CLR);
        if !dot_pen.is_null() {
            draw_cell_edges_pass(
                hdc,
                prov,
                mr0,
                mc0,
                mr1,
                mc1,
                rc,
                scale_pct,
                dpi_x,
                dpi_y,
                dot_pen,
                false,
                force_box_lines,
            );
            w32::DeleteObject(dot_pen);
        }
    }

    let solid_pen = ds_w32::CreatePen(ds_w32::PS_SOLID, 1, line_clr);
    if !solid_pen.is_null() {
        draw_cell_edges_pass(
            hdc,
            prov,
            mr0,
            mc0,
            mr1,
            mc1,
            rc,
            scale_pct,
            dpi_x,
            dpi_y,
            solid_pen,
            true,
            force_box_lines,
        );
        w32::DeleteObject(solid_pen);
    }
}

#[cfg(windows)]
struct GridState {
    hwnd: w32::HWND,
    hunit: HUnit,
    form_id: u32,
    unit_id: u32,
    in_design: bool,
    props: GridProps,
    ds: Option<SharedDataSource>,
    reg_id: usize,
    observer_key: usize,
    caret_row: i32,
    caret_col: i32,
    sel_rows: i32,
    sel_cols: i32,
    scroll_row: i32,
    scroll_col: i32,
    edit_hwnd: w32::HWND,
    edit_font: ScopedHFont,
    edit_row: i32,
    edit_col: i32,
    /// Active mouse drag selection mode: 0 = none, 1 = cells, 2 = rows, 3 = cols
    sel_mode: u8,
    sel_anchor_r: i32,
    sel_anchor_c: i32,
    sel_end_r: i32,
    sel_end_c: i32,
    resize_col: i32,
    resize_row: i32,
    resize_start: i32,
    resize_orig: i32,
    text_cache: Vec<u8>,
}

#[cfg(windows)]
impl Drop for GridState {
    fn drop(&mut self) {
        self.end_inline_edit(false);
        if self.reg_id != 0 {
            data_src::reg_unregister_binding(self.reg_id);
            self.reg_id = 0;
        }
        self.unbind_datasrc();
    }
}

#[cfg(windows)]
impl GridState {
    fn unbind_datasrc(&mut self) {
        if let Some(old) = self.ds.take() {
            let mut g = old.lock().unwrap_or_else(|e| e.into_inner());
            g.remove_observer(self.observer_key);
        }
    }

    fn bind_datasrc(&mut self, next: Option<SharedDataSource>) {
        let same = match (&self.ds, &next) {
            (Some(a), Some(b)) => Arc::ptr_eq(a, b),
            (None, None) => true,
            _ => false,
        };
        if same {
            return;
        }
        self.end_inline_edit(false);
        self.unbind_datasrc();
        if let Some(ref ds) = next {
            let hunit = self.hunit;
            let cb = Arc::new(move |kind: DsNotifyKind| {
                unsafe {
                    let _ = ui_host::with_unit_state::<GridState, ()>(hunit, KIND_GRID, |st| {
                        st.on_ds_notify(kind);
                    });
                }
            });
            ds.lock()
                .unwrap_or_else(|e| e.into_inner())
                .add_observer(self.observer_key, cb);
        }
        self.ds = next;
        self.clamp_caret_and_scroll();
        self.update_scrollbars();
        self.repaint();
    }

    fn on_ds_notify(&mut self, kind: DsNotifyKind) {
        match kind {
            DsNotifyKind::Refresh => {
                self.end_inline_edit(false);
                self.clamp_caret_and_scroll();
                self.update_scrollbars();
                self.repaint();
            }
            DsNotifyKind::VisualChanged => {
                self.repaint();
            }
            DsNotifyKind::SaveChange => {
                self.end_inline_edit(true);
            }
            DsNotifyKind::RecordChanged => {
                let target_opt = self.ds.as_ref().and_then(|ds| {
                    let g = ds.lock().unwrap_or_else(|e| e.into_inner());
                    let rec = g.cur_record_1based();
                    let prov = g.provider()?;
                    if rec >= 1 {
                        let fr = prov.lock().unwrap_or_else(|e| e.into_inner()).get_fixed_row_count();
                        Some(fr + rec - 1)
                    } else {
                        None
                    }
                });
                if let Some(target) = target_opt {
                    self.set_caret(target, self.caret_col, false);
                }
            }
            DsNotifyKind::Destroyed => {
                self.end_inline_edit(false);
                self.ds = None;
                self.repaint();
            }
        }
    }

    fn provider(&self) -> Option<SharedProvider> {
        self.ds
            .as_ref()
            .and_then(|d| d.lock().unwrap_or_else(|e| e.into_inner()).provider())
    }

    fn ds_is_read_only(&self) -> bool {
        self.ds
            .as_ref()
            .is_some_and(|d| d.lock().unwrap_or_else(|e| e.into_inner()).is_read_only())
    }

    fn repaint(&self) {
        unsafe {
            if !self.hwnd.is_null() && w32::IsWindow(self.hwnd) != 0 {
                w32::InvalidateRect(self.hwnd, ptr::null(), 0);
            }
        }
    }

    fn get_dpi(&self) -> (i32, i32) {
        unsafe {
            let target = if self.hwnd.is_null() { ptr::null_mut() } else { self.hwnd };
            let hdc = w32::GetDC(target);
            let dx = if !hdc.is_null() { ds_w32::GetDeviceCaps(hdc, ds_w32::LOGPIXELSX) } else { 96 };
            let dy = if !hdc.is_null() { ds_w32::GetDeviceCaps(hdc, ds_w32::LOGPIXELSY) } else { 96 };
            if !hdc.is_null() {
                w32::ReleaseDC(target, hdc);
            }
            (if dx > 0 { dx } else { 96 }, if dy > 0 { dy } else { 96 })
        }
    }

    fn visible_body_counts(&self) -> (i32, i32) {
        let Some(prov) = self.provider() else {
            return (1, 1);
        };
        if self.hwnd.is_null() || unsafe { w32::IsWindow(self.hwnd) } == 0 {
            return (1, 1);
        }
        let mut rc = w32::RECT::default();
        unsafe {
            w32::GetClientRect(self.hwnd, &mut rc);
        }
        let ox = if self.props.show_ruler != 0 { RULER_COL_W } else { 0 };
        let oy = if self.props.show_ruler != 0 { RULER_ROW_H } else { 0 };
        let (dx, dy) = self.get_dpi();
        let p = prov.lock().unwrap_or_else(|e| e.into_inner());
        let mr = p.get_row_count();
        let mc = p.get_col_count();
        let fr = p.get_fixed_row_count().min(mr);
        let fc = p.get_fixed_col_count().min(mc);
        let mut fixed_h = 0;
        for r in 0..fr {
            fixed_h += mm01_to_px(p.get_row_height(r), self.props.scale, dy);
        }
        let mut fixed_w = 0;
        for c in 0..fc {
            fixed_w += mm01_to_px(p.get_col_width(c), self.props.scale, dx);
        }
        let avail_h = (rc.bottom - rc.top - oy - fixed_h).max(0);
        let avail_w = (rc.right - rc.left - ox - fixed_w).max(0);

        let mut vis_r = 0;
        let mut acc_h = 0;
        let start_r = (fr + self.scroll_row).clamp(fr, mr);
        for r in start_r..mr {
            let rh = mm01_to_px(p.get_row_height(r), self.props.scale, dy);
            if acc_h + rh > avail_h {
                break;
            }
            acc_h += rh;
            vis_r += 1;
        }
        if start_r > fr && acc_h <= avail_h {
            for r in (fr..start_r).rev() {
                let rh = mm01_to_px(p.get_row_height(r), self.props.scale, dy);
                if acc_h + rh > avail_h {
                    break;
                }
                acc_h += rh;
                vis_r += 1;
            }
        }

        let mut vis_c = 0;
        let mut acc_w = 0;
        let start_c = (fc + self.scroll_col).clamp(fc, mc);
        for c in start_c..mc {
            let cw = mm01_to_px(p.get_col_width(c), self.props.scale, dx);
            if acc_w + cw > avail_w {
                break;
            }
            acc_w += cw;
            vis_c += 1;
        }
        if start_c > fc && acc_w <= avail_w {
            for c in (fc..start_c).rev() {
                let cw = mm01_to_px(p.get_col_width(c), self.props.scale, dx);
                if acc_w + cw > avail_w {
                    break;
                }
                acc_w += cw;
                vis_c += 1;
            }
        }

        (vis_r.max(1), vis_c.max(1))
    }

    fn max_scroll(&self) -> (i32, i32) {
        let Some(prov) = self.provider() else {
            return (0, 0);
        };
        let (data_rows, data_cols) = {
            let p = prov.lock().unwrap_or_else(|e| e.into_inner());
            (
                (p.get_row_count() - p.get_fixed_row_count()).max(0),
                (p.get_col_count() - p.get_fixed_col_count()).max(0),
            )
        };
        let (vis_r, vis_c) = self.visible_body_counts();
        ((data_rows - vis_r).max(0), (data_cols - vis_c).max(0))
    }

    fn clamp_caret_and_scroll(&mut self) {
        let Some(prov) = self.provider() else {
            self.caret_row = -1;
            self.caret_col = -1;
            self.sel_rows = 0;
            self.sel_cols = 0;
            self.scroll_row = 0;
            self.scroll_col = 0;
            return;
        };
        let (mr, mc, r0, c0, r1, c1) = {
            let p = prov.lock().unwrap_or_else(|e| e.into_inner());
            let mr = p.get_row_count();
            let mc = p.get_col_count();
            if mr <= 0 || mc <= 0 {
                (0, 0, -1, -1, -1, -1)
            } else {
                let cr = self.caret_row.max(0).clamp(0, mr - 1);
                let cc = self.caret_col.max(0).clamp(0, mc - 1);
                let (r0, c0, r1, c1) = p.get_merge_bounds(cr, cc);
                (mr, mc, r0, c0, r1, c1)
            }
        };
        if mr <= 0 || mc <= 0 {
            self.caret_row = -1;
            self.caret_col = -1;
            self.sel_rows = 0;
            self.sel_cols = 0;
            self.scroll_row = 0;
            self.scroll_col = 0;
            return;
        }
        self.caret_row = r0;
        self.caret_col = c0;
        let min_sr = r1 - r0 + 1;
        let min_sc = c1 - c0 + 1;
        if self.props.enable_sel == 0 {
            self.sel_rows = min_sr;
            self.sel_cols = min_sc;
        } else {
            self.sel_rows = self.sel_rows.max(min_sr).clamp(min_sr, mr - self.caret_row);
            self.sel_cols = self.sel_cols.max(min_sc).clamp(min_sc, mc - self.caret_col);
        }
        self.sel_anchor_r = self.sel_anchor_r.clamp(0, mr - 1);
        self.sel_anchor_c = self.sel_anchor_c.clamp(0, mc - 1);
        self.sel_end_r = self.sel_end_r.clamp(0, mr - 1);
        self.sel_end_c = self.sel_end_c.clamp(0, mc - 1);
        let (max_sr, max_sc) = self.max_scroll();
        self.scroll_row = self.scroll_row.clamp(0, max_sr);
        self.scroll_col = self.scroll_col.clamp(0, max_sc);
    }

    fn update_scrollbars(&mut self) {
        unsafe {
            if self.hwnd.is_null() || w32::IsWindow(self.hwnd) == 0 {
                return;
            }
            let (data_rows, data_cols) = self.provider().map_or((0, 0), |prov| {
                let p = prov.lock().unwrap_or_else(|e| e.into_inner());
                (
                    (p.get_row_count() - p.get_fixed_row_count()).max(0),
                    (p.get_col_count() - p.get_fixed_col_count()).max(0),
                )
            });
            let (vis_r, vis_c) = self.visible_body_counts();
            let max_sr = (data_rows - vis_r).max(0);
            let max_sc = (data_cols - vis_c).max(0);
            self.scroll_row = self.scroll_row.clamp(0, max_sr);
            self.scroll_col = self.scroll_col.clamp(0, max_sc);

            let mut si = ds_w32::SCROLLINFO {
                cbSize: size_of::<ds_w32::SCROLLINFO>() as u32,
                fMask: ds_w32::SIF_RANGE | ds_w32::SIF_POS | ds_w32::SIF_PAGE,
                nMin: 0,
                nMax: (data_rows - 1).max(0),
                nPage: if data_rows <= 0 { 1 } else { vis_r.max(1) as u32 },
                nPos: self.scroll_row,
                nTrackPos: 0,
            };
            ds_w32::SetScrollInfo(self.hwnd, ds_w32::SB_VERT, &si, 1);
            si.nMax = (data_cols - 1).max(0);
            si.nPage = if data_cols <= 0 { 1 } else { vis_c.max(1) as u32 };
            si.nPos = self.scroll_col;
            ds_w32::SetScrollInfo(self.hwnd, ds_w32::SB_HORZ, &si, 1);
        }
    }

    fn ensure_cell_visible(&mut self, target_r: i32, target_c: i32) {
        let Some(prov) = self.provider() else { return };
        if target_r < 0 || target_c < 0 {
            return;
        }
        let mut rc = w32::RECT::default();
        if !self.hwnd.is_null() && unsafe { w32::IsWindow(self.hwnd) } != 0 {
            unsafe {
                w32::GetClientRect(self.hwnd, &mut rc);
            }
        }
        let ox = if self.props.show_ruler != 0 { RULER_COL_W } else { 0 };
        let oy = if self.props.show_ruler != 0 { RULER_ROW_H } else { 0 };
        let (dx, dy) = self.get_dpi();
        {
            let p = prov.lock().unwrap_or_else(|e| e.into_inner());
            let mr = p.get_row_count();
            let mc = p.get_col_count();
            if mr <= 0 || mc <= 0 {
                return;
            }
            let fr = p.get_fixed_row_count().min(mr);
            let fc = p.get_fixed_col_count().min(mc);
            let tr = target_r.clamp(0, mr - 1);
            let tc = target_c.clamp(0, mc - 1);
            let (r0, c0, r1, c1) = p.get_merge_bounds(tr, tc);

            let mut fixed_h = 0;
            for r in 0..fr {
                fixed_h += mm01_to_px(p.get_row_height(r), self.props.scale, dy);
            }
            let avail_h = (rc.bottom - rc.top - oy - fixed_h).max(0);
            if r0 >= fr {
                if r0 < fr + self.scroll_row {
                    self.scroll_row = r0 - fr;
                } else if avail_h > 0 {
                    let mut span_h = 0;
                    for r in (fr + self.scroll_row)..=r1.min(mr - 1) {
                        span_h += mm01_to_px(p.get_row_height(r), self.props.scale, dy);
                    }
                    while span_h > avail_h && fr + self.scroll_row < r0 {
                        span_h -= mm01_to_px(
                            p.get_row_height(fr + self.scroll_row),
                            self.props.scale,
                            dy,
                        );
                        self.scroll_row += 1;
                    }
                }
            }

            let mut fixed_w = 0;
            for c in 0..fc {
                fixed_w += mm01_to_px(p.get_col_width(c), self.props.scale, dx);
            }
            let avail_w = (rc.right - rc.left - ox - fixed_w).max(0);
            if c0 >= fc {
                if c0 < fc + self.scroll_col {
                    self.scroll_col = c0 - fc;
                } else if avail_w > 0 {
                    let mut span_w = 0;
                    for c in (fc + self.scroll_col)..=c1.min(mc - 1) {
                        span_w += mm01_to_px(p.get_col_width(c), self.props.scale, dx);
                    }
                    while span_w > avail_w && fc + self.scroll_col < c0 {
                        span_w -= mm01_to_px(
                            p.get_col_width(fc + self.scroll_col),
                            self.props.scale,
                            dx,
                        );
                        self.scroll_col += 1;
                    }
                }
            }
        }
        self.update_scrollbars();
    }

    fn ensure_caret_visible(&mut self) {
        self.ensure_cell_visible(self.caret_row, self.caret_col);
    }

    fn expand_range_for_merges(
        p: &dyn DataProvider,
        mut r0: i32,
        mut c0: i32,
        mut r1: i32,
        mut c1: i32,
    ) -> (i32, i32, i32, i32) {
        let mr = p.get_row_count();
        let mc = p.get_col_count();
        if mr <= 0 || mc <= 0 {
            return (0, 0, 0, 0);
        }
        r0 = r0.clamp(0, mr - 1);
        r1 = r1.clamp(0, mr - 1);
        c0 = c0.clamp(0, mc - 1);
        c1 = c1.clamp(0, mc - 1);
        loop {
            let prev = (r0, c0, r1, c1);
            for r in prev.0..=prev.2 {
                let (mr0, mc0, mr1, mc1) = p.get_merge_bounds(r, prev.1);
                r0 = r0.min(mr0);
                c0 = c0.min(mc0);
                r1 = r1.max(mr1);
                c1 = c1.max(mc1);
                let (mr0, mc0, mr1, mc1) = p.get_merge_bounds(r, prev.3);
                r0 = r0.min(mr0);
                c0 = c0.min(mc0);
                r1 = r1.max(mr1);
                c1 = c1.max(mc1);
            }
            for c in prev.1..=prev.3 {
                let (mr0, mc0, mr1, mc1) = p.get_merge_bounds(prev.0, c);
                r0 = r0.min(mr0);
                c0 = c0.min(mc0);
                r1 = r1.max(mr1);
                c1 = c1.max(mc1);
                let (mr0, mc0, mr1, mc1) = p.get_merge_bounds(prev.2, c);
                r0 = r0.min(mr0);
                c0 = c0.min(mc0);
                r1 = r1.max(mr1);
                c1 = c1.max(mc1);
            }
            if (r0, c0, r1, c1) == prev {
                break;
            }
        }
        (r0, c0, r1, c1)
    }

    fn set_caret(&mut self, row0: i32, col0: i32, fire_events: bool) {
        let Some(prov) = self.provider() else { return };
        let (mr, mc, r0, c0, r1, c1) = {
            let p = prov.lock().unwrap_or_else(|e| e.into_inner());
            let mr = p.get_row_count();
            let mc = p.get_col_count();
            if mr <= 0 || mc <= 0 {
                (0, 0, -1, -1, -1, -1)
            } else {
                let cr = row0.clamp(0, mr - 1);
                let cc = col0.clamp(0, mc - 1);
                let (r0, c0, r1, c1) = p.get_merge_bounds(cr, cc);
                (mr, mc, r0, c0, r1, c1)
            }
        };
        if mr <= 0 || mc <= 0 {
            return;
        }
        self.end_inline_edit(true);
        let (old_r, old_c, old_sr, old_sc) =
            (self.caret_row, self.caret_col, self.sel_rows, self.sel_cols);
        self.caret_row = r0;
        self.caret_col = c0;
        self.sel_rows = r1 - r0 + 1;
        self.sel_cols = c1 - c0 + 1;
        self.sel_anchor_r = r0;
        self.sel_anchor_c = c0;
        self.sel_end_r = r1;
        self.sel_end_c = c1;
        self.ensure_caret_visible();
        self.repaint();
        if fire_events && !self.in_design {
            if self.caret_row != old_r || self.caret_col != old_c {
                fire_unit_event_full(self.form_id, self.unit_id, 0, &[]);
            }
            if self.sel_rows != old_sr || self.sel_cols != old_sc {
                fire_unit_event_full(self.form_id, self.unit_id, 1, &[]);
            }
        }
    }

    fn set_selection(&mut self, row0: i32, col0: i32, rows: i32, cols: i32, fire_events: bool) {
        let Some(prov) = self.provider() else { return };
        let (mr, mc, cr0, cc0, cr1, cc1) = {
            let p = prov.lock().unwrap_or_else(|e| e.into_inner());
            let mr = p.get_row_count();
            let mc = p.get_col_count();
            if mr <= 0 || mc <= 0 {
                (0, 0, -1, -1, -1, -1)
            } else {
                let cr = row0.clamp(0, mr - 1);
                let cc = col0.clamp(0, mc - 1);
                let (r0, c0, r1, c1) = p.get_merge_bounds(cr, cc);
                (mr, mc, r0, c0, r1, c1)
            }
        };
        if mr <= 0 || mc <= 0 {
            return;
        }
        self.end_inline_edit(true);
        let (old_r, old_c, old_sr, old_sc) =
            (self.caret_row, self.caret_col, self.sel_rows, self.sel_cols);
        if self.props.enable_sel == 0 {
            self.caret_row = cr0;
            self.caret_col = cc0;
            self.sel_rows = cr1 - cr0 + 1;
            self.sel_cols = cc1 - cc0 + 1;
        } else {
            self.caret_row = row0.clamp(0, mr - 1);
            self.caret_col = col0.clamp(0, mc - 1);
            self.sel_rows = rows.max(1).clamp(1, mr - self.caret_row);
            self.sel_cols = cols.max(1).clamp(1, mc - self.caret_col);
        }
        self.repaint();
        if fire_events && !self.in_design {
            if self.caret_row != old_r || self.caret_col != old_c {
                fire_unit_event_full(self.form_id, self.unit_id, 0, &[]);
            }
            if self.sel_rows != old_sr || self.sel_cols != old_sc {
                fire_unit_event_full(self.form_id, self.unit_id, 1, &[]);
            }
        }
    }

    fn select_all(&mut self, fire_events: bool) {
        let Some(prov) = self.provider() else { return };
        let (mr, mc) = {
            let p = prov.lock().unwrap_or_else(|e| e.into_inner());
            (p.get_row_count(), p.get_col_count())
        };
        if mr > 0 && mc > 0 {
            self.sel_anchor_r = 0;
            self.sel_anchor_c = 0;
            self.sel_end_r = mr - 1;
            self.sel_end_c = mc - 1;
            self.set_selection(0, 0, mr, mc, fire_events);
        }
    }

    fn extend_selection_to(&mut self, target_r: i32, target_c: i32, fire_events: bool) {
        if self.props.enable_sel == 0 {
            self.set_caret(target_r, target_c, fire_events);
            return;
        }
        let Some(prov) = self.provider() else { return };
        let (tr, tc, r0, c0, r1, c1) = {
            let p = prov.lock().unwrap_or_else(|e| e.into_inner());
            let mr = p.get_row_count();
            let mc = p.get_col_count();
            if mr <= 0 || mc <= 0 {
                return;
            }
            let ar = self.sel_anchor_r.clamp(0, mr - 1);
            let ac = self.sel_anchor_c.clamp(0, mc - 1);
            let tr = target_r.clamp(0, mr - 1);
            let tc = target_c.clamp(0, mc - 1);
            let (r0, c0, r1, c1) =
                Self::expand_range_for_merges(&*p, ar.min(tr), ac.min(tc), ar.max(tr), ac.max(tc));
            (tr, tc, r0, c0, r1, c1)
        };
        self.sel_end_r = tr;
        self.sel_end_c = tc;
        self.set_selection(r0, c0, r1 - r0 + 1, c1 - c0 + 1, fire_events);
        self.ensure_cell_visible(tr, tc);
    }

    fn move_caret_by(&mut self, dr: i32, dc: i32, extend_sel: bool) {
        let Some(prov) = self.provider() else { return };
        let extend = extend_sel && self.props.enable_sel != 0;
        let (tr, tc) = {
            let p = prov.lock().unwrap_or_else(|e| e.into_inner());
            let mr = p.get_row_count();
            let mc = p.get_col_count();
            if mr <= 0 || mc <= 0 {
                return;
            }
            let (base_r, base_c) = if extend {
                (self.sel_end_r.clamp(0, mr - 1), self.sel_end_c.clamp(0, mc - 1))
            } else {
                (self.caret_row.clamp(0, mr - 1), self.caret_col.clamp(0, mc - 1))
            };
            let (r0, c0, r1, c1) = p.get_merge_bounds(base_r, base_c);
            let nr = if dr > 0 {
                r1 + dr
            } else if dr < 0 {
                r0 + dr
            } else {
                base_r
            };
            let nc = if dc > 0 {
                c1 + dc
            } else if dc < 0 {
                c0 + dc
            } else {
                base_c
            };
            (nr.clamp(0, mr - 1), nc.clamp(0, mc - 1))
        };
        if extend {
            self.extend_selection_to(tr, tc, true);
        } else {
            self.set_caret(tr, tc, true);
        }
    }

    fn fit_in_window(&mut self) {
        let Some(prov) = self.provider() else { return };
        if self.hwnd.is_null() {
            return;
        }
        let mut rc = w32::RECT::default();
        unsafe {
            w32::GetClientRect(self.hwnd, &mut rc);
        }
        let ruler_w = if self.props.show_ruler != 0 { RULER_COL_W } else { 0 };
        let avail_w = (rc.right - rc.left - ruler_w - 4).max(16);
        let total_01mm: i64 = {
            let p = prov.lock().unwrap_or_else(|e| e.into_inner());
            let mc = p.get_col_count();
            if mc <= 0 {
                return;
            }
            (0..mc).map(|c| p.get_col_width(c) as i64).sum()
        };
        if total_01mm <= 0 {
            return;
        }
        let (dx, _) = self.get_dpi();
        let pct = ((avail_w as i64) * 25400) / (total_01mm * (dx as i64));
        self.props.scale = pct.clamp(20, 1000) as i32;
        self.scroll_col = 0;
        self.update_scrollbars();
        self.repaint();
    }

    fn copy_range(&self, r0: i32, c0: i32, rows: i32, cols: i32) -> bool {
        let Some(prov) = self.provider() else { return false };
        if r0 < 0 || c0 < 0 || rows <= 0 || cols <= 0 {
            return false;
        }
        let (tsv, bin) = {
            let mut p = prov.lock().unwrap_or_else(|e| e.into_inner());
            let mr = p.get_row_count();
            let mc = p.get_col_count();
            if r0 >= mr || c0 >= mc {
                return false;
            }
            let rr = rows.min(mr - r0);
            let cc = cols.min(mc - c0);
            let mut tsv = String::new();
            for r in 0..rr {
                for c in 0..cc {
                    if c > 0 {
                        tsv.push('\t');
                    }
                    tsv.push_str(&p.get_text(r0 + r, c0 + c));
                }
                if r + 1 < rr {
                    tsv.push_str("\r\n");
                }
            }
            let bin = p.save_cells(r0, c0, rr, cc);
            (tsv, bin)
        };
        let wtsv = edk::ui::to_wide_nul(&tsv);
        unsafe {
            if ds_w32::OpenClipboard(self.hwnd) == 0 {
                return false;
            }
            ds_w32::EmptyClipboard();
            let h_txt = w32::GlobalAlloc(w32::GMEM_MOVEABLE, wtsv.len() * 2);
            if !h_txt.is_null() {
                let dst = w32::GlobalLock(h_txt) as *mut u16;
                if !dst.is_null() {
                    ptr::copy_nonoverlapping(wtsv.as_ptr(), dst, wtsv.len());
                    w32::GlobalUnlock(h_txt);
                    ds_w32::SetClipboardData(ds_w32::CF_UNICODETEXT, h_txt);
                } else {
                    w32::GlobalFree(h_txt);
                }
            }
            if !bin.is_empty() {
                let fmt = grid_clipboard_format();
                if fmt != 0 {
                    let h_bin = w32::GlobalAlloc(w32::GMEM_MOVEABLE, bin.len());
                    if !h_bin.is_null() {
                        let dst = w32::GlobalLock(h_bin) as *mut u8;
                        if !dst.is_null() {
                            ptr::copy_nonoverlapping(bin.as_ptr(), dst, bin.len());
                            w32::GlobalUnlock(h_bin);
                            ds_w32::SetClipboardData(fmt, h_bin);
                        } else {
                            w32::GlobalFree(h_bin);
                        }
                    }
                }
            }
            ds_w32::CloseClipboard();
        }
        true
    }

    fn paste_at(&mut self, r0: i32, c0: i32) -> bool {
        let Some(prov) = self.provider() else { return false };
        if self.ds_is_read_only() || r0 < 0 || c0 < 0 {
            return false;
        }
        self.end_inline_edit(true);

        let mut pasted = false;
        let mut extended = false;
        let mut changed_rows = 0;
        let mut changed_cols = 0;

        unsafe {
            if ds_w32::OpenClipboard(self.hwnd) == 0 {
                return false;
            }
            let fmt = grid_clipboard_format();
            if fmt != 0 && ds_w32::IsClipboardFormatAvailable(fmt) != 0 {
                let h_bin = ds_w32::GetClipboardData(fmt);
                if !h_bin.is_null() {
                    let sz = w32::GlobalSize(h_bin);
                    let p_bin = w32::GlobalLock(h_bin) as *const u8;
                    if !p_bin.is_null() && sz > 0 {
                        let slice = core::slice::from_raw_parts(p_bin, sz);
                        if let Some((ext, rr, cc)) = prov
                            .lock()
                            .unwrap_or_else(|e| e.into_inner())
                            .load_cells(r0, c0, slice, self.props.auto_extend != 0)
                        {
                            pasted = true;
                            extended = ext;
                            changed_rows = rr;
                            changed_cols = cc;
                        }
                        w32::GlobalUnlock(h_bin);
                    }
                }
            }

            if !pasted && ds_w32::IsClipboardFormatAvailable(ds_w32::CF_UNICODETEXT) != 0 {
                let h_txt = ds_w32::GetClipboardData(ds_w32::CF_UNICODETEXT);
                if !h_txt.is_null() {
                    let wptr = w32::GlobalLock(h_txt) as *const u16;
                    if !wptr.is_null() {
                        let mut len = 0usize;
                        while *wptr.add(len) != 0 {
                            len += 1;
                        }
                        let utf8 = String::from_utf16_lossy(core::slice::from_raw_parts(wptr, len));
                        w32::GlobalUnlock(h_txt);

                        let mut lines: Vec<Vec<String>> = Vec::new();
                        let mut max_c = 0i32;
                        for raw_line in utf8.split('\n') {
                            let line = raw_line.strip_suffix('\r').unwrap_or(raw_line);
                            let row: Vec<String> = line.split('\t').map(|s| s.to_owned()).collect();
                            max_c = max_c.max(row.len() as i32);
                            lines.push(row);
                        }
                        if lines.len() > 1 && lines.last().is_some_and(|r| r.len() == 1 && r[0].is_empty()) {
                            lines.pop();
                        }
                        if !lines.is_empty() && max_c > 0 {
                            let mut p = prov.lock().unwrap_or_else(|e| e.into_inner());
                            let mut pr = lines.len() as i32;
                            let mut pc = max_c;
                            if r0 + pr > p.get_row_count() {
                                let need = (r0 + pr) - p.get_row_count();
                                if self.props.auto_extend != 0 && p.append_row(need) {
                                    extended = true;
                                } else {
                                    pr = (p.get_row_count() - r0).max(0);
                                }
                            }
                            if c0 + pc > p.get_col_count() {
                                let cur_c = p.get_col_count();
                                let need = (c0 + pc) - cur_c;
                                if self.props.auto_extend != 0 && p.insert_col(cur_c, need) {
                                    extended = true;
                                } else {
                                    pc = (p.get_col_count() - c0).max(0);
                                }
                            }
                            for r in 0..pr {
                                let row_cells = &lines[r as usize];
                                for c in 0..pc.min(row_cells.len() as i32) {
                                    if !p.get_read_only(r0 + r, c0 + c) {
                                        let _ = p.set_text(r0 + r, c0 + c, &row_cells[c as usize]);
                                    }
                                }
                            }
                            changed_rows = pr;
                            changed_cols = pc;
                            pasted = pr > 0 && pc > 0;
                        }
                    }
                }
            }
            ds_w32::CloseClipboard();
        }

        if pasted {
            self.update_scrollbars();
            self.repaint();
            if !self.in_design {
                if extended {
                    fire_unit_event_full(self.form_id, self.unit_id, 5, &[]);
                }
                fire_unit_event_full(
                    self.form_id,
                    self.unit_id,
                    2,
                    &[r0 + 1, c0 + 1, changed_rows, changed_cols],
                );
            }
        }
        pasted
    }

    fn print_grid(&mut self, _show_progress: bool, job_title: &str) -> String {
        let Some(prov) = self.provider() else {
            return "没有可供打印的数据".to_owned();
        };
        let (copies, is_print_file, file_name) = {
            let p = prov.lock().unwrap_or_else(|e| e.into_inner());
            if p.get_row_count() <= 0 || p.get_col_count() <= 0 {
                return "没有可供打印的数据".to_owned();
            }
            let pi = &p.base().print_info;
            (pi.print_copies.max(1) as u16, pi.is_print_file, pi.file_name.clone())
        };
        self.end_inline_edit(true);

        unsafe {
            let mut pd: ds_w32::PRINTDLGW = core::mem::zeroed();
            pd.lStructSize = size_of::<ds_w32::PRINTDLGW>() as u32;
            pd.hwndOwner = if !self.hwnd.is_null() {
                w32::GetAncestor(self.hwnd, ds_w32::GA_ROOT)
            } else {
                ds_w32::GetActiveWindow()
            };
            pd.Flags = ds_w32::PD_RETURNDC
                | ds_w32::PD_USEDEVMODECOPIESANDCOLLATE
                | ds_w32::PD_NOPAGENUMS
                | ds_w32::PD_NOSELECTION;
            pd.nCopies = copies;

            if ds_w32::call_print_dlg_w(&mut pd) == 0 {
                return String::new();
            }
            let hdc = pd.hDC;
            let h_dev_mode = pd.hDevMode;
            let h_dev_names = pd.hDevNames;
            if hdc.is_null() {
                if !h_dev_mode.is_null() {
                    w32::GlobalFree(h_dev_mode);
                }
                if !h_dev_names.is_null() {
                    w32::GlobalFree(h_dev_names);
                }
                return "无法获取打印机设备上下文".to_owned();
            }

            let wtitle = edk::ui::to_wide_nul(if job_title.is_empty() { "报表" } else { job_title });
            let wfile = if is_print_file && !file_name.is_empty() {
                Some(edk::ui::to_wide_nul(&file_name))
            } else {
                None
            };
            let di = ds_w32::DOCINFOW {
                cbSize: size_of::<ds_w32::DOCINFOW>() as i32,
                lpszDocName: wtitle.as_ptr(),
                lpszOutput: wfile.as_ref().map_or(ptr::null(), |w| w.as_ptr()),
                lpszDatatype: ptr::null(),
                fwType: 0,
            };
            let mut err = String::new();
            if ds_w32::StartDocW(hdc, &di) <= 0 {
                err = "启动打印作业失败".to_owned();
            } else {
                let mut p = prov.lock().unwrap_or_else(|e| e.into_inner());
                render_print_pages(hdc, &mut *p, self.props.line_color);
                ds_w32::EndDoc(hdc);
            }
            w32::DeleteDC(hdc);
            if !h_dev_mode.is_null() {
                w32::GlobalFree(h_dev_mode);
            }
            if !h_dev_names.is_null() {
                w32::GlobalFree(h_dev_names);
            }
            err
        }
    }

    fn show_print_preview(&mut self) {
        let Some(prov) = self.provider() else { return };
        {
            let p = prov.lock().unwrap_or_else(|e| e.into_inner());
            if p.get_row_count() <= 0 || p.get_col_count() <= 0 {
                return;
            }
        }
        self.end_inline_edit(true);

        unsafe {
            static REG: OnceLock<()> = OnceLock::new();
            REG.get_or_init(|| {
                let cls = edk::ui::to_wide_nul("_EL_GridPrintPreview");
                let wc = w32::WNDCLASSEXW {
                    cb_size: size_of::<w32::WNDCLASSEXW>() as u32,
                    style: w32::CS_HREDRAW | w32::CS_VREDRAW,
                    lpfn_wnd_proc: Some(preview_wnd_proc),
                    cb_cls_extra: 0,
                    cb_wnd_extra: 0,
                    h_instance: crate::runtime::ui_common::current_hmodule(),
                    h_icon: ptr::null_mut(),
                    h_cursor: ds_w32::LoadCursorW(ptr::null_mut(), 32512usize as *const u16),
                    hbr_background: ds_w32::GetSysColorBrush(ds_w32::COLOR_APPWORKSPACE),
                    lpsz_menu_name: ptr::null(),
                    lpsz_class_name: cls.as_ptr(),
                    h_icon_sm: ptr::null_mut(),
                };
                w32::RegisterClassExW(&wc);
            });

            let mut ctx = GridPreviewCtx {
                prov,
                line_color: self.props.line_color,
            };
            let h_owner = if !self.hwnd.is_null() {
                w32::GetAncestor(self.hwnd, ds_w32::GA_ROOT)
            } else {
                ds_w32::GetActiveWindow()
            };
            let wcls = edk::ui::to_wide_nul("_EL_GridPrintPreview");
            let wcap = edk::ui::to_wide_nul("打印预览");
            let h_prev = w32::CreateWindowExW(
                ds_w32::WS_EX_DLGMODALFRAME,
                wcls.as_ptr(),
                wcap.as_ptr(),
                ds_w32::WS_OVERLAPPEDWINDOW | w32::WS_VISIBLE,
                ds_w32::CW_USEDEFAULT,
                ds_w32::CW_USEDEFAULT,
                780,
                620,
                h_owner,
                ptr::null_mut(),
                crate::runtime::ui_common::current_hmodule(),
                (&mut ctx as *mut GridPreviewCtx) as *mut c_void,
            );
            if h_prev.is_null() {
                return;
            }
            if !h_owner.is_null() {
                w32::EnableWindow(h_owner, 0);
            }
            let mut msg: ds_w32::MSG = core::mem::zeroed();
            while w32::IsWindow(h_prev) != 0
                && ds_w32::GetMessageW(&mut msg, ptr::null_mut(), 0, 0) > 0
            {
                if msg.message == ds_w32::WM_KEYDOWN && msg.wParam == ds_w32::VK_ESCAPE as usize {
                    w32::DestroyWindow(h_prev);
                    break;
                }
                ds_w32::TranslateMessage(&msg);
                ds_w32::DispatchMessageW(&msg);
            }
            if !h_owner.is_null() {
                w32::EnableWindow(h_owner, 1);
                w32::SetActiveWindow(h_owner);
            }
        }
    }

    fn get_cell_rect(&self, row0: i32, col0: i32) -> Option<w32::RECT> {
        let prov = self.provider()?;
        let p = prov.lock().unwrap_or_else(|e| e.into_inner());
        let mr = p.get_row_count();
        let mc = p.get_col_count();
        if row0 < 0 || col0 < 0 || row0 >= mr || col0 >= mc {
            return None;
        }
        let (r0, c0, r1, c1) = p.get_merge_bounds(row0, col0);
        let (dx, dy) = self.get_dpi();
        let ox = if self.props.show_ruler != 0 { RULER_COL_W } else { 0 };
        let oy = if self.props.show_ruler != 0 { RULER_ROW_H } else { 0 };
        let fr = p.get_fixed_row_count().min(mr);
        let fc = p.get_fixed_col_count().min(mc);

        let mut y = oy;
        if r0 < fr {
            for r in 0..r0 {
                y += mm01_to_px(p.get_row_height(r), self.props.scale, dy);
            }
        } else {
            for r in 0..fr {
                y += mm01_to_px(p.get_row_height(r), self.props.scale, dy);
            }
            if r1 < fr + self.scroll_row {
                return None;
            }
            if r0 >= fr + self.scroll_row {
                for r in (fr + self.scroll_row)..r0 {
                    y += mm01_to_px(p.get_row_height(r), self.props.scale, dy);
                }
            } else {
                for r in r0..(fr + self.scroll_row) {
                    y -= mm01_to_px(p.get_row_height(r), self.props.scale, dy);
                }
            }
        }

        let mut x = ox;
        if c0 < fc {
            for c in 0..c0 {
                x += mm01_to_px(p.get_col_width(c), self.props.scale, dx);
            }
        } else {
            for c in 0..fc {
                x += mm01_to_px(p.get_col_width(c), self.props.scale, dx);
            }
            if c1 < fc + self.scroll_col {
                return None;
            }
            if c0 >= fc + self.scroll_col {
                for c in (fc + self.scroll_col)..c0 {
                    x += mm01_to_px(p.get_col_width(c), self.props.scale, dx);
                }
            } else {
                for c in c0..(fc + self.scroll_col) {
                    x -= mm01_to_px(p.get_col_width(c), self.props.scale, dx);
                }
            }
        }

        let mut mw = 0;
        let mut mh = 0;
        for cc in c0..=c1 {
            mw += mm01_to_px(p.get_col_width(cc), self.props.scale, dx);
        }
        for rr in r0..=r1 {
            mh += mm01_to_px(p.get_row_height(rr), self.props.scale, dy);
        }
        Some(w32::RECT {
            left: x,
            top: y,
            right: x + mw,
            bottom: y + mh,
        })
    }

    fn hit_test_row_at_y(&self, py: i32, clamp: bool) -> Option<i32> {
        let prov = self.provider()?;
        let p = prov.lock().unwrap_or_else(|e| e.into_inner());
        let (_, dy) = self.get_dpi();
        let oy = if self.props.show_ruler != 0 { RULER_ROW_H } else { 0 };
        let mr = p.get_row_count();
        if mr <= 0 {
            return None;
        }
        let fr = p.get_fixed_row_count().min(mr);
        if py < oy {
            return if clamp {
                Some(if fr > 0 { 0 } else { (fr + self.scroll_row).min(mr - 1) })
            } else {
                None
            };
        }
        let mut y = oy;
        for r in 0..fr {
            let rh = mm01_to_px(p.get_row_height(r), self.props.scale, dy);
            if py >= y && py < y + rh {
                return Some(r);
            }
            y += rh;
        }
        for r in (fr + self.scroll_row)..mr {
            let rh = mm01_to_px(p.get_row_height(r), self.props.scale, dy);
            if py >= y && py < y + rh {
                return Some(r);
            }
            y += rh;
        }
        if clamp { Some(mr - 1) } else { None }
    }

    fn hit_test_col_at_x(&self, px: i32, clamp: bool) -> Option<i32> {
        let prov = self.provider()?;
        let p = prov.lock().unwrap_or_else(|e| e.into_inner());
        let (dx, _) = self.get_dpi();
        let ox = if self.props.show_ruler != 0 { RULER_COL_W } else { 0 };
        let mc = p.get_col_count();
        if mc <= 0 {
            return None;
        }
        let fc = p.get_fixed_col_count().min(mc);
        if px < ox {
            return if clamp {
                Some(if fc > 0 { 0 } else { (fc + self.scroll_col).min(mc - 1) })
            } else {
                None
            };
        }
        let mut x = ox;
        for c in 0..fc {
            let cw = mm01_to_px(p.get_col_width(c), self.props.scale, dx);
            if px >= x && px < x + cw {
                return Some(c);
            }
            x += cw;
        }
        for c in (fc + self.scroll_col)..mc {
            let cw = mm01_to_px(p.get_col_width(c), self.props.scale, dx);
            if px >= x && px < x + cw {
                return Some(c);
            }
            x += cw;
        }
        if clamp { Some(mc - 1) } else { None }
    }

    fn hit_test_cell(&self, pt: w32::POINT) -> Option<(i32, i32)> {
        let r = self.hit_test_row_at_y(pt.y, false)?;
        let c = self.hit_test_col_at_x(pt.x, false)?;
        Some((r, c))
    }

    fn hit_test_col_divider(&self, pt: w32::POINT) -> i32 {
        if self.props.show_ruler == 0
            || self.props.disable_resize_col != 0
            || pt.y < 0
            || pt.y >= RULER_ROW_H
        {
            return -1;
        }
        let Some(prov) = self.provider() else { return -1 };
        let p = prov.lock().unwrap_or_else(|e| e.into_inner());
        let (dx, _) = self.get_dpi();
        let mc = p.get_col_count();
        let fc = p.get_fixed_col_count();
        let mut x = RULER_COL_W;
        for c in 0..fc.min(mc) {
            x += mm01_to_px(p.get_col_width(c), self.props.scale, dx);
            if (pt.x - x).abs() <= 4 {
                return c;
            }
        }
        for c in (fc + self.scroll_col)..mc {
            x += mm01_to_px(p.get_col_width(c), self.props.scale, dx);
            if (pt.x - x).abs() <= 4 {
                return c;
            }
        }
        -1
    }

    fn hit_test_row_divider(&self, pt: w32::POINT) -> i32 {
        if self.props.show_ruler == 0
            || self.props.disable_resize_row != 0
            || pt.x < 0
            || pt.x >= RULER_COL_W
        {
            return -1;
        }
        let Some(prov) = self.provider() else { return -1 };
        let p = prov.lock().unwrap_or_else(|e| e.into_inner());
        let (_, dy) = self.get_dpi();
        let mr = p.get_row_count();
        let fr = p.get_fixed_row_count();
        let mut y = RULER_ROW_H;
        for r in 0..fr.min(mr) {
            y += mm01_to_px(p.get_row_height(r), self.props.scale, dy);
            if (pt.y - y).abs() <= 4 {
                return r;
            }
        }
        for r in (fr + self.scroll_row)..mr {
            y += mm01_to_px(p.get_row_height(r), self.props.scale, dy);
            if (pt.y - y).abs() <= 4 {
                return r;
            }
        }
        -1
    }

    fn begin_inline_edit(&mut self, initial_char: Option<u16>) {
        if self.in_design || self.hwnd.is_null() || self.ds_is_read_only() {
            return;
        }
        if self.caret_row < 0 || self.caret_col < 0 {
            return;
        }
        let Some(prov) = self.provider() else { return };
        let (r0, c0, fr, fc, is_ro, ct, pwd, font_name, font_size, font_attr, cur_text) = {
            let mut p = prov.lock().unwrap_or_else(|e| e.into_inner());
            let mr = p.get_row_count();
            let mc = p.get_col_count();
            if mr <= 0 || mc <= 0 {
                return;
            }
            let (r0, c0, _, _) =
                p.get_merge_bounds(self.caret_row.clamp(0, mr - 1), self.caret_col.clamp(0, mc - 1));
            (
                r0,
                c0,
                p.get_fixed_row_count().min(mr),
                p.get_fixed_col_count().min(mc),
                p.get_read_only(r0, c0),
                p.get_type(r0, c0),
                p.get_pwd_mode(r0, c0),
                p.get_font_name(r0, c0),
                p.get_font_size(r0, c0),
                p.get_font_attr(r0, c0),
                p.get_text(r0, c0),
            )
        };
        if is_ro || (ct != CELL_TEXT && ct != CELL_PIC_FILE) {
            return;
        }
        self.end_inline_edit(true);
        self.ensure_cell_visible(r0, c0);

        let Some(mut cell_rc) = self.get_cell_rect(r0, c0) else {
            return;
        };
        unsafe {
            let mut client = w32::RECT::default();
            w32::GetClientRect(self.hwnd, &mut client);
            let ox = if self.props.show_ruler != 0 { RULER_COL_W } else { 0 };
            let oy = if self.props.show_ruler != 0 { RULER_ROW_H } else { 0 };
            let (dx, dy) = self.get_dpi();
            let (min_x, min_y) = {
                let p = prov.lock().unwrap_or_else(|e| e.into_inner());
                let mut fx = ox;
                if c0 >= fc {
                    for c in 0..fc {
                        fx += mm01_to_px(p.get_col_width(c), self.props.scale, dx);
                    }
                }
                let mut fy = oy;
                if r0 >= fr {
                    for r in 0..fr {
                        fy += mm01_to_px(p.get_row_height(r), self.props.scale, dy);
                    }
                }
                (fx, fy)
            };
            cell_rc.left = (cell_rc.left + 1).max(min_x);
            cell_rc.top = (cell_rc.top + 1).max(min_y);
            cell_rc.right = cell_rc.right.min(client.right);
            cell_rc.bottom = cell_rc.bottom.min(client.bottom);

            let mut estyle = w32::WS_CHILD | w32::WS_VISIBLE | ds_w32::ES_AUTOHSCROLL;
            if pwd {
                estyle |= ds_w32::ES_PASSWORD;
            }
            let h_edit = crate::runtime::ui_common::create_window_utf8(
                0,
                "Edit",
                "",
                estyle,
                cell_rc.left,
                cell_rc.top,
                (cell_rc.right - cell_rc.left).max(8),
                (cell_rc.bottom - cell_rc.top).max(8),
                self.hwnd,
                INLINE_EDIT_ID as Handle,
            );
            if h_edit.is_null() {
                return;
            }
            self.edit_hwnd = h_edit;
            self.edit_row = r0;
            self.edit_col = c0;

            let hf = create_cell_font(&font_name, font_size, font_attr, self.props.scale, dy);
            self.edit_font.reset(hf);
            if self.edit_font.is_valid() {
                w32::SendMessageW(h_edit, w32::WM_SETFONT, self.edit_font.get() as usize, 0);
            }
            if let Some(ch) = initial_char {
                let buf = [ch, 0u16];
                ds_w32::SetWindowTextW(h_edit, buf.as_ptr());
                w32::SendMessageW(h_edit, ds_w32::EM_SETSEL, 1, 1);
            } else {
                let wcur = edk::ui::to_wide_nul(&cur_text);
                ds_w32::SetWindowTextW(h_edit, wcur.as_ptr());
                w32::SendMessageW(h_edit, ds_w32::EM_SETSEL, 0, -1);
            }
            ds_w32::SetWindowSubclass(h_edit, inline_edit_subclass, 1, self.hunit);
            w32::SetFocus(h_edit);
        }
    }

    fn end_inline_edit(&mut self, commit: bool) {
        if self.edit_hwnd.is_null() {
            return;
        }
        let h = self.edit_hwnd;
        let er = self.edit_row;
        let ec = self.edit_col;
        self.edit_hwnd = ptr::null_mut();
        self.edit_row = -1;
        self.edit_col = -1;

        unsafe {
            if commit && er >= 0 && ec >= 0 {
                if let Some(prov) = self.provider() {
                    let len = ds_w32::GetWindowTextLengthW(h).max(0) as usize;
                    let mut wbuf = vec![0u16; len + 1];
                    if len > 0 {
                        ds_w32::GetWindowTextW(h, wbuf.as_mut_ptr(), (len + 1) as i32);
                    }
                    let next_text = String::from_utf16_lossy(&wbuf[..len]);
                    let changed = {
                        let mut p = prov.lock().unwrap_or_else(|e| e.into_inner());
                        if next_text != p.get_text(er, ec) {
                            p.set_text(er, ec, &next_text)
                        } else {
                            false
                        }
                    };
                    if changed && !self.in_design {
                        fire_unit_event_full(self.form_id, self.unit_id, 2, &[er + 1, ec + 1, 1, 1]);
                    }
                }
            }
            ds_w32::RemoveWindowSubclass(h, inline_edit_subclass, 1);
            w32::DestroyWindow(h);
        }
        self.edit_font.reset(ptr::null_mut());
        self.repaint();
    }

    unsafe fn paint_grid(&self, hdc: w32::HDC, client: &w32::RECT) {
        if hdc.is_null() {
            return;
        }
        let cw = client.right - client.left;
        let ch = client.bottom - client.top;
        if cw <= 0 || ch <= 0 {
            return;
        }
        let mem_dc = w32::CreateCompatibleDC(hdc);
        let mem_bmp = if !mem_dc.is_null() {
            ds_w32::CreateCompatibleBitmap(hdc, cw, ch)
        } else {
            ptr::null_mut()
        };
        let (dc, old_bmp) = if !mem_dc.is_null() && !mem_bmp.is_null() {
            (mem_dc, w32::SelectObject(mem_dc, mem_bmp))
        } else {
            (hdc, ptr::null_mut())
        };

        let back_clr = self.props.back_color & 0x00FF_FFFF;
        let line_clr = self.props.line_color & 0x00FF_FFFF;
        let local = w32::RECT { left: 0, top: 0, right: cw, bottom: ch };
        let bg_br = w32::CreateSolidBrush(back_clr);
        if !bg_br.is_null() {
            w32::FillRect(dc, &local, bg_br);
            w32::DeleteObject(bg_br);
        } else {
            w32::FillRect(dc, &local, w32::GetStockObject(ds_w32::WHITE_BRUSH));
        }

        let (dx, dy) = self.get_dpi();
        let prov_opt = self.provider();
        let mut design_placeholder = if prov_opt.is_none() && self.in_design {
            Some(NormalProvider::new(5, 4))
        } else {
            None
        };

        if let Some(ref prov) = prov_opt {
            let mut p = prov.lock().unwrap_or_else(|e| e.into_inner());
            self.paint_grid_with_provider(dc, &mut *p, cw, ch, dx, dy, line_clr, back_clr);
        } else if let Some(ref mut p) = design_placeholder {
            self.paint_grid_with_provider(dc, p, cw, ch, dx, dy, line_clr, back_clr);
        }

        if dc == mem_dc {
            w32::BitBlt(hdc, client.left, client.top, cw, ch, dc, 0, 0, w32::SRCCOPY);
            w32::SelectObject(dc, old_bmp);
        }
        if !mem_bmp.is_null() {
            w32::DeleteObject(mem_bmp);
        }
        if !mem_dc.is_null() {
            w32::DeleteDC(mem_dc);
        }
    }

    #[allow(clippy::too_many_arguments)]
    unsafe fn paint_grid_with_provider(
        &self,
        dc: w32::HDC,
        p: &mut dyn DataProvider,
        cw: i32,
        ch: i32,
        dx: i32,
        dy: i32,
        line_clr: u32,
        back_clr: u32,
    ) {
        struct DrawnCell {
            r0: i32,
            c0: i32,
            r1: i32,
            c1: i32,
            rc: w32::RECT,
            pane: w32::RECT,
        }

        let mr = p.get_row_count();
        let mc = p.get_col_count();
        let fr = p.get_fixed_row_count().min(mr);
        let fc = p.get_fixed_col_count().min(mc);
        let ox = if self.props.show_ruler != 0 { RULER_COL_W } else { 0 };
        let oy = if self.props.show_ruler != 0 { RULER_ROW_H } else { 0 };
        let scale = self.props.scale;

        let mut vis_rows = Vec::new();
        let mut row_y = Vec::new();
        let mut row_h = Vec::new();
        let mut y = oy;
        for r in 0..fr {
            let rh = mm01_to_px(p.get_row_height(r), scale, dy);
            if y < ch {
                vis_rows.push(r);
                row_y.push(y);
                row_h.push(rh);
            }
            y += rh;
        }
        let fixed_y = y;
        for r in (fr + self.scroll_row)..mr {
            if y >= ch {
                break;
            }
            let rh = mm01_to_px(p.get_row_height(r), scale, dy);
            vis_rows.push(r);
            row_y.push(y);
            row_h.push(rh);
            y += rh;
        }

        let mut vis_cols = Vec::new();
        let mut col_x = Vec::new();
        let mut col_w = Vec::new();
        let mut x = ox;
        for c in 0..fc {
            let w = mm01_to_px(p.get_col_width(c), scale, dx);
            if x < cw {
                vis_cols.push(c);
                col_x.push(x);
                col_w.push(w);
            }
            x += w;
        }
        let fixed_x = x;
        for c in (fc + self.scroll_col)..mc {
            if x >= cw {
                break;
            }
            let w = mm01_to_px(p.get_col_width(c), scale, dx);
            vis_cols.push(c);
            col_x.push(x);
            col_w.push(w);
            x += w;
        }

        let mut drawn_body: Vec<DrawnCell> = Vec::with_capacity(vis_rows.len() * vis_cols.len());
        let mut drawn_fixed: Vec<DrawnCell> = Vec::new();
        let mut seen_merges: HashSet<(i32, i32)> = HashSet::new();

        for (ri, &r) in vis_rows.iter().enumerate() {
            let cy0 = row_y[ri];
            let ch0 = row_h[ri];
            for (ci, &c) in vis_cols.iter().enumerate() {
                let is_merged = p.has_cmb(r, c, 1)
                    || p.has_cmb(r, c, 2)
                    || p.has_cmb(r, c, 3)
                    || p.has_cmb(r, c, 4);
                let (r0, c0, r1, c1, cell_rc) = if !is_merged {
                    (
                        r,
                        c,
                        r,
                        c,
                        w32::RECT {
                            left: col_x[ci],
                            top: cy0,
                            right: col_x[ci] + col_w[ci],
                            bottom: cy0 + ch0,
                        },
                    )
                } else {
                    let (r0, c0, r1, c1) = p.get_merge_bounds(r, c);
                    if !seen_merges.insert((r0, c0)) {
                        continue;
                    }
                    let top = if r0 < fr {
                        let mut py = oy;
                        for k in 0..r0 {
                            py += mm01_to_px(p.get_row_height(k), scale, dy);
                        }
                        py
                    } else if r0 >= fr + self.scroll_row {
                        let mut py = cy0;
                        for k in r0..r {
                            py -= mm01_to_px(p.get_row_height(k), scale, dy);
                        }
                        py
                    } else {
                        let mut py = fixed_y;
                        for k in r0..(fr + self.scroll_row) {
                            py -= mm01_to_px(p.get_row_height(k), scale, dy);
                        }
                        py
                    };
                    let left = if c0 < fc {
                        let mut px = ox;
                        for k in 0..c0 {
                            px += mm01_to_px(p.get_col_width(k), scale, dx);
                        }
                        px
                    } else if c0 >= fc + self.scroll_col {
                        let mut px = col_x[ci];
                        for k in c0..c {
                            px -= mm01_to_px(p.get_col_width(k), scale, dx);
                        }
                        px
                    } else {
                        let mut px = fixed_x;
                        for k in c0..(fc + self.scroll_col) {
                            px -= mm01_to_px(p.get_col_width(k), scale, dx);
                        }
                        px
                    };
                    let mut mw = 0;
                    for cc in c0..=c1 {
                        mw += mm01_to_px(p.get_col_width(cc), scale, dx);
                    }
                    let mut mh = 0;
                    for rr in r0..=r1 {
                        mh += mm01_to_px(p.get_row_height(rr), scale, dy);
                    }
                    (
                        r0,
                        c0,
                        r1,
                        c1,
                        w32::RECT {
                            left,
                            top,
                            right: left + mw,
                            bottom: top + mh,
                        },
                    )
                };

                let (pane_l, pane_r) = if c0 < fc && c1 >= fc {
                    (ox, cw)
                } else if c0 < fc {
                    (ox, fixed_x.min(cw))
                } else {
                    (fixed_x, cw)
                };
                let (pane_t, pane_b) = if r0 < fr && r1 >= fr {
                    (oy, ch)
                } else if r0 < fr {
                    (oy, fixed_y.min(ch))
                } else {
                    (fixed_y, ch)
                };
                let entry = DrawnCell {
                    r0,
                    c0,
                    r1,
                    c1,
                    rc: cell_rc,
                    pane: w32::RECT {
                        left: pane_l,
                        top: pane_t,
                        right: pane_r,
                        bottom: pane_b,
                    },
                };
                if r0 < fr || c0 < fc {
                    drawn_fixed.push(entry);
                } else {
                    drawn_body.push(entry);
                }
            }
        }

        // Pass 1: Cell backgrounds, text, and images (strictly clipped to pane & cell bounds)
        for d in drawn_body.iter().chain(drawn_fixed.iter()) {
            draw_cell_fill_and_body(
                dc, p, d.r0, d.c0, &d.rc, &d.pane, scale, dx, dy, back_clr,
            );
        }

        // Pass 2: Dotted empty grid lines (darker 0x0080_8080 in fixed headers, 0x00C0_C0C0 in body)
        if self.props.show_hide != 0 {
            let dot_body_pen = ds_w32::CreatePen(ds_w32::PS_DOT, 1, EMPTY_LINE_BODY_CLR);
            let dot_fixed_pen = ds_w32::CreatePen(ds_w32::PS_DOT, 1, EMPTY_LINE_FIXED_CLR);
            if !dot_body_pen.is_null() {
                for d in &drawn_body {
                    let save = w32::SaveDC(dc);
                    ds_w32::IntersectClipRect(
                        dc,
                        d.pane.left,
                        d.pane.top,
                        (d.pane.right + 1).min(cw),
                        (d.pane.bottom + 1).min(ch),
                    );
                    draw_cell_edges_pass(
                        dc, p, d.r0, d.c0, d.r1, d.c1, &d.rc, scale, dx, dy, dot_body_pen, false,
                        false,
                    );
                    w32::RestoreDC(dc, save);
                }
                w32::DeleteObject(dot_body_pen);
            }
            if !dot_fixed_pen.is_null() {
                for d in &drawn_fixed {
                    let save = w32::SaveDC(dc);
                    ds_w32::IntersectClipRect(
                        dc,
                        d.pane.left,
                        d.pane.top,
                        (d.pane.right + 1).min(cw),
                        (d.pane.bottom + 1).min(ch),
                    );
                    draw_cell_edges_pass(
                        dc, p, d.r0, d.c0, d.r1, d.c1, &d.rc, scale, dx, dy, dot_fixed_pen, false,
                        false,
                    );
                    w32::RestoreDC(dc, save);
                }
                w32::DeleteObject(dot_fixed_pen);
            }
        }

        // Pass 3: Solid borders & diagonal lines (drawn over dotted lines on shared 1px coords)
        let solid_pen = ds_w32::CreatePen(ds_w32::PS_SOLID, 1, line_clr);
        if !solid_pen.is_null() {
            for d in drawn_body.iter().chain(drawn_fixed.iter()) {
                let save = w32::SaveDC(dc);
                ds_w32::IntersectClipRect(
                    dc,
                    d.pane.left,
                    d.pane.top,
                    (d.pane.right + 1).min(cw),
                    (d.pane.bottom + 1).min(ch),
                );
                draw_cell_edges_pass(
                    dc, p, d.r0, d.c0, d.r1, d.c1, &d.rc, scale, dx, dy, solid_pen, true, false,
                );
                w32::RestoreDC(dc, save);
            }
            w32::DeleteObject(solid_pen);
        }

        // Pass 4: Selection highlight & caret focus box
        if !self.in_design && self.caret_row >= 0 && self.caret_col >= 0 {
            let sel_r0 = self.caret_row;
            let sel_c0 = self.caret_col;
            let sel_r1 = self.caret_row + self.sel_rows - 1;
            let sel_c1 = self.caret_col + self.sel_cols - 1;
            let caret_pen = ds_w32::CreatePen(ds_w32::PS_SOLID, 2, 0x00CC_6600);
            for d in drawn_body.iter().chain(drawn_fixed.iter()) {
                if d.r0 <= sel_r1 && d.r1 >= sel_r0 && d.c0 <= sel_c1 && d.c1 >= sel_c0 {
                    if d.r0 == self.caret_row && d.c0 == self.caret_col {
                        if !caret_pen.is_null()
                            && d.rc.right - d.rc.left >= 4
                            && d.rc.bottom - d.rc.top >= 4
                        {
                            let save = w32::SaveDC(dc);
                            ds_w32::IntersectClipRect(
                                dc,
                                d.pane.left,
                                d.pane.top,
                                d.pane.right,
                                d.pane.bottom,
                            );
                            let op = w32::SelectObject(dc, caret_pen);
                            let ob =
                                w32::SelectObject(dc, w32::GetStockObject(ds_w32::NULL_BRUSH));
                            ds_w32::Rectangle(
                                dc,
                                d.rc.left + 1,
                                d.rc.top + 1,
                                d.rc.right,
                                d.rc.bottom,
                            );
                            w32::SelectObject(dc, ob);
                            w32::SelectObject(dc, op);
                            w32::RestoreDC(dc, save);
                        }
                    } else {
                        let inner = w32::RECT {
                            left: d.rc.left + 1,
                            top: d.rc.top + 1,
                            right: d.rc.right,
                            bottom: d.rc.bottom,
                        };
                        let inv = intersect_rect(&inner, &d.pane);
                        if inv.right > inv.left && inv.bottom > inv.top {
                            ds_w32::InvertRect(dc, &inv);
                        }
                    }
                }
            }
            if !caret_pen.is_null() {
                w32::DeleteObject(caret_pen);
            }
        }

        // Pass 5: Rulers
        if self.props.show_ruler != 0 {
            let old_f = w32::SelectObject(dc, w32::GetStockObject(ds_w32::DEFAULT_GUI_FONT));
            w32::SetBkMode(dc, w32::TRANSPARENT);
            w32::SetTextColor(dc, ds_w32::GetSysColor(ds_w32::COLOR_BTNTEXT));

            for (ci, &c) in vis_cols.iter().enumerate() {
                let mut hr = w32::RECT {
                    left: col_x[ci],
                    top: 0,
                    right: col_x[ci] + col_w[ci],
                    bottom: oy,
                };
                w32::FillRect(dc, &hr, ds_w32::GetSysColorBrush(ds_w32::COLOR_BTNFACE));
                w32::DrawEdge(dc, &mut hr, ds_w32::EDGE_RAISED, ds_w32::BF_RECT);
                let wnum = edk::ui::to_wide_nul(&(c + 1).to_string());
                ds_w32::DrawTextW(
                    dc,
                    wnum.as_ptr(),
                    -1,
                    &mut hr,
                    ds_w32::DT_CENTER | ds_w32::DT_VCENTER | ds_w32::DT_SINGLELINE,
                );
            }
            for (ri, &r) in vis_rows.iter().enumerate() {
                let mut vr = w32::RECT {
                    left: 0,
                    top: row_y[ri],
                    right: ox,
                    bottom: row_y[ri] + row_h[ri],
                };
                w32::FillRect(dc, &vr, ds_w32::GetSysColorBrush(ds_w32::COLOR_BTNFACE));
                w32::DrawEdge(dc, &mut vr, ds_w32::EDGE_RAISED, ds_w32::BF_RECT);
                let wnum = edk::ui::to_wide_nul(&(r + 1).to_string());
                ds_w32::DrawTextW(
                    dc,
                    wnum.as_ptr(),
                    -1,
                    &mut vr,
                    ds_w32::DT_CENTER | ds_w32::DT_VCENTER | ds_w32::DT_SINGLELINE,
                );
            }
            let mut corner = w32::RECT { left: 0, top: 0, right: ox, bottom: oy };
            w32::FillRect(dc, &corner, ds_w32::GetSysColorBrush(ds_w32::COLOR_BTNFACE));
            w32::DrawEdge(dc, &mut corner, ds_w32::EDGE_RAISED, ds_w32::BF_RECT);
            w32::SelectObject(dc, old_f);
        }
    }
}

#[cfg(windows)]
unsafe fn render_print_pages(hdc: w32::HDC, prov: &mut dyn DataProvider, line_color: u32) {
    let dpi_x = ds_w32::GetDeviceCaps(hdc, ds_w32::LOGPIXELSX).max(72);
    let dpi_y = ds_w32::GetDeviceCaps(hdc, ds_w32::LOGPIXELSY).max(72);
    let pi = prov.base().print_info.clone();
    let margin_l = mm01_to_px(pi.left_margin, 100, dpi_x);
    let margin_t = mm01_to_px(pi.top_margin, 100, dpi_y);
    let body_w = mm01_to_px(pi.page_width(), 100, dpi_x);
    let body_h = mm01_to_px(pi.page_height(), 100, dpi_y);

    let mut scale = if pi.scale == 0 { 100 } else { pi.scale };
    if scale == -1 || scale == -2 {
        let tot_w: i64 = (0..prov.get_col_count()).map(|c| prov.get_col_width(c) as i64).sum();
        let fit = if tot_w > 0 {
            (((pi.page_width() as i64) * 100) / tot_w) as i32
        } else {
            100
        };
        scale = if scale == -2 { fit.min(100) } else { fit }.clamp(20, 1000);
    }

    let total_rows = prov.get_row_count();
    let fixed_rows = prov.get_fixed_row_count().min(total_rows);
    let cols = prov.get_col_count();
    let line_clr = line_color & 0x00FF_FFFF;
    let force_box = pi.auto_add_line;

    let mut cur_row = fixed_rows;
    let mut page_no = 1;
    loop {
        ds_w32::StartPage(hdc);
        let mut y = margin_t;

        let emit_row = |prov: &mut dyn DataProvider, r: i32, y: &mut i32| {
            let rh = mm01_to_px(prov.get_row_height(r), scale, dpi_y);
            let mut x = margin_l;
            for c in 0..cols {
                let cw = mm01_to_px(prov.get_col_width(c), scale, dpi_x);
                if x - margin_l >= body_w {
                    break;
                }
                if !prov.has_cmb(r, c, 1) && !prov.has_cmb(r, c, 2) {
                    let (r0, c0, r1, c1) = prov.get_merge_bounds(r, c);
                    let mut mw = 0;
                    let mut mh = 0;
                    for cc in c0..=c1 {
                        mw += mm01_to_px(prov.get_col_width(cc), scale, dpi_x);
                    }
                    for rr in r0..=r1 {
                        mh += mm01_to_px(prov.get_row_height(rr), scale, dpi_y);
                    }
                    let cell_rc = w32::RECT { left: x, top: *y, right: x + mw, bottom: *y + mh };
                    draw_cell_content(
                        hdc,
                        prov,
                        r,
                        c,
                        &cell_rc,
                        scale,
                        dpi_x,
                        dpi_y,
                        line_clr,
                        0x00FF_FFFF,
                        false,
                        force_box,
                    );
                }
                x += cw;
            }
            *y += rh;
        };

        for fr in 0..fixed_rows {
            emit_row(prov, fr, &mut y);
        }

        let mut lines_on_page = 0;
        while cur_row < total_rows {
            let rh = mm01_to_px(prov.get_row_height(cur_row), scale, dpi_y);
            if lines_on_page > 0 && y + rh > margin_t + body_h {
                break;
            }
            if pi.lines_per_page > 0 && lines_on_page >= pi.lines_per_page {
                break;
            }
            emit_row(prov, cur_row, &mut y);
            cur_row += 1;
            lines_on_page += 1;
        }

        if (1..=6).contains(&pi.page_num) {
            let pbuf = edk::ui::to_wide_nul(&format!("- {} -", pi.first_page_num + page_no - 1));
            let mut pr = w32::RECT {
                left: margin_l,
                top: if pi.page_num <= 3 { (margin_t / 3).max(4) } else { margin_t + body_h + 8 },
                right: margin_l + body_w,
                bottom: if pi.page_num <= 3 { margin_t } else { margin_t + body_h + 48 },
            };
            let align = match pi.page_num {
                1 | 4 => ds_w32::DT_LEFT,
                2 | 5 => ds_w32::DT_CENTER,
                _ => ds_w32::DT_RIGHT,
            };
            w32::SetBkMode(hdc, w32::TRANSPARENT);
            w32::SetTextColor(hdc, 0);
            ds_w32::DrawTextW(hdc, pbuf.as_ptr(), -1, &mut pr, align | ds_w32::DT_SINGLELINE);
        }

        ds_w32::EndPage(hdc);
        page_no += 1;
        if cur_row >= total_rows || page_no > 10_000 {
            break;
        }
    }
}

#[cfg(windows)]
struct GridPreviewCtx {
    prov: SharedProvider,
    line_color: u32,
}

#[cfg(windows)]
unsafe extern "system" fn preview_wnd_proc(
    hwnd: w32::HWND,
    msg: u32,
    wparam: usize,
    lparam: isize,
) -> isize {
    if msg == ds_w32::WM_NCCREATE {
        let cs = &*(lparam as *const ds_w32::CREATESTRUCTW);
        ds_w32::set_user_ptr(hwnd, cs.lpCreateParams as isize);
        return 1;
    }
    let ctx_ptr = ds_w32::get_user_ptr(hwnd) as *const GridPreviewCtx;
    if ctx_ptr.is_null() {
        return w32::DefWindowProcW(hwnd, msg, wparam, lparam);
    }
    if msg == ds_w32::WM_PAINT {
        let ctx = &*ctx_ptr;
        let mut ps = w32::PAINTSTRUCT::default();
        let hdc = w32::BeginPaint(hwnd, &mut ps);
        if !hdc.is_null() {
            let mut rc = w32::RECT::default();
            w32::GetClientRect(hwnd, &mut rc);
            w32::FillRect(hdc, &rc, ds_w32::GetSysColorBrush(ds_w32::COLOR_APPWORKSPACE));
            let page_rc = w32::RECT {
                left: rc.left + 24,
                top: rc.top + 24,
                right: rc.right - 24,
                bottom: rc.bottom - 24,
            };
            w32::FillRect(hdc, &page_rc, w32::GetStockObject(ds_w32::WHITE_BRUSH));
            w32::FrameRect(hdc, &page_rc, w32::GetStockObject(ds_w32::BLACK_BRUSH));
            let save = w32::SaveDC(hdc);
            ds_w32::IntersectClipRect(
                hdc,
                page_rc.left + 8,
                page_rc.top + 8,
                page_rc.right - 8,
                page_rc.bottom - 8,
            );
            ds_w32::SetViewportOrgEx(hdc, page_rc.left + 12, page_rc.top + 12, ptr::null_mut());
            let mut p = ctx.prov.lock().unwrap_or_else(|e| e.into_inner());
            let dpi_x = ds_w32::GetDeviceCaps(hdc, ds_w32::LOGPIXELSX).max(72);
            let dpi_y = ds_w32::GetDeviceCaps(hdc, ds_w32::LOGPIXELSY).max(72);
            let max_w = (page_rc.right - page_rc.left - 24).max(1);
            let max_h = (page_rc.bottom - page_rc.top - 24).max(1);
            let scale = if p.base().print_info.scale <= 0 { 100 } else { p.base().print_info.scale };
            let force_box = p.base().print_info.auto_add_line;
            let line_clr = ctx.line_color & 0x00FF_FFFF;
            let rows = p.get_row_count();
            let cols = p.get_col_count();
            let mut y = 0;
            for r in 0..rows {
                if y >= max_h {
                    break;
                }
                let rh = mm01_to_px(p.get_row_height(r), scale, dpi_y);
                let mut x = 0;
                for c in 0..cols {
                    if x >= max_w {
                        break;
                    }
                    let cw = mm01_to_px(p.get_col_width(c), scale, dpi_x);
                    if !p.has_cmb(r, c, 1) && !p.has_cmb(r, c, 2) {
                        let (r0, c0, r1, c1) = p.get_merge_bounds(r, c);
                        let mut mw = 0;
                        let mut mh = 0;
                        for cc in c0..=c1 {
                            mw += mm01_to_px(p.get_col_width(cc), scale, dpi_x);
                        }
                        for rr in r0..=r1 {
                            mh += mm01_to_px(p.get_row_height(rr), scale, dpi_y);
                        }
                        let cell_rc = w32::RECT { left: x, top: y, right: x + mw, bottom: y + mh };
                        draw_cell_content(
                            hdc,
                            &mut *p,
                            r,
                            c,
                            &cell_rc,
                            scale,
                            dpi_x,
                            dpi_y,
                            line_clr,
                            0x00FF_FFFF,
                            false,
                            force_box,
                        );
                    }
                    x += cw;
                }
                y += rh;
            }
            w32::RestoreDC(hdc, save);
        }
        w32::EndPaint(hwnd, &ps);
        return 0;
    }
    w32::DefWindowProcW(hwnd, msg, wparam, lparam)
}

#[cfg(windows)]
unsafe extern "system" fn inline_edit_subclass(
    hwnd: w32::HWND,
    msg: u32,
    wparam: usize,
    lparam: isize,
    _uid_subclass: usize,
    ref_data: usize,
) -> isize {
    let hunit = ref_data as HUnit;
    if msg == ds_w32::WM_KEYDOWN {
        let vk = wparam as u32;
        if vk == ds_w32::VK_RETURN || vk == ds_w32::VK_ESCAPE || vk == ds_w32::VK_TAB {
            let shift = w32::GetKeyState(VK_SHIFT) < 0;
            let _ = ui_host::with_unit_state::<GridState, ()>(hunit, KIND_GRID, |st| {
                st.end_inline_edit(vk != ds_w32::VK_ESCAPE);
                if !st.hwnd.is_null() {
                    w32::SetFocus(st.hwnd);
                }
                if vk == ds_w32::VK_TAB {
                    st.move_caret_by(0, if shift { -1 } else { 1 }, false);
                }
            });
            return 0;
        }
    } else if msg == ds_w32::WM_KILLFOCUS {
        let _ = ui_host::with_unit_state::<GridState, ()>(hunit, KIND_GRID, |st| {
            st.end_inline_edit(true);
        });
        return 0;
    }
    ds_w32::DefSubclassProc(hwnd, msg, wparam, lparam)
}

#[cfg(windows)]
unsafe fn grid_msg_handler(
    state_ptr: *mut c_void,
    hwnd: Handle,
    msg: u32,
    wparam: usize,
    lparam: isize,
) -> Option<isize> {
    let st = &mut *(state_ptr as *mut GridState);
    match msg {
        WM_EL_SET_UNIT_NAME => {
            let reg_id = st.reg_id;
            let ds_name = st.props.data_source_name.clone();
            data_src::reg_update_binding(reg_id, &ds_name);
            Some(0)
        }
        ds_w32::WM_ERASEBKGND => Some(1),
        ds_w32::WM_PAINT => {
            let mut ps = w32::PAINTSTRUCT::default();
            let hdc = w32::BeginPaint(hwnd, &mut ps);
            if !hdc.is_null() {
                let mut rc = w32::RECT::default();
                w32::GetClientRect(hwnd, &mut rc);
                st.paint_grid(hdc, &rc);
            }
            w32::EndPaint(hwnd, &ps);
            Some(0)
        }
        ds_w32::WM_PRINTCLIENT => {
            if wparam != 0 {
                let mut rc = w32::RECT::default();
                w32::GetClientRect(hwnd, &mut rc);
                st.paint_grid(wparam as w32::HDC, &rc);
            }
            Some(0)
        }
        ds_w32::WM_SIZE => {
            st.update_scrollbars();
            st.repaint();
            None
        }
        ds_w32::WM_HSCROLL => {
            if st.provider().is_some() {
                let (_, max_sc) = st.max_scroll();
                let (_, page_c) = st.visible_body_counts();
                let page_step = page_c.max(1);
                match ds_w32::loword_u16(wparam) {
                    ds_w32::SB_LINELEFT => st.scroll_col -= 1,
                    ds_w32::SB_LINERIGHT => st.scroll_col += 1,
                    ds_w32::SB_PAGELEFT => st.scroll_col -= page_step,
                    ds_w32::SB_PAGERIGHT => st.scroll_col += page_step,
                    ds_w32::SB_THUMBTRACK | ds_w32::SB_THUMBPOSITION => {
                        st.scroll_col = ds_w32::hiword_u16(wparam) as i32;
                    }
                    _ => {}
                }
                st.scroll_col = st.scroll_col.clamp(0, max_sc);
                st.end_inline_edit(true);
                st.update_scrollbars();
                st.repaint();
            }
            Some(0)
        }
        ds_w32::WM_VSCROLL => {
            if st.provider().is_some() {
                let (max_sr, _) = st.max_scroll();
                let (page_r, _) = st.visible_body_counts();
                let page_step = page_r.max(1);
                match ds_w32::loword_u16(wparam) {
                    ds_w32::SB_LINEUP => st.scroll_row -= 1,
                    ds_w32::SB_LINEDOWN => st.scroll_row += 1,
                    ds_w32::SB_PAGEUP => st.scroll_row -= page_step,
                    ds_w32::SB_PAGEDOWN => st.scroll_row += page_step,
                    ds_w32::SB_THUMBTRACK | ds_w32::SB_THUMBPOSITION => {
                        st.scroll_row = ds_w32::hiword_u16(wparam) as i32;
                    }
                    _ => {}
                }
                st.scroll_row = st.scroll_row.clamp(0, max_sr);
                st.end_inline_edit(true);
                st.update_scrollbars();
                st.repaint();
            }
            Some(0)
        }
        ds_w32::WM_MOUSEWHEEL => {
            if st.provider().is_some() {
                let delta = ds_w32::hiword_u16(wparam) as i16;
                let (max_sr, _) = st.max_scroll();
                st.scroll_row = (st.scroll_row + if delta < 0 { 3 } else { -3 }).clamp(0, max_sr);
                st.end_inline_edit(true);
                st.update_scrollbars();
                st.repaint();
            }
            Some(0)
        }
        ds_w32::WM_SETCURSOR => {
            if !st.in_design && ds_w32::loword_u16(lparam as usize) == ds_w32::HTCLIENT {
                let mut pt = w32::POINT::default();
                w32::GetCursorPos(&mut pt);
                ds_w32::ScreenToClient(hwnd, &mut pt);
                if st.hit_test_col_divider(pt) >= 0 {
                    ds_w32::SetCursor(ds_w32::LoadCursorW(ptr::null_mut(), 32644usize as *const u16));
                    return Some(1);
                }
                if st.hit_test_row_divider(pt) >= 0 {
                    ds_w32::SetCursor(ds_w32::LoadCursorW(ptr::null_mut(), 32645usize as *const u16));
                    return Some(1);
                }
            }
            None
        }
        ds_w32::WM_LBUTTONDOWN => {
            if !st.in_design {
                w32::SetFocus(hwnd);
                let pt = w32::POINT {
                    x: ds_w32::loword_i16(lparam),
                    y: ds_w32::hiword_i16(lparam),
                };
                let col_div = st.hit_test_col_divider(pt);
                if col_div >= 0 {
                    st.resize_col = col_div;
                    st.resize_start = pt.x;
                    st.resize_orig = st.provider().map_or(DEFAULT_COL_WIDTH, |prov| {
                        prov.lock().unwrap_or_else(|e| e.into_inner()).get_col_width(col_div)
                    });
                    ds_w32::SetCapture(hwnd);
                    return None;
                }
                let row_div = st.hit_test_row_divider(pt);
                if row_div >= 0 {
                    st.resize_row = row_div;
                    st.resize_start = pt.y;
                    st.resize_orig = st.provider().map_or(DEFAULT_ROW_HEIGHT, |prov| {
                        prov.lock().unwrap_or_else(|e| e.into_inner()).get_row_height(row_div)
                    });
                    ds_w32::SetCapture(hwnd);
                    return None;
                }
                if st.props.show_ruler != 0 && st.props.enable_sel != 0 {
                    if pt.x >= 0 && pt.x < RULER_COL_W && pt.y >= 0 && pt.y < RULER_ROW_H {
                        st.select_all(true);
                        return None;
                    }
                    if pt.y >= 0 && pt.y < RULER_ROW_H && pt.x >= RULER_COL_W {
                        if let Some(hc) = st.hit_test_col_at_x(pt.x, false) {
                            let mr = st.provider().map_or(0, |prov| {
                                prov.lock().unwrap_or_else(|e| e.into_inner()).get_row_count()
                            });
                            if mr > 0 {
                                st.sel_anchor_r = 0;
                                st.sel_anchor_c = hc;
                                st.sel_end_r = mr - 1;
                                st.sel_end_c = hc;
                                st.set_selection(0, hc, mr, 1, true);
                                st.sel_mode = 3;
                                ds_w32::SetCapture(hwnd);
                            }
                        }
                        return None;
                    }
                    if pt.x >= 0 && pt.x < RULER_COL_W && pt.y >= RULER_ROW_H {
                        if let Some(hr) = st.hit_test_row_at_y(pt.y, false) {
                            let mc = st.provider().map_or(0, |prov| {
                                prov.lock().unwrap_or_else(|e| e.into_inner()).get_col_count()
                            });
                            if mc > 0 {
                                st.sel_anchor_r = hr;
                                st.sel_anchor_c = 0;
                                st.sel_end_r = hr;
                                st.sel_end_c = mc - 1;
                                st.set_selection(hr, 0, 1, mc, true);
                                st.sel_mode = 2;
                                ds_w32::SetCapture(hwnd);
                            }
                        }
                        return None;
                    }
                }
                if let Some((hr, hc)) = st.hit_test_cell(pt) {
                    let shift = w32::GetKeyState(VK_SHIFT) < 0;
                    if shift && st.props.enable_sel != 0 && st.caret_row >= 0 && st.caret_col >= 0 {
                        st.extend_selection_to(hr, hc, true);
                    } else {
                        st.set_caret(hr, hc, true);
                    }
                    if st.props.enable_sel != 0 {
                        st.sel_mode = 1;
                        ds_w32::SetCapture(hwnd);
                    }
                }
            }
            None
        }
        ds_w32::WM_MOUSEMOVE => {
            if !st.in_design && (wparam & ds_w32::MK_LBUTTON) != 0 {
                let pt = w32::POINT {
                    x: ds_w32::loword_i16(lparam),
                    y: ds_w32::hiword_i16(lparam),
                };
                if st.resize_col >= 0 {
                    if let Some(prov) = st.provider() {
                        let (dx, _) = st.get_dpi();
                        let delta_mm = px_delta_to_mm01(pt.x - st.resize_start, st.props.scale, dx);
                        prov.lock().unwrap_or_else(|e| e.into_inner()).set_col_width(
                            st.resize_col,
                            1,
                            (st.resize_orig + delta_mm).max(20),
                        );
                        st.repaint();
                    }
                } else if st.resize_row >= 0 {
                    if let Some(prov) = st.provider() {
                        let (_, dy) = st.get_dpi();
                        let delta_mm = px_delta_to_mm01(pt.y - st.resize_start, st.props.scale, dy);
                        prov.lock().unwrap_or_else(|e| e.into_inner()).set_row_height(
                            st.resize_row,
                            1,
                            (st.resize_orig + delta_mm).max(20),
                        );
                        st.repaint();
                    }
                } else if st.sel_mode == 1 {
                    if let Some((hr, hc)) = st.hit_test_cell(pt) {
                        if hr != st.sel_end_r || hc != st.sel_end_c {
                            st.extend_selection_to(hr, hc, true);
                        }
                    }
                } else if st.sel_mode == 2 {
                    if let Some(hr) = st.hit_test_row_at_y(pt.y, true) {
                        let mc = st.provider().map_or(0, |prov| {
                            prov.lock().unwrap_or_else(|e| e.into_inner()).get_col_count()
                        });
                        if mc > 0 {
                            let r0 = st.sel_anchor_r.min(hr);
                            let nr = (hr - st.sel_anchor_r).abs() + 1;
                            st.sel_end_r = hr;
                            st.sel_end_c = mc - 1;
                            if r0 != st.caret_row
                                || st.caret_col != 0
                                || nr != st.sel_rows
                                || mc != st.sel_cols
                            {
                                st.set_selection(r0, 0, nr, mc, true);
                            }
                        }
                    }
                } else if st.sel_mode == 3 {
                    if let Some(hc) = st.hit_test_col_at_x(pt.x, true) {
                        let mr = st.provider().map_or(0, |prov| {
                            prov.lock().unwrap_or_else(|e| e.into_inner()).get_row_count()
                        });
                        if mr > 0 {
                            let c0 = st.sel_anchor_c.min(hc);
                            let nc = (hc - st.sel_anchor_c).abs() + 1;
                            st.sel_end_r = mr - 1;
                            st.sel_end_c = hc;
                            if st.caret_row != 0
                                || c0 != st.caret_col
                                || mr != st.sel_rows
                                || nc != st.sel_cols
                            {
                                st.set_selection(0, c0, mr, nc, true);
                            }
                        }
                    }
                }
            }
            None
        }
        ds_w32::WM_LBUTTONUP => {
            if st.resize_col >= 0 {
                let c = st.resize_col;
                st.resize_col = -1;
                if ds_w32::GetCapture() == hwnd {
                    ds_w32::ReleaseCapture();
                }
                st.update_scrollbars();
                st.repaint();
                if !st.in_design {
                    fire_unit_event_full(st.form_id, st.unit_id, 4, &[c + 1]);
                }
            } else if st.resize_row >= 0 {
                let r = st.resize_row;
                st.resize_row = -1;
                if ds_w32::GetCapture() == hwnd {
                    ds_w32::ReleaseCapture();
                }
                st.update_scrollbars();
                st.repaint();
                if !st.in_design {
                    fire_unit_event_full(st.form_id, st.unit_id, 3, &[r + 1]);
                }
            } else if st.sel_mode != 0 {
                st.sel_mode = 0;
                if ds_w32::GetCapture() == hwnd {
                    ds_w32::ReleaseCapture();
                }
            }
            None
        }
        ds_w32::WM_CAPTURECHANGED => {
            st.resize_col = -1;
            st.resize_row = -1;
            st.sel_mode = 0;
            None
        }
        ds_w32::WM_LBUTTONDBLCLK => {
            if !st.in_design {
                let pt = w32::POINT {
                    x: ds_w32::loword_i16(lparam),
                    y: ds_w32::hiword_i16(lparam),
                };
                if let Some((hr, hc)) = st.hit_test_cell(pt) {
                    st.set_caret(hr, hc, true);
                    st.begin_inline_edit(None);
                }
            }
            None
        }
        ds_w32::WM_KEYDOWN => {
            if !st.in_design && st.provider().is_some() {
                let ctrl = w32::GetKeyState(ds_w32::VK_CONTROL) < 0;
                let shift = w32::GetKeyState(VK_SHIFT) < 0;
                if ctrl && wparam == b'A' as usize {
                    if st.props.enable_sel != 0 {
                        st.select_all(true);
                    }
                    return Some(0);
                }
                if ctrl && wparam == b'C' as usize {
                    st.copy_range(st.caret_row, st.caret_col, st.sel_rows, st.sel_cols);
                    return Some(0);
                }
                if ctrl && wparam == b'X' as usize {
                    if st.caret_row >= 0 && st.caret_col >= 0 {
                        st.copy_range(st.caret_row, st.caret_col, st.sel_rows, st.sel_cols);
                        if !st.ds_is_read_only() {
                            if let Some(prov) = st.provider() {
                                prov.lock().unwrap_or_else(|e| e.into_inner()).empty_cells(
                                    st.caret_row,
                                    st.caret_col,
                                    st.sel_rows,
                                    st.sel_cols,
                                );
                            }
                            st.repaint();
                            fire_unit_event_full(
                                st.form_id,
                                st.unit_id,
                                2,
                                &[st.caret_row + 1, st.caret_col + 1, st.sel_rows, st.sel_cols],
                            );
                        }
                    }
                    return Some(0);
                }
                if ctrl && wparam == b'V' as usize {
                    st.paste_at(st.caret_row, st.caret_col);
                    return Some(0);
                }
                match wparam as u32 {
                    ds_w32::VK_LEFT => {
                        st.move_caret_by(0, -1, shift);
                        return Some(0);
                    }
                    ds_w32::VK_RIGHT => {
                        st.move_caret_by(0, 1, shift);
                        return Some(0);
                    }
                    ds_w32::VK_TAB => {
                        st.move_caret_by(0, if shift { -1 } else { 1 }, false);
                        return Some(0);
                    }
                    ds_w32::VK_UP => {
                        st.move_caret_by(-1, 0, shift);
                        return Some(0);
                    }
                    ds_w32::VK_DOWN => {
                        st.move_caret_by(1, 0, shift);
                        return Some(0);
                    }
                    VK_HOME => {
                        let tr = if ctrl { 0 } else if shift { st.sel_end_r } else { st.caret_row };
                        if shift && st.props.enable_sel != 0 {
                            st.extend_selection_to(tr, 0, true);
                        } else {
                            st.set_caret(tr, 0, true);
                        }
                        return Some(0);
                    }
                    VK_END => {
                        let (mr, mc) = st.provider().map_or((0, 0), |prov| {
                            let p = prov.lock().unwrap_or_else(|e| e.into_inner());
                            (p.get_row_count(), p.get_col_count())
                        });
                        if mr > 0 && mc > 0 {
                            let tr = if ctrl {
                                mr - 1
                            } else if shift {
                                st.sel_end_r
                            } else {
                                st.caret_row
                            };
                            if shift && st.props.enable_sel != 0 {
                                st.extend_selection_to(tr, mc - 1, true);
                            } else {
                                st.set_caret(tr, mc - 1, true);
                            }
                        }
                        return Some(0);
                    }
                    VK_PRIOR => {
                        let (vis_r, _) = st.visible_body_counts();
                        st.move_caret_by(-vis_r.max(1), 0, shift);
                        return Some(0);
                    }
                    VK_NEXT => {
                        let (vis_r, _) = st.visible_body_counts();
                        st.move_caret_by(vis_r.max(1), 0, shift);
                        return Some(0);
                    }
                    ds_w32::VK_RETURN | ds_w32::VK_F2 => {
                        st.begin_inline_edit(None);
                        return Some(0);
                    }
                    ds_w32::VK_DELETE => {
                        if !st.ds_is_read_only() && st.caret_row >= 0 && st.caret_col >= 0 {
                            if let Some(prov) = st.provider() {
                                prov.lock().unwrap_or_else(|e| e.into_inner()).empty_cells(
                                    st.caret_row,
                                    st.caret_col,
                                    st.sel_rows,
                                    st.sel_cols,
                                );
                            }
                            st.repaint();
                            fire_unit_event_full(
                                st.form_id,
                                st.unit_id,
                                2,
                                &[st.caret_row + 1, st.caret_col + 1, st.sel_rows, st.sel_cols],
                            );
                        }
                        return Some(0);
                    }
                    _ => {}
                }
            }
            None
        }
        ds_w32::WM_CHAR => {
            if !st.in_design && wparam >= 32 && wparam != 127 {
                st.begin_inline_edit(Some(wparam as u16));
                return Some(0);
            }
            None
        }
        _ => None,
    }
}

#[cfg(windows)]
unsafe fn grid_wants_key(_state: *mut c_void, vk: u32) -> bool {
    matches!(vk, ds_w32::VK_RETURN | ds_w32::VK_TAB | ds_w32::VK_ESCAPE)
}

#[cfg(windows)]
unsafe fn grid_on_nc_destroy(state_ptr: *mut c_void, _hwnd: Handle) {
    let st = &mut *(state_ptr as *mut GridState);
    st.end_inline_edit(false);
    if st.reg_id != 0 {
        data_src::reg_unregister_binding(st.reg_id);
        st.reg_id = 0;
    }
    st.unbind_datasrc();
    notify_unit_destroyed(st.form_id, st.unit_id);
}

#[cfg(windows)]
unsafe extern "system" fn create_grid(
    all_data: *mut Byte,
    all_data_size: i32,
    style: Dword,
    h_parent_raw: Handle,
    u_id: u32,
    _h_menu: Handle,
    x: i32,
    y: i32,
    cx: i32,
    cy: i32,
    win_form_id: Dword,
    unit_id: Dword,
    _h_design_wnd: Handle,
    bl_in_design_mode: Bool,
) -> HUnit {
    let mut props = GridProps::default();
    if !props.load(all_data, all_data_size) {
        return 0;
    }
    let null_br = w32::GetStockObject(ds_w32::NULL_BRUSH);
    ensure_window_class_registered(
        "_EL_Grid",
        w32::CS_DBLCLKS | w32::CS_HREDRAW | w32::CS_VREDRAW,
        null_br,
    );

    let wnd_style = style
        | w32::WS_CHILD
        | w32::WS_CLIPSIBLINGS
        | w32::WS_HSCROLL
        | w32::WS_VSCROLL
        | w32::WS_TABSTOP;
    let hwnd = crate::runtime::ui_common::create_window_utf8(
        ds_w32::WS_EX_CLIENTEDGE,
        "_EL_Grid",
        "",
        wnd_style,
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

    let ds_name = props.data_source_name.clone();
    let state = Box::new(GridState {
        hwnd,
        hunit: 0,
        form_id: win_form_id,
        unit_id,
        in_design: bl_in_design_mode != 0,
        props,
        ds: None,
        reg_id: 0,
        observer_key: 0,
        caret_row: 0,
        caret_col: 0,
        sel_rows: 1,
        sel_cols: 1,
        scroll_row: 0,
        scroll_col: 0,
        edit_hwnd: ptr::null_mut(),
        edit_font: ScopedHFont::new(ptr::null_mut()),
        edit_row: -1,
        edit_col: -1,
        sel_mode: 0,
        sel_anchor_r: 0,
        sel_anchor_c: 0,
        sel_end_r: 0,
        sel_end_c: 0,
        resize_col: -1,
        resize_row: -1,
        resize_start: 0,
        resize_orig: 0,
        text_cache: Vec::new(),
    });

    let hunit = ui_host::register_native_unit(
        hwnd,
        h_parent_raw,
        win_form_id,
        unit_id,
        bl_in_design_mode != 0,
        KIND_GRID,
        state,
        Some(grid_msg_handler),
        Some(grid_wants_key),
        Some(grid_on_nc_destroy),
    );
    if hunit == 0 {
        w32::DestroyWindow(hwnd);
        return 0;
    }

    let _ = ui_host::with_unit_state::<GridState, ()>(hunit, KIND_GRID, |st| {
        st.hunit = hunit;
        st.observer_key = hunit;
    });

    let rebind_cb = Arc::new(move |next_ds: Option<SharedDataSource>| {
        let _ = ui_host::with_unit_state::<GridState, ()>(hunit, KIND_GRID, |st| {
            st.bind_datasrc(next_ds);
        });
    });
    let reg_id = data_src::reg_register_binding(win_form_id, &ds_name, rebind_cb);
    let _ = ui_host::with_unit_state::<GridState, ()>(hunit, KIND_GRID, |st| {
        st.reg_id = reg_id;
    });
    hunit
}

#[cfg(windows)]
unsafe extern "system" fn get_property_data_grid(
    h_unit: HUnit,
    index: i32,
    out: *mut UnitPropertyValue,
) -> Bool {
    if out.is_null() {
        return 0;
    }
    ui_host::with_unit_state::<GridState, Bool>(h_unit, KIND_GRID, |st| {
        let o = &mut *out;
        let p = &st.props;
        match index {
            0 => {
                o.text = write_cstring_cache(&mut st.text_cache, &p.data_source_name);
                1
            }
            1 => { o.color = p.line_color; 1 }
            2 => { o.color = p.back_color; 1 }
            3 => { o.int_val = p.scale; 1 }
            4 => { o.bool_val = p.enable_sel; 1 }
            5 => { o.bool_val = p.show_ruler; 1 }
            6 => { o.bool_val = p.show_hide; 1 }
            7 => { o.bool_val = p.disable_resize_row; 1 }
            8 => { o.bool_val = p.disable_resize_col; 1 }
            9 => { o.bool_val = p.auto_extend; 1 }
            _ => 0,
        }
    })
    .unwrap_or(0)
}

#[cfg(windows)]
unsafe extern "system" fn notify_property_changed_grid(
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
    let rebind: Option<(usize, String)> =
        ui_host::with_unit_state::<GridState, Option<(usize, String)>>(h_unit, KIND_GRID, |st| {
            match index {
                0 => {
                    st.props.data_source_name = cstr_to_string(val.text);
                    return Some((st.reg_id, st.props.data_source_name.clone()));
                }
                1 => st.props.line_color = val.color,
                2 => st.props.back_color = val.color,
                3 => st.props.scale = val.int_val.clamp(20, 1000),
                4 => {
                    st.props.enable_sel = if val.bool_val != 0 { 1 } else { 0 };
                    if st.props.enable_sel == 0 && st.caret_row >= 0 && st.caret_col >= 0 {
                        if let Some(prov) = st.provider() {
                            let pr = prov.lock().unwrap_or_else(|e| e.into_inner());
                            let (r0, c0, r1, c1) = pr.get_merge_bounds(st.caret_row, st.caret_col);
                            st.caret_row = r0;
                            st.caret_col = c0;
                            st.sel_rows = r1 - r0 + 1;
                            st.sel_cols = c1 - c0 + 1;
                            st.sel_anchor_r = r0;
                            st.sel_anchor_c = c0;
                            st.sel_end_r = r1;
                            st.sel_end_c = c1;
                        } else {
                            st.sel_rows = 1;
                            st.sel_cols = 1;
                        }
                        st.sel_mode = 0;
                    }
                }
                5 => st.props.show_ruler = if val.bool_val != 0 { 1 } else { 0 },
                6 => st.props.show_hide = if val.bool_val != 0 { 1 } else { 0 },
                7 => st.props.disable_resize_row = if val.bool_val != 0 { 1 } else { 0 },
                8 => st.props.disable_resize_col = if val.bool_val != 0 { 1 } else { 0 },
                9 => st.props.auto_extend = if val.bool_val != 0 { 1 } else { 0 },
                _ => return None,
            }
            st.update_scrollbars();
            st.repaint();
            None
        })
        .flatten();
    if let Some((reg_id, name)) = rebind {
        data_src::reg_update_binding(reg_id, &name);
        let _ = ui_host::with_unit_state::<GridState, ()>(h_unit, KIND_GRID, |st| {
            st.update_scrollbars();
            st.repaint();
        });
    }
    0
}

#[cfg(windows)]
unsafe extern "system" fn get_all_property_data_grid(h_unit: HUnit) -> Handle {
    ui_host::with_unit_state::<GridState, Handle>(h_unit, KIND_GRID, |st| {
        let mut wr = PropWriter::new();
        st.props.save(&mut wr);
        wr.to_hglobal(None)
    })
    .unwrap_or(ptr::null_mut())
}

#[cfg(windows)]
unsafe extern "system" fn lang_cnv_grid(
    all_data: *mut Byte,
    all_data_size: *mut i32,
    fn_cnv: Option<PfnCnv>,
    param: isize,
) -> Handle {
    if all_data_size.is_null() || fn_cnv.is_none() {
        return ptr::null_mut();
    }
    let mut p = GridProps::default();
    if !p.load(all_data, *all_data_size) {
        return ptr::null_mut();
    }
    apply_lang_cnv_string(&mut p.data_source_name, fn_cnv, param);
    let mut wr = PropWriter::new();
    p.save(&mut wr);
    wr.to_hglobal(Some(&mut *all_data_size))
}

#[cfg(windows)]
unsafe extern "system" fn is_need_this_key_grid(_h_unit: HUnit, key: Word) -> Bool {
    let vk = key as u32;
    if matches!(
        vk,
        ds_w32::VK_LEFT
            | ds_w32::VK_RIGHT
            | ds_w32::VK_UP
            | ds_w32::VK_DOWN
            | ds_w32::VK_TAB
            | ds_w32::VK_RETURN
            | ds_w32::VK_ESCAPE
            | VK_HOME
            | VK_END
            | VK_PRIOR
            | VK_NEXT
    ) {
        1
    } else {
        0
    }
}

// 3. 14 Member Command Implementations (called by commands/class_grid_*.rs)

pub(crate) fn gd_set_caret(unit: edk::UnitRef, row1: i32, col1: i32) {
    #[cfg(windows)]
    unsafe {
        let _ = ui_host::with_unit_state_by_id::<GridState, ()>(
            unit.form_id,
            unit.unit_id,
            KIND_GRID,
            |g| g.set_caret(row1 - 1, col1 - 1, false),
        );
    }
    #[cfg(not(windows))]
    let _ = (unit, row1, col1);
}

pub(crate) fn gd_select(
    unit: edk::UnitRef,
    row1: i32,
    col1: i32,
    rows: Option<i32>,
    cols: Option<i32>,
) {
    #[cfg(windows)]
    unsafe {
        let _ = ui_host::with_unit_state_by_id::<GridState, ()>(
            unit.form_id,
            unit.unit_id,
            KIND_GRID,
            |g| g.set_selection(row1 - 1, col1 - 1, rows.unwrap_or(1), cols.unwrap_or(1), false),
        );
    }
    #[cfg(not(windows))]
    let _ = (unit, row1, col1, rows, cols);
}

pub(crate) fn gd_select_all(unit: edk::UnitRef) {
    #[cfg(windows)]
    unsafe {
        let _ = ui_host::with_unit_state_by_id::<GridState, ()>(
            unit.form_id,
            unit.unit_id,
            KIND_GRID,
            |g| g.select_all(false),
        );
    }
    #[cfg(not(windows))]
    let _ = unit;
}

pub(crate) fn gd_caret_row(unit: edk::UnitRef) -> i32 {
    #[cfg(windows)]
    unsafe {
        ui_host::with_unit_state_by_id::<GridState, i32>(
            unit.form_id,
            unit.unit_id,
            KIND_GRID,
            |g| if g.caret_row >= 0 { g.caret_row + 1 } else { 0 },
        )
        .unwrap_or(0)
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
        0
    }
}

pub(crate) fn gd_caret_col(unit: edk::UnitRef) -> i32 {
    #[cfg(windows)]
    unsafe {
        ui_host::with_unit_state_by_id::<GridState, i32>(
            unit.form_id,
            unit.unit_id,
            KIND_GRID,
            |g| if g.caret_col >= 0 { g.caret_col + 1 } else { 0 },
        )
        .unwrap_or(0)
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
        0
    }
}

pub(crate) fn gd_select_rows(unit: edk::UnitRef) -> i32 {
    #[cfg(windows)]
    unsafe {
        ui_host::with_unit_state_by_id::<GridState, i32>(
            unit.form_id,
            unit.unit_id,
            KIND_GRID,
            |g| g.sel_rows,
        )
        .unwrap_or(0)
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
        0
    }
}

pub(crate) fn gd_select_cols(unit: edk::UnitRef) -> i32 {
    #[cfg(windows)]
    unsafe {
        ui_host::with_unit_state_by_id::<GridState, i32>(
            unit.form_id,
            unit.unit_id,
            KIND_GRID,
            |g| g.sel_cols,
        )
        .unwrap_or(0)
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
        0
    }
}

pub(crate) fn gd_in_win(unit: edk::UnitRef) {
    #[cfg(windows)]
    unsafe {
        let _ = ui_host::with_unit_state_by_id::<GridState, ()>(
            unit.form_id,
            unit.unit_id,
            KIND_GRID,
            |g| g.fit_in_window(),
        );
    }
    #[cfg(not(windows))]
    let _ = unit;
}

pub(crate) fn gd_copy_all(unit: edk::UnitRef) {
    #[cfg(windows)]
    unsafe {
        let _ = ui_host::with_unit_state_by_id::<GridState, ()>(
            unit.form_id,
            unit.unit_id,
            KIND_GRID,
            |g| {
                if let Some(prov) = g.provider() {
                    let (r, c) = {
                        let p = prov.lock().unwrap_or_else(|e| e.into_inner());
                        (p.get_row_count(), p.get_col_count())
                    };
                    g.copy_range(0, 0, r, c);
                }
            },
        );
    }
    #[cfg(not(windows))]
    let _ = unit;
}

pub(crate) fn gd_copy(
    unit: edk::UnitRef,
    row1: i32,
    col1: i32,
    rows: Option<i32>,
    cols: Option<i32>,
) {
    #[cfg(windows)]
    unsafe {
        let _ = ui_host::with_unit_state_by_id::<GridState, ()>(
            unit.form_id,
            unit.unit_id,
            KIND_GRID,
            |g| {
                g.copy_range(row1 - 1, col1 - 1, rows.unwrap_or(1), cols.unwrap_or(1));
            },
        );
    }
    #[cfg(not(windows))]
    let _ = (unit, row1, col1, rows, cols);
}

pub(crate) fn gd_paste_to_caret(unit: edk::UnitRef) {
    #[cfg(windows)]
    unsafe {
        let _ = ui_host::with_unit_state_by_id::<GridState, ()>(
            unit.form_id,
            unit.unit_id,
            KIND_GRID,
            |g| {
                if g.caret_row >= 0 && g.caret_col >= 0 {
                    g.paste_at(g.caret_row, g.caret_col);
                }
            },
        );
    }
    #[cfg(not(windows))]
    let _ = unit;
}

pub(crate) fn gd_paste(unit: edk::UnitRef, row1: i32, col1: i32) {
    #[cfg(windows)]
    unsafe {
        let _ = ui_host::with_unit_state_by_id::<GridState, ()>(
            unit.form_id,
            unit.unit_id,
            KIND_GRID,
            |g| {
                g.paste_at(row1 - 1, col1 - 1);
            },
        );
    }
    #[cfg(not(windows))]
    let _ = (unit, row1, col1);
}

pub(crate) fn gd_print(
    unit: edk::UnitRef,
    show_progress: Option<bool>,
    title: Option<&str>,
) -> String {
    #[cfg(windows)]
    unsafe {
        ui_host::with_unit_state_by_id::<GridState, String>(
            unit.form_id,
            unit.unit_id,
            KIND_GRID,
            |g| g.print_grid(show_progress.unwrap_or(true), title.unwrap_or("报表")),
        )
        .unwrap_or_else(|| "无效的表格组件".to_owned())
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, show_progress, title);
        "不支持打印".to_owned()
    }
}

pub(crate) fn gd_print_preview(unit: edk::UnitRef) {
    #[cfg(windows)]
    unsafe {
        let _ = ui_host::with_unit_state_by_id::<GridState, ()>(
            unit.form_id,
            unit.unit_id,
            KIND_GRID,
            |g| g.show_print_preview(),
        );
    }
    #[cfg(not(windows))]
    let _ = unit;
}

// 4. Unit Interface Export & TYPE_INFO

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = Grid,
    |id| {
        #[cfg(windows)]
        {
            match id {
                InterfaceId::CREATE_UNIT => {
                    Some(transmute::<PfnCreateUnit, PfnInterface>(create_grid))
                }
                InterfaceId::NOTIFY_PROPERTY_CHANGED => {
                    Some(transmute::<PfnNotifyPropertyChanged, PfnInterface>(
                        notify_property_changed_grid,
                    ))
                }
                InterfaceId::GET_ALL_PROPERTY_DATA => {
                    Some(transmute::<PfnGetAllPropertyData, PfnInterface>(
                        get_all_property_data_grid,
                    ))
                }
                InterfaceId::GET_PROPERTY_DATA => {
                    Some(transmute::<PfnGetPropertyData, PfnInterface>(
                        get_property_data_grid,
                    ))
                }
                InterfaceId::IS_NEED_THIS_KEY => {
                    Some(transmute::<PfnIsNeedThisKey, PfnInterface>(
                        is_need_this_key_grid,
                    ))
                }
                InterfaceId::LANG_CNV => {
                    Some(transmute::<PfnLangCnv, PfnInterface>(lang_cnv_grid))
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

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(40);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("表格"),
    eg_name: edk::cstr!("Grid"),
    explain: core::ptr::null(),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 1022,
    event_count: 6,
    event_begin: EVENTS.as_ptr(),
    property_count: 18,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};

#[cfg(all(test, windows))]
mod tests {
    use super::*;
    use crate::types::data_src::test_support::TestHostGuard;
    use std::ffi::CString;

    #[test]
    fn grid_live_win32_datasrc_binding_methods_and_paint() {
        let host = TestHostGuard::new();

        unsafe {
            let fid = 0x7201u32;
            let np_uid = 0x002A_0010u32;
            let ds_uid = 0x0029_0010u32;
            let gd_uid = 0x0028_0010u32;

            // 1. Live NProvider ("NP_GRID_T")
            let np_create: PfnCreateUnit = transmute(
                crate::types::n_provider::get_interface(InterfaceId::CREATE_UNIT).unwrap(),
            );
            let h_np = np_create(
                ptr::null_mut(),
                0,
                0,
                host.host_hwnd,
                2001,
                ptr::null_mut(),
                0,
                0,
                24,
                24,
                fid,
                np_uid,
                ptr::null_mut(),
                0,
            );
            assert_ne!(h_np, 0);
            let np_hwnd = ui_host::get_hwnd_of_cwnd_object(h_np);
            let np_name = CString::new("NP_GRID_T").unwrap();
            w32::SendMessageW(np_hwnd, WM_EL_SET_UNIT_NAME, np_name.as_ptr() as usize, 0);

            // 2. Live DataSrc ("DS_GRID_T") bound to "NP_GRID_T"
            let ds_create: PfnCreateUnit = transmute(
                crate::types::data_src::get_interface(InterfaceId::CREATE_UNIT).unwrap(),
            );
            let ds_set: PfnNotifyPropertyChanged = transmute(
                crate::types::data_src::get_interface(InterfaceId::NOTIFY_PROPERTY_CHANGED).unwrap(),
            );
            let h_ds = ds_create(
                ptr::null_mut(),
                0,
                w32::WS_VISIBLE,
                host.host_hwnd,
                2002,
                ptr::null_mut(),
                0,
                0,
                260,
                28,
                fid,
                ds_uid,
                ptr::null_mut(),
                0,
            );
            assert_ne!(h_ds, 0);
            let ds_hwnd = ui_host::get_hwnd_of_cwnd_object(h_ds);
            let ds_name = CString::new("DS_GRID_T").unwrap();
            w32::SendMessageW(ds_hwnd, WM_EL_SET_UNIT_NAME, ds_name.as_ptr() as usize, 0);
            let mut pv_np = UnitPropertyValue::zeroed();
            pv_np.text = np_name.as_ptr() as *mut c_char;
            ds_set(h_ds, 0, &mut pv_np, ptr::null_mut());

            let ds_ref = UnitRef {
                form_id: fid,
                unit_id: ds_uid,
            };
            assert!(data_src::ds_init_size(ds_ref, Some(5), Some(4)));
            data_src::ds_set_fixed_row_count(ds_ref, Some(1));
            data_src::ds_set_fixed_col_count(ds_ref, Some(1));
            data_src::ds_set_text(ds_ref, 2, 2, "单元格A");
            data_src::ds_set_text(ds_ref, 2, 3, "单元格B");

            // 3. Live Grid bound to "DS_GRID_T"
            let mut gprops = GridProps::default();
            gprops.data_source_name = "DS_GRID_T".to_owned();
            gprops.scale = 100;
            gprops.show_ruler = 1;
            let mut wr = PropWriter::new();
            gprops.save(&mut wr);
            let mut gblob = wr.into_bytes();

            let h_gd = create_grid(
                gblob.as_mut_ptr(),
                gblob.len() as i32,
                w32::WS_VISIBLE,
                host.host_hwnd,
                2003,
                ptr::null_mut(),
                0,
                40,
                420,
                260,
                fid,
                gd_uid,
                ptr::null_mut(),
                0,
            );
            assert_ne!(h_gd, 0);
            let gd_hwnd = ui_host::get_hwnd_of_cwnd_object(h_gd);
            assert!(!gd_hwnd.is_null() && w32::IsWindow(gd_hwnd) != 0);

            let gd_ref = UnitRef {
                form_id: fid,
                unit_id: gd_uid,
            };
            // Caret + selection + InWin
            gd_set_caret(gd_ref, 2, 2);
            assert_eq!(gd_caret_row(gd_ref), 2);
            assert_eq!(gd_caret_col(gd_ref), 2);
            gd_select(gd_ref, 2, 2, Some(2), Some(2));
            assert_eq!(gd_select_rows(gd_ref), 2);
            assert_eq!(gd_select_cols(gd_ref), 2);
            gd_select_all(gd_ref);
            assert!(gd_select_rows(gd_ref) >= 4);
            gd_in_win(gd_ref);

            // Clipboard copy & paste into (4, 2)
            gd_copy(gd_ref, 2, 2, Some(1), Some(2));
            gd_paste(gd_ref, 4, 2);
            assert_eq!(data_src::ds_get_text(ds_ref, 4, 2), "单元格A");
            assert_eq!(data_src::ds_get_text(ds_ref, 4, 3), "单元格B");

            // IsNeedThisKey
            assert_eq!(is_need_this_key_grid(h_gd, ds_w32::VK_LEFT as u16), 1);
            assert_eq!(is_need_this_key_grid(h_gd, ds_w32::VK_RETURN as u16), 1);
            assert_eq!(is_need_this_key_grid(h_gd, ds_w32::VK_TAB as u16), 1);

            // Offscreen WM_PRINTCLIENT exercises full GDI cell + ruler + selection paint pipeline
            let hdc_scr = w32::GetDC(ptr::null_mut());
            let hdc_mem = w32::CreateCompatibleDC(hdc_scr);
            let hbmp = ds_w32::CreateCompatibleBitmap(hdc_scr, 420, 260);
            let old = w32::SelectObject(hdc_mem, hbmp);
            w32::SendMessageW(gd_hwnd, ds_w32::WM_PRINTCLIENT, hdc_mem as usize, 0);
            w32::SelectObject(hdc_mem, old);
            w32::DeleteObject(hbmp);
            w32::DeleteDC(hdc_mem);
            w32::ReleaseDC(ptr::null_mut(), hdc_scr);

            // GetAllPropertyData
            let hg = get_all_property_data_grid(h_gd);
            assert!(!hg.is_null());
            w32::GlobalFree(hg);

            w32::DestroyWindow(gd_hwnd);
            w32::DestroyWindow(ds_hwnd);
            w32::DestroyWindow(np_hwnd);
        }
    }
}
