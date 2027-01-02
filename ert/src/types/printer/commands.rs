//! Printer member methods: document control, GDI shapes, gradients, text, and pictures.

#[cfg(windows)]
use core::ptr;

use edk::abi::*;

#[cfg(windows)]
use crate::runtime::ui_common::w32;
#[cfg(windows)]
use crate::runtime::ui_host;
#[cfg(windows)]
use crate::runtime::value;
#[cfg(windows)]
use crate::types::draw_panel::draw_common::{
    draw_picture_handle, fill_gradient_rect, format_printable_arg, gdi, normalize_rect,
    query_picture_handle_size,
};

#[cfg(windows)]
use super::state::PrinterState;
#[cfg(windows)]
use super::unit::{find_printer_ptr_from_args, find_printer_ptr_from_unit};

#[cfg(windows)]
unsafe fn with_active_printer_draw<F>(unit: UnitRef, is_text: bool, f: F)
where
    F: FnOnce(&mut PrinterState, w32::HDC, i32, i32),
{
    let st_ptr = find_printer_ptr_from_unit(unit);
    if st_ptr.is_null() {
        return;
    }
    let _ = edk::host::notify(NotifySys::NRS_DO_EVENTS, 0, 0);
    let st = &mut *st_ptr;
    if !st.print_dc.is_valid() {
        return;
    }
    st.apply_map_mode();
    if !st.ensure_page_started() {
        return;
    }
    st.begin_draw(is_text);
    let hdc = st.print_dc.get();
    let ox = st.props.left_space;
    let oy = st.props.top_space;
    f(st, hdc, ox, oy);
    st.end_draw();
}

/// `[306]` 取设备句柄 (`GetHDC`)
pub(crate) fn prt_get_hdc(unit: UnitRef) -> edk::IntPtr {
    #[cfg(windows)]
    unsafe {
        let st_ptr = find_printer_ptr_from_unit(unit);
        if !st_ptr.is_null() && (*st_ptr).print_dc.is_valid() {
            return edk::IntPtr((*st_ptr).print_dc.get() as isize);
        }
    }
    #[cfg(not(windows))]
    let _ = unit;
    edk::IntPtr(0)
}

/// `[307]` 开始打印 (`StartDoc`)
pub(crate) fn prt_start_doc_raw(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::runtime::value::write_bool(ret, false);
    #[cfg(windows)]
    unsafe {
        let st_ptr = find_printer_ptr_from_args(args, 0);
        if st_ptr.is_null() {
            return;
        }
        let slot0 = value::copy_slot(&args[0]);
        let owner = ui_host::resolve_unit_hwnd(slot0.value.unit.form_id, 0, false);
        let ok = (*st_ptr).start_print(owner, args);
        crate::runtime::value::write_bool(ret, ok);
    }
    #[cfg(not(windows))]
    let _ = args;
}

/// `[308]` 结束打印 (`EndDoc`)
pub(crate) fn prt_end_doc(unit: UnitRef) {
    #[cfg(windows)]
    unsafe {
        let st_ptr = find_printer_ptr_from_unit(unit);
        if !st_ptr.is_null() {
            (*st_ptr).finish_doc(false);
        }
    }
    #[cfg(not(windows))]
    let _ = unit;
}

/// `[309]` 取消打印 (`AbortDoc`)
pub(crate) fn prt_abort_doc(unit: UnitRef) {
    #[cfg(windows)]
    unsafe {
        let st_ptr = find_printer_ptr_from_unit(unit);
        if !st_ptr.is_null() {
            (*st_ptr).finish_doc(true);
        }
    }
    #[cfg(not(windows))]
    let _ = unit;
}

/// `[310]` 换页 (`NewPage`)
pub(crate) fn prt_new_page(unit: UnitRef) -> bool {
    #[cfg(windows)]
    unsafe {
        let st_ptr = find_printer_ptr_from_unit(unit);
        if !st_ptr.is_null() {
            return (*st_ptr).new_page();
        }
    }
    #[cfg(not(windows))]
    let _ = unit;
    false
}

/// `[311]` 开始下一份 (`NewCopy`)
pub(crate) fn prt_new_copy(unit: UnitRef) -> bool {
    #[cfg(windows)]
    unsafe {
        let st_ptr = find_printer_ptr_from_unit(unit);
        if !st_ptr.is_null() {
            return (*st_ptr).new_copy();
        }
    }
    #[cfg(not(windows))]
    let _ = unit;
    false
}

