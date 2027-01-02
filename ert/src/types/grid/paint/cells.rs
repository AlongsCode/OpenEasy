//! Grid cell font creation, background/text/image body rendering, and border/diagonal line passes.

use super::super::*;

pub(in super::super) unsafe fn create_cell_font(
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

#[allow(clippy::too_many_arguments)]
pub(in super::super) unsafe fn draw_cell_fill_and_body(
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

#[allow(clippy::too_many_arguments)]
pub(in super::super) unsafe fn draw_cell_edges_pass(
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

#[allow(clippy::too_many_arguments)]
pub(in super::super) unsafe fn draw_cell_content(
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
