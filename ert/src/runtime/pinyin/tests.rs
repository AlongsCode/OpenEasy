use super::*;

#[test]
fn basic_lookup_and_polyphonic() {
    assert_eq!(get_py("中", 1), "zhong");
    assert_eq!(get_sm("中", 1), "zh");
    assert_eq!(get_ym("中", 1), "ong");
    assert_eq!(get_py("啊", 1), "a");
    assert_eq!(get_sm("啊", 1), "");
    assert_eq!(get_ym("啊", 1), "a");
    assert_eq!(get_py("国", 1), "guo");
    assert_eq!(get_py_count("中"), 1);
    assert!(get_py_count("长") >= 2);
    let all_chang = get_all_py("长");
    assert!(all_chang.contains(&"chang".to_string()));
    assert!(all_chang.contains(&"zhang".to_string()));
    assert_eq!(get_py_count("A"), 0);
    assert!(get_all_py("😀").is_empty());
}

#[test]
fn comp_py_fuzzy_and_prefix() {
    assert!(comp_py("南", "兰", true, false));
    assert!(!comp_py("南", "兰", false, false));
    assert!(comp_py("知", "资", true, false));
    assert!(!comp_py("知", "资", false, false));
    assert!(comp_py("中国", "中国人", true, true));
    assert!(!comp_py("中国", "中国人", true, false));
}

#[test]
fn comp_quick_code_all_modes() {
    assert!(comp_quick_code("jsj", "计算机", true, None));
    assert!(comp_quick_code(";jsj", "计算机", true, None));
    assert!(comp_quick_code(";jisuanji", "计算机", true, None));
    assert!(comp_quick_code(":jisrji", "计算机", true, None));
    assert!(comp_quick_code("jsjA", "计算机a", true, None));
    assert!(comp_quick_code("jsjA", "计算机A", true, None));
    assert!(comp_quick_code("jsj1", "计算机1", true, None));
    assert!(comp_quick_code("j算j1", "计算机1", true, None));
    assert!(!comp_quick_code("abc", "计算机", true, None));
}

