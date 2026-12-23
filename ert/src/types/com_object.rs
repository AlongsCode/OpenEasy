//! 数据类型 47「对象」 (ComObject) — Thin Rust FFI shim over `krnln_com_variant.lib`.
//! All Windows COM Automation (`IDispatch` / `ITypeInfo` / `ITypeComp` / `ByRef` /
//! `EXCEPINFO` / `IPicture` / `IFont` / `QueryInterface`) logic lives in the C++20
//! static library `ert/native/com_variant/` (compiled only on Windows when
//! `feature = "ert"` is disabled).

use edk::abi::*;

#[cfg(not(windows))]
use crate::runtime::value;

#[cfg(windows)]
use crate::types::variant::{args_ptr, ensure_host_api, ffi};

#[cfg(target_pointer_width = "64")]
const COM_OBJ_ELEM_DT: DataType = SDT_INT64;
#[cfg(target_pointer_width = "32")]
const COM_OBJ_ELEM_DT: DataType = SDT_INT;

static ELEMENTS: [LibDataTypeElement; 2] = [
    edk::edk_struct_field!(
        "指针",
        "UnknownPtr",
        COM_OBJ_ELEM_DT,
        "本成员为指向对象的 Unknown 指针",
        ElementState::HIDDEN,
        0
    ),
    edk::edk_struct_field!("辅助数据", "data", COM_OBJ_ELEM_DT, "", ElementState::HIDDEN, 0),
];

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(47);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("对象"),
    eg_name: edk::cstr!("ComObject"),
    explain: edk::cstr!(
        "提供对微软公司 COM 对象的支持，注意对象在超出其作用域后会自动被释放，例如：假设对象存在于子程序局部变量中，当子程序调用退出时，该对象会被自动释放"
    ),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState::OS_WIN,
    unit_bmp_id: 0,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 0,
    property_begin: core::ptr::null(),
    get_interface: None,
    element_count: 2,
    element_begin: ELEMENTS.as_ptr(),
};

// All 27 `对象` Member Method Entry Points (`582..607, 621`)

pub(crate) fn run_com(ret: *mut MDataInf, args: &[MDataInf], ret_dt: DataType, mode: i32) {
    #[cfg(windows)]
    {
        ensure_host_api();
        unsafe { ffi::easy_com_cmd_invoke(ret, args.len() as i32, args_ptr(args), ret_dt, mode) };
    }
    #[cfg(not(windows))]
    {
        let _ = (args, mode);
        match ret_dt {
            SDT_TEXT => value::write_text(ret, ""),
            SDT_DOUBLE => value::write_double(ret, 0.0),
            SDT_BOOL => value::write_bool(ret, false),
            SDT_DATE_TIME => value::write_date(ret, crate::types::variant::MIN_OLE_DATE),
            _ => value::write_null(ret),
        }
    }
}

crate::__krnln_com_var_shims! {
    com_copy                => easy_com_cmd_copy,                fallback: |r| value::write_null(r);
    com_create_object       => easy_com_cmd_create_object,       fallback: |r| value::write_bool(r, false);
    com_get_object          => easy_com_cmd_get_object,          fallback: |r| value::write_bool(r, false);
    com_clear               => easy_com_cmd_clear,               fallback: |r| value::write_null(r);
    com_is_empty            => easy_com_cmd_is_empty,            fallback: |r| value::write_bool(r, true);
    com_is_equal            => easy_com_cmd_is_equal,            fallback: |r| value::write_bool(r, false);
    com_create_pic_disp_obj => easy_com_cmd_create_pic_disp_obj, fallback: |r| value::write_bool(r, false);
    com_create_font_disp_obj => easy_com_cmd_create_font_disp_obj, fallback: |r| value::write_bool(r, false);
    com_get_pic             => easy_com_cmd_get_pic,             fallback: |r| value::write_bytes(r, &[]);
    com_get_font            => easy_com_cmd_get_font,            fallback: |r| value::write_null(r);
    com_get_error_text      => easy_com_cmd_get_error_text,      fallback: |r| value::write_text(r, "");
    com_view_obj_inf        => easy_com_cmd_view_obj_inf,        fallback: |r| value::write_null(r);
    com_query_interface     => easy_com_cmd_query_interface,     fallback: |r| value::write_bool(r, false);
}

