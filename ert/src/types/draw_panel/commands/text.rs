//! DrawPanel text output, write-cursor positioning, and text extent measurement commands.

use super::super::*;
#[cfg(windows)]
use super::{find_draw_panel_ptr_from_args, with_draw_panel};

pub(crate) fn dp_set_write_pos(unit: UnitRef, x: Option<i32>, y: Option<i32>) {
    #[cfg(windows)]
    unsafe {
        let _ = with_draw_panel(unit, |st| {
            if st.hwnd.is_null() || w32::IsWindow(st.hwnd) == 0 {
                return;
            }
            let mut pt = w32::POINT {
                x: x.unwrap_or(0),
                y: y.unwrap_or(0),
            };
            let dc = w32::GetDC(st.hwnd);
            if !dc.is_null() {
                let saved = w32::SaveDC(dc);
                set_draw_unit(dc, st.props.unit);
                gdi::LPtoDP(dc, &mut pt, 1);
                if saved != 0 {
                    w32::RestoreDC(dc, saved);
                }
                w32::ReleaseDC(st.hwnd, dc);
            }
            if x.is_some() {
                st.write_x = pt.x;
            }
            if y.is_some() {
                st.write_y = pt.y;
            }
        });
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, x, y);
    }
}

/// Shared handler for `[296] print`, `[297] sprint`, `[298] write`, `[299] say`.
/// `mode`: 0=print, 1=sprint, 2=write, 3=say.
pub(crate) fn dp_text_output_raw(args: &[MDataInf], mode: u8) {
    #[cfg(windows)]
    unsafe {
        let st_ptr = find_draw_panel_ptr_from_args(args, 0);
        if st_ptr.is_null() {
            return;
        }
        let st = &mut *st_ptr;
        let advance_line = mode == 0 || mode == 1;
        let is_sprint = mode == 1;
        let is_say = mode == 3;
        let first_idx = if is_say { 3usize } else { 1usize };

        let say_x = if is_say {
            crate::runtime::value::arg_at(args, 1).and_then(|s| {
                if s.dt_data_type != SDT_NULL && s.value.int_val != i32::MAX {
                    Some(s.value.int_val)
                } else {
                    None
                }
            })
        } else {
            None
        };
        let say_y = if is_say {
            crate::runtime::value::arg_at(args, 2).and_then(|s| {
                if s.dt_data_type != SDT_NULL && s.value.int_val != i32::MAX {
                    Some(s.value.int_val)
                } else {
                    None
                }
            })
        } else {
            None
        };

        let mut items: Vec<String> = Vec::new();
        if args.len() <= first_idx && advance_line {
            items.push(String::new());
        } else {
            for a in args.iter().skip(first_idx) {
                if let Some(text) = format_printable_arg(a) {
                    items.push(text);
                }
            }
        }

        st.run_draw_op(true, |s, hdc, update_write_pos| {
            const LINE_EXTRA_PX: i32 = 2;
            let mut client_px = w32::RECT::default();
            w32::GetClientRect(s.hwnd, &mut client_px);

            let mut pt = w32::POINT {
                x: s.write_x,
                y: s.write_y,
            };
            gdi::DPtoLP(hdc, &mut pt, 1);
            if is_say {
                if let Some(xv) = say_x {
                    pt.x = xv;
                }
                if let Some(yv) = say_y {
                    pt.y = yv;
                }
                gdi::LPtoDP(hdc, &mut pt, 1);
                gdi::DPtoLP(hdc, &mut pt, 1);
            }

            let mut area_pts = [
                w32::POINT {
                    x: client_px.left,
                    y: client_px.top,
                },
                w32::POINT {
                    x: client_px.right,
                    y: client_px.bottom,
                },
            ];
            gdi::DPtoLP(hdc, area_pts.as_mut_ptr(), 2);
            let draw_area = w32::RECT {
                left: area_pts[0].x,
                top: area_pts[0].y,
                right: area_pts[1].x,
                bottom: area_pts[1].y,
            };

            let mut extra_pts = [
                w32::POINT { x: 0, y: 0 },
                w32::POINT {
                    x: 0,
                    y: LINE_EXTRA_PX,
                },
            ];
            gdi::DPtoLP(hdc, extra_pts.as_mut_ptr(), 2);
            let extra_ly = extra_pts[1].y - extra_pts[0].y;

            let mut tm = gdi::TEXTMETRICW::default();
            if gdi::GetTextMetricsW(hdc, &mut tm) == 0 {
                return;
            }

            for text in &items {
                let bytes = text.as_bytes();
                let mut pos = 0usize;
                let mut first_iter = true;
                while pos < bytes.len() || (first_iter && advance_line) {
                    first_iter = false;
                    let mut nl = pos;
                    while nl < bytes.len() && bytes[nl] != b'\r' && bytes[nl] != b'\n' {
                        nl += 1;
                    }
                    let seg = &text[pos..nl];
                    let wseg: Vec<u16> = seg.encode_utf16().collect();
                    let mut ext = w32::SIZE {
                        cx: 0,
                        cy: tm.tmHeight,
                    };
                    if !wseg.is_empty() {
                        gdi::GetTextExtentPoint32W(hdc, wseg.as_ptr(), wseg.len() as i32, &mut ext);
                    }
                    if is_sprint && pt.y + ext.cy > draw_area.bottom {
                        let dy = pt.y + ext.cy - draw_area.bottom + extra_ly;
                        let mut exposed = w32::RECT::default();
                        if gdi::ScrollDC(
                            hdc,
                            0,
                            -dy,
                            &draw_area,
                            &draw_area,
                            ptr::null_mut(),
                            &mut exposed,
                        ) != 0
                        {
                            let mut exp_pts = [
                                w32::POINT {
                                    x: exposed.left,
                                    y: exposed.top,
                                },
                                w32::POINT {
                                    x: exposed.right,
                                    y: exposed.bottom,
                                },
                            ];
                            gdi::LPtoDP(hdc, exp_pts.as_mut_ptr(), 2);
                            s.clear_panel_pixels(
                                hdc,
                                w32::RECT {
                                    left: exp_pts[0].x,
                                    top: exp_pts[0].y,
                                    right: exp_pts[1].x,
                                    bottom: exp_pts[1].y,
                                },
                            );
                        }
                        pt.y -= dy;
                    }
                    if !wseg.is_empty() {
                        gdi::TextOutW(hdc, pt.x, pt.y, wseg.as_ptr(), wseg.len() as i32);
                    }
                    if nl < bytes.len() || advance_line {
                        pt.x = 0;
                        pt.y += ext.cy;
                        gdi::LPtoDP(hdc, &mut pt, 1);
                        pt.y += LINE_EXTRA_PX;
                        gdi::DPtoLP(hdc, &mut pt, 1);
                    } else {
                        pt.x += ext.cx;
                    }
                    if nl >= bytes.len() {
                        break;
                    }
                    pos = nl + 1;
                    if bytes[nl] == b'\r' && pos < bytes.len() && bytes[pos] == b'\n' {
                        pos += 1;
                    }
                }
            }

            if !is_say && update_write_pos {
                gdi::LPtoDP(hdc, &mut pt, 1);
                s.write_x = pt.x;
                s.write_y = pt.y;
            }
        });
    }
    #[cfg(not(windows))]
    {
        let _ = (args, mode);
    }
}

pub(crate) fn dp_measure_text_raw(ret: *mut MDataInf, args: &[MDataInf], want_width: bool) {
    crate::runtime::value::write_int(ret, 0);
    #[cfg(windows)]
    unsafe {
        if args.len() < 2 {
            return;
        }
        let st_ptr = find_draw_panel_ptr_from_args(args, 0);
        if st_ptr.is_null() {
            return;
        }
        let st = &*st_ptr;
        if st.hwnd.is_null() || w32::IsWindow(st.hwnd) == 0 {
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
        let surface = BorrowedOrWindowDC::new(st.hwnd, st.active_draw_dc);
        if surface.get().is_null() {
            return;
        }
        st.prepare_dc(surface.get(), true);
        let mut sz = w32::SIZE::default();
        if gdi::GetTextExtentPoint32W(surface.get(), wtext.as_ptr(), wtext.len() as i32, &mut sz)
            != 0
        {
            crate::runtime::value::write_int(ret, if want_width { sz.cx } else { sz.cy });
        }
    }
    #[cfg(not(windows))]
    {
        let _ = (args, want_width);
    }
}