/// `[312]` 画点 (`SetPixel`)
pub(crate) fn prt_set_pixel(unit: UnitRef, x: i32, y: i32, color: i32) {
    #[cfg(windows)]
    unsafe {
        with_active_printer_draw(unit, false, |_, hdc, ox, oy| {
            w32::SetPixelV(
                hdc,
                ox.saturating_add(x),
                oy.saturating_add(y),
                (color as u32) & 0x00FF_FFFF,
            );
        });
    }
    #[cfg(not(windows))]
    let _ = (unit, x, y, color);
}

/// `[313]` 画直线 (`LineTo`)
pub(crate) fn prt_line_to(unit: UnitRef, x1: i32, y1: i32, x2: i32, y2: i32) {
    #[cfg(windows)]
    unsafe {
        with_active_printer_draw(unit, false, |_, hdc, ox, oy| {
            w32::MoveToEx(
                hdc,
                ox.saturating_add(x1),
                oy.saturating_add(y1),
                ptr::null_mut(),
            );
            w32::LineTo(hdc, ox.saturating_add(x2), oy.saturating_add(y2));
        });
    }
    #[cfg(not(windows))]
    let _ = (unit, x1, y1, x2, y2);
}

/// `[314]` 画椭圆 (`ellipse`)
pub(crate) fn prt_ellipse(unit: UnitRef, x1: i32, y1: i32, x2: i32, y2: i32) {
    #[cfg(windows)]
    unsafe {
        with_active_printer_draw(unit, false, |_, hdc, ox, oy| {
            let rc = normalize_rect(
                ox.saturating_add(x1),
                oy.saturating_add(y1),
                ox.saturating_add(x2),
                oy.saturating_add(y2),
            );
            gdi::Ellipse(hdc, rc.left, rc.top, rc.right, rc.bottom);
        });
    }
    #[cfg(not(windows))]
    let _ = (unit, x1, y1, x2, y2);
}

/// `[315]` 画弧线 (`ArcTo`)
#[allow(clippy::too_many_arguments)]
pub(crate) fn prt_arc_to(
    unit: UnitRef,
    x1: i32,
    y1: i32,
    x2: i32,
    y2: i32,
    x3: i32,
    y3: i32,
    x4: i32,
    y4: i32,
) {
    #[cfg(windows)]
    unsafe {
        with_active_printer_draw(unit, false, |_, hdc, ox, oy| {
            let rc = normalize_rect(
                ox.saturating_add(x1),
                oy.saturating_add(y1),
                ox.saturating_add(x2),
                oy.saturating_add(y2),
            );
            gdi::Arc(
                hdc,
                rc.left,
                rc.top,
                rc.right,
                rc.bottom,
                ox.saturating_add(x3),
                oy.saturating_add(y3),
                ox.saturating_add(x4),
                oy.saturating_add(y4),
            );
        });
    }
    #[cfg(not(windows))]
    let _ = (unit, x1, y1, x2, y2, x3, y3, x4, y4);
}

/// `[316]` 画弦 (`chord`)
#[allow(clippy::too_many_arguments)]
pub(crate) fn prt_chord(
    unit: UnitRef,
    x1: i32,
    y1: i32,
    x2: i32,
    y2: i32,
    x3: i32,
    y3: i32,
    x4: i32,
    y4: i32,
) {
    #[cfg(windows)]
    unsafe {
        with_active_printer_draw(unit, false, |_, hdc, ox, oy| {
            let rc = normalize_rect(
                ox.saturating_add(x1),
                oy.saturating_add(y1),
                ox.saturating_add(x2),
                oy.saturating_add(y2),
            );
            gdi::Chord(
                hdc,
                rc.left,
                rc.top,
                rc.right,
                rc.bottom,
                ox.saturating_add(x3),
                oy.saturating_add(y3),
                ox.saturating_add(x4),
                oy.saturating_add(y4),
            );
        });
    }
    #[cfg(not(windows))]
    let _ = (unit, x1, y1, x2, y2, x3, y3, x4, y4);
}

