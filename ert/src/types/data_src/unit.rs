use super::*;

// 7. Exact CPIDataSource v1 Wire Layout & DataSrcUnit (Win32 Visual Navigator)

#[derive(Clone, Debug, PartialEq, Eq)]
pub(super) struct DataSrcProps {
    pub(super) provider_name: String,
    pub(super) read_only: i32,
    pub(super) allow_delete: i32,
    pub(super) allow_append: i32,
}

impl Default for DataSrcProps {
    fn default() -> Self {
        Self {
            provider_name: String::new(),
            read_only: 0,
            allow_delete: 1,
            allow_append: 1,
        }
    }
}

impl DataSrcProps {
    pub(super) fn reset(&mut self) {
        *self = Self::default();
    }

    pub(super) fn load(&mut self, data: *const u8, size: i32) -> bool {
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
        let Some(ro) = rd.read_i32() else {
            self.reset();
            return false;
        };
        let Some(ad) = rd.read_i32() else {
            self.reset();
            return false;
        };
        let Some(aa) = rd.read_i32() else {
            self.reset();
            return false;
        };
        let Some(pn) = rd.read_string(false) else {
            self.reset();
            return false;
        };
        if !rd.is_ok() {
            self.reset();
            return false;
        }
        self.read_only = if ro != 0 { 1 } else { 0 };
        self.allow_delete = if ad != 0 { 1 } else { 0 };
        self.allow_append = if aa != 0 { 1 } else { 0 };
        self.provider_name = pn;
        true
    }

    pub(super) fn save(&self, wr: &mut PropWriter) {
        wr.write_u32(1);
        wr.write_i32(self.read_only);
        wr.write_i32(self.allow_delete);
        wr.write_i32(self.allow_append);
        wr.write_string(&self.provider_name);
    }
}

#[cfg(windows)]
pub(super) struct DataSrcState {
    pub(super) hwnd: w32::HWND,
    pub(super) form_id: u32,
    pub(super) unit_id: u32,
    pub(super) in_design: bool,
    pub(super) props: DataSrcProps,
    pub(super) core: SharedDataSource,
    pub(super) reg_id: usize,
    pub(super) pressed_btn: i32,
    pub(super) text_cache: Vec<u8>,
}

#[cfg(windows)]
impl Drop for DataSrcState {
    fn drop(&mut self) {
        if self.reg_id != 0 {
            reg_unregister_datasrc(self.reg_id);
            self.reg_id = 0;
        }
        ds_core_set_provider(&self.core, None);
        ds_core_notify(&self.core, DsNotifyKind::Destroyed);
    }
}

#[cfg(windows)]
impl DataSrcState {
    pub(super) fn apply_state_flags(&self) {
        let mut flg = 0u32;
        if self.props.read_only != 0 {
            flg |= DS_STATE_READ_ONLY;
        }
        if self.props.allow_append != 0 {
            flg |= DS_STATE_ALLOW_APPEND;
        }
        if self.props.allow_delete != 0 {
            flg |= DS_STATE_ALLOW_DELETE;
        }
        {
            let mut g = self.core.lock().unwrap_or_else(|e| e.into_inner());
            g.set_state_flags(flg);
        }
        self.repaint();
    }

    pub(super) fn repaint(&self) {
        unsafe {
            if !self.hwnd.is_null() && w32::IsWindow(self.hwnd) != 0 {
                w32::InvalidateRect(self.hwnd, ptr::null(), 0);
            }
        }
    }

    pub(super) fn compute_button_rects(rc: &w32::RECT) -> ([w32::RECT; 6], w32::RECT) {
        let w = rc.right - rc.left;
        let h = rc.bottom - rc.top;
        let bw = h.clamp(16, (w / 7).max(16));
        let y0 = rc.top + 1;
        let y1 = (rc.bottom - 1).max(y0 + 1);
        let btn = [
            w32::RECT { left: rc.left + 1, top: y0, right: rc.left + 1 + bw, bottom: y1 },
            w32::RECT { left: rc.left + 1 + bw, top: y0, right: rc.left + 1 + bw * 2, bottom: y1 },
            w32::RECT { left: rc.right - 1 - bw * 4, top: y0, right: rc.right - 1 - bw * 3, bottom: y1 },
            w32::RECT { left: rc.right - 1 - bw * 3, top: y0, right: rc.right - 1 - bw * 2, bottom: y1 },
            w32::RECT { left: rc.right - 1 - bw * 2, top: y0, right: rc.right - 1 - bw, bottom: y1 },
            w32::RECT { left: rc.right - 1 - bw, top: y0, right: rc.right - 1, bottom: y1 },
        ];
        let center = w32::RECT {
            left: btn[1].right + 2,
            top: y0,
            right: btn[2].left - 2,
            bottom: y1,
        };
        (btn, center)
    }

