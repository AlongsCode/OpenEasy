//! DrawPanel picture drawing/measurement, surface copy, BMP capture, and unit conversion.

use super::super::*;
#[cfg(windows)]
use super::{find_draw_panel_ptr_from_args, with_draw_panel};

pub(crate) fn dp_draw_pic(
    unit: UnitRef,
    pic_handle: edk::IntPtr,
    left: i32,
    top: i32,
    width: Option<i32>,
    height: Option<i32>,
    draw_mode: Option<i32>,
) {
    #[cfg(windows)]
    unsafe {
        let pic = pic_handle.0 as usize;
        if pic == 0 {
            return;
        }
        let mode = draw_mode.unwrap_or(1);
        let _ = with_draw_panel(unit, |st| {
            st.run_draw_op(false, |_, hdc, _| {
                let mut origin = w32::POINT { x: left, y: top };
                let mut end_pt = w32::POINT {
                    x: left + width.unwrap_or(0),
                    y: top + height.unwrap_or(0),
                };
                gdi::LPtoDP(hdc, &mut origin, 1);
                gdi::LPtoDP(hdc, &mut end_pt, 1);
                gdi::SetMapMode(hdc, gdi::MM_TEXT);
                let dw = if width.is_some() {
                    end_pt.x - origin.x
                } else {
                    -1
                };
                let dh = if height.is_some() {
                    end_pt.y - origin.y
                } else {
                    -1
                };
                let _ = draw_picture_handle(hdc, pic, origin.x, origin.y, dw, dh, mode, true);
            });
        });
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, pic_handle, left, top, width, height, draw_mode);
    }
}

pub(crate) fn dp_measure_pic(unit: UnitRef, pic_handle: edk::IntPtr, want_width: bool) -> i32 {
    #[cfg(windows)]
    unsafe {
        let Some((w, h)) = query_picture_handle_size(pic_handle.0 as usize) else {
            return 0;
        };
        with_draw_panel(unit, |st| {
            if st.hwnd.is_null() || w32::IsWindow(st.hwnd) == 0 {
                return 0;
            }
            let mut pt = w32::POINT { x: w, y: h };
            if st.props.unit != 0 {
                let dc = w32::GetDC(st.hwnd);
                if !dc.is_null() {
                    let saved = w32::SaveDC(dc);
                    set_draw_unit(dc, st.props.unit);
                    gdi::DPtoLP(dc, &mut pt, 1);
                    if saved != 0 {
                        w32::RestoreDC(dc, saved);
                    }
                    w32::ReleaseDC(st.hwnd, dc);
                }
            }
            if want_width { pt.x } else { pt.y }
        })
        .unwrap_or(0)
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, pic_handle, want_width);
        0
    }
}

