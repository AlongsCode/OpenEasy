use super::*;

impl GridState {
    pub(super) fn visible_body_counts(&self) -> (i32, i32) {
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

    pub(super) fn max_scroll(&self) -> (i32, i32) {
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

    pub(super) fn clamp_caret_and_scroll(&mut self) {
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

    pub(super) fn update_scrollbars(&mut self) {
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

    pub(super) fn ensure_cell_visible(&mut self, target_r: i32, target_c: i32) {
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

    pub(super) fn ensure_caret_visible(&mut self) {
        self.ensure_cell_visible(self.caret_row, self.caret_col);
    }

    pub(super) fn expand_range_for_merges(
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

    pub(super) fn set_caret(&mut self, row0: i32, col0: i32, fire_events: bool) {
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

    pub(super) fn set_selection(&mut self, row0: i32, col0: i32, rows: i32, cols: i32, fire_events: bool) {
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

    pub(super) fn select_all(&mut self, fire_events: bool) {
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

    pub(super) fn extend_selection_to(&mut self, target_r: i32, target_c: i32, fire_events: bool) {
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

    pub(super) fn move_caret_by(&mut self, dr: i32, dc: i32, extend_sel: bool) {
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

    pub(super) fn fit_in_window(&mut self) {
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

    pub(super) fn get_cell_rect(&self, row0: i32, col0: i32) -> Option<w32::RECT> {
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

    pub(super) fn hit_test_row_at_y(&self, py: i32, clamp: bool) -> Option<i32> {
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

    pub(super) fn hit_test_col_at_x(&self, px: i32, clamp: bool) -> Option<i32> {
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

    pub(super) fn hit_test_cell(&self, pt: w32::POINT) -> Option<(i32, i32)> {
        let r = self.hit_test_row_at_y(pt.y, false)?;
        let c = self.hit_test_col_at_x(pt.x, false)?;
        Some((r, c))
    }

    pub(super) fn hit_test_col_divider(&self, pt: w32::POINT) -> i32 {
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

    pub(super) fn hit_test_row_divider(&self, pt: w32::POINT) -> i32 {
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

    pub(super) fn begin_inline_edit(&mut self, initial_char: Option<u16>) {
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

    pub(super) fn end_inline_edit(&mut self, commit: bool) {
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
}
