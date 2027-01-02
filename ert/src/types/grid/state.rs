use super::*;

#[cfg(windows)]
pub(super) const RULER_COL_W: i32 = 38;
#[cfg(windows)]
pub(super) const RULER_ROW_H: i32 = 22;
#[cfg(windows)]
pub(super) const INLINE_EDIT_ID: usize = 0x7001;
#[cfg(windows)]
pub(super) const VK_SHIFT: i32 = 0x10;
#[cfg(windows)]
pub(super) const VK_PRIOR: u32 = 0x21;
#[cfg(windows)]
pub(super) const VK_NEXT: u32 = 0x22;
#[cfg(windows)]
pub(super) const VK_END: u32 = 0x23;
#[cfg(windows)]
pub(super) const VK_HOME: u32 = 0x24;
#[cfg(windows)]
pub(super) const EMPTY_LINE_BODY_CLR: u32 = 0x00C0_C0C0;
#[cfg(windows)]
pub(super) const EMPTY_LINE_FIXED_CLR: u32 = 0x0080_8080;

#[cfg(windows)]
pub(super) fn grid_clipboard_format() -> u32 {
    static FMT: OnceLock<u32> = OnceLock::new();
    *FMT.get_or_init(|| {
        let w = edk::ui::to_wide_nul("EL_KRNLN_GRID_CELLS_V1");
        unsafe { ds_w32::RegisterClipboardFormatW(w.as_ptr()) }
    })
}

#[cfg(windows)]
#[inline]
pub(super) fn mm01_to_px(val_01mm: i32, scale_pct: i32, dpi: i32) -> i32 {
    let num = (val_01mm as i64) * (scale_pct as i64) * (dpi as i64);
    (((num + 12700) / 25400) as i32).max(1)
}

#[cfg(windows)]
#[inline]
pub(super) fn px_delta_to_mm01(delta_px: i32, scale_pct: i32, dpi: i32) -> i32 {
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
pub(super) fn intersect_rect(a: &w32::RECT, b: &w32::RECT) -> w32::RECT {
    w32::RECT {
        left: a.left.max(b.left),
        top: a.top.max(b.top),
        right: a.right.min(b.right),
        bottom: a.bottom.min(b.bottom),
    }
}

#[cfg(windows)]
pub(super) struct GridState {
    pub(super) hwnd: w32::HWND,
    pub(super) hunit: HUnit,
    pub(super) form_id: u32,
    pub(super) unit_id: u32,
    pub(super) in_design: bool,
    pub(super) props: GridProps,
    pub(super) ds: Option<SharedDataSource>,
    pub(super) reg_id: usize,
    pub(super) observer_key: usize,
    pub(super) caret_row: i32,
    pub(super) caret_col: i32,
    pub(super) sel_rows: i32,
    pub(super) sel_cols: i32,
    pub(super) scroll_row: i32,
    pub(super) scroll_col: i32,
    pub(super) edit_hwnd: w32::HWND,
    pub(super) edit_font: ScopedHFont,
    pub(super) edit_row: i32,
    pub(super) edit_col: i32,
    /// Active mouse drag selection mode: 0 = none, 1 = cells, 2 = rows, 3 = cols
    pub(super) sel_mode: u8,
    pub(super) sel_anchor_r: i32,
    pub(super) sel_anchor_c: i32,
    pub(super) sel_end_r: i32,
    pub(super) sel_end_c: i32,
    pub(super) resize_col: i32,
    pub(super) resize_row: i32,
    pub(super) resize_start: i32,
    pub(super) resize_orig: i32,
    pub(super) text_cache: Vec<u8>,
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
    pub(super) fn unbind_datasrc(&mut self) {
        if let Some(old) = self.ds.take() {
            let mut g = old.lock().unwrap_or_else(|e| e.into_inner());
            g.remove_observer(self.observer_key);
        }
    }

    pub(super) fn bind_datasrc(&mut self, next: Option<SharedDataSource>) {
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

    pub(super) fn on_ds_notify(&mut self, kind: DsNotifyKind) {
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

    pub(super) fn provider(&self) -> Option<SharedProvider> {
        self.ds
            .as_ref()
            .and_then(|d| d.lock().unwrap_or_else(|e| e.into_inner()).provider())
    }

    pub(super) fn ds_is_read_only(&self) -> bool {
        self.ds
            .as_ref()
            .is_some_and(|d| d.lock().unwrap_or_else(|e| e.into_inner()).is_read_only())
    }

    pub(super) fn repaint(&self) {
        unsafe {
            if !self.hwnd.is_null() && w32::IsWindow(self.hwnd) != 0 {
                w32::InvalidateRect(self.hwnd, ptr::null(), 0);
            }
        }
    }

    pub(super) fn get_dpi(&self) -> (i32, i32) {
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

    pub(super) fn copy_range(&self, r0: i32, c0: i32, rows: i32, cols: i32) -> bool {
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

    pub(super) fn paste_at(&mut self, r0: i32, c0: i32) -> bool {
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

    pub(super) fn print_grid(&mut self, _show_progress: bool, job_title: &str) -> String {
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

    pub(super) fn show_print_preview(&mut self) {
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
}
