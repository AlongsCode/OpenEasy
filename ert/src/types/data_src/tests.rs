use super::test_support::*;
use super::*;
use core::mem::size_of;
use std::ffi::CString;

#[test]
fn datasrc_print_inf_abi_and_wire_v1_roundtrip() {
    let _host = TestHostGuard::new();
    #[cfg(target_pointer_width = "32")]
    assert_eq!(size_of::<PrintInfAbi>(), 76);
    #[cfg(target_pointer_width = "64")]
    assert_eq!(size_of::<PrintInfAbi>(), 80);

    let mut pi = PrintInfo::default();
    pi.paper = 1;
    pi.orient = 1;
    pi.left_margin = 150;
    pi.top_margin = 200;
    pi.page_num = 5;
    pi.first_page_num = 3;
    pi.lines_per_page = 25;
    unsafe {
        let abi = pi.to_abi_alloc();
        let mut pi2 = PrintInfo::default();
        assert!(pi2.validate_and_apply(&abi));
        if !abi.file_name.is_null() {
            edk::host::free(abi.file_name as *mut c_void);
        }
        assert_eq!(pi2.paper, 1);
        assert_eq!(pi2.orient, 1);
        assert_eq!(pi2.left_margin, 150);
        assert_eq!(pi2.top_margin, 200);
        assert_eq!(pi2.page_num, 5);
        assert_eq!(pi2.first_page_num, 3);
        assert_eq!(pi2.lines_per_page, 25);
    }

    let mut props = DataSrcProps::default();
    props.provider_name = "通用提供者1".to_owned();
    props.read_only = 1;
    props.allow_delete = 0;
    props.allow_append = 1;
    let mut wr = PropWriter::new();
    props.save(&mut wr);
    let bytes = wr.bytes();

    let mut props2 = DataSrcProps::default();
    assert!(props2.load(bytes.as_ptr(), bytes.len() as i32));
    assert_eq!(props, props2);
}

#[test]
fn datasrc_normal_provider_cells_merge_lines_and_snapshots() {
    let mut np = NormalProvider::new(4, 3);
    assert_eq!(np.get_row_count(), 4);
    assert_eq!(np.get_col_count(), 3);

    // Text / styles / alignment / password / binary data
    assert!(np.set_text(0, 0, "编号"));
    assert!(np.set_text(1, 0, "12345.67"));
    np.set_text_color(1, 1, 1, 1, 0x0000_00FF);
    assert_eq!(np.get_text_color(1, 1), 0x0000_00FF);
    np.set_background(1, 1, 1, 1, 0x00EE_FFEE);
    assert_eq!(np.get_background(1, 1), 0x00EE_FFEE);
    np.set_font_name(1, 1, 1, 1, "微软雅黑");
    assert_eq!(np.get_font_name(1, 1), "微软雅黑");
    np.set_font_size(1, 1, 1, 1, 42);
    assert_eq!(np.get_font_size(1, 1), 42);
    np.set_font_attr(1, 1, 1, 1, 1 | 2);
    assert_eq!(np.get_font_attr(1, 1), 1 | 2);

    // Merge + split
    np.cmb(1, 1, 2, 2);
    assert_eq!(np.get_merge_bounds(1, 1), (1, 1, 2, 2));
    assert!(np.has_cmb(1, 2, 1));
    assert!(np.has_cmb(2, 1, 2));
    np.split(1, 1);
    assert_eq!(np.get_merge_bounds(1, 1), (1, 1, 1, 1));

    // Borders / lines
    np.add_line(0, 0, 2, 2, 1);
    assert!(np.has_line(0, 0, 1));
    np.remove_line(0, 0, 2, 2, 1);
    assert!(!np.has_line(0, 0, 1));

    // Insert / remove rows & cols
    assert!(np.insert_row(1, 2));
    assert_eq!(np.get_row_count(), 6);
    assert!(np.remove_row(1, 2));
    assert_eq!(np.get_row_count(), 4);
    assert!(np.insert_col(1, 1));
    assert_eq!(np.get_col_count(), 4);
    assert!(np.remove_col(1, 1));
    assert_eq!(np.get_col_count(), 3);

    // SaveDS / LoadDS full snapshot round-trip
    let blob = np.save_ds();
    assert!(!blob.is_empty());
    let mut np2 = NormalProvider::new(1, 1);
    assert!(np2.load_ds(&blob));
    assert_eq!(np2.get_row_count(), 4);
    assert_eq!(np2.get_col_count(), 3);
    assert_eq!(np2.get_text(0, 0), "编号");
    assert_eq!(np2.get_text(1, 0), "12345.67");
    assert_eq!(np2.get_font_name(1, 1), "微软雅黑");

    // SaveCells / LoadCells range round-trip
    let cell_blob = np.save_cells(0, 0, 2, 2);
    assert!(!cell_blob.is_empty());
    let mut np3 = NormalProvider::new(4, 4);
    assert!(np3.load_cells(2, 2, &cell_blob, false).is_some());
    assert_eq!(np3.get_text(2, 2), "编号");
    assert_eq!(np3.get_text(3, 2), "12345.67");
}