/// `[317]` 画饼 (`pie`)
#[allow(clippy::too_many_arguments)]
pub(crate) fn prt_pie(
    unit: UnitRef,
    x1: i32,
    y1: i32,
    x2: i32,
    y2: i32,
    x3: i32,
    y3: i32,
    x4: i32,
    y4: i32,
) {
    #[cfg(windows)]
    unsafe {
        with_active_printer_draw(unit, false, |_, hdc, ox, oy| {
            let rc = normalize_rect(
                ox.saturating_add(x1),
                oy.saturating_add(y1),
                ox.saturating_add(x2),
                oy.saturating_add(y2),
            );
            gdi::Pie(
                hdc,
                rc.left,
                rc.top,
                rc.right,
                rc.bottom,
                ox.saturating_add(x3),
                oy.saturating_add(y3),
                ox.saturating_add(x4),
                oy.saturating_add(y4),
            );
        });
    }
    #[cfg(not(windows))]
    let _ = (unit, x1, y1, x2, y2, x3, y3, x4, y4);
}

/// `[318]` 画矩形 (`DrawRect`)
pub(crate) fn prt_draw_rect(unit: UnitRef, x1: i32, y1: i32, x2: i32, y2: i32) {
    #[cfg(windows)]
    unsafe {
        with_active_printer_draw(unit, false, |_, hdc, ox, oy| {
            let rc = normalize_rect(
                ox.saturating_add(x1),
                oy.saturating_add(y1),
                ox.saturating_add(x2),
                oy.saturating_add(y2),
            );
            gdi::Rectangle(hdc, rc.left, rc.top, rc.right, rc.bottom);
        });
    }
    #[cfg(not(windows))]
    let _ = (unit, x1, y1, x2, y2);
}

/// `[319]` 画渐变矩形 (`DrawJBRect`)
#[allow(clippy::too_many_arguments)]
pub(crate) fn prt_draw_jb_rect(
    unit: UnitRef,
    left: i32,
    top: i32,
    width: i32,
    height: i32,
    dir: Option<i32>,
    first_color: i32,
    extra_colors: &[i32],
) {
    #[cfg(windows)]
    unsafe {
        let mode = dir.unwrap_or(2).clamp(1, 8);
        let mut colors = Vec::with_capacity(1 + extra_colors.len());
        colors.push((first_color as u32) & 0x00FF_FFFF);
        for &c in extra_colors {
            colors.push((c as u32) & 0x00FF_FFFF);
        }
        if colors.len() < 2 {
            return;
        }
        with_active_printer_draw(unit, false, |_, hdc, ox, oy| {
            let mut p0 = w32::POINT {
                x: ox.saturating_add(left),
                y: oy.saturating_add(top),
            };
            let mut p1 = w32::POINT {
                x: ox.saturating_add(left).saturating_add(width),
                y: oy.saturating_add(top).saturating_add(height),
            };
            gdi::LPtoDP(hdc, &mut p0, 1);
            gdi::LPtoDP(hdc, &mut p1, 1);
            let saved = w32::SaveDC(hdc);
            gdi::SetMapMode(hdc, gdi::MM_TEXT);
            let rc = normalize_rect(p0.x, p0.y, p1.x, p1.y);
            if w32::IsRectEmpty(&rc) == 0 {
                fill_gradient_rect(hdc, rc, None, mode, &colors, w32::SRCCOPY);
            }
            if saved != 0 {
                w32::RestoreDC(hdc, saved);
            }
        });
    }
    #[cfg(not(windows))]
    let _ = (unit, left, top, width, height, dir, first_color, extra_colors);
}