#[test]
fn group2_commands_abi_basic() {
    let _host_lock = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
    let prev_notify = edk::host::get_notify_sys();
    use core::ffi::{c_char, c_void, CStr};
    use edk::abi::*;
    use std::alloc::{alloc_zeroed, dealloc, Layout};
    use std::collections::HashMap;
    use std::sync::Mutex;

    static ALLOC_MAP: Mutex<Option<HashMap<usize, Layout>>> = Mutex::new(None);
    unsafe extern "system" fn mock_notify(
        msg: NotifySys,
        p1: NotifyParam,
        _p2: NotifyParam,
    ) -> NotifyRet {
        match msg {
            NotifySys::NRS_MALLOC => {
                let sz = p1.max(1);
                let layout = Layout::from_size_align(sz, 8).unwrap();
                let ptr = alloc_zeroed(layout);
                ALLOC_MAP
                    .lock()
                    .unwrap()
                    .get_or_insert_with(HashMap::new)
                    .insert(ptr as usize, layout);
                ptr as usize
            }
            NotifySys::NRS_MFREE => {
                if let Some(layout) = ALLOC_MAP
                    .lock()
                    .unwrap()
                    .get_or_insert_with(HashMap::new)
                    .remove(&p1)
                {
                    dealloc(p1 as *mut u8, layout);
                }
                0
            }
            _ => 0,
        }
    }

    edk::host::set_notify_sys(Some(mock_notify));

    // Cat 7: Env UTF-8 + Emoji
    let key = "KRNLN_RS_G2_TEST_ENV";
    let val = "跨平台环境变量😀";
    assert!(crate::commands::ert_sys_io::fn_put_env(key, val));
    assert_eq!(crate::commands::ert_sys_io::fn_get_env(key), val);
    assert!(crate::commands::ert_sys_io::fn_put_env(key, ""));
    assert_eq!(crate::commands::ert_sys_io::fn_get_env(key), "");
    assert!(!crate::commands::ert_sys_io::fn_get_run_path().is_empty());
    assert!(!crate::commands::ert_sys_io::fn_get_run_file_name().is_empty());

    // Cat 9: Text (UTF-8 + Emoji, 倒找文本, 到全角/半角, 删空, 分割文本, UTF8/UTF16, 到文本, 指针到文本)
    assert_eq!(crate::commands::ert_text::fn_qj_case("abc 123!"), "ａｂｃ\u{3000}１２３！");
    assert_eq!(crate::commands::ert_text::fn_bj_case("ａｂｃ\u{3000}１２３！"), "abc 123!");
    assert_eq!(crate::commands::ert_text::fn_trim(" \u{3000}你好\u{3000} "), "你好");
    unsafe {
        use crate::runtime::value::{free_array_and_elements, parse_array_header};
        let mut arg = MDataInf::zeroed();
        arg.dt_data_type = SDT_TEXT;
        let mut ret = MDataInf::zeroed();
        arg.value.text_ptr = "ab中文😀\0".as_ptr() as *mut c_char;
        (crate::commands::ert_text::FN_LEN.func)(&mut ret, 1, &mut arg);
        let length = ret.value.int_val;
        assert_eq!(length, 12);
        arg.value.text_ptr = " a \u{3000}b \0".as_ptr() as *mut c_char;
        (crate::commands::ert_text::FN_TRIM_ALL.func)(&mut ret, 1, &mut arg);
        assert_eq!(CStr::from_ptr(ret.value.text_ptr).to_bytes(), b"ab");
        edk::host::free(ret.value.text_ptr.cast());

        arg.value.text_ptr = "a,中文😀,b,\0".as_ptr() as *mut c_char;
        (crate::commands::ert_text::FN_SPLIT.func)(&mut ret, 1, &mut arg);
        let header = parse_array_header(ret.value.ary_data).unwrap();
        assert_eq!(header.total_elems, 3);
        for (i, expected) in ["a", "中文😀", "b"].iter().enumerate() {
            let p = header.data_ptr.cast::<*const c_char>().add(i).read_unaligned();
            assert_eq!(CStr::from_ptr(p).to_str().unwrap(), *expected);
        }
        free_array_and_elements(ret.value.ary_data, SDT_TEXT);
    }
    let u16_bytes = crate::commands::ert_text::fn_str_to_utf16("Hello中文😀");
    assert_eq!(crate::commands::ert_text::fn_utf16_to_str(&u16_bytes), "Hello中文😀");
    let u8_bytes = crate::commands::ert_text::fn_str_to_utf8("Hello中文😀");
    unsafe {
        let mut ret = MDataInf::zeroed();
        crate::commands::ert_text::fn_utf8_to_str(u8_bytes).write_to(&mut ret);
        assert_eq!(CStr::from_ptr(ret.value.text_ptr).to_str().unwrap(), "Hello中文😀");
        edk::host::free(ret.value.text_ptr.cast());
    }

    // 倒找文本 [83] (verify_krnln_next parity: "ab中文😀ab中文😀" -> "中文😀" == 15)
    unsafe {
        let hay = b"ab\xE4\xB8\xAD\xE6\x96\x87\xF0\x9F\x98\x80ab\xE4\xB8\xAD\xE6\x96\x87\xF0\x9F\x98\x80\0";
        let sub = b"\xE4\xB8\xAD\xE6\x96\x87\xF0\x9F\x98\x80\0";
        let mut a = [MDataInf::zeroed(); 4];
        a[0].dt_data_type = SDT_TEXT;
        a[0].value.text_ptr = hay.as_ptr() as *mut c_char;
        a[1].dt_data_type = SDT_TEXT;
        a[1].value.text_ptr = sub.as_ptr() as *mut c_char;
        a[2].dt_data_type = SDT_NULL;
        a[3].dt_data_type = SDT_BOOL;
        a[3].value.bool_val = 0;
        let mut r = MDataInf::zeroed();
        (crate::commands::ert_text::FN_IN_STR_REV.func)(&mut r, 4, a.as_mut_ptr());
        let pos = r.value.int_val;
        assert_eq!(pos, 15);
    }

    // 到文本 [90] (bool "真" & bin truncated at NUL)
    unsafe {
        let mut a = [MDataInf::zeroed(); 1];
        a[0].dt_data_type = SDT_BOOL;
        a[0].value.bool_val = 1;
        let mut r = MDataInf::zeroed();
        (crate::commands::ert_text::FN_STR.func)(&mut r, 1, a.as_mut_ptr());
        let p = r.value.text_ptr;
        assert_eq!(CStr::from_ptr(p).to_str().unwrap(), "真");
        edk::host::free(p as *mut c_void);

        let raw_bin = edk::host::clone_bin(b"Hello\xE4\xB8\xAD\xE6\x96\x87\0IGNORED");
        a[0].dt_data_type = SDT_BIN;
        a[0].value.bin_ptr = raw_bin;
        r = MDataInf::zeroed();
        (crate::commands::ert_text::FN_STR.func)(&mut r, 1, a.as_mut_ptr());
        let p2 = r.value.text_ptr;
        assert_eq!(CStr::from_ptr(p2).to_str().unwrap(), "Hello中文");
        edk::host::free(p2 as *mut c_void);
        edk::host::free(raw_bin as *mut c_void);
    }

    // 指针到文本 [579] + 指针到整数 [663] (x86 & x64 pointer safe!)
    unsafe {
        let cstr = b"PtrHello\xE4\xB8\xAD\xE6\x96\x87\0";
        let mut a = [MDataInf::zeroed(); 1];
        a[0].dt_data_type = SDT_INT;
        a[0].value.uintptr_val = cstr.as_ptr() as usize;
        let mut r = MDataInf::zeroed();
        (crate::commands::ert_bin::FNPSTR.func)(&mut r, 1, a.as_mut_ptr());
        let p = r.value.text_ptr;
        assert_eq!(CStr::from_ptr(p).to_str().unwrap(), "PtrHello中文");
        edk::host::free(p as *mut c_void);

        let iv: i32 = 0x1357_2468;
        a[0].value.uintptr_val = (&iv as *const i32) as usize;
        r = MDataInf::zeroed();
        (crate::commands::ert_bin::FNP2INT.func)(&mut r, 1, a.as_mut_ptr());
        let got = r.value.int_val;
        assert_eq!(got, 0x1357_2468);
    }

    // Cat 10: 取字节集数据 [103] (INT + UTF-8 TEXT + byref pos advance) & 置/取字节集内整数 [682/683]
    unsafe {
        let mut payload = Vec::new();
        payload.extend_from_slice(&0x1122_3344_i32.to_ne_bytes());
        payload.extend_from_slice("你好".as_bytes());
        payload.push(0);
        let raw_bin = edk::host::clone_bin(&payload);
        let mut pos_var: i32 = 1;
        let mut a = [MDataInf::zeroed(); 3];
        a[0].dt_data_type = SDT_BIN;
        a[0].value.bin_ptr = raw_bin;
        a[1].dt_data_type = SDT_INT;
        a[1].value.int_val = 3;
        a[2].dt_data_type = SDT_INT | DT_IS_VAR;
        a[2].value.p_int = &mut pos_var;
        let mut r = MDataInf::zeroed();
        (crate::commands::ert_bin::FN_GET_BIN_DATA.func)(&mut r, 3, a.as_mut_ptr());
        let dt1 = r.dt_data_type;
        let v1 = r.value.int_val;
        assert_eq!(dt1, SDT_INT);
        assert_eq!(v1, 0x1122_3344);
        assert_eq!(pos_var, 5);

        a[1].value.int_val = 10;
        r = MDataInf::zeroed();
        (crate::commands::ert_bin::FN_GET_BIN_DATA.func)(&mut r, 3, a.as_mut_ptr());
        let dt2 = r.dt_data_type;
        let tp = r.value.text_ptr;
        assert_eq!(dt2, SDT_TEXT);
        assert_eq!(CStr::from_ptr(tp).to_str().unwrap(), "你好");
        assert_eq!(pos_var, -1);
        edk::host::free(tp as *mut c_void);

        // 置字节集内整数 [683] + 取字节集内整数 [682] with endian swap
        let mut sa = [MDataInf::zeroed(); 4];
        sa[0].dt_data_type = SDT_BIN;
        sa[0].value.bin_ptr = raw_bin;
        sa[1].dt_data_type = SDT_INT;
        sa[1].value.int_val = 0;
        sa[2].dt_data_type = SDT_INT;
        sa[2].value.int_val = 0x1234_5678;
        sa[3].dt_data_type = SDT_BOOL;
        sa[3].value.bool_val = 1;
        (crate::commands::ert_bin::FN_SET_INT_INSIDE_BIN.func)(&mut r, 4, sa.as_mut_ptr());
        let slice = edk::marshal::bin_to_slice(raw_bin);
        assert_eq!(
            crate::commands::ert_bin::fn_get_int_inside_bin(slice, 0, Some(true)),
            0x1234_5678
        );
        assert_eq!(
            crate::commands::ert_bin::fn_get_int_inside_bin(slice, 0, Some(false)),
            0x7856_3412
        );
        edk::host::free(raw_bin as *mut c_void);
    }

    // Cat 12: DateTime (verify_krnln_next parity)
    let d2026 = crate::commands::ert_datetime::fn_time_serial(
        2026,
        Some(12),
        Some(4),
        Some(15),
        Some(30),
        Some(45),
    );
    assert_eq!(
        crate::commands::ert_datetime::fn_time_to_text(d2026, None),
        "2026年12月4日15时30分45秒"
    );
    assert_eq!(crate::commands::ert_datetime::fn_week_day(d2026), 6);
    assert_eq!(
        crate::commands::ert_datetime::fn_get_jp_date(d2026),
        "令和8年12月4日"
    );
    let d1850 = crate::commands::ert_datetime::fn_time_serial(
        1850,
        Some(5),
        Some(6),
        Some(6),
        Some(0),
        Some(0),
    );
    assert!(d1850.0 < 0.0);
    assert_eq!(
        crate::commands::ert_datetime::fn_time_to_text(d1850, None),
        "1850年5月6日6时"
    );
    let tp = crate::commands::ert_datetime::fn_get_time_part(d2026);
    assert_eq!(crate::commands::ert_datetime::fn_year(tp), 2000);
    assert_eq!(crate::commands::ert_datetime::fn_hour(tp), 15);
    assert_eq!(
        crate::commands::ert_datetime::fn_get_days_of_spec_month(2024, 2),
        29
    );
    assert!(crate::commands::ert_datetime::fn_now().0 > 40000.0);

    // Cat 21 & Cat 23 basic check (deprecated Cat 21 cmds moved to Win32 provider, share edk::cmd_noop)
    #[cfg(not(feature = "ert"))]
    {
        assert_eq!(
            crate::commands::win32_sys::FN_CLEAR_REC.func as *const () as usize,
            edk::cmd_noop as *const () as usize
        );
        assert_eq!(
            crate::commands::win32_sys::FN_WRITE_PRG.func as *const () as usize,
            edk::cmd_noop as *const () as usize
        );
    }
    assert!(!crate::commands::ert_epk::fn_is_epk_loaded("nonexistent_epk"));
    edk::host::set_notify_sys(prev_notify);
}