#[test]
fn datasrc_live_win32_binding_methods_and_events() {
    let host = TestHostGuard::new();

    assert_eq!(TYPE_INFO.cmd_count, 71);
    assert_eq!(TYPE_INFO.event_count, 3);
    assert_eq!(TYPE_INFO.property_count, 12);
    unsafe {
        assert!(get_interface(InterfaceId::CREATE_UNIT).is_some());
        assert!(get_interface(InterfaceId::NOTIFY_PROPERTY_CHANGED).is_some());
        assert!(get_interface(InterfaceId::GET_ALL_PROPERTY_DATA).is_some());
        assert!(get_interface(InterfaceId::GET_PROPERTY_DATA).is_some());
        assert!(get_interface(InterfaceId::LANG_CNV).is_some());

        let fid = 0x7101u32;
        let np_uid = 0x002A_0001u32;
        let ds_uid = 0x0029_0001u32;

        // Create live NProvider and rename to "NP_DS_TEST"
        let np_create: PfnCreateUnit = transmute(
            crate::types::n_provider::get_interface(InterfaceId::CREATE_UNIT).unwrap(),
        );
        let h_np = np_create(
            ptr::null_mut(),
            0,
            0,
            host.host_hwnd,
            1001,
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
        let np_name = CString::new("NP_DS_TEST").unwrap();
        w32::SendMessageW(np_hwnd, WM_EL_SET_UNIT_NAME, np_name.as_ptr() as usize, 0);

        // Create live DataSrc bound to "NP_DS_TEST"
        let mut props = DataSrcProps::default();
        props.provider_name = "NP_DS_TEST".to_owned();
        props.read_only = 0;
        props.allow_append = 1;
        props.allow_delete = 1;
        let mut wr = PropWriter::new();
        props.save(&mut wr);
        let mut blob = wr.into_bytes();

        let h_ds = create_datasrc(
            blob.as_mut_ptr(),
            blob.len() as i32,
            w32::WS_VISIBLE,
            host.host_hwnd,
            1002,
            ptr::null_mut(),
            10,
            10,
            320,
            28,
            fid,
            ds_uid,
            ptr::null_mut(),
            0,
        );
        assert_ne!(h_ds, 0);
        let ds_hwnd = ui_host::get_hwnd_of_cwnd_object(h_ds);
        assert!(!ds_hwnd.is_null() && w32::IsWindow(ds_hwnd) != 0);

        let uref = UnitRef {
            form_id: fid,
            unit_id: ds_uid,
        };
        assert!(ds_init_size(uref, Some(3), Some(2)));
        assert_eq!(ds_get_row_count(uref), 3);
        assert_eq!(ds_get_col_count(uref), 2);

        // SetText / GetText + SetData / GetData round-trip
        ds_set_text(uref, 1, 1, "测试单元格");
        assert_eq!(ds_get_text(uref, 1, 1), "测试单元格");
        ds_set_type(uref, 1, 2, Some(1), Some(1), Some(CELL_BIN_DATA));
        ds_set_data(uref, 1, 2, &[1u8, 2, 3, 4]);
        assert_eq!(ds_get_data(uref, 1, 2).0.as_slice(), &[1u8, 2, 3, 4]);

        // Programmatic navigation (does not fire user toolbar events)
        reset_events();
        assert_eq!(ds_rec_no(uref), 1);
        ds_skip(uref, Some(1));
        assert_eq!(ds_rec_no(uref), 2);
        assert_eq!(event_count(0), 0);
        ds_go_bottom(uref);
        assert_eq!(ds_rec_no(uref), 3);
        ds_go_top(uref);
        assert_eq!(ds_rec_no(uref), 1);

        // Interactive toolbar button triggers fire events 0 (record changed), 1 (append), 2 (delete)
        ui_host::with_unit_state::<DataSrcState, ()>(h_ds, KIND_DATA_SRC, |st| {
            st.trigger_button(2); // '>' next -> event 0
            st.trigger_button(4); // '+' append -> event 1
            st.trigger_button(5); // '-' delete -> event 2
        });
        assert_eq!(event_count(0), 1);
        assert_eq!(event_count(1), 1);
        assert_eq!(event_count(2), 1);
        assert_eq!(ds_get_row_count(uref), 3);

        assert!(ds_append_row(uref, Some(1)));
        assert_eq!(ds_get_row_count(uref), 4);
        assert!(ds_remove_row(uref, 4, Some(1)));
        assert_eq!(ds_get_row_count(uref), 3);

        // SaveDS / LoadDS round-trip
        let saved = ds_save_ds(uref);
        assert!(!saved.0.is_empty());
        assert!(ds_init_size(uref, Some(1), Some(1)));
        assert!(ds_load_ds(uref, &saved.0));
        assert_eq!(ds_get_row_count(uref), 3);
        assert_eq!(ds_get_text(uref, 1, 1), "测试单元格");

        // PrintInf raw get/set round-trip
        let mut pi_ret = MDataInf::zeroed();
        let args_pi_get = [mk_unit_arg(crate::types::DTP_DATA_SRC, fid, ds_uid)];
        ds_get_print_inf_raw(&mut pi_ret, &args_pi_get);
        assert!(!pi_ret.value.compound_data.is_null());
        let mut pi_copy = *(pi_ret.value.compound_data as *const PrintInfAbi);
        if !pi_copy.file_name.is_null() {
            edk::host::free(pi_copy.file_name as *mut c_void);
            pi_copy.file_name = ptr::null_mut();
        }
        edk::host::free(pi_ret.value.compound_data);
        pi_copy.left_margin = 180;
        let mut v_pi = MDataValue::zeroed();
        v_pi.compound_data = (&mut pi_copy as *mut PrintInfAbi) as *mut c_void;
        let args_pi_set = [
            mk_unit_arg(crate::types::DTP_DATA_SRC, fid, ds_uid),
            MDataInf {
                value: v_pi,
                dt_data_type: crate::types::DTP_PRINT_INFO,
            },
        ];
        let mut set_pi_ret = MDataInf::zeroed();
        ds_set_print_inf_raw(&mut set_pi_ret, &args_pi_set);

        let mut pi_ret2 = MDataInf::zeroed();
        ds_get_print_inf_raw(&mut pi_ret2, &args_pi_get);
        let pi_after = *(pi_ret2.value.compound_data as *const PrintInfAbi);
        if !pi_after.file_name.is_null() {
            edk::host::free(pi_after.file_name as *mut c_void);
        }
        edk::host::free(pi_ret2.value.compound_data);
        assert_eq!(pi_after.left_margin, 180);

        // GetAllPropertyData / GetPropertyData
        let hg = get_all_property_data_datasrc(h_ds);
        assert!(!hg.is_null());
        w32::GlobalFree(hg);
        let mut pv = UnitPropertyValue::zeroed();
        assert_eq!(get_property_data_datasrc(h_ds, 0, &mut pv), 1);
        assert_eq!(cstr_to_string(pv.text), "NP_DS_TEST");
        assert_eq!(get_property_data_datasrc(h_ds, 2, &mut pv), 1);
        assert_eq!(pv.bool_val, 1);

        w32::DestroyWindow(ds_hwnd);
        w32::DestroyWindow(np_hwnd);
    }
}

#[test]
fn datasrc_out_of_order_explicit_name_binding_and_auto_notifications() {
    let host = TestHostGuard::new();

    unsafe {
        let fid = 0x7199u32;
        let ds2_uid = 0x0029_0012u32;
        let np2_uid = 0x002A_0012u32;
        let np1_uid = 0x002A_0011u32;
        let ds1_uid = 0x0029_0011u32;

        let np_create: PfnCreateUnit = transmute(
            crate::types::n_provider::get_interface(InterfaceId::CREATE_UNIT).unwrap(),
        );
        let np_set: PfnNotifyPropertyChanged = transmute(
            crate::types::n_provider::get_interface(InterfaceId::NOTIFY_PROPERTY_CHANGED).unwrap(),
        );

        let make_np_blob = |rows: i32, cols: i32| -> Vec<u8> {
            let mut wr = PropWriter::new();
            wr.write_u32(1);
            wr.write_i32(rows);
            wr.write_i32(cols);
            wr.into_bytes()
        };
        let make_ds_blob = |prov_name: &str| -> Vec<u8> {
            let mut props = DataSrcProps::default();
            props.provider_name = prov_name.to_owned();
            let mut wr = PropWriter::new();
            props.save(&mut wr);
            wr.into_bytes()
        };

        // Exact 易之表 creation order: 数据源2 & 通用提供者2 (1x1) BEFORE 通用提供者1 (50x10) & 数据源1,
        // and a Grid observer bound to "数据源1" created before any WM_EL_SET_UNIT_NAME arrives.
        let mut ds2_blob = make_ds_blob("通用提供者2");
        let h_ds2 = create_datasrc(
            ds2_blob.as_mut_ptr(),
            ds2_blob.len() as i32,
            0,
            host.host_hwnd,
            3001,
            ptr::null_mut(),
            0,
            0,
            24,
            24,
            fid,
            ds2_uid,
            ptr::null_mut(),
            0,
        );
        assert_ne!(h_ds2, 0);
        let ds2_hwnd = ui_host::get_hwnd_of_cwnd_object(h_ds2);

        let mut np2_blob = make_np_blob(1, 1);
        let h_np2 = np_create(
            np2_blob.as_mut_ptr(),
            np2_blob.len() as i32,
            0,
            host.host_hwnd,
            3002,
            ptr::null_mut(),
            0,
            0,
            24,
            24,
            fid,
            np2_uid,
            ptr::null_mut(),
            0,
        );
        assert_ne!(h_np2, 0);
        let np2_hwnd = ui_host::get_hwnd_of_cwnd_object(h_np2);

        // Register a binding targeting "数据源1" while only unnamed 数据源2 (ordinal=1) exists.
        let bound_ds: Arc<Mutex<Option<SharedDataSource>>> = Arc::new(Mutex::new(None));
        let bound_ds_cb = Arc::clone(&bound_ds);
        let bind_id = reg_register_binding(
            fid,
            "数据源1",
            Arc::new(move |next| {
                *bound_ds_cb.lock().unwrap_or_else(|e| e.into_inner()) = next;
            }),
        );

        let mut np1_blob = make_np_blob(50, 10);
        let h_np1 = np_create(
            np1_blob.as_mut_ptr(),
            np1_blob.len() as i32,
            0,
            host.host_hwnd,
            3003,
            ptr::null_mut(),
            0,
            0,
            24,
            24,
            fid,
            np1_uid,
            ptr::null_mut(),
            0,
        );
        assert_ne!(h_np1, 0);
        let np1_hwnd = ui_host::get_hwnd_of_cwnd_object(h_np1);

        let mut ds1_blob = make_ds_blob("通用提供者1");
        let h_ds1 = create_datasrc(
            ds1_blob.as_mut_ptr(),
            ds1_blob.len() as i32,
            0,
            host.host_hwnd,
            3004,
            ptr::null_mut(),
            0,
            0,
            24,
            24,
            fid,
            ds1_uid,
            ptr::null_mut(),
            0,
        );
        assert_ne!(h_ds1, 0);
        let ds1_hwnd = ui_host::get_hwnd_of_cwnd_object(h_ds1);

        // Send WM_EL_SET_UNIT_NAME in creation order (数据源2, 通用提供者2, 通用提供者1, 数据源1).
        let n_ds2 = CString::new("数据源2").unwrap();
        let n_np2 = CString::new("通用提供者2").unwrap();
        let n_np1 = CString::new("通用提供者1").unwrap();
        let n_ds1 = CString::new("数据源1").unwrap();
        w32::SendMessageW(ds2_hwnd, WM_EL_SET_UNIT_NAME, n_ds2.as_ptr() as usize, 0);
        // Once 数据源2 is explicitly named "数据源2", binding for "数据源1" MUST detach from it.
        assert!(bound_ds.lock().unwrap().is_none());

        w32::SendMessageW(np2_hwnd, WM_EL_SET_UNIT_NAME, n_np2.as_ptr() as usize, 0);
        w32::SendMessageW(np1_hwnd, WM_EL_SET_UNIT_NAME, n_np1.as_ptr() as usize, 0);
        w32::SendMessageW(ds1_hwnd, WM_EL_SET_UNIT_NAME, n_ds1.as_ptr() as usize, 0);

        let ds1_ref = UnitRef {
            form_id: fid,
            unit_id: ds1_uid,
        };
        let ds2_ref = UnitRef {
            form_id: fid,
            unit_id: ds2_uid,
        };
        assert_eq!(ds_get_row_count(ds1_ref), 50);
        assert_eq!(ds_get_col_count(ds1_ref), 10);
        assert_eq!(ds_get_row_count(ds2_ref), 1);
        assert_eq!(ds_get_col_count(ds2_ref), 1);

        let resolved_ds = bound_ds.lock().unwrap().clone().expect("binding must resolve to 数据源1");
        let (rows, cols) = {
            let prov = resolved_ds.lock().unwrap().provider().expect("数据源1 provider");
            let p = prov.lock().unwrap();
            (p.get_row_count(), p.get_col_count())
        };
        assert_eq!((rows, cols), (50, 10));

        // Verify observer notifications for structural vs visual commands and provider property changes.
        let events: Arc<Mutex<Vec<DsNotifyKind>>> = Arc::new(Mutex::new(Vec::new()));
        let events_cb = Arc::clone(&events);
        resolved_ds.lock().unwrap().add_observer(
            9999,
            Arc::new(move |kind| {
                events_cb.lock().unwrap().push(kind);
            }),
        );

        ds_set_text(ds1_ref, 1, 1, "标题");
        ds_set_text_color(ds1_ref, 1, 1, Some(1), Some(1), Some(0x00FF_0000));
        ds_add_line(ds1_ref, 1, 1, Some(1), Some(1), Some(LINE_LEFT));
        assert_eq!(
            *events.lock().unwrap(),
            vec![
                DsNotifyKind::VisualChanged,
                DsNotifyKind::VisualChanged,
                DsNotifyKind::VisualChanged
            ]
        );
        events.lock().unwrap().clear();

        assert!(ds_insert_row(ds1_ref, 2, Some(1)));
        ds_set_col_width(ds1_ref, 1, Some(1), 250);
        assert_eq!(
            *events.lock().unwrap(),
            vec![DsNotifyKind::Refresh, DsNotifyKind::Refresh]
        );
        events.lock().unwrap().clear();

        // Changing NProvider property must also emit Refresh to attached DataSrc.
        let mut pv_rows = UnitPropertyValue::zeroed();
        pv_rows.int_val = 20;
        np_set(h_np1, 0, &mut pv_rows, ptr::null_mut());
        assert_eq!(ds_get_row_count(ds1_ref), 20);
        assert_eq!(*events.lock().unwrap(), vec![DsNotifyKind::Refresh]);

        resolved_ds.lock().unwrap().remove_observer(9999);
        reg_unregister_binding(bind_id);

        w32::DestroyWindow(ds1_hwnd);
        w32::DestroyWindow(np1_hwnd);
        w32::DestroyWindow(np2_hwnd);
        w32::DestroyWindow(ds2_hwnd);
    }
}

#[test]
fn edb_question_mark_password_opens_unencrypted_db() {
    use crate::runtime::edb::{CreateFieldInf, Database};
    let tmp = std::env::temp_dir().join(format!(
        "openeasy_edb_qmark_test_{}.edb",
        std::process::id()
    ));
    let _ = std::fs::remove_file(&tmp);
    let path_str = tmp.to_string_lossy().to_string();
    let fields = [CreateFieldInf {
        name: "F1".to_owned(),
        field_type: 10,
        width: 16,
    }];
    assert_eq!(Database::create(&path_str, &fields), 0);

    let mut db = Database::default();
    assert_eq!(db.open(&path_str, "?", true, 1, "", &[]), 0);
    db.close();
    let _ = std::fs::remove_file(&tmp);
}