/// `[320]` 填充矩形 (`FillRect`)
pub(crate) fn prt_fill_rect(unit: UnitRef, x1: i32, y1: i32, x2: i32, y2: i32) {
    #[cfg(windows)]
    unsafe {
        with_active_printer_draw(unit, false, |_, hdc, ox, oy| {
            let rc = normalize_rect(
                ox.saturating_add(x1),
                oy.saturating_add(y1),
                ox.saturating_add(x2),
                oy.saturating_add(y2),
            );
            let mut pts = [
                w32::POINT {
                    x: rc.left,
                    y: rc.top,
                },
                w32::POINT {
                    x: rc.right,
                    y: rc.bottom,
                },
            ];
            gdi::LPtoDP(hdc, pts.as_mut_ptr(), 2);
            if pts[1].x == pts[0].x {
                pts[1].x = pts[0].x.saturating_add(1);
            }
            if pts[1].y == pts[0].y {
                pts[1].y = pts[0].y.saturating_add(1);
            }
            gdi::DPtoLP(hdc, pts.as_mut_ptr(), 2);
            let frc = w32::RECT {
                left: pts[0].x,
                top: pts[0].y,
                right: pts[1].x,
                bottom: pts[1].y,
            };
            let hbr = gdi::GetCurrentObject(hdc, gdi::OBJ_BRUSH);
            w32::FillRect(hdc, &frc, hbr);
        });
    }
    #[cfg(not(windows))]
    let _ = (unit, x1, y1, x2, y2);
}

/// `[321]` 画圆角矩形 (`RoundRect`)
pub(crate) fn prt_round_rect(
    unit: UnitRef,
    x1: i32,
    y1: i32,
    x2: i32,
    y2: i32,
    rw: i32,
    rh_opt: Option<i32>,
) {
    #[cfg(windows)]
    unsafe {
        let rh = rh_opt.unwrap_or(rw);
        with_active_printer_draw(unit, false, |_, hdc, ox, oy| {
            let rc = normalize_rect(
                ox.saturating_add(x1),
                oy.saturating_add(y1),
                ox.saturating_add(x2),
                oy.saturating_add(y2),
            );
            w32::RoundRect(hdc, rc.left, rc.top, rc.right, rc.bottom, rw, rh);
        });
    }
    #[cfg(not(windows))]
    let _ = (unit, x1, y1, x2, y2, rw, rh_opt);
}

/// `[322]` 画多边形 (`polygon`)
pub(crate) fn prt_polygon(unit: UnitRef, coords: &[i32], count_opt: Option<i32>) {
    #[cfg(windows)]
    unsafe {
        let mut n_pts = coords.len() / 2;
        if let Some(c) = count_opt {
            if c <= 0 {
                n_pts = 0;
            } else {
                n_pts = n_pts.min(c as usize);
            }
        }
        if n_pts <= 1 {
            return;
        }
        with_active_printer_draw(unit, false, |_, hdc, ox, oy| {
            let mut pts = Vec::with_capacity(n_pts);
            for i in 0..n_pts {
                pts.push(w32::POINT {
                    x: coords[i * 2].saturating_add(ox),
                    y: coords[i * 2 + 1].saturating_add(oy),
                });
            }
            gdi::Polygon(hdc, pts.as_ptr(), n_pts as i32);
        });
    }
    #[cfg(not(windows))]
    let _ = (unit, coords, count_opt);
}

/// `[323]` 置写出位置 (`SetWritePos`)
pub(crate) fn prt_set_write_pos(unit: UnitRef, x_opt: Option<i32>, y_opt: Option<i32>) {
    #[cfg(windows)]
    unsafe {
        let st_ptr = find_printer_ptr_from_unit(unit);
        if st_ptr.is_null() {
            return;
        }
        let st = &mut *st_ptr;
        if !st.print_dc.is_valid() {
            return;
        }
        let mut pt = w32::POINT {
            x: x_opt.unwrap_or(0),
            y: y_opt.unwrap_or(0),
        };
        let hdc = st.print_dc.get();
        let saved = w32::SaveDC(hdc);
        st.apply_map_mode();
        gdi::LPtoDP(hdc, &mut pt, 1);
        if saved != 0 {
            w32::RestoreDC(hdc, saved);
        }
        if x_opt.is_some() {
            st.write_x = pt.x;
        }
        if y_opt.is_some() {
            st.write_y = pt.y;
        }
    }
    #[cfg(not(windows))]
    let _ = (unit, x_opt, y_opt);
}

