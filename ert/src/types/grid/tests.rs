use super::*;
use crate::types::data_src::test_support::TestHostGuard;
use std::ffi::CString;

#[test]
fn grid_live_win32_datasrc_binding_methods_and_paint() {
    let host = TestHostGuard::new();

    unsafe {
        let fid = 0x7201u32;
        let np_uid = 0x002A_0010u32;
        let ds_uid = 0x0029_0010u32;
        let gd_uid = 0x0028_0010u32;

        // 1. Live NProvider ("NP_GRID_T")
        let np_create: PfnCreateUnit = transmute(
            crate::types::n_provider::get_interface(InterfaceId::CREATE_UNIT).unwrap(),
        );
        let h_np = np_create(
            ptr::null_mut(),
            0,
            0,
            host.host_hwnd,
            2001,
            ptr::null_mut(),
            0,
            0,
            24,
            24,
            fid,
            np_uid,
            ptr::null_mut(),
            0,
        );
        assert_ne!(h_np, 0);
        let np_hwnd = ui_host::get_hwnd_of_cwnd_object(h_np);
        let np_name = CString::new("NP_GRID_T").unwrap();
        w32::SendMessageW(np_hwnd, WM_EL_SET_UNIT_NAME, np_name.as_ptr() as usize, 0);

        // 2. Live DataSrc ("DS_GRID_T") bound to "NP_GRID_T"
        let ds_create: PfnCreateUnit = transmute(
            crate::types::data_src::get_interface(InterfaceId::CREATE_UNIT).unwrap(),
        );
        let ds_set: PfnNotifyPropertyChanged = transmute(
            crate::types::data_src::get_interface(InterfaceId::NOTIFY_PROPERTY_CHANGED).unwrap(),
        );
        let h_ds = ds_create(
            ptr::null_mut(),
            0,
            w32::WS_VISIBLE,
            host.host_hwnd,
            2002,
            ptr::null_mut(),
            0,
            0,
            260,
            28,
            fid,
            ds_uid,
            ptr::null_mut(),
            0,
        );
        assert_ne!(h_ds, 0);
        let ds_hwnd = ui_host::get_hwnd_of_cwnd_object(h_ds);
        let ds_name = CString::new("DS_GRID_T").unwrap();
        w32::SendMessageW(ds_hwnd, WM_EL_SET_UNIT_NAME, ds_name.as_ptr() as usize, 0);
        let mut pv_np = UnitPropertyValue::zeroed();
        pv_np.text = np_name.as_ptr() as *mut c_char;
        ds_set(h_ds, 0, &mut pv_np, ptr::null_mut());

        let ds_ref = UnitRef {
            form_id: fid,
            unit_id: ds_uid,
        };
        assert!(data_src::ds_init_size(ds_ref, Some(5), Some(4)));
        data_src::ds_set_fixed_row_count(ds_ref, Some(1));
        data_src::ds_set_fixed_col_count(ds_ref, Some(1));
        data_src::ds_set_text(ds_ref, 2, 2, "单元格A");
        data_src::ds_set_text(ds_ref, 2, 3, "单元格B");

        // 3. Live Grid bound to "DS_GRID_T"
        let mut gprops = GridProps::default();
        gprops.data_source_name = "DS_GRID_T".to_owned();
        gprops.scale = 100;
        gprops.show_ruler = 1;
        let mut wr = PropWriter::new();
        gprops.save(&mut wr);
        let mut gblob = wr.into_bytes();

        let h_gd = create_grid(
            gblob.as_mut_ptr(),
            gblob.len() as i32,
            w32::WS_VISIBLE,
            host.host_hwnd,
            2003,
            ptr::null_mut(),
            0,
            40,
            420,
            260,
            fid,
            gd_uid,
            ptr::null_mut(),
            0,
        );
        assert_ne!(h_gd, 0);
        let gd_hwnd = ui_host::get_hwnd_of_cwnd_object(h_gd);
        assert!(!gd_hwnd.is_null() && w32::IsWindow(gd_hwnd) != 0);

        let gd_ref = UnitRef {
            form_id: fid,
            unit_id: gd_uid,
        };
        // Caret + selection + InWin
        gd_set_caret(gd_ref, 2, 2);
        assert_eq!(gd_caret_row(gd_ref), 2);
        assert_eq!(gd_caret_col(gd_ref), 2);
        gd_select(gd_ref, 2, 2, Some(2), Some(2));
        assert_eq!(gd_select_rows(gd_ref), 2);
        assert_eq!(gd_select_cols(gd_ref), 2);
        gd_select_all(gd_ref);
        assert!(gd_select_rows(gd_ref) >= 4);
        gd_in_win(gd_ref);

        // Clipboard copy & paste into (4, 2)
        gd_copy(gd_ref, 2, 2, Some(1), Some(2));
        gd_paste(gd_ref, 4, 2);
        assert_eq!(data_src::ds_get_text(ds_ref, 4, 2), "单元格A");
        assert_eq!(data_src::ds_get_text(ds_ref, 4, 3), "单元格B");

        // IsNeedThisKey
        assert_eq!(is_need_this_key_grid(h_gd, ds_w32::VK_LEFT as u16), 1);
        assert_eq!(is_need_this_key_grid(h_gd, ds_w32::VK_RETURN as u16), 1);
        assert_eq!(is_need_this_key_grid(h_gd, ds_w32::VK_TAB as u16), 1);

        // Offscreen WM_PRINTCLIENT exercises full GDI cell + ruler + selection paint pipeline
        let hdc_scr = w32::GetDC(ptr::null_mut());
        let hdc_mem = w32::CreateCompatibleDC(hdc_scr);
        let hbmp = ds_w32::CreateCompatibleBitmap(hdc_scr, 420, 260);
        let old = w32::SelectObject(hdc_mem, hbmp);
        w32::SendMessageW(gd_hwnd, ds_w32::WM_PRINTCLIENT, hdc_mem as usize, 0);
        w32::SelectObject(hdc_mem, old);
        w32::DeleteObject(hbmp);
        w32::DeleteDC(hdc_mem);
        w32::ReleaseDC(ptr::null_mut(), hdc_scr);

        // GetAllPropertyData
        let hg = get_all_property_data_grid(h_gd);
        assert!(!hg.is_null());
        w32::GlobalFree(hg);

        w32::DestroyWindow(gd_hwnd);
        w32::DestroyWindow(ds_hwnd);
        w32::DestroyWindow(np_hwnd);
    }
}
