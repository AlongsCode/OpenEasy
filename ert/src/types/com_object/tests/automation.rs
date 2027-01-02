//! Variant 生命周期、SafeArray 与实机 COM Automation 集成测试。

use core::ffi::c_void;
use core::mem::size_of;
use std::ffi::CString;

use edk::abi::MDataInf;

use crate::types::variant::{ensure_host_api, ffi};

use super::{
    mk_bool, mk_com_arg, mk_double, mk_int, mk_text, mk_var_arg, mock_com_heap_notify,
    take_text_ret, RestoreNotify,
};

#[test]
fn variant_full_lifecycle_and_safearray() {
    let _lock = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
    let _restore = RestoreNotify(edk::host::get_notify_sys());
    edk::host::set_notify_sys(Some(mock_com_heap_notify));

    #[cfg(target_pointer_width = "32")]
    assert_eq!(size_of::<ffi::EasyVariantStorage>(), 16);
    #[cfg(target_pointer_width = "64")]
    assert_eq!(size_of::<ffi::EasyVariantStorage>(), 32);

    ensure_host_api();
    let mut registered: ffi::EasyComHostApi = unsafe { core::mem::zeroed() };
    unsafe { ffi::easy_com_variant_get_host_api(&mut registered) };
    assert_eq!(registered.abi_version, ffi::EASY_COM_HOST_API_VERSION);
    assert_eq!(
        registered.struct_size as usize,
        size_of::<ffi::EasyComHostApi>()
    );
    assert!(registered.krnl_malloc.is_some());
    assert!(registered.decode_picture_handle.is_some());

    unsafe {
        let mut v: ffi::EasyVariantStorage = core::mem::zeroed();
        let mut ret = MDataInf::zeroed();

        // Initially empty -> GetType() == 0
        let mut a_type = [mk_var_arg(&mut v)];
        (crate::commands::win32_com::CLASS_VARIANT_FN_VARIANT_GET_TYPE.func)(
            &mut ret,
            1,
            a_type.as_mut_ptr(),
        );
        assert_eq!({ ret.value.int_val }, 0);

        // Set text -> GetType == 2, GetText == "测试变体型"
        let c_txt = CString::new("测试变体型").unwrap();
        let mut a_set = [mk_var_arg(&mut v), mk_text(&c_txt)];
        ret = MDataInf::zeroed();
        (crate::commands::win32_com::CLASS_VARIANT_FN_VARIANT_SET.func)(
            &mut ret,
            2,
            a_set.as_mut_ptr(),
        );
        assert_eq!({ ret.value.bool_val }, 1);

        ret = MDataInf::zeroed();
        let mut a_g = [mk_var_arg(&mut v)];
        (crate::commands::win32_com::CLASS_VARIANT_FN_VARIANT_GET_TYPE.func)(
            &mut ret,
            1,
            a_g.as_mut_ptr(),
        );
        assert_eq!({ ret.value.int_val }, 2);

        ret = MDataInf::zeroed();
        let mut a_gt = [mk_var_arg(&mut v)];
        (crate::commands::win32_com::CLASS_VARIANT_FN_VARIANT_GET_TEXT.func)(
            &mut ret,
            1,
            a_gt.as_mut_ptr(),
        );
        assert_eq!(take_text_ret(&ret), "测试变体型");

        // Set numeric -> GetNum
        let mut a_num = [mk_var_arg(&mut v), mk_double(42.5)];
        ret = MDataInf::zeroed();
        (crate::commands::win32_com::CLASS_VARIANT_FN_VARIANT_SET.func)(
            &mut ret,
            2,
            a_num.as_mut_ptr(),
        );
        assert_eq!({ ret.value.bool_val }, 1);
        ret = MDataInf::zeroed();
        let mut a_gn = [mk_var_arg(&mut v)];
        (crate::commands::win32_com::CLASS_VARIANT_FN_VARIANT_GET_NUM.func)(
            &mut ret,
            1,
            a_gn.as_mut_ptr(),
        );
        let d1 = ret.value.double_val;
        assert!((d1 - 42.5).abs() < 1e-9);

        // Copy to v2 & verify value preserved
        let mut v2: ffi::EasyVariantStorage = core::mem::zeroed();
        let mut a_cp = [mk_var_arg(&mut v2), mk_var_arg(&mut v)];
        ret = MDataInf::zeroed();
        (crate::commands::win32_com::CLASS_VARIANT_FN_VARIANT_COPY.func)(
            &mut ret,
            2,
            a_cp.as_mut_ptr(),
        );
        ret = MDataInf::zeroed();
        let mut a_gn2 = [mk_var_arg(&mut v2)];
        (crate::commands::win32_com::CLASS_VARIANT_FN_VARIANT_GET_NUM.func)(
            &mut ret,
            1,
            a_gn2.as_mut_ptr(),
        );
        let d2 = ret.value.double_val;
        assert!((d2 - 42.5).abs() < 1e-9);

        // Set bool -> GetBool
        let mut a_b = [mk_var_arg(&mut v), mk_bool(true)];
        ret = MDataInf::zeroed();
        (crate::commands::win32_com::CLASS_VARIANT_FN_VARIANT_SET.func)(
            &mut ret,
            2,
            a_b.as_mut_ptr(),
        );
        ret = MDataInf::zeroed();
        let mut a_gb = [mk_var_arg(&mut v)];
        (crate::commands::win32_com::CLASS_VARIANT_FN_VARIANT_GET_BOOL.func)(
            &mut ret,
            1,
            a_gb.as_mut_ptr(),
        );
        assert_eq!({ ret.value.bool_val }, 1);

        // CreateArray (type 10 = Variant array, len 3) -> 1-based Set & GetText & GetCount
        let mut a_arr = [mk_var_arg(&mut v), mk_int(10), mk_int(3)];
        ret = MDataInf::zeroed();
        (crate::commands::win32_com::CLASS_VARIANT_FN_VARIANT_CREATE_ARRAY.func)(
            &mut ret,
            3,
            a_arr.as_mut_ptr(),
        );
        assert_eq!({ ret.value.bool_val }, 1);

        ret = MDataInf::zeroed();
        let mut a_cnt = [mk_var_arg(&mut v)];
        (crate::commands::win32_com::CLASS_VARIANT_FN_VARIANT_GET_COUNT.func)(
            &mut ret,
            1,
            a_cnt.as_mut_ptr(),
        );
        assert_eq!({ ret.value.int_val }, 3);

        let e1 = CString::new("alpha").unwrap();
        let e2 = CString::new("中文二").unwrap();
        let mut a_s1 = [mk_var_arg(&mut v), mk_text(&e1), mk_int(1)];
        let mut a_s2 = [mk_var_arg(&mut v), mk_text(&e2), mk_int(2)];
        (crate::commands::win32_com::CLASS_VARIANT_FN_VARIANT_SET.func)(
            &mut ret,
            3,
            a_s1.as_mut_ptr(),
        );
        assert_eq!({ ret.value.bool_val }, 1);
        (crate::commands::win32_com::CLASS_VARIANT_FN_VARIANT_SET.func)(
            &mut ret,
            3,
            a_s2.as_mut_ptr(),
        );
        assert_eq!({ ret.value.bool_val }, 1);

        let mut a_r2 = [mk_var_arg(&mut v), mk_int(2)];
        ret = MDataInf::zeroed();
        (crate::commands::win32_com::CLASS_VARIANT_FN_VARIANT_GET_TEXT.func)(
            &mut ret,
            2,
            a_r2.as_mut_ptr(),
        );
        assert_eq!(take_text_ret(&ret), "中文二");

        // CreateArray of BYTE (type 1) -> GetBin returns raw byte slice
        let mut a_ba = [mk_var_arg(&mut v), mk_int(1), mk_int(4)];
        ret = MDataInf::zeroed();
        (crate::commands::win32_com::CLASS_VARIANT_FN_VARIANT_CREATE_ARRAY.func)(
            &mut ret,
            3,
            a_ba.as_mut_ptr(),
        );
        assert_eq!({ ret.value.bool_val }, 1);
        for i in 1..=4i32 {
            let mut a_si = [mk_var_arg(&mut v), mk_int(i * 10), mk_int(i)];
            (crate::commands::win32_com::CLASS_VARIANT_FN_VARIANT_SET.func)(
                &mut ret,
                3,
                a_si.as_mut_ptr(),
            );
            assert_eq!({ ret.value.bool_val }, 1);
        }
        let mut a_gbin = [mk_var_arg(&mut v)];
        ret = MDataInf::zeroed();
        (crate::commands::win32_com::CLASS_VARIANT_FN_VARIANT_GET_BIN.func)(
            &mut ret,
            1,
            a_gbin.as_mut_ptr(),
        );
        let bin = edk::marshal::bin_to_slice(ret.value.bin_ptr).to_vec();
        if !ret.value.bin_ptr.is_null() {
            edk::host::free(ret.value.bin_ptr as *mut c_void);
        }
        assert_eq!(bin, vec![10u8, 20, 30, 40]);

        // Clear both variants
        let mut a_clr1 = [mk_var_arg(&mut v)];
        let mut a_clr2 = [mk_var_arg(&mut v2)];
        (crate::commands::win32_com::CLASS_VARIANT_FN_VARIANT_CLEAR.func)(
            &mut ret,
            1,
            a_clr1.as_mut_ptr(),
        );
        (crate::commands::win32_com::CLASS_VARIANT_FN_VARIANT_CLEAR.func)(
            &mut ret,
            1,
            a_clr2.as_mut_ptr(),
        );
    }
}

