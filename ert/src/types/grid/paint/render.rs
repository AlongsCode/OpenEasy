//! Multi-pass viewport painting for `GridState` (cells, grid lines, selection, and rulers).

use super::super::*;
use super::cells::{draw_cell_edges_pass, draw_cell_fill_and_body};

impl GridState {
    pub(in super::super) unsafe fn paint_grid(&self, hdc: w32::HDC, client: &w32::RECT) {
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
    pub(in super::super) unsafe fn paint_grid_with_provider(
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