    pub(super) unsafe fn hit_test_button(&self, pt: w32::POINT) -> i32 {
        if self.hwnd.is_null() {
            return -1;
        }
        let mut rc = w32::RECT::default();
        w32::GetClientRect(self.hwnd, &mut rc);
        let (btn, _) = Self::compute_button_rects(&rc);
        for (i, r) in btn.iter().enumerate() {
            if ds_w32::PtInRect(r, pt) != 0 {
                return i as i32;
            }
        }
        -1
    }

    pub(super) fn button_enabled(&self, idx: i32) -> bool {
        if self.in_design {
            return true;
        }
        let g = self.core.lock().unwrap_or_else(|e| e.into_inner());
        if g.provider().is_none() {
            return false;
        }
        let total = g.data_record_count();
        let cur = g.cur_record_1based();
        match idx {
            0 | 1 => total > 0 && cur > 1,
            2 | 3 => total > 0 && cur < total,
            4 => !g.is_read_only() && g.allow_append(),
            5 => !g.is_read_only() && g.allow_delete() && total > 0 && cur >= 1,
            _ => false,
        }
    }

    pub(super) fn trigger_button(&self, idx: i32) {
        if self.in_design || !self.button_enabled(idx) {
            return;
        }
        let prov = {
            let g = self.core.lock().unwrap_or_else(|e| e.into_inner());
            g.provider()
        };
        let Some(prov) = prov else { return };
        match idx {
            0 => {
                if ds_core_go_top(&self.core) {
                    fire_unit_event_full(self.form_id, self.unit_id, 0, &[]);
                }
            }
            1 => {
                if ds_core_skip(&self.core, -1) {
                    fire_unit_event_full(self.form_id, self.unit_id, 0, &[]);
                }
            }
            2 => {
                if ds_core_skip(&self.core, 1) {
                    fire_unit_event_full(self.form_id, self.unit_id, 0, &[]);
                }
            }
            3 => {
                if ds_core_go_bottom(&self.core) {
                    fire_unit_event_full(self.form_id, self.unit_id, 0, &[]);
                }
            }
            4 => {
                let ok = prov.lock().unwrap_or_else(|e| e.into_inner()).append_row(1);
                if ok {
                    ds_core_go_bottom(&self.core);
                    ds_core_notify(&self.core, DsNotifyKind::Refresh);
                    fire_unit_event_full(self.form_id, self.unit_id, 1, &[]);
                }
            }
            5 => {
                let cur = self.core.lock().unwrap_or_else(|e| e.into_inner()).cur_record_1based();
                if cur >= 1 {
                    let removed = {
                        let mut p = prov.lock().unwrap_or_else(|e| e.into_inner());
                        let row0 = p.get_fixed_row_count() + cur - 1;
                        p.remove_row(row0, 1)
                    };
                    if removed {
                        ds_core_notify(&self.core, DsNotifyKind::Refresh);
                        fire_unit_event_full(self.form_id, self.unit_id, 2, &[]);
                    }
                }
            }
            _ => {}
        }
        self.repaint();
    }

