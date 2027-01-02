use core::ffi::c_char;
use core::mem::transmute;
use core::ptr;
use std::ffi::CString;

use edk::abi::*;

use crate::runtime::edb;
use crate::runtime::ui_common::{w32, PropWriter};
use crate::runtime::ui_host;
use crate::types::data_src::{self, test_support::TestHostGuard, WM_EL_SET_UNIT_NAME};

use super::props::DBProviderProps;
use super::unit::{create_dbprovider, get_all_property_data_dbprovider};

#[test]
fn dbprovider_live_edb_end_to_end_through_datasrc() {
    let host = TestHostGuard::new();

    // Create a real temporary .edb database using crate::runtime::edb::Database
    let mut path = std::env::temp_dir();
    let pid = std::process::id();
    path.push(format!("ert_dbprov_test_{}.edb", pid));
    let path_str = path.to_string_lossy().into_owned();
    let _ = std::fs::remove_file(&path);

    let fields = vec![
        edb::CreateFieldInf {
            name: "姓名".to_owned(),
            field_type: 10, // Text
            width: 32,
        },
        edb::CreateFieldInf {
            name: "年龄".to_owned(),
            field_type: 3, // Int
            width: 4,
        },
        edb::CreateFieldInf {
            name: "分数".to_owned(),
            field_type: 6, // Double
            width: 8,
        },
        edb::CreateFieldInf {
            name: "活跃".to_owned(),
            field_type: 7, // Bool
            width: 1,
        },
    ];
    assert_eq!(edb::Database::create(&path_str, &fields), 0);

    // Seed 2 records directly via edb::Database
    {
        let mut db = edb::Database::default();
        assert_eq!(db.open(&path_str, "", false, 0, "", &[]), 0);
        assert_eq!(db.append_blank(), 0);
        assert_eq!(db.write_field_raw(0, b"Alice", None), 0);
        assert_eq!(db.write_field_raw(1, &28i32.to_le_bytes(), None), 0);
        assert_eq!(db.write_field_raw(2, &95.5f64.to_le_bytes(), None), 0);
        assert_eq!(db.write_field_raw(3, &[1u8], None), 0);

        assert_eq!(db.append_blank(), 0);
        assert_eq!(db.write_field_raw(0, "李四".as_bytes(), None), 0);
        assert_eq!(db.write_field_raw(1, &35i32.to_le_bytes(), None), 0);
        assert_eq!(db.write_field_raw(2, &88.0f64.to_le_bytes(), None), 0);
        assert_eq!(db.write_field_raw(3, &[0u8], None), 0);
        db.close();
    }

    unsafe {
        let fid = 0x7401u32;
        let dbp_uid = 0x002B_0001u32;
        let ds_uid = 0x0029_0020u32;

        let props = DBProviderProps {
            bin_mode: 0,
            db_file: path_str.clone(),
            password: String::new(),
        };
        let mut wr = PropWriter::new();
        props.save(&mut wr);
        let mut blob = wr.into_bytes();

        let h_dbp = create_dbprovider(
            blob.as_mut_ptr(),
            blob.len() as i32,
            0,
            host.host_hwnd,
            4001,
            ptr::null_mut(),
            0,
            0,
            24,
            24,
            fid,
            dbp_uid,
            ptr::null_mut(),
            0,
        );
        assert_ne!(h_dbp, 0);
        let dbp_hwnd = ui_host::get_hwnd_of_cwnd_object(h_dbp);
        let dbp_name = CString::new("DBP_E2E_TEST").unwrap();
        w32::SendMessageW(dbp_hwnd, WM_EL_SET_UNIT_NAME, dbp_name.as_ptr() as usize, 0);

        // Bind live DataSrc to "DBP_E2E_TEST"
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
            4002,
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
        let mut pv = UnitPropertyValue::zeroed();
        pv.text = dbp_name.as_ptr() as *mut c_char;
        ds_set(h_ds, 0, &mut pv, ptr::null_mut());

        let ds_ref = UnitRef {
            form_id: fid,
            unit_id: ds_uid,
        };

        // 1 fixed header row + 2 data rows, 4 columns
        assert_eq!(data_src::ds_get_row_count(ds_ref), 3);
        assert_eq!(data_src::ds_get_col_count(ds_ref), 4);
        assert_eq!(data_src::ds_get_fixed_row_count(ds_ref), 1);

        // Header row (1-based row 1)
        assert_eq!(data_src::ds_get_text(ds_ref, 1, 1), "姓名");
        assert_eq!(data_src::ds_get_text(ds_ref, 1, 2), "年龄");
        assert_eq!(data_src::ds_get_text(ds_ref, 1, 3), "分数");
        assert_eq!(data_src::ds_get_text(ds_ref, 1, 4), "活跃");

        // Data rows (1-based rows 2 and 3)
        assert_eq!(data_src::ds_get_text(ds_ref, 2, 1), "Alice");
        assert_eq!(data_src::ds_get_text(ds_ref, 2, 2), "28");
        assert_eq!(data_src::ds_get_text(ds_ref, 2, 3), "95.5");
        assert_eq!(data_src::ds_get_text(ds_ref, 2, 4), "真");

        assert_eq!(data_src::ds_get_text(ds_ref, 3, 1), "李四");
        assert_eq!(data_src::ds_get_text(ds_ref, 3, 2), "35");
        assert_eq!(data_src::ds_get_text(ds_ref, 3, 4), "假");

        // Mutate row 2 via DataSrc + Append a 3rd record + verify persistence on disk
        data_src::ds_set_text(ds_ref, 2, 1, "王五");
        data_src::ds_set_text(ds_ref, 2, 2, "42");
        assert_eq!(data_src::ds_get_text(ds_ref, 2, 1), "王五");
        assert_eq!(data_src::ds_get_text(ds_ref, 2, 2), "42");

        assert!(data_src::ds_append_row(ds_ref, Some(1)));
        assert_eq!(data_src::ds_get_row_count(ds_ref), 4);
        data_src::ds_set_text(ds_ref, 4, 1, "新记录");

        let hg = get_all_property_data_dbprovider(h_dbp);
        assert!(!hg.is_null());
        w32::GlobalFree(hg);

        w32::DestroyWindow(ds_hwnd);
        w32::DestroyWindow(dbp_hwnd);
    }

    // Re-open raw .edb file and confirm mutations persisted!
    {
        let mut db = edb::Database::default();
        assert_eq!(db.open(&path_str, "", false, 0, "", &[]), 0);
        assert_eq!(db.record_count(), 3);
        let r0_name = db.read_field_raw(0, Some(0)).unwrap();
        assert_eq!(String::from_utf8_lossy(&r0_name).trim_end_matches('\0'), "王五");
        let r0_age = db.read_field_raw(1, Some(0)).unwrap();
        assert_eq!(i32::from_le_bytes([r0_age[0], r0_age[1], r0_age[2], r0_age[3]]), 42);
        let r2_name = db.read_field_raw(0, Some(2)).unwrap();
        assert_eq!(String::from_utf8_lossy(&r2_name).trim_end_matches('\0'), "新记录");
        db.close();
    }

    let _ = std::fs::remove_file(&path);
}
