#[cfg(test)]
mod tests_fnfputs {
    use edk::abi::*;
    use crate::commands::ert_sys_io_impl::format_console_args;

    #[test]
    fn format_console_line_handles_empty_null_and_multi_args() {
        assert_eq!(format_console_args(&[], true), "\n");
        let empty_opt = MDataInf {
            value: MDataValue { int_val: 0 },
            dt_data_type: SDT_NULL,
        };
        assert_eq!(format_console_args(&[empty_opt], true), "\n");

        let c_hi = std::ffi::CString::new("count=").unwrap();
        let a0 = MDataInf {
            value: MDataValue { text_ptr: c_hi.as_ptr() as *mut _ },
            dt_data_type: SDT_TEXT,
        };
        let a1 = MDataInf {
            value: MDataValue { int_val: 42 },
            dt_data_type: SDT_INT,
        };
        let a2 = MDataInf {
            value: MDataValue { bool_val: 1 },
            dt_data_type: SDT_BOOL,
        };
        assert_eq!(format_console_args(&[a0, a1, a2], true), "count=42真\n");
    }
}

#[cfg(all(test, windows))]
mod tests_fnfgets {
    use super::super::console_io::win_stdin::{decode_line_bytes, decode_line_bytes_with_acp};

    #[test]
    fn decode_utf8_and_gbk_pipe_lines() {
        assert_eq!(decode_line_bytes("HELLO_中文_2026".as_bytes()), "HELLO_中文_2026");
        // GBK bytes for "中文" = [0xD6, 0xD0, 0xCE, 0xC4]
        let gbk = b"LINE1_\xD6\xD0\xCE\xC4";
        assert_eq!(decode_line_bytes_with_acp(gbk, 936), "LINE1_中文");
        assert_eq!(decode_line_bytes_with_acp(gbk, 65001), "LINE1_中文");
        assert_eq!(decode_line_bytes_with_acp(gbk, 0), "LINE1_中文");
    }
}

#[cfg(test)]
mod tests_spec_mem_commands {
    use core::ffi::{c_char, c_void, CStr};
    use core::ptr;
    use edk::abi::*;
    use crate::commands::ert_sys_io::*;
    use crate::commands::ert_sys_io_impl::*;
    use crate::runtime::value;
    use core::sync::atomic::{AtomicUsize, Ordering};
    use std::alloc::{alloc, dealloc, Layout};
    use std::collections::HashMap;
    use std::sync::{Mutex, OnceLock};

    static DO_EVENTS_COUNT: AtomicUsize = AtomicUsize::new(0);