pub(crate) fn dp_copy_raw(args: &[MDataInf]) {
    #[cfg(windows)]
    unsafe {
        let src_ptr = find_draw_panel_ptr_from_args(args, 0);
        if src_ptr.is_null() {
            return;
        }
        let dst_ptr = if let Some(s) = crate::runtime::value::arg_at(args, 5) {
            if s.dt_data_type != SDT_NULL {
                find_draw_panel_ptr_from_args(args, 5)
            } else {
                src_ptr
            }
        } else {
            src_ptr
        };
        if dst_ptr.is_null() {
            return;
        }

        let src_unit = &*src_ptr;
        let dst_unit = &*dst_ptr;
        if src_unit.hwnd.is_null()
            || w32::IsWindow(src_unit.hwnd) == 0
            || dst_unit.hwnd.is_null()
            || w32::IsWindow(dst_unit.hwnd) == 0
        {
            return;
        }

        let opt_i32 = |idx: usize| -> Option<i32> {
            crate::runtime::value::arg_at(args, idx).and_then(|s| {
                if s.dt_data_type == SDT_NULL {
                    None
                } else {
                    Some(crate::runtime::value::read_i32(&s))
                }
            })
        };

        let rop = opt_i32(8).map(map_draw_rop).unwrap_or(w32::SRCCOPY);
        let dst_screen = BorrowedOrWindowDC::new(dst_unit.hwnd, dst_unit.active_draw_dc);
        if dst_screen.get().is_null() {
            return;
        }
        let dst_backing = if dst_unit.backing_dc.is_valid() && dst_unit.backing_bmp.is_valid() {
            dst_unit.backing_dc.get()
        } else {
            ptr::null_mut()
        };
        let src_backing = if src_unit.backing_dc.is_valid() && src_unit.backing_bmp.is_valid() {
            src_unit.backing_dc.get()
        } else {
            ptr::null_mut()
        };
        let src_pref = if !src_backing.is_null() {
            src_backing
        } else if core::ptr::eq(src_ptr, dst_ptr) {
            dst_screen.get()
        } else {
            src_unit.active_draw_dc
        };
        let src_dc = BorrowedOrWindowDC::new(src_unit.hwnd, src_pref);
        if src_dc.get().is_null() {
            return;
        }

        set_draw_unit(src_dc.get(), src_unit.props.unit);
        let sx_l = opt_i32(1).unwrap_or(0);
        let sy_l = opt_i32(2).unwrap_or(0);
        let w_arg = opt_i32(3);
        let h_arg = opt_i32(4);
        let mut from_pt = w32::POINT { x: sx_l, y: sy_l };
        let mut end_pt = w32::POINT {
            x: sx_l + w_arg.unwrap_or(0),
            y: sy_l + h_arg.unwrap_or(0),
        };
        gdi::LPtoDP(src_dc.get(), &mut from_pt, 1);
        gdi::LPtoDP(src_dc.get(), &mut end_pt, 1);
        gdi::SetMapMode(src_dc.get(), gdi::MM_TEXT);

        let mut src_client = w32::RECT::default();
        w32::GetClientRect(src_unit.hwnd, &mut src_client);
        let copy_w = if w_arg.is_some() {
            end_pt.x - from_pt.x
        } else {
            src_client.right - src_client.left
        };
        let copy_h = if h_arg.is_some() {
            end_pt.y - from_pt.y
        } else {
            src_client.bottom - src_client.top
        };
        if copy_w <= 0 || copy_h <= 0 {
            return;
        }

        set_draw_unit(dst_screen.get(), dst_unit.props.unit);
        let mut to_pt = w32::POINT {
            x: opt_i32(6).unwrap_or(0),
            y: opt_i32(7).unwrap_or(0),
        };
        gdi::LPtoDP(dst_screen.get(), &mut to_pt, 1);
        gdi::SetMapMode(dst_screen.get(), gdi::MM_TEXT);

        w32::BitBlt(
            dst_screen.get(),
            to_pt.x,
            to_pt.y,
            copy_w,
            copy_h,
            src_dc.get(),
            from_pt.x,
            from_pt.y,
            rop,
        );
        if !dst_backing.is_null() && dst_backing != dst_screen.get() {
            let dst_buf = BorrowedOrWindowDC::new(dst_unit.hwnd, dst_backing);
            if !dst_buf.get().is_null() {
                gdi::SetMapMode(dst_buf.get(), gdi::MM_TEXT);
                w32::BitBlt(
                    dst_buf.get(),
                    to_pt.x,
                    to_pt.y,
                    copy_w,
                    copy_h,
                    src_dc.get(),
                    from_pt.x,
                    from_pt.y,
                    rop,
                );
            }
        }
    }
    #[cfg(not(windows))]
    {
        let _ = args;
    }
}

pub(crate) fn dp_get_pic(unit: UnitRef, req_w: Option<i32>, req_h: Option<i32>) -> edk::Bytes {
    #[cfg(windows)]
    unsafe {
        let bmp = with_draw_panel(unit, |st| {
            if st.hwnd.is_null() || w32::IsWindow(st.hwnd) == 0 {
                return Vec::new();
            }
            let mut rc = w32::RECT::default();
            w32::GetClientRect(st.hwnd, &mut rc);
            let cw = rc.right - rc.left;
            let ch = rc.bottom - rc.top;
            if cw <= 0 || ch <= 0 {
                return Vec::new();
            }
            let rw = req_w.unwrap_or(0);
            let rh = req_h.unwrap_or(0);
            if st.backing_dc.is_valid() && st.backing_bmp.is_valid() {
                capture_hdc_to_bmp24(st.backing_dc.get(), cw, ch, rw, rh)
            } else {
                let wdc = w32::GetDC(st.hwnd);
                if wdc.is_null() {
                    return Vec::new();
                }
                let out = capture_hdc_to_bmp24(wdc, cw, ch, rw, rh);
                w32::ReleaseDC(st.hwnd, wdc);
                out
            }
        })
        .unwrap_or_default();
        edk::Bytes(bmp)
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, req_w, req_h);
        edk::Bytes::new()
    }
}

pub(crate) fn dp_cnv_unit(unit: UnitRef, coord: i32, mode: i32) -> i32 {
    #[cfg(windows)]
    unsafe {
        with_draw_panel(unit, |st| {
            if st.hwnd.is_null() || w32::IsWindow(st.hwnd) == 0 {
                return 0;
            }
            let mut pt = if mode == 2 || mode == 4 {
                w32::POINT { x: 0, y: coord }
            } else {
                w32::POINT { x: coord, y: 0 }
            };
            let dc = w32::GetDC(st.hwnd);
            if !dc.is_null() {
                let saved = w32::SaveDC(dc);
                set_draw_unit(dc, st.props.unit);
                if mode == 3 || mode == 4 {
                    gdi::DPtoLP(dc, &mut pt, 1);
                } else {
                    gdi::LPtoDP(dc, &mut pt, 1);
                }
                if saved != 0 {
                    w32::RestoreDC(dc, saved);
                }
                w32::ReleaseDC(st.hwnd, dc);
            }
            if mode == 2 || mode == 4 { pt.y } else { pt.x }
        })
        .unwrap_or(0)
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, coord, mode);
        0
    }
}
