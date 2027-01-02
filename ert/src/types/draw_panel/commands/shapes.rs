//! DrawPanel GDI pixel, clear, primitive shape, and gradient commands.

use super::super::*;
#[cfg(windows)]
use super::with_draw_panel;

pub(crate) fn dp_get_hdc(unit: UnitRef) -> edk::IntPtr {
    #[cfg(windows)]
    unsafe {
        edk::IntPtr(
            with_draw_panel(unit, |st| st.active_draw_dc as isize).unwrap_or(0),
        )
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
        edk::IntPtr(0)
    }
}

pub(crate) fn dp_clear(
    unit: UnitRef,
    left: Option<i32>,
    top: Option<i32>,
    width: Option<i32>,
    height: Option<i32>,
) {
    #[cfg(windows)]
    unsafe {
        let _ = with_draw_panel(unit, |st| {
            st.run_draw_op(false, |s, hdc, update_write_pos| {
                let mut client_px = w32::RECT::default();
                w32::GetClientRect(s.hwnd, &mut client_px);
                let mut rc_px = client_px;
                if left.is_some() || top.is_some() || width.is_some() || height.is_some() {
                    let l_val = left.unwrap_or(0);
                    let t_val = top.unwrap_or(0);
                    let mut origin = w32::POINT { x: l_val, y: t_val };
                    gdi::LPtoDP(hdc, &mut origin, 1);
                    if left.is_some() {
                        rc_px.left = origin.x;
                    }
                    if top.is_some() {
                        rc_px.top = origin.y;
                    }
                    if let Some(w_val) = width {
                        let mut ext = w32::POINT {
                            x: l_val + w_val,
                            y: 0,
                        };
                        gdi::LPtoDP(hdc, &mut ext, 1);
                        rc_px.right = ext.x;
                    }
                    if let Some(h_val) = height {
                        let mut ext = w32::POINT {
                            x: 0,
                            y: t_val + h_val,
                        };
                        gdi::LPtoDP(hdc, &mut ext, 1);
                        rc_px.bottom = ext.y;
                    }
                    rc_px = normalize_rect(rc_px.left, rc_px.top, rc_px.right, rc_px.bottom);
                }
                gdi::SetMapMode(hdc, gdi::MM_TEXT);
                s.clear_panel_pixels(hdc, rc_px);
                if update_write_pos {
                    s.write_x = rc_px.left;
                    s.write_y = rc_px.top;
                }
            });
        });
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, left, top, width, height);
    }
}

pub(crate) fn dp_get_pixel(unit: UnitRef, x: i32, y: i32) -> i32 {
    #[cfg(windows)]
    unsafe {
        with_draw_panel(unit, |st| {
            if st.hwnd.is_null() || w32::IsWindow(st.hwnd) == 0 {
                return -1;
            }
            let pref = if !st.active_draw_dc.is_null() {
                st.active_draw_dc
            } else if st.backing_dc.is_valid() && st.backing_bmp.is_valid() {
                st.backing_dc.get()
            } else {
                ptr::null_mut()
            };
            let surface = BorrowedOrWindowDC::new(st.hwnd, pref);
            if surface.get().is_null() {
                return -1;
            }
            set_draw_unit(surface.get(), st.props.unit);
            let clr = gdi::GetPixel(surface.get(), x, y);
            if clr == CLR_INVALID { -1 } else { clr as i32 }
        })
        .unwrap_or(-1)
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, x, y);
        -1
    }
}

pub(crate) fn dp_set_pixel(unit: UnitRef, x: i32, y: i32, color: i32) {
    #[cfg(windows)]
    unsafe {
        let _ = with_draw_panel(unit, |st| {
            st.run_draw_op(false, |_, hdc, _| {
                w32::SetPixelV(hdc, x, y, (color as u32) & 0x00FF_FFFF);
            });
        });
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, x, y, color);
    }
}

pub(crate) fn dp_line_to(unit: UnitRef, x1: i32, y1: i32, x2: i32, y2: i32) {
    #[cfg(windows)]
    unsafe {
        let _ = with_draw_panel(unit, |st| {
            st.run_draw_op(false, |_, hdc, _| {
                w32::MoveToEx(hdc, x1, y1, ptr::null_mut());
                w32::LineTo(hdc, x2, y2);
            });
        });
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, x1, y1, x2, y2);
    }
}

pub(crate) fn dp_ellipse(unit: UnitRef, x1: i32, y1: i32, x2: i32, y2: i32) {
    #[cfg(windows)]
    unsafe {
        let rc = normalize_rect(x1, y1, x2, y2);
        let _ = with_draw_panel(unit, |st| {
            st.run_draw_op(false, |_, hdc, _| {
                gdi::Ellipse(hdc, rc.left, rc.top, rc.right, rc.bottom);
            });
        });
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, x1, y1, x2, y2);
    }
}

#[allow(clippy::too_many_arguments)]
pub(crate) fn dp_arc_to(
    unit: UnitRef,
    x1: i32,
    y1: i32,
    x2: i32,
    y2: i32,
    sx: i32,
    sy: i32,
    ex: i32,
    ey: i32,
) {
    #[cfg(windows)]
    unsafe {
        let rc = normalize_rect(x1, y1, x2, y2);
        let _ = with_draw_panel(unit, |st| {
            st.run_draw_op(false, |_, hdc, _| {
                gdi::Arc(hdc, rc.left, rc.top, rc.right, rc.bottom, sx, sy, ex, ey);
            });
        });
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, x1, y1, x2, y2, sx, sy, ex, ey);
    }
}