#[test]
fn com_live_scripting_dictionary() {
    let _lock = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
    let _restore = RestoreNotify(edk::host::get_notify_sys());
    edk::host::set_notify_sys(Some(mock_com_heap_notify));

    unsafe {
        let mut dict: ffi::EasyComObjectStorage = core::mem::zeroed();
        let mut ret = MDataInf::zeroed();

        // Create("Scripting.Dictionary")
        let prog_id = CString::new("Scripting.Dictionary").unwrap();
        let mut a_create = [mk_com_arg(&mut dict), mk_text(&prog_id)];
        (crate::commands::win32_com::CLASS_COM_OBJECT_FN_OBJ_CREATE_OBJECT.func)(
            &mut ret,
            2,
            a_create.as_mut_ptr(),
        );
        assert_eq!({ ret.value.bool_val }, 1, "Create Scripting.Dictionary failed");

        // IsEmpty() == false
        let mut a_emp = [mk_com_arg(&mut dict)];
        ret = MDataInf::zeroed();
        (crate::commands::win32_com::CLASS_COM_OBJECT_FN_OBJ_IS_EMPTY.func)(
            &mut ret,
            1,
            a_emp.as_mut_ptr(),
        );
        assert_eq!({ ret.value.bool_val }, 0);

        // Copy + IsEqual == true
        let mut dict2: ffi::EasyComObjectStorage = core::mem::zeroed();
        let mut a_cp = [mk_com_arg(&mut dict2), mk_com_arg(&mut dict)];
        (crate::commands::win32_com::CLASS_COM_OBJECT_FN_OBJ_COPY.func)(
            &mut ret,
            2,
            a_cp.as_mut_ptr(),
        );
        let mut a_eq = [mk_com_arg(&mut dict), mk_com_arg(&mut dict2)];
        ret = MDataInf::zeroed();
        (crate::commands::win32_com::CLASS_COM_OBJECT_FN_OBJ_IS_EQUAL.func)(
            &mut ret,
            2,
            a_eq.as_mut_ptr(),
        );
        assert_eq!({ ret.value.bool_val }, 1);

        // Method("Add", "k1", "你好COM")
        let m_add = CString::new("Add").unwrap();
        let k1 = CString::new("k1").unwrap();
        let v1 = CString::new("你好COM").unwrap();
        let mut a_add = [
            mk_com_arg(&mut dict),
            mk_text(&m_add),
            mk_text(&k1),
            mk_text(&v1),
        ];
        ret = MDataInf::zeroed();
        (crate::commands::win32_com::CLASS_COM_OBJECT_FN_OBJ_RUN_METHOD.func)(
            &mut ret,
            4,
            a_add.as_mut_ptr(),
        );

        // GetErrorText() == ""
        let mut a_err = [mk_com_arg(&mut dict)];
        ret = MDataInf::zeroed();
        (crate::commands::win32_com::CLASS_COM_OBJECT_FN_GET_ERROR_TEXT.func)(
            &mut ret,
            1,
            a_err.as_mut_ptr(),
        );
        assert_eq!(take_text_ret(&ret), "");

        // GetTextProperty("Item", "k1") == "你好COM"
        let p_item = CString::new("Item").unwrap();
        let mut a_read = [mk_com_arg(&mut dict), mk_text(&p_item), mk_text(&k1)];
        ret = MDataInf::zeroed();
        (crate::commands::win32_com::CLASS_COM_OBJECT_FN_OBJ_GET_TEXT_PROPERTY.func)(
            &mut ret,
            3,
            a_read.as_mut_ptr(),
        );
        assert_eq!(take_text_ret(&ret), "你好COM");

        // SetProperty("Item", "k1", "updated-值")
        let v2 = CString::new("updated-值").unwrap();
        let mut a_write = [
            mk_com_arg(&mut dict),
            mk_text(&p_item),
            mk_text(&k1),
            mk_text(&v2),
        ];
        ret = MDataInf::zeroed();
        (crate::commands::win32_com::CLASS_COM_OBJECT_FN_OBJ_SET_PROPERTY.func)(
            &mut ret,
            4,
            a_write.as_mut_ptr(),
        );
        assert_eq!({ ret.value.bool_val }, 1);

        // Read back via GetTextProperty AND GetProperty (Variant)
        let mut a_read2 = [mk_com_arg(&mut dict), mk_text(&p_item), mk_text(&k1)];
        ret = MDataInf::zeroed();
        (crate::commands::win32_com::CLASS_COM_OBJECT_FN_OBJ_GET_TEXT_PROPERTY.func)(
            &mut ret,
            3,
            a_read2.as_mut_ptr(),
        );
        assert_eq!(take_text_ret(&ret), "updated-值");

        let mut a_read_var = [mk_com_arg(&mut dict), mk_text(&p_item), mk_text(&k1)];
        ret = MDataInf::zeroed();
        (crate::commands::win32_com::CLASS_COM_OBJECT_FN_OBJ_GET_PROPERTY.func)(
            &mut ret,
            3,
            a_read_var.as_mut_ptr(),
        );
        let ret_var_ptr = ret.value.compound_data as *mut ffi::EasyVariantStorage;
        assert!(!ret_var_ptr.is_null());
        let mut v_txt_ret = MDataInf::zeroed();
        let mut a_vt = [mk_var_arg(&mut *ret_var_ptr)];
        (crate::commands::win32_com::CLASS_VARIANT_FN_VARIANT_GET_TEXT.func)(
            &mut v_txt_ret,
            1,
            a_vt.as_mut_ptr(),
        );
        assert_eq!(take_text_ret(&v_txt_ret), "updated-值");
        let mut a_vclr = [mk_var_arg(&mut *ret_var_ptr)];
        (crate::commands::win32_com::CLASS_VARIANT_FN_VARIANT_CLEAR.func)(
            &mut v_txt_ret,
            1,
            a_vclr.as_mut_ptr(),
        );
        edk::host::free(ret_var_ptr as *mut c_void);

        // GetNumProperty("Count") == 1.0
        let p_cnt = CString::new("Count").unwrap();
        let mut a_cnt = [mk_com_arg(&mut dict), mk_text(&p_cnt)];
        ret = MDataInf::zeroed();
        (crate::commands::win32_com::CLASS_COM_OBJECT_FN_OBJ_GET_NUM_PROPERTY.func)(
            &mut ret,
            2,
            a_cnt.as_mut_ptr(),
        );
        let cnt_d = ret.value.double_val;
        assert!((cnt_d - 1.0).abs() < 1e-9);

        // RunBoolMethod("Exists", "k1") == true, ("Exists", "missing") == false
        let m_ex = CString::new("Exists").unwrap();
        let k_miss = CString::new("missing").unwrap();
        let mut a_ex1 = [mk_com_arg(&mut dict), mk_text(&m_ex), mk_text(&k1)];
        ret = MDataInf::zeroed();
        (crate::commands::win32_com::CLASS_COM_OBJECT_FN_OBJ_RUN_BOOL_METHOD.func)(
            &mut ret,
            3,
            a_ex1.as_mut_ptr(),
        );
        assert_eq!({ ret.value.bool_val }, 1);

        let mut a_ex2 = [mk_com_arg(&mut dict), mk_text(&m_ex), mk_text(&k_miss)];
        ret = MDataInf::zeroed();
        (crate::commands::win32_com::CLASS_COM_OBJECT_FN_OBJ_RUN_BOOL_METHOD.func)(
            &mut ret,
            3,
            a_ex2.as_mut_ptr(),
        );
        assert_eq!({ ret.value.bool_val }, 0);

        // RunVariantMethod("Keys") -> Variant array of length 1 containing "k1"
        let m_keys = CString::new("Keys").unwrap();
        let mut a_keys = [mk_com_arg(&mut dict), mk_text(&m_keys)];
        ret = MDataInf::zeroed();
        (crate::commands::win32_com::CLASS_COM_OBJECT_FN_RUN_VARIANT_METHOD.func)(
            &mut ret,
            2,
            a_keys.as_mut_ptr(),
        );
        let keys_var = ret.value.compound_data as *mut ffi::EasyVariantStorage;
        assert!(!keys_var.is_null());
        let mut k_cnt = MDataInf::zeroed();
        let mut a_kc = [mk_var_arg(&mut *keys_var)];
        (crate::commands::win32_com::CLASS_VARIANT_FN_VARIANT_GET_COUNT.func)(
            &mut k_cnt,
            1,
            a_kc.as_mut_ptr(),
        );
        assert_eq!({ k_cnt.value.int_val }, 1);

        let mut k_first = MDataInf::zeroed();
        let mut a_kf = [mk_var_arg(&mut *keys_var), mk_int(1)];
        (crate::commands::win32_com::CLASS_VARIANT_FN_VARIANT_GET_TEXT.func)(
            &mut k_first,
            2,
            a_kf.as_mut_ptr(),
        );
        assert_eq!(take_text_ret(&k_first), "k1");

        let mut a_kclr = [mk_var_arg(&mut *keys_var)];
        (crate::commands::win32_com::CLASS_VARIANT_FN_VARIANT_CLEAR.func)(
            &mut k_cnt,
            1,
            a_kclr.as_mut_ptr(),
        );
        edk::host::free(keys_var as *mut c_void);

        // Nonexistent property -> GetErrorText() non-empty
        let p_bad = CString::new("__NoSuchProperty__").unwrap();
        let mut a_bad = [mk_com_arg(&mut dict), mk_text(&p_bad)];
        ret = MDataInf::zeroed();
        (crate::commands::win32_com::CLASS_COM_OBJECT_FN_OBJ_GET_TEXT_PROPERTY.func)(
            &mut ret,
            2,
            a_bad.as_mut_ptr(),
        );
        let _ = take_text_ret(&ret);
        let mut a_err2 = [mk_com_arg(&mut dict)];
        ret = MDataInf::zeroed();
        (crate::commands::win32_com::CLASS_COM_OBJECT_FN_GET_ERROR_TEXT.func)(
            &mut ret,
            1,
            a_err2.as_mut_ptr(),
        );
        assert!(!take_text_ret(&ret).is_empty());

        // Clear both objects -> IsEmpty() == true
        let mut a_c1 = [mk_com_arg(&mut dict)];
        let mut a_c2 = [mk_com_arg(&mut dict2)];
        (crate::commands::win32_com::CLASS_COM_OBJECT_FN_OBJ_CLEAR.func)(
            &mut ret,
            1,
            a_c1.as_mut_ptr(),
        );
        (crate::commands::win32_com::CLASS_COM_OBJECT_FN_OBJ_CLEAR.func)(
            &mut ret,
            1,
            a_c2.as_mut_ptr(),
        );
        let mut a_emp2 = [mk_com_arg(&mut dict)];
        ret = MDataInf::zeroed();
        (crate::commands::win32_com::CLASS_COM_OBJECT_FN_OBJ_IS_EMPTY.func)(
            &mut ret,
            1,
            a_emp2.as_mut_ptr(),
        );
        assert_eq!({ ret.value.bool_val }, 1);
    }
}