    pub(super) unsafe fn paint_toolbar(&self, hdc: w32::HDC, rc: &w32::RECT) {
        if hdc.is_null() {
            return;
        }
        let w = rc.right - rc.left;
        let h = rc.bottom - rc.top;
        if w <= 0 || h <= 0 {
            return;
        }
        let mem_dc = w32::CreateCompatibleDC(hdc);
        let mem_bmp = if !mem_dc.is_null() {
            ds_w32::CreateCompatibleBitmap(hdc, w, h)
        } else {
            ptr::null_mut()
        };
        let (dc, old_bmp) = if !mem_dc.is_null() && !mem_bmp.is_null() {
            (mem_dc, w32::SelectObject(mem_dc, mem_bmp))
        } else {
            (hdc, ptr::null_mut())
        };

        let mut local = w32::RECT { left: 0, top: 0, right: w, bottom: h };
        w32::FillRect(dc, &local, ds_w32::GetSysColorBrush(ds_w32::COLOR_BTNFACE));
        w32::DrawEdge(dc, &mut local, ds_w32::EDGE_SUNKEN, ds_w32::BF_RECT);

        let (mut btn, mut center) = Self::compute_button_rects(&local);
        let glyphs = ["|<", "<", ">", ">|", "+", "-"];
        let old_font = w32::SelectObject(dc, w32::GetStockObject(ds_w32::DEFAULT_GUI_FONT));
        w32::SetBkMode(dc, w32::TRANSPARENT);

        for (i, g) in glyphs.iter().enumerate() {
            let en = self.button_enabled(i as i32);
            let pressed = self.pressed_btn == i as i32;
            let state = ds_w32::DFCS_BUTTONPUSH
                | (if pressed { ds_w32::DFCS_PUSHED } else { 0 })
                | (if en { 0 } else { ds_w32::DFCS_INACTIVE });
            ds_w32::DrawFrameControl(dc, &mut btn[i], ds_w32::DFC_BUTTON, state);
            w32::SetTextColor(
                dc,
                ds_w32::GetSysColor(if en { ds_w32::COLOR_BTNTEXT } else { ds_w32::COLOR_GRAYTEXT }),
            );
            let mut tr = btn[i];
            if pressed {
                ds_w32::OffsetRect(&mut tr, 1, 1);
            }
            let wg = edk::ui::to_wide_nul(g);
            ds_w32::DrawTextW(
                dc,
                wg.as_ptr(),
                -1,
                &mut tr,
                ds_w32::DT_CENTER | ds_w32::DT_VCENTER | ds_w32::DT_SINGLELINE,
            );
        }

        if center.right > center.left + 8 {
            let label = {
                let g = self.core.lock().unwrap_or_else(|e| e.into_inner());
                if self.in_design || g.provider().is_none() {
                    "数据源".to_owned()
                } else {
                    format!("{} / {}", g.cur_record_1based(), g.data_record_count())
                }
            };
            let wl = edk::ui::to_wide_nul(&label);
            w32::SetTextColor(dc, ds_w32::GetSysColor(ds_w32::COLOR_WINDOWTEXT));
            ds_w32::DrawTextW(
                dc,
                wl.as_ptr(),
                -1,
                &mut center,
                ds_w32::DT_CENTER
                    | ds_w32::DT_VCENTER
                    | ds_w32::DT_SINGLELINE
                    | ds_w32::DT_END_ELLIPSIS,
            );
        }

        w32::SelectObject(dc, old_font);
        if dc == mem_dc {
            w32::BitBlt(hdc, rc.left, rc.top, w, h, dc, 0, 0, w32::SRCCOPY);
            w32::SelectObject(dc, old_bmp);
        }
        if !mem_bmp.is_null() {
            w32::DeleteObject(mem_bmp);
        }
        if !mem_dc.is_null() {
            w32::DeleteDC(mem_dc);
        }
    }
}