// Unit Tests (Live COM Automation, Variant/SafeArray, Picture/Font, Win32 Slot)

#[cfg(all(test, windows))]
mod tests {
    use super::*;
    use core::ffi::{c_char, c_void, CStr};
    use core::mem::size_of;
    use core::ptr;
    use std::ffi::CString;

    use crate::runtime::value;
    #[cfg(feature = "win32-provider")]
    use crate::types::variant::resolved_win32_type;
    use crate::types::variant::{
        is_com_object_type, is_variant_type, TYPE_COM_OBJECT, TYPE_FONT, TYPE_VARIANT,
    };

    #[link(name = "kernel32")]
    extern "system" {
        fn GetProcessHeap() -> Handle;
        fn HeapAlloc(h_heap: Handle, dw_flags: u32, dw_bytes: usize) -> *mut c_void;
        fn HeapReAlloc(
            h_heap: Handle,
            dw_flags: u32,
            lp_mem: *mut c_void,
            dw_bytes: usize,
        ) -> *mut c_void;
        fn HeapFree(h_heap: Handle, dw_flags: u32, lp_mem: *mut c_void) -> i32;
    }

    unsafe extern "system" fn mock_com_heap_notify(
        msg: NotifySys,
        p1: NotifyParam,
        p2: NotifyParam,
    ) -> NotifyRet {
        const HEAP_ZERO_MEMORY: u32 = 0x0000_0008;
        match msg {
            NotifySys::NRS_MALLOC => {
                HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, p1.max(1)) as usize as NotifyRet
            }
            NotifySys::NRS_MREALLOC => {
                let p = if p1 == 0 {
                    HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, p2.max(1))
                } else {
                    HeapReAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, p1 as *mut c_void, p2.max(1))
                };
                p as usize as NotifyRet
            }
            NotifySys::NRS_MFREE => {
                if p1 != 0 {
                    HeapFree(GetProcessHeap(), 0, p1 as *mut c_void);
                }
                1
            }
            _ => 0,
        }
    }

    struct RestoreNotify(Option<PfnNotifySys>);
    impl Drop for RestoreNotify {
        fn drop(&mut self) {
            edk::host::set_notify_sys(self.0);
        }
    }

    struct ScopedVariant(ffi::EasyVariantStorage);
    impl ScopedVariant {
        fn new() -> Self {
            Self(unsafe { core::mem::zeroed() })
        }
    }
    impl Drop for ScopedVariant {
        fn drop(&mut self) {
            unsafe { ffi::easy_variant_clear(&mut self.0) };
        }
    }

    fn mk_com_arg(obj: &mut ffi::EasyComObjectStorage) -> MDataInf {
        let mut v = MDataValue::zeroed();
        v.compound_data = (obj as *mut ffi::EasyComObjectStorage) as *mut c_void;
        MDataInf {
            value: v,
            dt_data_type: TYPE_COM_OBJECT,
        }
    }

    fn mk_var_arg(var: &mut ffi::EasyVariantStorage) -> MDataInf {
        let mut v = MDataValue::zeroed();
        v.compound_data = (var as *mut ffi::EasyVariantStorage) as *mut c_void;
        MDataInf {
            value: v,
            dt_data_type: TYPE_VARIANT,
        }
    }

    fn mk_text(c: &CString) -> MDataInf {
        let mut v = MDataValue::zeroed();
        v.text_ptr = c.as_ptr() as *mut c_char;
        MDataInf {
            value: v,
            dt_data_type: SDT_TEXT,
        }
    }

    fn mk_int(n: i32) -> MDataInf {
        let mut v = MDataValue::zeroed();
        v.int_val = n;
        MDataInf {
            value: v,
            dt_data_type: SDT_INT,
        }
    }

    fn mk_double(d: f64) -> MDataInf {
        let mut v = MDataValue::zeroed();
        v.double_val = d;
        MDataInf {
            value: v,
            dt_data_type: SDT_DOUBLE,
        }
    }

    fn mk_bool(b: bool) -> MDataInf {
        let mut v = MDataValue::zeroed();
        v.bool_val = if b { 1 } else { 0 };
        MDataInf {
            value: v,
            dt_data_type: SDT_BOOL,
        }
    }

    unsafe fn take_text_ret(r: &MDataInf) -> String {
        if r.value.text_ptr.is_null() {
            return String::new();
        }
        let s = CStr::from_ptr(r.value.text_ptr).to_string_lossy().into_owned();
        edk::host::free(r.value.text_ptr as *mut c_void);
        s
    }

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

    #[test]
    fn com_ipicture_ifont_and_query_interface() {
        let _lock = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
        let _restore = RestoreNotify(edk::host::get_notify_sys());
        edk::host::set_notify_sys(Some(mock_com_heap_notify));

        unsafe {
            // 1a. Minimal valid 2x2 24-bpp BMP (handled by OleLoadPicture)
            let mut bmp: Vec<u8> = Vec::with_capacity(70);
            bmp.extend_from_slice(b"BM");
            bmp.extend_from_slice(&70u32.to_le_bytes()); // file size
            bmp.extend_from_slice(&0u32.to_le_bytes()); // reserved
            bmp.extend_from_slice(&54u32.to_le_bytes()); // pixel offset
            bmp.extend_from_slice(&40u32.to_le_bytes()); // DIB header size
            bmp.extend_from_slice(&2i32.to_le_bytes()); // width
            bmp.extend_from_slice(&2i32.to_le_bytes()); // height
            bmp.extend_from_slice(&1u16.to_le_bytes()); // planes
            bmp.extend_from_slice(&24u16.to_le_bytes()); // bpp
            bmp.extend_from_slice(&0u32.to_le_bytes()); // BI_RGB
            bmp.extend_from_slice(&16u32.to_le_bytes()); // image size
            bmp.extend_from_slice(&2835i32.to_le_bytes());
            bmp.extend_from_slice(&2835i32.to_le_bytes());
            bmp.extend_from_slice(&0u32.to_le_bytes());
            bmp.extend_from_slice(&0u32.to_le_bytes());
            bmp.extend_from_slice(&[0xFF, 0x00, 0x00, 0x00, 0xFF, 0x00, 0x00, 0x00]); // row 0
            bmp.extend_from_slice(&[0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00]); // row 1

            let mut bin_inf = MDataInf::zeroed();
            value::write_bytes(&mut bin_inf, &bmp);
            let bin_ptr = bin_inf.value.bin_ptr;
            assert!(!bin_ptr.is_null());

            let mut pic_obj: ffi::EasyComObjectStorage = core::mem::zeroed();
            let mut ret = MDataInf::zeroed();
            let mut a_pic = [mk_com_arg(&mut pic_obj), bin_inf];
            (crate::commands::win32_com::CLASS_COM_OBJECT_FN_OBJ_CREATE_PIC_DISP_OBJ.func)(
                &mut ret,
                2,
                a_pic.as_mut_ptr(),
            );
            edk::host::free(bin_ptr as *mut c_void);
            assert_eq!({ ret.value.bool_val }, 1, "CreatePicDispObj(BMP) failed");

            // GetPic roundtrip returns valid BMP starting with "BM"
            let mut a_gpic = [mk_com_arg(&mut pic_obj)];
            ret = MDataInf::zeroed();
            (crate::commands::win32_com::CLASS_COM_OBJECT_FN_OBJ_GET_PIC.func)(
                &mut ret,
                1,
                a_gpic.as_mut_ptr(),
            );
            let out_bmp = edk::marshal::bin_to_slice(ret.value.bin_ptr).to_vec();
            if !ret.value.bin_ptr.is_null() {
                edk::host::free(ret.value.bin_ptr as *mut c_void);
            }
            assert!(out_bmp.len() >= 54);
            assert_eq!(&out_bmp[..2], b"BM");

            let mut a_pclr = [mk_com_arg(&mut pic_obj)];
            (crate::commands::win32_com::CLASS_COM_OBJECT_FN_OBJ_CLEAR.func)(
                &mut ret,
                1,
                a_pclr.as_mut_ptr(),
            );

            // 1b. Minimal 1x1 PNG exercises `host_decode_picture_handle` fallback
            const PNG_1X1: &[u8] = &[
                0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A, 0x00, 0x00, 0x00, 0x0D, 0x49, 0x48,
                0x44, 0x52, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x08, 0x02, 0x00, 0x00,
                0x00, 0x90, 0x77, 0x53, 0xDE, 0x00, 0x00, 0x00, 0x0C, 0x49, 0x44, 0x41, 0x54, 0x08,
                0xD7, 0x63, 0xF8, 0xCF, 0xC0, 0x00, 0x00, 0x03, 0x01, 0x01, 0x00, 0x18, 0xDD, 0x8D,
                0xB0, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4E, 0x44, 0xAE, 0x42, 0x60, 0x82,
            ];
            let mut png_inf = MDataInf::zeroed();
            value::write_bytes(&mut png_inf, PNG_1X1);
            let png_ptr = png_inf.value.bin_ptr;
            assert!(!png_ptr.is_null());
            let mut a_png = [mk_com_arg(&mut pic_obj), png_inf];
            ret = MDataInf::zeroed();
            (crate::commands::win32_com::CLASS_COM_OBJECT_FN_OBJ_CREATE_PIC_DISP_OBJ.func)(
                &mut ret,
                2,
                a_png.as_mut_ptr(),
            );
            edk::host::free(png_ptr as *mut c_void);
            assert_eq!(
                { ret.value.bool_val },
                1,
                "CreatePicDispObj(PNG via host_decode_picture_handle) failed"
            );
            let mut a_pclr2 = [mk_com_arg(&mut pic_obj)];
            (crate::commands::win32_com::CLASS_COM_OBJECT_FN_OBJ_CLEAR.func)(
                &mut ret,
                1,
                a_pclr2.as_mut_ptr(),
            );

            // 2. CreateFontDispObj + GetFont + QueryInterface
            let face_c = CString::new("Arial").unwrap();
            let mut f_in = ffi::EasyFontData {
                orient: 0,
                bold: 1,
                italic: 1,
                strikeout: 0,
                underline: 1,
                points: 14,
                face_name: face_c.as_ptr() as *mut c_char,
            };
            let mut f_val = MDataValue::zeroed();
            f_val.compound_data = (&mut f_in as *mut ffi::EasyFontData) as *mut c_void;

            let mut font_obj: ffi::EasyComObjectStorage = core::mem::zeroed();
            let mut a_font = [
                mk_com_arg(&mut font_obj),
                MDataInf {
                    value: f_val,
                    dt_data_type: TYPE_FONT,
                },
            ];
            ret = MDataInf::zeroed();
            (crate::commands::win32_com::CLASS_COM_OBJECT_FN_OBJ_CREATE_FONT_DISP_OBJ.func)(
                &mut ret,
                2,
                a_font.as_mut_ptr(),
            );
            assert_eq!({ ret.value.bool_val }, 1, "CreateFontDispObj failed");

            let mut a_gfont = [mk_com_arg(&mut font_obj)];
            ret = MDataInf::zeroed();
            (crate::commands::win32_com::CLASS_COM_OBJECT_FN_OBJ_GET_FONT.func)(
                &mut ret,
                1,
                a_gfont.as_mut_ptr(),
            );
            let f_ptr = ret.value.compound_data;
            assert!(!f_ptr.is_null());
            let f_out = *(f_ptr as *const ffi::EasyFontData);
            assert_eq!(f_out.points, 14);
            assert_eq!(f_out.bold, 1);
            assert_eq!(f_out.italic, 1);
            assert_eq!(f_out.underline, 1);
            if !f_out.face_name.is_null() {
                edk::host::free(f_out.face_name as *mut c_void);
            }
            edk::host::free(f_ptr);

            // QueryInterface for IDispatch
            let mut qi_obj: ffi::EasyComObjectStorage = core::mem::zeroed();
            let iid_disp = CString::new("{00020400-0000-0000-C000-000000000046}").unwrap();
            let mut a_qi = [
                mk_com_arg(&mut qi_obj),
                mk_com_arg(&mut font_obj),
                mk_text(&iid_disp),
            ];
            ret = MDataInf::zeroed();
            (crate::commands::win32_com::CLASS_COM_OBJECT_FN_QUERY_INTERFACE.func)(
                &mut ret,
                3,
                a_qi.as_mut_ptr(),
            );
            assert_eq!({ ret.value.bool_val }, 1, "QueryInterface(IDispatch) failed");

            let mut a_qclr = [mk_com_arg(&mut qi_obj)];
            let mut a_fclr = [mk_com_arg(&mut font_obj)];
            (crate::commands::win32_com::CLASS_COM_OBJECT_FN_OBJ_CLEAR.func)(
                &mut ret,
                1,
                a_qclr.as_mut_ptr(),
            );
            (crate::commands::win32_com::CLASS_COM_OBJECT_FN_OBJ_CLEAR.func)(
                &mut ret,
                1,
                a_fclr.as_mut_ptr(),
            );
        }
    }

    #[test]
    fn com_and_variant_recognize_win32_provider_slot_types_without_false_positives() {
        let _lock = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
        let _restore = RestoreNotify(edk::host::get_notify_sys());
        edk::host::set_notify_sys(Some(mock_com_heap_notify));

        let make_lib = |guid: *const c_char| LibInfo {
            lib_format_ver: LIB_FORMAT_VER,
            guid,
            major_version: 1,
            minor_version: 0,
            build_number: 0,
            rq_sys_major_ver: 6,
            rq_sys_minor_ver: 0,
            rq_sys_krnl_lib_major_ver: 1,
            rq_sys_krnl_lib_minor_ver: 0,
            name: edk::cstr!("MockLib"),
            language: Lang::UTF8,
            explain: ptr::null(),
            state: LibState::OS_WIN,
            author: ptr::null(),
            zip_code: ptr::null(),
            address: ptr::null(),
            photo: ptr::null(),
            fax: ptr::null(),
            email: ptr::null(),
            home_page: ptr::null(),
            other: ptr::null(),
            data_type_count: 0,
            data_type: ptr::null(),
            category_count: 0,
            category: ptr::null(),
            cmd_count: 0,
            begin_cmd_info: ptr::null(),
            cmds_func: ptr::null(),
            run_addin_fn: None,
            addin_fn_info: ptr::null(),
            notify: None,
            super_template: None,
            super_template_info: ptr::null(),
            lib_const_count: 0,
            lib_const: ptr::null(),
            depend_files: ptr::null(),
        };

        let ert_lib = make_lib(edk::cstr!("87258059a3ac402492c639ed2c6c1fa3"));
        let third_lib = make_lib(edk::cstr!("11111111111111111111111111111111"));
        let win32_lib = make_lib(edk::cstr!("207b557719734aceb6554da832b44d7e"));
        let libs = [
            (&ert_lib as *const LibInfo) as usize,
            (&third_lib as *const LibInfo) as usize,
            (&win32_lib as *const LibInfo) as usize,
        ];

        #[cfg(feature = "win32-provider")]
        const WIN32_FONT_DT: DataType = 0x0003_0004;
        const WIN32_COM_DT: DataType = 0x0003_0030;
        const WIN32_VAR_DT: DataType = 0x0003_0031;
        const THIRD_COM_DT: DataType = 0x0002_0030;
        const THIRD_VAR_DT: DataType = 0x0002_0031;

        crate::runtime::core_app::with_test_libraries(&libs, || unsafe {
            assert!(is_com_object_type(TYPE_COM_OBJECT));
            assert!(is_com_object_type(WIN32_COM_DT));
            assert!(!is_com_object_type(THIRD_COM_DT));
            assert!(!is_com_object_type(WIN32_VAR_DT));

            assert!(is_variant_type(TYPE_VARIANT));
            assert!(is_variant_type(WIN32_VAR_DT));
            assert!(!is_variant_type(THIRD_VAR_DT));
            assert!(!is_variant_type(WIN32_COM_DT));

            #[cfg(feature = "win32-provider")]
            {
                assert_eq!(resolved_win32_type(TYPE_COM_OBJECT), WIN32_COM_DT);
                assert_eq!(resolved_win32_type(TYPE_VARIANT), WIN32_VAR_DT);
                assert_eq!(resolved_win32_type(TYPE_FONT), WIN32_FONT_DT);
            }

            // Create a real COM font object (requires no external COM registration).
            let face_c = CString::new("Arial").unwrap();
            let mut f_in = ffi::EasyFontData {
                orient: 0,
                bold: 1,
                italic: 0,
                strikeout: 0,
                underline: 0,
                points: 12,
                face_name: face_c.as_ptr() as *mut c_char,
            };
            let mut f_val = MDataValue::zeroed();
            f_val.compound_data = (&mut f_in as *mut ffi::EasyFontData) as *mut c_void;
            let mut font_obj: ffi::EasyComObjectStorage = core::mem::zeroed();
            let mut a_font = [
                mk_com_arg(&mut font_obj),
                MDataInf {
                    value: f_val,
                    dt_data_type: TYPE_FONT,
                },
            ];
            let mut ret = MDataInf::zeroed();
            (crate::commands::win32_com::CLASS_COM_OBJECT_FN_OBJ_CREATE_FONT_DISP_OBJ.func)(
                &mut ret,
                2,
                a_font.as_mut_ptr(),
            );
            assert_eq!({ ret.value.bool_val }, 1);

            let mk_tagged_com = |obj: &mut ffi::EasyComObjectStorage, dt: DataType| {
                let mut v = MDataValue::zeroed();
                v.compound_data = (obj as *mut ffi::EasyComObjectStorage) as *mut c_void;
                MDataInf {
                    value: v,
                    dt_data_type: dt,
                }
            };
            let mk_tagged_var = |var: &mut ffi::EasyVariantStorage, dt: DataType| {
                let mut v = MDataValue::zeroed();
                v.compound_data = (var as *mut ffi::EasyVariantStorage) as *mut c_void;
                MDataInf {
                    value: v,
                    dt_data_type: dt,
                }
            };

            // 1. 变体型.赋值 accepts Win32-slot ComObject (0x30030) and rejects third-party (0x20030).
            let mut v1: ffi::EasyVariantStorage = core::mem::zeroed();
            let mut a_reject = [
                mk_tagged_var(&mut v1, WIN32_VAR_DT),
                mk_tagged_com(&mut font_obj, THIRD_COM_DT),
            ];
            ret = MDataInf::zeroed();
            (crate::commands::win32_com::CLASS_VARIANT_FN_VARIANT_SET.func)(
                &mut ret,
                2,
                a_reject.as_mut_ptr(),
            );
            assert_eq!({ ret.value.bool_val }, 0, "third-party 0x20030 must be rejected");

            let mut a_set_com = [
                mk_tagged_var(&mut v1, WIN32_VAR_DT),
                mk_tagged_com(&mut font_obj, WIN32_COM_DT),
            ];
            ret = MDataInf::zeroed();
            (crate::commands::win32_com::CLASS_VARIANT_FN_VARIANT_SET.func)(
                &mut ret,
                2,
                a_set_com.as_mut_ptr(),
            );
            assert_eq!(
                { ret.value.bool_val },
                1,
                "Win32 0x30030 must be accepted by Variant.Set"
            );

            // 2. 变体型.赋值 accepts Win32-slot Variant (0x30031) and rejects third-party (0x20031).
            let mut v2: ffi::EasyVariantStorage = core::mem::zeroed();
            let mut a_reject_var = [
                mk_tagged_var(&mut v2, WIN32_VAR_DT),
                mk_tagged_var(&mut v1, THIRD_VAR_DT),
            ];
            ret = MDataInf::zeroed();
            (crate::commands::win32_com::CLASS_VARIANT_FN_VARIANT_SET.func)(
                &mut ret,
                2,
                a_reject_var.as_mut_ptr(),
            );
            assert_eq!({ ret.value.bool_val }, 0, "third-party 0x20031 must be rejected");

            let mut a_set_var = [
                mk_tagged_var(&mut v2, WIN32_VAR_DT),
                mk_tagged_var(&mut v1, WIN32_VAR_DT),
            ];
            ret = MDataInf::zeroed();
            (crate::commands::win32_com::CLASS_VARIANT_FN_VARIANT_SET.func)(
                &mut ret,
                2,
                a_set_var.as_mut_ptr(),
            );
            assert_eq!(
                { ret.value.bool_val },
                1,
                "Win32 0x30031 must be accepted by Variant.Set"
            );

            // 3. 变体型.取对象 returns valid COM object with resolved Win32 type ID.
            let mut a_get_obj = [mk_tagged_var(&mut v2, WIN32_VAR_DT)];
            ret = MDataInf::zeroed();
            (crate::commands::win32_com::CLASS_VARIANT_FN_VARIANT_GET_OBJECT.func)(
                &mut ret,
                1,
                a_get_obj.as_mut_ptr(),
            );
            #[cfg(feature = "win32-provider")]
            assert_eq!({ ret.dt_data_type }, WIN32_COM_DT);
            let out_obj = ret.value.compound_data as *mut ffi::EasyComObjectStorage;
            assert!(!out_obj.is_null() && !(*out_obj).unk.is_null());
            ffi::easy_com_obj_clear(out_obj);
            edk::host::free(out_obj as *mut c_void);

            // 3b. 对象.取字体 tags return with resolved Win32 Font type ID.
            let mut a_gfont = [mk_tagged_com(&mut font_obj, WIN32_COM_DT)];
            ret = MDataInf::zeroed();
            (crate::commands::win32_com::CLASS_COM_OBJECT_FN_OBJ_GET_FONT.func)(
                &mut ret,
                1,
                a_gfont.as_mut_ptr(),
            );
            #[cfg(feature = "win32-provider")]
            assert_eq!({ ret.dt_data_type }, WIN32_FONT_DT);
            let f_ptr = ret.value.compound_data as *mut ffi::EasyFontData;
            assert!(!f_ptr.is_null());
            if !(*f_ptr).face_name.is_null() {
                edk::host::free((*f_ptr).face_name as *mut c_void);
            }
            edk::host::free(f_ptr as *mut c_void);

            // 4. 对象.取接口 recognizes Win32-slot ComObject (0x30030).
            let mut qi_obj: ffi::EasyComObjectStorage = core::mem::zeroed();
            let iid_disp = CString::new("{00020400-0000-0000-C000-000000000046}").unwrap();
            let mut a_qi = [
                mk_tagged_com(&mut qi_obj, WIN32_COM_DT),
                mk_tagged_com(&mut font_obj, WIN32_COM_DT),
                mk_text(&iid_disp),
            ];
            ret = MDataInf::zeroed();
            (crate::commands::win32_com::CLASS_COM_OBJECT_FN_QUERY_INTERFACE.func)(
                &mut ret,
                3,
                a_qi.as_mut_ptr(),
            );
            assert_eq!(
                { ret.value.bool_val },
                1,
                "QueryInterface must recognize Win32 0x30030"
            );

            // 5. easy_com_marshal_arg_to_variant recognizes Win32-slot Variant & ComObject
            //    and rejects unrelated third-party slots.
            ensure_host_api();
            let mut marshaled = ScopedVariant::new();
            assert_eq!(
                ffi::easy_com_marshal_arg_to_variant(
                    &mk_tagged_var(&mut v2, THIRD_VAR_DT),
                    ffi::VT_VARIANT,
                    &mut marshaled.0,
                ),
                0
            );
            assert_eq!(
                ffi::easy_com_marshal_arg_to_variant(
                    &mk_tagged_var(&mut v2, WIN32_VAR_DT),
                    ffi::VT_VARIANT,
                    &mut marshaled.0,
                ),
                1
            );
            assert_eq!(marshaled.0.vt(), ffi::VT_UNKNOWN);
            assert_eq!(
                ffi::easy_com_marshal_arg_to_variant(
                    &mk_tagged_com(&mut font_obj, WIN32_COM_DT),
                    ffi::VT_DISPATCH,
                    &mut marshaled.0,
                ),
                1
            );
            assert_eq!(marshaled.0.vt(), ffi::VT_DISPATCH);
            assert!(!marshaled.0.ptr_val().is_null());

            // Cleanup
            let mut a_v1_clr = [mk_tagged_var(&mut v1, WIN32_VAR_DT)];
            let mut a_v2_clr = [mk_tagged_var(&mut v2, WIN32_VAR_DT)];
            let mut a_q_clr = [mk_tagged_com(&mut qi_obj, WIN32_COM_DT)];
            let mut a_f_clr = [mk_tagged_com(&mut font_obj, WIN32_COM_DT)];
            (crate::commands::win32_com::CLASS_VARIANT_FN_VARIANT_CLEAR.func)(
                &mut ret,
                1,
                a_v1_clr.as_mut_ptr(),
            );
            (crate::commands::win32_com::CLASS_VARIANT_FN_VARIANT_CLEAR.func)(
                &mut ret,
                1,
                a_v2_clr.as_mut_ptr(),
            );
            (crate::commands::win32_com::CLASS_COM_OBJECT_FN_OBJ_CLEAR.func)(
                &mut ret,
                1,
                a_q_clr.as_mut_ptr(),
            );
            (crate::commands::win32_com::CLASS_COM_OBJECT_FN_OBJ_CLEAR.func)(
                &mut ret,
                1,
                a_f_clr.as_mut_ptr(),
            );
        });
    }
}
