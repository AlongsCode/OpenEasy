use std::ffi::{CStr, CString};
use crate::commands::ert_text::{
    fn_char_len, fn_char_mid, fn_code_point_at, fn_from_code_point, FN_IN_STR, FN_IN_STR_REV,
    FN_LEN,
};
use crate::runtime::command_buffer::HostText;
use crate::runtime::value;
use edk::abi::*;
use super::search_replace::{split_byte, Parts};
use super::slice_chr::{asc_bytes, fn_chr_impl};
use super::transform_comp::{fn_str_comp_impl, scalar};

#[test]
fn length_matches_utf8_at_every_vector_boundary() {
    let mut bytes = [b'x'; 192];
    for sample in [
        "中😀é".as_bytes(),
        b"\xc2\x80",
        b"\xdf\xbf",
        b"\xe0\xa0\x80",
        b"\xed\x9f\xbf",
        b"\xf0\x90\x80\x80",
        b"\xf4\x8f\xbf\xbf",
        b"\xc0\x80",
        b"\xe0\x9f\xbf",
        b"\xed\xa0\x80",
        b"\xf0\x8f\xbf\xbf",
        b"\xf4\x90\x80\x80",
        b"\x80",
        b"\xf5\x80\x80\x80",
        b"\xe0",
        b"\xf0\x90\x80",
        b"\xc2\0\xff",
        b"ok\0\xff",
    ] {
        for start in 0..32 {
            for offset in 0..64 {
                bytes.fill(0xff);
                bytes[start..start + offset].fill(b'x');
                let pos = start + offset;
                bytes[pos..pos + sample.len()].copy_from_slice(sample);
                bytes[pos + sample.len()] = 0;
                let p = bytes[start..].as_mut_ptr().cast();
                let expected = unsafe { CStr::from_ptr(p) }.to_str().map_or(0, str::len);
                let mut arg = MDataInf::zeroed();
                arg.dt_data_type = SDT_TEXT;
                arg.value.text_ptr = p;
                let mut ret = MDataInf::zeroed();
                unsafe { (FN_LEN.func)(&mut ret, 1, &mut arg) };
                assert_eq!(unsafe { ret.value.int_val }, expected as i32);
            }
        }
    }
}