#[cfg(windows)]
pub(super) unsafe fn datasrc_msg_handler(
    state_ptr: *mut c_void,
    hwnd: Handle,
    msg: u32,
    wparam: usize,
    lparam: isize,
) -> Option<isize> {
    let st = &mut *(state_ptr as *mut DataSrcState);
    match msg {
        WM_EL_SET_UNIT_NAME => {
            if wparam != 0 {
                let nm = cstr_to_string(wparam as *const c_char);
                if !nm.is_empty() {
                    reg_set_datasrc_name(st.reg_id, &nm);
                }
            }
            reg_update_datasrc_provider_name(st.reg_id, &st.props.provider_name);
            st.repaint();
            Some(0)
        }
        ds_w32::WM_ERASEBKGND => Some(1),
        ds_w32::WM_PAINT => {
            let mut ps = w32::PAINTSTRUCT::default();
            let hdc = w32::BeginPaint(hwnd, &mut ps);
            if !hdc.is_null() {
                let mut rc = w32::RECT::default();
                w32::GetClientRect(hwnd, &mut rc);
                st.paint_toolbar(hdc, &rc);
            }
            w32::EndPaint(hwnd, &ps);
            Some(0)
        }
        ds_w32::WM_PRINTCLIENT => {
            if wparam != 0 {
                let mut rc = w32::RECT::default();
                w32::GetClientRect(hwnd, &mut rc);
                st.paint_toolbar(wparam as w32::HDC, &rc);
            }
            Some(0)
        }
        ds_w32::WM_LBUTTONDOWN => {
            if !st.in_design {
                let pt = w32::POINT {
                    x: ds_w32::loword_i16(lparam),
                    y: ds_w32::hiword_i16(lparam),
                };
                let hit = st.hit_test_button(pt);
                if hit >= 0 && st.button_enabled(hit) {
                    st.pressed_btn = hit;
                    ds_w32::SetCapture(hwnd);
                    st.repaint();
                }
            }
            None
        }
        ds_w32::WM_LBUTTONUP => {
            if st.pressed_btn >= 0 {
                let prev = st.pressed_btn;
                st.pressed_btn = -1;
                if ds_w32::GetCapture() == hwnd {
                    ds_w32::ReleaseCapture();
                }
                let pt = w32::POINT {
                    x: ds_w32::loword_i16(lparam),
                    y: ds_w32::hiword_i16(lparam),
                };
                if st.hit_test_button(pt) == prev {
                    st.trigger_button(prev);
                } else {
                    st.repaint();
                }
            }
            None
        }
        ds_w32::WM_CAPTURECHANGED => {
            if st.pressed_btn >= 0 {
                st.pressed_btn = -1;
                st.repaint();
            }
            None
        }
        _ => None,
    }
}

#[cfg(windows)]
pub(super) unsafe fn datasrc_on_nc_destroy(state_ptr: *mut c_void, _hwnd: Handle) {
    let st = &mut *(state_ptr as *mut DataSrcState);
    if st.reg_id != 0 {
        reg_unregister_datasrc(st.reg_id);
        st.reg_id = 0;
    }
    ds_core_set_provider(&st.core, None);
    ds_core_notify(&st.core, DsNotifyKind::Destroyed);
    notify_unit_destroyed(st.form_id, st.unit_id);
}