/// `[324]` 写文本行 (`mode = 0`), `[325]` 写出 (`mode = 1`), `[326]` 定位写出 (`mode = 2`).
pub(crate) fn prt_text_output_raw(args: &[MDataInf], mode: u8) {
    #[cfg(windows)]
    unsafe {
        let st_ptr = find_printer_ptr_from_args(args, 0);
        if st_ptr.is_null() {
            return;
        }
        let _ = edk::host::notify(NotifySys::NRS_DO_EVENTS, 0, 0);
        let st = &mut *st_ptr;
        if !st.print_dc.is_valid() {
            return;
        }
        st.apply_map_mode();
        if !st.ensure_page_started() {
            return;
        }
        st.begin_draw(true);

        let is_print = mode == 0;
        let is_say = mode == 2;
        let ox = st.props.left_space;
        let oy = st.props.top_space;
        let max_h = st.printable_height_units();

        let mut pt = w32::POINT {
            x: st.write_x,
            y: st.write_y,
        };
        gdi::DPtoLP(st.print_dc.get(), &mut pt, 1);
        if is_say {
            if args.len() > 1 {
                let s1 = value::copy_slot(&args[1]);
                if s1.dt_data_type != SDT_NULL && s1.value.int_val != i32::MAX {
                    pt.x = s1.value.int_val;
                }
            }
            if args.len() > 2 {
                let s2 = value::copy_slot(&args[2]);
                if s2.dt_data_type != SDT_NULL && s2.value.int_val != i32::MAX {
                    pt.y = s2.value.int_val;
                }
            }
        }

        let mut sz_w = w32::SIZE::default();
        let w_ch = ['W' as u16];
        gdi::GetTextExtentPoint32W(st.print_dc.get(), w_ch.as_ptr(), 1, &mut sz_w);

        let first = if is_say { 3 } else { 1 };

        let emit_one = |st: &mut PrinterState, pt: &mut w32::POINT, text: &str| {
            let bytes = text.as_bytes();
            let mut pos = 0usize;
            let mut first_iter = true;
            while pos < bytes.len() || (first_iter && is_print) {
                first_iter = false;
                let mut nl = pos;
                while nl < bytes.len() && bytes[nl] != b'\r' && bytes[nl] != b'\n' {
                    nl += 1;
                }
                let seg = &text[pos..nl];
                let wseg: Vec<u16> = seg.encode_utf16().collect();
                let mut ext = w32::SIZE { cx: 0, cy: sz_w.cy };
                if !wseg.is_empty() {
                    gdi::GetTextExtentPoint32W(
                        st.print_dc.get(),
                        wseg.as_ptr(),
                        wseg.len() as i32,
                        &mut ext,
                    );
                }
                if is_print && max_h > 0 && pt.y.saturating_add(ext.cy) > max_h {
                    st.end_draw();
                    if !st.new_page() || !st.ensure_page_started() {
                        return;
                    }
                    st.begin_draw(true);
                    pt.x = 0;
                    pt.y = 0;
                }
                if !wseg.is_empty() {
                    gdi::TextOutW(
                        st.print_dc.get(),
                        ox.saturating_add(pt.x),
                        oy.saturating_add(pt.y),
                        wseg.as_ptr(),
                        wseg.len() as i32,
                    );
                }
                if nl < bytes.len() || is_print {
                    pt.x = 0;
                    pt.y = pt.y.saturating_add(ext.cy);
                    gdi::LPtoDP(st.print_dc.get(), pt, 1);
                    pt.y = pt.y.saturating_add(2);
                    gdi::DPtoLP(st.print_dc.get(), pt, 1);
                } else {
                    pt.x = pt.x.saturating_add(ext.cx);
                }
                if nl >= bytes.len() {
                    break;
                }
                pos = nl + 1;
                if bytes[nl] == b'\r' && pos < bytes.len() && bytes[pos] == b'\n' {
                    pos += 1;
                }
            }
        };

        if args.len() <= first && is_print {
            emit_one(st, &mut pt, "");
        } else {
            for arg in args.iter().skip(first) {
                if let Some(formatted) = format_printable_arg(arg) {
                    emit_one(st, &mut pt, &formatted);
                    if !st.print_dc.is_valid() {
                        break;
                    }
                }
            }
        }

        if !is_say && st.print_dc.is_valid() {
            gdi::LPtoDP(st.print_dc.get(), &mut pt, 1);
            st.write_x = pt.x;
            st.write_y = pt.y;
        }
        st.end_draw();
    }
    #[cfg(not(windows))]
    let _ = (args, mode);
}