#[allow(clippy::too_many_arguments)]
pub(crate) fn dp_chord(
    unit: UnitRef,
    x1: i32,
    y1: i32,
    x2: i32,
    y2: i32,
    sx: i32,
    sy: i32,
    ex: i32,
    ey: i32,
) {
    #[cfg(windows)]
    unsafe {
        let rc = normalize_rect(x1, y1, x2, y2);
        let _ = with_draw_panel(unit, |st| {
            st.run_draw_op(false, |_, hdc, _| {
                gdi::Chord(hdc, rc.left, rc.top, rc.right, rc.bottom, sx, sy, ex, ey);
            });
        });
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, x1, y1, x2, y2, sx, sy, ex, ey);
    }
}

#[allow(clippy::too_many_arguments)]
pub(crate) fn dp_pie(
    unit: UnitRef,
    x1: i32,
    y1: i32,
    x2: i32,
    y2: i32,
    sx: i32,
    sy: i32,
    ex: i32,
    ey: i32,
) {
    #[cfg(windows)]
    unsafe {
        let rc = normalize_rect(x1, y1, x2, y2);
        let _ = with_draw_panel(unit, |st| {
            st.run_draw_op(false, |_, hdc, _| {
                gdi::Pie(hdc, rc.left, rc.top, rc.right, rc.bottom, sx, sy, ex, ey);
            });
        });
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, x1, y1, x2, y2, sx, sy, ex, ey);
    }
}

pub(crate) fn dp_draw_rect(unit: UnitRef, x1: i32, y1: i32, x2: i32, y2: i32) {
    #[cfg(windows)]
    unsafe {
        let rc = normalize_rect(x1, y1, x2, y2);
        let _ = with_draw_panel(unit, |st| {
            st.run_draw_op(false, |_, hdc, _| {
                gdi::Rectangle(hdc, rc.left, rc.top, rc.right, rc.bottom);
            });
        });
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, x1, y1, x2, y2);
    }
}

pub(crate) fn dp_fill_rect(unit: UnitRef, x1: i32, y1: i32, x2: i32, y2: i32) {
    #[cfg(windows)]
    unsafe {
        let mut rc = normalize_rect(x1, y1, x2, y2);
        if rc.bottom == rc.top {
            rc.bottom = rc.top + 1;
        }
        if rc.right == rc.left {
            rc.right = rc.left + 1;
        }
        let _ = with_draw_panel(unit, |st| {
            st.run_draw_op(false, |_, hdc, _| {
                let hbr = gdi::GetCurrentObject(hdc, gdi::OBJ_BRUSH);
                w32::FillRect(hdc, &rc, hbr);
            });
        });
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, x1, y1, x2, y2);
    }
}

pub(crate) fn dp_round_rect(
    unit: UnitRef,
    x1: i32,
    y1: i32,
    x2: i32,
    y2: i32,
    rw: i32,
    rh: Option<i32>,
) {
    #[cfg(windows)]
    unsafe {
        let rc = normalize_rect(x1, y1, x2, y2);
        let rh_val = rh.unwrap_or(rw);
        let _ = with_draw_panel(unit, |st| {
            st.run_draw_op(false, |_, hdc, _| {
                w32::RoundRect(hdc, rc.left, rc.top, rc.right, rc.bottom, rw, rh_val);
            });
        });
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, x1, y1, x2, y2, rw, rh);
    }
}

pub(crate) fn dp_invert_rect(unit: UnitRef, x1: i32, y1: i32, x2: i32, y2: i32) {
    #[cfg(windows)]
    unsafe {
        let rc = normalize_rect(x1, y1, x2, y2);
        let _ = with_draw_panel(unit, |st| {
            st.run_draw_op(false, |_, hdc, _| {
                gdi::InvertRect(hdc, &rc);
            });
        });
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, x1, y1, x2, y2);
    }
}

pub(crate) fn dp_polygon(unit: UnitRef, coords: &[i32], count_opt: Option<i32>) {
    #[cfg(windows)]
    unsafe {
        let mut n_pts = coords.len() / 2;
        if let Some(c) = count_opt {
            n_pts = if c <= 0 { 0 } else { n_pts.min(c as usize) };
        }
        if n_pts <= 1 {
            return;
        }
        let mut pts = Vec::with_capacity(n_pts);
        for i in 0..n_pts {
            pts.push(w32::POINT {
                x: coords[i * 2],
                y: coords[i * 2 + 1],
            });
        }
        let _ = with_draw_panel(unit, |st| {
            st.run_draw_op(false, |_, hdc, _| {
                gdi::Polygon(hdc, pts.as_ptr(), pts.len() as i32);
            });
        });
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, coords, count_opt);
    }
}

#[allow(clippy::too_many_arguments)]
pub(crate) fn dp_draw_jb_rect(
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
        let _ = with_draw_panel(unit, |st| {
            st.run_draw_op(false, |s, hdc, _| {
                let mut client_px = w32::RECT::default();
                w32::GetClientRect(s.hwnd, &mut client_px);
                let mut p0 = w32::POINT { x: left, y: top };
                let mut p1 = w32::POINT {
                    x: left + width,
                    y: top + height,
                };
                gdi::LPtoDP(hdc, &mut p0, 1);
                gdi::LPtoDP(hdc, &mut p1, 1);
                gdi::SetMapMode(hdc, gdi::MM_TEXT);
                let rc = normalize_rect(p0.x, p0.y, p1.x, p1.y);
                if w32::IsRectEmpty(&rc) == 0 {
                    let _ = fill_gradient_rect(
                        hdc,
                        rc,
                        Some(client_px),
                        mode,
                        &colors,
                        w32::SRCCOPY,
                    );
                }
            });
        });
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, left, top, width, height, dir, first_color, extra_colors);
    }
}
