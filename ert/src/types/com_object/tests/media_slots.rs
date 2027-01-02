//! IPicture/IFont、QueryInterface 与 Win32 Provider 槽位类型识别测试。

use core::ffi::{c_char, c_void};
use core::ptr;
use std::ffi::CString;

use edk::abi::*;

use crate::runtime::value;
use crate::types::type_ids::{DTP_COM_OBJECT, DTP_FONT, DTP_VARIANT};
#[cfg(feature = "win32-provider")]
use crate::types::variant::resolved_win32_type;
use crate::types::variant::{ensure_host_api, ffi, is_com_object_type, is_variant_type};

use super::{mk_com_arg, mk_text, mock_com_heap_notify, RestoreNotify, ScopedVariant};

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
                dt_data_type: DTP_FONT,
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
        assert!(is_com_object_type(DTP_COM_OBJECT));
        assert!(is_com_object_type(WIN32_COM_DT));
        assert!(!is_com_object_type(THIRD_COM_DT));
        assert!(!is_com_object_type(WIN32_VAR_DT));

        assert!(is_variant_type(DTP_VARIANT));
        assert!(is_variant_type(WIN32_VAR_DT));
        assert!(!is_variant_type(THIRD_VAR_DT));
        assert!(!is_variant_type(WIN32_COM_DT));

        #[cfg(feature = "win32-provider")]
        {
            assert_eq!(resolved_win32_type(DTP_COM_OBJECT), WIN32_COM_DT);
            assert_eq!(resolved_win32_type(DTP_VARIANT), WIN32_VAR_DT);
            assert_eq!(resolved_win32_type(DTP_FONT), WIN32_FONT_DT);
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
                dt_data_type: DTP_FONT,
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
