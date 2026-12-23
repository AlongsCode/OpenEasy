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
        let args_pi_get = [mk_unit_arg(0x0001_002A, fid, ds_uid)];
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
            mk_unit_arg(0x0001_002A, fid, ds_uid),
            MDataInf {
                value: v_pi,
                dt_data_type: 0x0001_0036,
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