#[cfg(windows)]
pub(super) unsafe extern "system" fn create_datasrc(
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
    crate::types::catch_ffi_panic(0, || {
        let mut props = DataSrcProps::default();
        if !props.load(all_data, all_data_size) {
            return 0;
        }
        let null_br = w32::GetStockObject(ds_w32::NULL_BRUSH);
        ensure_window_class_registered("_EL_DataSource", w32::CS_DBLCLKS, null_br);

        let wnd_style = style | w32::WS_CHILD | w32::WS_CLIPSIBLINGS;
        let hwnd = crate::runtime::ui_common::create_window_utf8(
            0,
            "_EL_DataSource",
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

        let core = Arc::new(Mutex::new(DataSourceCore::new()));
        let provider_name = props.provider_name.clone();
        let state = Box::new(DataSrcState {
            hwnd,
            form_id: win_form_id,
            unit_id,
            in_design: bl_in_design_mode != 0,
            props,
            core: core.clone(),
            reg_id: 0,
            pressed_btn: -1,
            text_cache: Vec::new(),
        });
        state.apply_state_flags();

        let hunit = ui_host::register_native_unit(
            hwnd,
            h_parent_raw,
            win_form_id,
            unit_id,
            bl_in_design_mode != 0,
            KIND_DATA_SRC,
            state,
            Some(datasrc_msg_handler),
            None,
            Some(datasrc_on_nc_destroy),
        );
        if hunit == 0 {
            w32::DestroyWindow(hwnd);
            return 0;
        }
        let reg_id = reg_register_datasrc(win_form_id, unit_id, hunit, core, &provider_name);
        let _ = ui_host::with_unit_state::<DataSrcState, ()>(hunit, KIND_DATA_SRC, |st| {
            st.reg_id = reg_id;
            st.repaint();
        });
        hunit
    })
}

#[cfg(windows)]
pub(super) unsafe extern "system" fn get_property_data_datasrc(
    h_unit: HUnit,
    index: i32,
    out: *mut UnitPropertyValue,
) -> Bool {
    crate::types::catch_ffi_panic(0, || {
        if out.is_null() {
            return 0;
        }
        ui_host::with_unit_state::<DataSrcState, Bool>(h_unit, KIND_DATA_SRC, |st| {
            let o = &mut *out;
            match index {
                0 => {
                    o.text = write_cstring_cache(&mut st.text_cache, &st.props.provider_name);
                    1
                }
                1 => {
                    o.bool_val = st.props.read_only;
                    1
                }
                2 => {
                    o.bool_val = st.props.allow_append;
                    1
                }
                3 => {
                    o.bool_val = st.props.allow_delete;
                    1
                }
                _ => 0,
            }
        })
        .unwrap_or(0)
    })
}

#[cfg(windows)]
pub(super) unsafe extern "system" fn notify_property_changed_datasrc(
    h_unit: HUnit,
    index: i32,
    value: *mut UnitPropertyValue,
    tip: *mut *mut c_char,
) -> Bool {
    crate::types::catch_ffi_panic(0, || {
        if !tip.is_null() {
            *tip = ptr::null_mut();
        }
        if value.is_null() {
            return 0;
        }
        let val = &*value;
        let rebind: Option<(usize, String)> =
            ui_host::with_unit_state::<DataSrcState, Option<(usize, String)>>(
                h_unit,
                KIND_DATA_SRC,
                |st| {
                    match index {
                        0 => {
                            st.props.provider_name = cstr_to_string(val.text);
                            return Some((st.reg_id, st.props.provider_name.clone()));
                        }
                        1 => {
                            st.props.read_only = if val.bool_val != 0 { 1 } else { 0 };
                            st.apply_state_flags();
                        }
                        2 => {
                            st.props.allow_append = if val.bool_val != 0 { 1 } else { 0 };
                            st.apply_state_flags();
                        }
                        3 => {
                            st.props.allow_delete = if val.bool_val != 0 { 1 } else { 0 };
                            st.apply_state_flags();
                        }
                        _ => {}
                    }
                    None
                },
            )
            .flatten();
        if let Some((reg_id, pname)) = rebind {
            reg_update_datasrc_provider_name(reg_id, &pname);
            let _ = ui_host::with_unit_state::<DataSrcState, ()>(h_unit, KIND_DATA_SRC, |st| {
                st.repaint();
            });
        }
        0
    })
}

#[cfg(windows)]
pub(super) unsafe extern "system" fn get_all_property_data_datasrc(h_unit: HUnit) -> Handle {
    crate::types::catch_ffi_panic(ptr::null_mut(), || {
        ui_host::with_unit_state::<DataSrcState, Handle>(h_unit, KIND_DATA_SRC, |st| {
            let mut wr = PropWriter::new();
            st.props.save(&mut wr);
            wr.to_hglobal(None)
        })
        .unwrap_or(ptr::null_mut())
    })
}

#[cfg(windows)]
pub(super) unsafe extern "system" fn lang_cnv_datasrc(
    all_data: *mut Byte,
    all_data_size: *mut i32,
    fn_cnv: Option<PfnCnv>,
    param: isize,
) -> Handle {
    crate::types::catch_ffi_panic(ptr::null_mut(), || {
        if all_data_size.is_null() || fn_cnv.is_none() {
            return ptr::null_mut();
        }
        let mut p = DataSrcProps::default();
        if !p.load(all_data, *all_data_size) {
            return ptr::null_mut();
        }
        apply_lang_cnv_string(&mut p.provider_name, fn_cnv, param);
        let mut wr = PropWriter::new();
        p.save(&mut wr);
        wr.to_hglobal(Some(&mut *all_data_size))
    })
}