/// `[327]` 取宽度 (`GetWidth`) & `[328]` 取高度 (`GetHeight`)
pub(crate) fn prt_measure_text_raw(ret: *mut MDataInf, args: &[MDataInf], want_width: bool) {
    crate::runtime::value::write_int(ret, 0);
    #[cfg(windows)]
    unsafe {
        let st_ptr = find_printer_ptr_from_args(args, 0);
        if st_ptr.is_null() || args.len() < 2 {
            return;
        }
        let st = &*st_ptr;
        if !st.print_dc.is_valid() {
            return;
        }
        let Some(text) = format_printable_arg(&args[1]) else {
            return;
        };
        if text.is_empty() {
            return;
        }
        let wtext: Vec<u16> = text.encode_utf16().collect();
        if wtext.is_empty() {
            return;
        }
        let hdc = st.print_dc.get();
        let saved = w32::SaveDC(hdc);
        st.apply_map_mode();
        st.begin_draw(true);
        let mut sz = w32::SIZE::default();
        if gdi::GetTextExtentPoint32W(hdc, wtext.as_ptr(), wtext.len() as i32, &mut sz) != 0 {
            crate::runtime::value::write_int(ret, if want_width { sz.cx } else { sz.cy });
        }
        st.end_draw();
        if saved != 0 {
            w32::RestoreDC(hdc, saved);
        }
    }
    #[cfg(not(windows))]
    let _ = (args, want_width);
}

/// `[329]` 画图片 (`DrawPic`)
#[allow(clippy::too_many_arguments)]
pub(crate) fn prt_draw_pic(
    unit: UnitRef,
    pic_handle: edk::IntPtr,
    left: i32,
    top: i32,
    width: Option<i32>,
    height: Option<i32>,
    draw_mode: Option<i32>,
    allow_alpha: Option<bool>,
) {
    #[cfg(windows)]
    unsafe {
        let handle = pic_handle.0 as usize;
        if handle == 0 {
            return;
        }
        let mode = draw_mode.unwrap_or(1);
        let alpha = allow_alpha.unwrap_or(false);
        with_active_printer_draw(unit, false, |_, hdc, ox, oy| {
            let mut origin = w32::POINT {
                x: ox.saturating_add(left),
                y: oy.saturating_add(top),
            };
            let mut end_pt = w32::POINT {
                x: ox.saturating_add(left).saturating_add(width.unwrap_or(0)),
                y: oy.saturating_add(top).saturating_add(height.unwrap_or(0)),
            };
            gdi::LPtoDP(hdc, &mut origin, 1);
            gdi::LPtoDP(hdc, &mut end_pt, 1);
            let saved = w32::SaveDC(hdc);
            gdi::SetMapMode(hdc, gdi::MM_TEXT);
            let dst_w = if width.is_some() {
                end_pt.x.saturating_sub(origin.x)
            } else {
                -1
            };
            let dst_h = if height.is_some() {
                end_pt.y.saturating_sub(origin.y)
            } else {
                -1
            };
            draw_picture_handle(hdc, handle, origin.x, origin.y, dst_w, dst_h, mode, alpha);
            if saved != 0 {
                w32::RestoreDC(hdc, saved);
            }
        });
    }
    #[cfg(not(windows))]
    let _ = (
        unit,
        pic_handle,
        left,
        top,
        width,
        height,
        draw_mode,
        allow_alpha,
    );
}

/// `[330]` 取图片宽度 (`GetPicWidth`) & `[331]` 取图片高度 (`GetPicHeight`)
pub(crate) fn prt_measure_pic(unit: UnitRef, pic_handle: edk::IntPtr, want_width: bool) -> i32 {
    #[cfg(windows)]
    unsafe {
        let Some((w, h)) = query_picture_handle_size(pic_handle.0 as usize) else {
            return 0;
        };
        let mut pt = w32::POINT { x: w, y: h };
        let st_ptr = find_printer_ptr_from_unit(unit);
        if !st_ptr.is_null() && (*st_ptr).print_dc.is_valid() {
            let st = &*st_ptr;
            let hdc = st.print_dc.get();
            let saved = w32::SaveDC(hdc);
            st.apply_map_mode();
            gdi::DPtoLP(hdc, &mut pt, 1);
            if saved != 0 {
                w32::RestoreDC(hdc, saved);
            }
        }
        return if want_width { pt.x } else { pt.y };
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, pic_handle, want_width);
        0
    }
}