    fn alloc_map() -> &'static Mutex<HashMap<usize, Layout>> {
        static MAP: OnceLock<Mutex<HashMap<usize, Layout>>> = OnceLock::new();
        MAP.get_or_init(|| Mutex::new(HashMap::new()))
    }

    unsafe extern "system" fn mock_notify(
        msg: NotifySys,
        p1: NotifyParam,
        _p2: NotifyParam,
    ) -> NotifyRet {
        match msg {
            NotifySys::NRS_MALLOC => {
                let sz = p1.max(1);
                let layout = Layout::from_size_align(sz, 8).unwrap();
                let ptr = alloc(layout);
                if !ptr.is_null() {
                    // Fill with non-zero pattern to verify zero_fill behavior explicitly.
                    ptr::write_bytes(ptr, 0xA5, sz);
                    alloc_map().lock().unwrap().insert(ptr as usize, layout);
                }
                ptr as usize
            }
            NotifySys::NRS_MFREE => {
                if p1 != 0 {
                    if let Some(layout) = alloc_map().lock().unwrap().remove(&p1) {
                        dealloc(p1 as *mut u8, layout);
                    }
                }
                0
            }
            NotifySys::NRS_DO_EVENTS => {
                DO_EVENTS_COUNT.fetch_add(1, Ordering::SeqCst);
                0
            }
            NotifySys::NRS_GET_PRG_TYPE => ProgramType::RELEASE_RUN_VER.raw() as usize,
            _ => 0,
        }
    }

    fn call_entry(entry: &edk::CmdEntry, args: &mut [MDataInf]) -> MDataInf {
        let mut ret = MDataInf::zeroed();
        unsafe {
            (entry.func)(&mut ret, args.len() as i32, args.as_mut_ptr());
        }
        ret
    }

    fn mk_i32(v: i32) -> MDataInf {
        let mut m = MDataInf::zeroed();
        m.dt_data_type = SDT_INT;
        m.value.int_val = v;
        m
    }

    fn mk_bool(v: bool) -> MDataInf {
        let mut m = MDataInf::zeroed();
        m.dt_data_type = SDT_BOOL;
        m.value.bool_val = i32::from(v);
        m
    }

    fn mk_intptr(v: usize) -> MDataInf {
        let mut m = MDataInf::zeroed();
        m.dt_data_type = SDT_INT_PTR;
        m.value.intptr_val = v as isize;
        m
    }

    fn mk_text(buf: &mut Vec<u8>, s: &str) -> MDataInf {
        buf.clear();
        buf.extend_from_slice(s.as_bytes());
        buf.push(0);
        let mut m = MDataInf::zeroed();
        m.dt_data_type = SDT_TEXT;
        m.value.text_ptr = buf.as_mut_ptr() as *mut c_char;
        m
    }

    #[test]
    fn alloc_and_free_mem_zero_fill_and_cleanup() {
        let _lock = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
        let prev = edk::host::get_notify_sys();
        edk::host::set_notify_sys(Some(mock_notify));
        alloc_map().lock().unwrap().clear();

        // Non-positive sizes return 0 without allocating.
        let r0 = call_entry(&FN_ALLOC_MEM, &mut [mk_i32(0)]);
        assert_eq!(unsafe { r0.value.intptr_val }, 0);
        let rneg = call_entry(&FN_ALLOC_MEM, &mut [mk_i32(-16), mk_bool(true)]);
        assert_eq!(unsafe { rneg.value.intptr_val }, 0);
        assert!(alloc_map().lock().unwrap().is_empty());

        // Zero-filled allocation zeroes mock 0xA5 fill bytes.
        let r1 = call_entry(&FN_ALLOC_MEM, &mut [mk_i32(32), mk_bool(true)]);
        let p1 = unsafe { r1.value.intptr_val } as usize;
        assert_ne!(p1, 0);
        let slice = unsafe { core::slice::from_raw_parts(p1 as *const u8, 32) };
        assert!(slice.iter().all(|&b| b == 0));

        // Free returns block cleanly; freeing 0 is a no-op.
        call_entry(&FN_FREE_MEM, &mut [mk_intptr(p1)]);
        call_entry(&FN_FREE_MEM, &mut [mk_intptr(0)]);
        assert!(alloc_map().lock().unwrap().is_empty());

        edk::host::set_notify_sys(prev);
    }

    #[test]
    fn copy_text_to_ptr_and_pstr_roundtrip_all_encodings() {
        let _lock = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
        let prev = edk::host::get_notify_sys();
        edk::host::set_notify_sys(Some(mock_notify));
        alloc_map().lock().unwrap().clear();

        let mut buf = Vec::new();

        // 1. UTF-8 (omitted + explicit 0)
        let utf8_sample = "Hello 世界 🦀";
        let p_utf8 = unsafe {
            call_entry(&crate::commands::ert_bin::FN_COPY_TEXT_TO_PTR, &mut [mk_text(&mut buf, utf8_sample)])
                .value
                .intptr_val as usize
        };
        assert_ne!(p_utf8, 0);
        let r_default = call_entry(&crate::commands::ert_bin::FNPSTR, &mut [mk_intptr(p_utf8)]);
        assert_eq!(value::read_text_lossy(&r_default), utf8_sample);
        edk::host::free(unsafe { r_default.value.text_ptr } as *mut c_void);

        let r_explicit = call_entry(&crate::commands::ert_bin::FNPSTR, &mut [mk_intptr(p_utf8), mk_i32(0)]);
        assert_eq!(value::read_text_lossy(&r_explicit), utf8_sample);
        edk::host::free(unsafe { r_explicit.value.text_ptr } as *mut c_void);
        call_entry(&FN_FREE_MEM, &mut [mk_intptr(p_utf8)]);

        // 2. UTF-16LE (encoding = 1), including surrogate pair emoji
        let p_u16 = unsafe {
            call_entry(
                &crate::commands::ert_bin::FN_COPY_TEXT_TO_PTR,
                &mut [mk_text(&mut buf, utf8_sample), mk_i32(1)],
            )
            .value
            .intptr_val as usize
        };
        assert_ne!(p_u16, 0);
        let expected_u16: Vec<u16> = utf8_sample.encode_utf16().chain(core::iter::once(0)).collect();
        let actual_u16 = unsafe { core::slice::from_raw_parts(p_u16 as *const u16, expected_u16.len()) };
        assert_eq!(actual_u16, expected_u16.as_slice());
        let r_u16 = call_entry(&crate::commands::ert_bin::FNPSTR, &mut [mk_intptr(p_u16), mk_i32(1)]);
        assert_eq!(value::read_text_lossy(&r_u16), utf8_sample);
        edk::host::free(unsafe { r_u16.value.text_ptr } as *mut c_void);
        call_entry(&FN_FREE_MEM, &mut [mk_intptr(p_u16)]);

        // Unaligned UTF-16LE pointer read
        let mut unaligned = vec![0xFFu8];
        for u in "中文A".encode_utf16().chain(core::iter::once(0u16)) {
            unaligned.extend_from_slice(&u.to_le_bytes());
        }
        let r_unaligned = call_entry(
            &crate::commands::ert_bin::FNPSTR,
            &mut [mk_intptr(unsafe { unaligned.as_ptr().add(1) } as usize), mk_i32(1)],
        );
        assert_eq!(value::read_text_lossy(&r_unaligned), "中文A");
        edk::host::free(unsafe { r_unaligned.value.text_ptr } as *mut c_void);

        // 3. GBK (encoding = 2)
        let p_gbk = unsafe {
            call_entry(
                &crate::commands::ert_bin::FN_COPY_TEXT_TO_PTR,
                &mut [mk_text(&mut buf, "中文"), mk_i32(2)],
            )
            .value
            .intptr_val as usize
        };
        assert_ne!(p_gbk, 0);
        let gbk_bytes = unsafe { CStr::from_ptr(p_gbk as *const c_char).to_bytes() };
        assert_eq!(gbk_bytes, &[0xD6, 0xD0, 0xCE, 0xC4]);
        let r_gbk = call_entry(&crate::commands::ert_bin::FNPSTR, &mut [mk_intptr(p_gbk), mk_i32(2)]);
        assert_eq!(value::read_text_lossy(&r_gbk), "中文");
        edk::host::free(unsafe { r_gbk.value.text_ptr } as *mut c_void);
        call_entry(&FN_FREE_MEM, &mut [mk_intptr(p_gbk)]);

        // 4. ANSI (encoding = 3)
        let p_ansi = unsafe {
            call_entry(
                &crate::commands::ert_bin::FN_COPY_TEXT_TO_PTR,
                &mut [mk_text(&mut buf, "ANSI_ABC"), mk_i32(3)],
            )
            .value
            .intptr_val as usize
        };
        assert_ne!(p_ansi, 0);
        let r_ansi = call_entry(&crate::commands::ert_bin::FNPSTR, &mut [mk_intptr(p_ansi), mk_i32(3)]);
        assert_eq!(value::read_text_lossy(&r_ansi), "ANSI_ABC");
        edk::host::free(unsafe { r_ansi.value.text_ptr } as *mut c_void);
        call_entry(&FN_FREE_MEM, &mut [mk_intptr(p_ansi)]);

        // 5. Empty string + null pointer safety
        for enc in [0, 1, 2, 3] {
            let p_empty = unsafe {
                call_entry(
                    &crate::commands::ert_bin::FN_COPY_TEXT_TO_PTR,
                    &mut [mk_text(&mut buf, ""), mk_i32(enc)],
                )
                .value
                .intptr_val as usize
            };
            assert_ne!(p_empty, 0);
            let r_e = call_entry(&crate::commands::ert_bin::FNPSTR, &mut [mk_intptr(p_empty), mk_i32(enc)]);
            assert_eq!(value::read_text_lossy(&r_e), "");
            edk::host::free(unsafe { r_e.value.text_ptr } as *mut c_void);
            call_entry(&FN_FREE_MEM, &mut [mk_intptr(p_empty)]);

            let r_null = call_entry(&crate::commands::ert_bin::FNPSTR, &mut [mk_intptr(0), mk_i32(enc)]);
            assert_eq!(value::read_text_lossy(&r_null), "");
            edk::host::free(unsafe { r_null.value.text_ptr } as *mut c_void);
        }

        assert!(alloc_map().lock().unwrap().is_empty());
        edk::host::set_notify_sys(prev);
    }

    #[test]
    fn read_mem_fallback_handles_scalars_bins_byte_arrays_and_errors() {
        let _lock = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
        let prev = edk::host::get_notify_sys();
        edk::host::set_notify_sys(Some(mock_notify));
        alloc_map().lock().unwrap().clear();

        // 1. Scalar i32 full read and clamped read
        let src_val: u32 = 0x1234_5678;
        let mut dst_i32: i32 = -1;
        let mut dst_var = MDataInf::zeroed();
        dst_var.dt_data_type = SDT_INT;
        dst_var.value.p_int = &mut dst_i32;

        let ok = call_entry(
            &FN_READ_MEM,
            &mut [mk_intptr((&src_val as *const u32) as usize), dst_var],
        );
        assert_eq!(unsafe { ok.value.bool_val }, 1);
        assert_eq!(dst_i32 as u32, 0x1234_5678);

        // Clamped 2-byte read zeroes upper bytes first.
        dst_i32 = -1;
        let ok2 = call_entry(
            &FN_READ_MEM,
            &mut [mk_intptr((&src_val as *const u32) as usize), dst_var, mk_i32(2)],
        );
        assert_eq!(unsafe { ok2.value.bool_val }, 1);
        let mut expected_bytes = [0u8; 4];
        expected_bytes[..2].copy_from_slice(&src_val.to_ne_bytes()[..2]);
        assert_eq!(dst_i32, i32::from_ne_bytes(expected_bytes));

        // 2. Scalar f64 and SDT_INT_PTR
        let src_f64: f64 = 3.25;
        let mut dst_f64: f64 = 0.0;
        let mut dst_f64_var = MDataInf::zeroed();
        dst_f64_var.dt_data_type = SDT_DOUBLE;
        dst_f64_var.value.p_double = &mut dst_f64;
        assert_eq!(
            unsafe {
                call_entry(&FN_READ_MEM, &mut [mk_intptr((&src_f64 as *const f64) as usize), dst_f64_var])
                    .value
                    .bool_val
            },
            1
        );
        assert_eq!(dst_f64, 3.25);

        // 3. SDT_BIN var target (requires cap > 0, frees old bin)
        let raw_payload = [0xDEu8, 0xAD, 0xBE, 0xEF, 0x42];
        let mut bin_ptr: *mut Byte = edk::host::clone_bin(&[1, 2]);
        let mut dst_bin_var = MDataInf::zeroed();
        dst_bin_var.dt_data_type = SDT_BIN;
        dst_bin_var.value.pp_bin = &mut bin_ptr;

        // Without positive cap -> false (existing bin preserved)
        assert_eq!(
            unsafe {
                call_entry(&FN_READ_MEM, &mut [mk_intptr(raw_payload.as_ptr() as usize), dst_bin_var])
                    .value
                    .bool_val
            },
            0
        );
        assert_eq!(unsafe { edk::marshal::bin_to_slice(bin_ptr) }, &[1, 2]);

        // With cap = 5 -> true (replaces old bin cleanly)
        assert_eq!(
            unsafe {
                call_entry(
                    &FN_READ_MEM,
                    &mut [mk_intptr(raw_payload.as_ptr() as usize), dst_bin_var, mk_i32(5)],
                )
                .value
                .bool_val
            },
            1
        );
        assert_eq!(unsafe { edk::marshal::bin_to_slice(bin_ptr) }, &raw_payload);
        edk::host::free(bin_ptr as *mut c_void);

        // 4. SDT_BYTE array target
        let (mut ary_ptr, ary_data) = value::alloc_array_raw(&[6], 1);
        let mut dst_ary_var = MDataInf::zeroed();
        dst_ary_var.dt_data_type = SDT_BYTE | DT_IS_ARY;
        dst_ary_var.value.pp_ary_data = &mut ary_ptr;
        assert_eq!(
            unsafe {
                call_entry(
                    &FN_READ_MEM,
                    &mut [mk_intptr(raw_payload.as_ptr() as usize), dst_ary_var, mk_i32(4)],
                )
                .value
                .bool_val
            },
            1
        );
        let got_ary = unsafe { core::slice::from_raw_parts(ary_data, 6) };
        assert_eq!(got_ary, &[0xDE, 0xAD, 0xBE, 0xEF, 0, 0]);
        edk::host::free(ary_ptr);

        // 5. Error cases: null src, cap=0, cap=-2, unsupported target
        assert_eq!(unsafe { call_entry(&FN_READ_MEM, &mut [mk_intptr(0), dst_var]).value.bool_val }, 0);
        assert_eq!(
            unsafe {
                call_entry(&FN_READ_MEM, &mut [mk_intptr(raw_payload.as_ptr() as usize), dst_var, mk_i32(0)])
                    .value
                    .bool_val
            },
            0
        );
        assert_eq!(
            unsafe {
                call_entry(&FN_READ_MEM, &mut [mk_intptr(raw_payload.as_ptr() as usize), dst_var, mk_i32(-2)])
                    .value
                    .bool_val
            },
            0
        );

        assert!(alloc_map().lock().unwrap().is_empty());
        edk::host::set_notify_sys(prev);
    }

    #[test]
    fn delay_pumps_events_and_waits() {
        let _lock = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
        let prev = edk::host::get_notify_sys();
        edk::host::set_notify_sys(Some(mock_notify));
        DO_EVENTS_COUNT.store(0, Ordering::SeqCst);

        // Non-positive delay returns immediately without pumping events.
        call_entry(&FN_DELAY, &mut [mk_i32(0)]);
        call_entry(&FN_DELAY, &mut [mk_i32(-5)]);
        assert_eq!(DO_EVENTS_COUNT.load(Ordering::SeqCst), 0);

        let start = std::time::Instant::now();
        call_entry(&FN_DELAY, &mut [mk_i32(25)]);
        assert!(start.elapsed() >= std::time::Duration::from_millis(15));
        assert!(DO_EVENTS_COUNT.load(Ordering::SeqCst) >= 1);

        edk::host::set_notify_sys(prev);
    }

    #[test]
    fn trace_formatting_and_verify_zero_checks() {
        let _lock = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
        let prev = edk::host::get_notify_sys();
        edk::host::set_notify_sys(Some(mock_notify));
        alloc_map().lock().unwrap().clear();

        let mut text_buf = Vec::new();
        let bin_ptr = edk::host::clone_bin(&[1, 2, 255]);
        let mut a_bin = MDataInf::zeroed();
        a_bin.dt_data_type = SDT_BIN;
        a_bin.value.bin_ptr = bin_ptr;

        let (ary_ptr, ary_data) = value::alloc_array_raw(&[2, 2], 4);
        unsafe {
            let ints = core::slice::from_raw_parts_mut(ary_data as *mut i32, 4);
            ints.copy_from_slice(&[10, 20, 30, 40]);
        }
        let mut a_ary = MDataInf::zeroed();
        a_ary.dt_data_type = SDT_INT | DT_IS_ARY;
        a_ary.value.ary_data = ary_ptr;

        let line = format_trace_line(&[
            mk_i32(42),
            mk_bool(true),
            mk_bool(false),
            mk_text(&mut text_buf, "你好"),
            a_bin,
            a_ary,
            MDataInf::zeroed(),
        ]);
        assert_eq!(
            line,
            "* 42 | 真 | 假 | “你好” | 字节集:3{1,2,255} | 数组:2*2{10,20,30,40} | (空)"
        );

        // Execute FN_TRACE and FN_VERIFY (release mode mock) cleanly.
        call_entry(&FN_TRACE, &mut [mk_i32(7), mk_text(&mut text_buf, "ok")]);
        call_entry(&FN_VERIFY, &mut [mk_i32(1), mk_bool(true)]);
        call_entry(&FN_VERIFY, &mut [mk_i32(0)]);

        // Verify zero-value predicate matches spec semantics.
        assert!(is_verify_zero_value(&mk_i32(0)));
        assert!(!is_verify_zero_value(&mk_i32(1)));
        assert!(is_verify_zero_value(&mk_bool(false)));
        assert!(!is_verify_zero_value(&mk_bool(true)));
        assert!(is_verify_zero_value(&mk_text(&mut text_buf, "")));
        assert!(!is_verify_zero_value(&mk_text(&mut text_buf, "x")));
        assert!(!is_verify_zero_value(&a_bin));
        assert!(!is_verify_zero_value(&a_ary));
        assert!(!is_verify_zero_value(&MDataInf::zeroed()));

        let mut f_small = MDataInf::zeroed();
        f_small.dt_data_type = SDT_DOUBLE;
        f_small.value.double_val = 0.000001;
        assert!(is_verify_zero_value(&f_small));
        f_small.value.double_val = 0.01;
        assert!(!is_verify_zero_value(&f_small));

        edk::host::free(bin_ptr as *mut c_void);
        edk::host::free(ary_ptr);
        assert!(alloc_map().lock().unwrap().is_empty());
        edk::host::set_notify_sys(prev);
    }
}
