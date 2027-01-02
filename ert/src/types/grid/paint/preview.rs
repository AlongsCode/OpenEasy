//! Paginated GDI printing and print preview window procedure for `Grid`.

use super::super::*;
use super::cells::draw_cell_content;

pub(in super::super) unsafe fn render_print_pages(
    hdc: w32::HDC,
    prov: &mut dyn DataProvider,
    line_color: u32,
) {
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

pub(in super::super) struct GridPreviewCtx {
    pub(in super::super) prov: SharedProvider,
    pub(in super::super) line_color: u32,
}

pub(in super::super) unsafe extern "system" fn preview_wnd_proc(
    hwnd: w32::HWND,
    msg: u32,
    wparam: usize,
    lparam: isize,
) -> isize {
    crate::types::catch_ffi_panic_or_else(
        || w32::DefWindowProcW(hwnd, msg, wparam, lparam),
        || {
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
                    ds_w32::SetViewportOrgEx(
                        hdc,
                        page_rc.left + 12,
                        page_rc.top + 12,
                        ptr::null_mut(),
                    );
                    let mut p = ctx.prov.lock().unwrap_or_else(|e| e.into_inner());
                    let dpi_x = ds_w32::GetDeviceCaps(hdc, ds_w32::LOGPIXELSX).max(72);
                    let dpi_y = ds_w32::GetDeviceCaps(hdc, ds_w32::LOGPIXELSY).max(72);
                    let max_w = (page_rc.right - page_rc.left - 24).max(1);
                    let max_h = (page_rc.bottom - page_rc.top - 24).max(1);
                    let scale = if p.base().print_info.scale <= 0 {
                        100
                    } else {
                        p.base().print_info.scale
                    };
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
                                let cell_rc =
                                    w32::RECT { left: x, top: y, right: x + mw, bottom: y + mh };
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
        },
    )
}