#[test]
fn chr_zero_returns_null_text_ptr_and_reads_as_empty() {
    unsafe extern "system" fn mock_notify(
        msg: NotifySys,
        param1: NotifyParam,
        _param2: NotifyParam,
    ) -> NotifyRet {
        match msg {
            NotifySys::NRS_MALLOC => {
                let size = param1.max(1);
                let layout = std::alloc::Layout::from_size_align(size + 16, 8).unwrap();
                let raw = unsafe { std::alloc::alloc_zeroed(layout) };
                if raw.is_null() {
                    return 0;
                }
                unsafe {
                    *(raw as *mut usize) = size;
                    raw.add(16) as usize
                }
            }
            NotifySys::NRS_MFREE => {
                if param1 != 0 {
                    let raw = unsafe { (param1 as *mut u8).sub(16) };
                    let size = unsafe { *(raw as *mut usize) };
                    let layout = std::alloc::Layout::from_size_align(size + 16, 8).unwrap();
                    unsafe { std::alloc::dealloc(raw, layout) };
                }
                0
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

    let _guard = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
    let _restore = RestoreNotify(edk::host::get_notify_sys());
    edk::host::set_notify_sys(Some(mock_notify));

    let mut arg_val = MDataValue::zeroed();
    arg_val.byte_val = 0;
    let args = [MDataInf {
        value: arg_val,
        dt_data_type: SDT_BYTE,
    }];
    let mut ret = MDataInf::zeroed();
    fn_chr_impl(&mut ret, &args);
    assert_eq!({ ret.dt_data_type }, SDT_TEXT);
    unsafe {
        assert!(ret.value.text_ptr.is_null());
        assert_eq!(value::read_text(&ret), "");
    }

    let mut arg_val_a = MDataValue::zeroed();
    arg_val_a.byte_val = b'A';
    let args_a = [MDataInf {
        value: arg_val_a,
        dt_data_type: SDT_BYTE,
    }];
    let mut ret_a = MDataInf::zeroed();
    fn_chr_impl(&mut ret_a, &args_a);
    assert_eq!({ ret_a.dt_data_type }, SDT_TEXT);
    unsafe {
        assert!(!ret_a.value.text_ptr.is_null());
        assert_eq!(value::read_text(&ret_a), "A");
        edk::host::free(ret_a.value.text_ptr as *mut core::ffi::c_void);
    }
}

#[test]
fn asc_handles_omitted_bounds_and_raw_high_bytes() {
    assert_eq!(asc_bytes(b"A", None), 65);
    assert_eq!(asc_bytes("中文AB".as_bytes(), Some(1)), -28);
    assert_eq!(asc_bytes("中文AB".as_bytes(), Some(7)), 65);
    assert_eq!(asc_bytes(b"abc", Some(9)), 0);
    assert_eq!(asc_bytes(b"abc", Some(0)), 0);
    assert_eq!(asc_bytes(b"abc", Some(-3)), 0);
    assert_eq!(asc_bytes(&[200u8], Some(1)), -56);
}

#[test]
fn text_search_preserves_byte_positions_and_last_candidate() {
    for (text, needle, start, ignore_case, forward, reverse) in [
        ("zAA", "AA", None, false, 2, 2),
        ("AAAA", "AA", Some(2), false, 2, 2),
        ("中A中", "中", Some(2), false, 5, 1),
        ("中A中", "中", Some(5), false, 5, 5),
        ("aAa", "AA", None, false, -1, -1),
        ("aAa", "AA", None, true, 1, 2),
        ("abc", "", None, false, -1, -1),
        ("abc", "a", Some(0), false, 1, -1),
        ("abc", "c", Some(i32::MAX), false, -1, 3),
    ] {
        let text = CString::new(text).unwrap();
        let needle = CString::new(needle).unwrap();
        let mut args = [MDataInf::zeroed(); 4];
        args[0].dt_data_type = SDT_TEXT;
        args[0].value.text_ptr = text.as_ptr().cast_mut();
        args[1].dt_data_type = SDT_TEXT;
        args[1].value.text_ptr = needle.as_ptr().cast_mut();
        if let Some(pos) = start {
            args[2].dt_data_type = SDT_INT;
            args[2].value.int_val = pos;
        }
        args[3].dt_data_type = SDT_BOOL;
        args[3].value.bool_val = i32::from(ignore_case);
        for (cmd, expected) in [(&FN_IN_STR, forward), (&FN_IN_STR_REV, reverse)] {
            let mut ret = MDataInf::zeroed();
            unsafe { (cmd.func)(&mut ret, 4, args.as_mut_ptr()) };
            assert_eq!(unsafe { ret.value.int_val }, expected);
        }
    }
}

fn compare_str_comp(a: &[u8], b: &[u8], sensitive: Option<bool>) -> i32 {
    let mut args = [MDataInf::zeroed(); 3];
    for (slot, s) in args.iter_mut().zip([a, b]) {
        slot.dt_data_type = SDT_TEXT;
        slot.value.text_ptr = s.as_ptr().cast_mut().cast();
    }
    if let Some(flag) = sensitive {
        args[2].dt_data_type = SDT_BOOL;
        args[2].value.bool_val = i32::from(flag);
    }
    let mut result = MDataInf::zeroed();
    fn_str_comp_impl(&mut result, &args);
    unsafe { result.value.int_val }
}

fn reference_str_comp(s: &[u8], sensitive: bool) -> Vec<u8> {
    let text = CStr::from_bytes_until_nul(s).unwrap().to_bytes();
    if sensitive {
        text.to_vec()
    } else {
        text.to_ascii_lowercase()
    }
}

#[test]
fn prefix_order_case_and_raw_bytes() {
    assert_eq!(compare_str_comp(b"A\0", b"a\0", None), -1);
    assert_eq!(compare_str_comp(b"A\0", b"a\0", Some(false)), 0);
    assert_eq!(compare_str_comp(b"[\0", b"Z\0", Some(false)), -1);
    assert_eq!(compare_str_comp(b"ab\0\xff", b"abc\0", None), -1);
    assert_eq!(compare_str_comp(b"z\xff\0", b"a\0", None), 1);
    assert_eq!(compare_str_comp(b"a\0", b"z\xff\0", None), -1);
    assert_eq!(compare_str_comp(b"\xff\0", b"\0", None), 1);
    assert_eq!(compare_str_comp(b"\x80\0", b"\x7f\0", Some(false)), 1);
    let mut args = [MDataInf::zeroed(); 2];
    args[0].dt_data_type = SDT_TEXT;
    args[1].dt_data_type = SDT_INT;
    args[1].value.int_val = 7;
    let mut result = MDataInf::zeroed();
    fn_str_comp_impl(&mut result, &args);
    assert_eq!(unsafe { result.value.int_val }, 0);
}

#[test]
fn matches_byte_reference_across_blocks_and_pages() {
    let mut a = vec![0xff; 12544];
    let mut b = vec![0xff; 12544];
    for i in 0..64 {
        let x = 4096 - (a.as_ptr().addr() & 4095) + 4096 - i;
        let y = 4096 - (b.as_ptr().addr() & 4095) + 4096 - (i * 23 % 64);
        for n in [0, 1, 15, 16, 31, 32, 33, 63, 64, 95, 128, 4097] {
            a[x..x + n].fill(b'A');
            b[y..y + n].fill(if i % 2 == 0 { b'A' } else { b'a' });
            for (left, right) in [
                (&b"Z\0"[..], &b"z\0"[..]),
                (b"\0!", b"X\0"),
                (b"X\0\x80", b"X\0Y"),
                (b"z\xed\xa0\x80\0", b"a\0"),
                (b"a\0", b"z\xc0\x80\0"),
                (b"a\x80\0", b"z\xff\0"),
                ("中😀A\0".as_bytes(), "中😀a\0".as_bytes()),
                ("é\0".as_bytes(), "É\0".as_bytes()),
            ] {
                a[x + n..x + n + left.len()].copy_from_slice(left);
                b[y + n..y + n + right.len()].copy_from_slice(right);
                for sensitive in [true, false] {
                    let expected = reference_str_comp(&a[x..], sensitive)
                        .cmp(&reference_str_comp(&b[y..], sensitive));
                    assert_eq!(
                        compare_str_comp(&a[x..], &b[y..], Some(sensitive)),
                        expected as i32
                    );
                    let portable = unsafe {
                        if sensitive {
                            scalar::<false>(a[x..].as_ptr(), b[y..].as_ptr())
                        } else {
                            scalar::<true>(a[x..].as_ptr(), b[y..].as_ptr())
                        }
                    };
                    assert_eq!(portable, expected);
                }
            }
        }
    }
}

#[test]
fn byte_split_matches_text_semantics_across_blocks_and_spills() {
    for sep in [',', '|', '\u{7f}'] {
        for offset in 0..32 {
            let input = format!(
                "{}{sep}{}",
                "x".repeat(offset),
                format!("中{sep}{sep}A😀{sep}").repeat(70)
            );
            for limit in [1, 2, 31, 32, 127, 128, 129, usize::MAX] {
                let mut parts = Parts::new();
                split_byte(&input, sep as u8, limit, &mut parts);
                assert!(parts
                    .iter()
                    .copied()
                    .eq(input.split_terminator(sep).take(limit)));
            }
        }
    }
}

#[test]
fn codepoint_and_char_helpers_roundtrip_unicode() {
    let s = "中A😀!";
    assert_eq!(fn_char_len(s), 4);
    assert_eq!(fn_code_point_at(s, None), 0x4E2D);
    assert_eq!(fn_code_point_at(s, Some(1)), 0x4E2D);
    assert_eq!(fn_code_point_at(s, Some(2)), 0x41);
    assert_eq!(fn_code_point_at(s, Some(3)), 0x1F600);
    assert_eq!(fn_code_point_at(s, Some(4)), 0x21);
    assert_eq!(fn_code_point_at(s, Some(0)), 0);
    assert_eq!(fn_code_point_at(s, Some(5)), 0);

    unsafe extern "system" fn mock_notify(
        msg: NotifySys,
        param1: NotifyParam,
        _param2: NotifyParam,
    ) -> NotifyRet {
        match msg {
            NotifySys::NRS_MALLOC => {
                let size = param1.max(1);
                let layout = std::alloc::Layout::from_size_align(size + 16, 8).unwrap();
                let raw = unsafe { std::alloc::alloc_zeroed(layout) };
                if raw.is_null() {
                    return 0;
                }
                unsafe {
                    *(raw as *mut usize) = size;
                    raw.add(16) as usize
                }
            }
            NotifySys::NRS_MFREE => {
                if param1 != 0 {
                    let raw = unsafe { (param1 as *mut u8).sub(16) };
                    let size = unsafe { *(raw as *mut usize) };
                    let layout = std::alloc::Layout::from_size_align(size + 16, 8).unwrap();
                    unsafe { std::alloc::dealloc(raw, layout) };
                }
                0
            }
            _ => 0,
        }
    }
    let _guard = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
    let prev = edk::host::get_notify_sys();
    edk::host::set_notify_sys(Some(mock_notify));
    let read_host = |t: HostText| -> String {
        let mut ret = MDataInf::zeroed();
        ret.dt_data_type = SDT_TEXT;
        unsafe {
            edk::IntoRet::into_ret(t, &mut ret);
            let out = value::read_text(&ret).to_owned();
            if !ret.value.text_ptr.is_null() {
                edk::host::free(ret.value.text_ptr as *mut core::ffi::c_void);
            }
            out
        }
    };
    assert_eq!(read_host(fn_from_code_point(0x4E2D)), "中");
    assert_eq!(read_host(fn_from_code_point(0x1F600)), "😀");
    assert_eq!(read_host(fn_from_code_point(0)), "");
    assert_eq!(read_host(fn_from_code_point(0xD800)), "");
    assert_eq!(read_host(fn_from_code_point(0x11_0000)), "");
    assert_eq!(read_host(fn_char_mid(s, 2, 2)), "A😀");
    assert_eq!(read_host(fn_char_mid(s, 3, 10)), "😀!");
    assert_eq!(read_host(fn_char_mid(s, 0, 2)), "");
    assert_eq!(read_host(fn_char_mid(s, 5, 1)), "");
    edk::host::set_notify_sys(prev);
}
