//! FFI boundary, null-pointer, invalid-length, malformed-JSON, and panic-isolation tests.

use core::ffi::c_char;
use core::ptr;
use std::ffi::{CStr, CString};

use super::{make_mock_jni_vtable, MockByteArray, MockJString, GLOBAL_STATE_LOCK};
use crate::abi::*;
use crate::allocator::alloc_stats;
use crate::c_api::*;
use crate::crypto_algo::sha256_hex;
use crate::edk_loader::{decode_and_free_return, SDT_BIN_HEADER_BYTES, SDT_BIN_HEADER_MAGIC};
use crate::ffi_guard::{
    catch_cstr_edk_load_json, catch_cstr_error_json, catch_cstr_self_check_json, catch_ffi_else,
    catch_ffi_or, catch_ffi_unit,
};
use crate::jni_bridge::*;
use crate::notify::*;

unsafe fn take_cstr(ptr: *mut c_char) -> String {
    assert!(!ptr.is_null(), "expected non-null C string pointer");
    let text = CStr::from_ptr(ptr).to_str().unwrap().to_owned();
    miniert_free_cstr(ptr);
    text
}

unsafe fn take_mock_jstring(obj: JString) -> String {
    assert!(!obj.is_null(), "expected non-null mock JString");
    *Box::from_raw(obj as *mut String)
}

#[test]
fn test_c_api_null_pointers_invalid_lengths_and_invalid_utf8() {
    let _guard = GLOBAL_STATE_LOCK.lock().unwrap_or_else(|e| e.into_inner());

    unsafe {
        // miniert_sha256_hex: valid empty slices vs invalid (null + non-zero len) / (> isize::MAX)
        let empty_null = take_cstr(miniert_sha256_hex(ptr::null(), 0));
        assert_eq!(empty_null, sha256_hex(&[]));

        let sample = b"abc";
        let empty_non_null = take_cstr(miniert_sha256_hex(sample.as_ptr(), 0));
        assert_eq!(empty_non_null, sha256_hex(&[]));

        assert!(miniert_sha256_hex(ptr::null(), 1).is_null());
        assert!(miniert_sha256_hex(ptr::null(), usize::MAX).is_null());
        assert!(miniert_sha256_hex(sample.as_ptr(), (isize::MAX as usize) + 1).is_null());
        assert!(miniert_sha256_hex(sample.as_ptr(), usize::MAX).is_null());

        // miniert_load_edk_lib_json: null & invalid UTF-8
        let load_null = take_cstr(miniert_load_edk_lib_json(ptr::null()));
        assert!(load_null.contains("\"ok\":false"));
        assert!(load_null.contains("\"handle\":0"));
        assert!(load_null.contains("null"));

        let bad_utf8: [u8; 3] = [0xFF, 0xFE, 0x00];
        let load_bad_utf8 = take_cstr(miniert_load_edk_lib_json(bad_utf8.as_ptr() as *const c_char));
        assert!(load_bad_utf8.contains("\"ok\":false"));
        assert!(load_bad_utf8.contains("\"handle\":0"));
        assert!(load_bad_utf8.contains("UTF-8"));

        // miniert_invoke_edk_text_cmd_json: null cmd, invalid UTF-8 cmd/args, bad handles
        let inv_null_cmd = take_cstr(miniert_invoke_edk_text_cmd_json(
            1,
            ptr::null(),
            ptr::null(),
        ));
        assert!(inv_null_cmd.contains("\"ok\":false"));
        assert!(inv_null_cmd.contains("null"));

        let inv_bad_cmd = take_cstr(miniert_invoke_edk_text_cmd_json(
            1,
            bad_utf8.as_ptr() as *const c_char,
            ptr::null(),
        ));
        assert!(inv_bad_cmd.contains("\"ok\":false"));
        assert!(inv_bad_cmd.contains("UTF-8"));

        let valid_cmd = CString::new("reverse_utf8").unwrap();
        let inv_bad_args = take_cstr(miniert_invoke_edk_text_cmd_json(
            1,
            valid_cmd.as_ptr(),
            bad_utf8.as_ptr() as *const c_char,
        ));
        assert!(inv_bad_args.contains("\"ok\":false"));
        assert!(inv_bad_args.contains("UTF-8"));

        let inv_zero_handle = take_cstr(miniert_invoke_edk_text_cmd_json(
            0,
            valid_cmd.as_ptr(),
            ptr::null(),
        ));
        assert!(inv_zero_handle.contains("\"ok\":false"));
        assert!(inv_zero_handle.contains("invalid EDK library handle: 0"));

        let inv_max_handle = take_cstr(miniert_invoke_edk_text_cmd_json(
            u64::MAX,
            valid_cmd.as_ptr(),
            ptr::null(),
        ));
        assert!(inv_max_handle.contains("\"ok\":false"));

        // Unload & free edge cases
        assert_eq!(miniert_unload_edk_lib(0), 0);
        assert_eq!(miniert_unload_edk_lib(u64::MAX), 0);
        miniert_free_cstr(ptr::null_mut());

        // Non-finite floats in C-ABI posture evaluator
        let posture = take_cstr(miniert_eval_posture_score(
            f64::NAN,
            f64::INFINITY,
            f64::NEG_INFINITY,
            f64::NAN,
            -0.0,
        ));
        assert!(posture.contains("\"engine\":\"MiniERT-Rust-Native\""));
        assert!(!posture.contains("NaN"));
        assert!(!posture.contains("inf"));

        // Platform info & version remain valid
        let info = miniert_platform_info();
        assert_eq!(info.lib_format_ver, LIB_FORMAT_VER);
        assert!(!miniert_version().is_null());
    }
}

#[test]
fn test_c_api_and_jni_malformed_json_args_rejected_cleanly() {
    let _guard = GLOBAL_STATE_LOCK.lock().unwrap_or_else(|e| e.into_inner());

    let malformed_inputs = [
        "[",
        "[123]",
        "[true]",
        "[null]",
        "[\"unterminated",
        "[\"a\",]",
        "[,\"a\"]",
        "[\"a\" \"b\"]",
        "[\"a\"] trailing",
        "[\"bad\\xescape\"]",
        "[\"\\u12\"]",
        "[\"\\uZZZZ\"]",
        "[\"raw\nctl\"]",
        "[\"\\uD83D\"]",
        "[\"\\uD83D\\u0041\"]",
        "[\"\\uDC00\"]",
        "   [{\"nested\":\"object\"}]",
    ];

    let vtable = make_mock_jni_vtable();
    let mut env_slot: JNIEnv = &vtable as *const JNINativeInterface;
    let env: *mut JNIEnv = &mut env_slot as *mut JNIEnv;

    let valid_cmd = CString::new("reverse_utf8").unwrap();

    for bad_json in malformed_inputs {
        unsafe {
            // 1. C-ABI path
            let c_args = CString::new(bad_json).unwrap();
            let c_res = take_cstr(miniert_invoke_edk_text_cmd_json(
                1,
                valid_cmd.as_ptr(),
                c_args.as_ptr(),
            ));
            assert!(
                c_res.contains("\"ok\":false") && c_res.contains("\"error\":"),
                "C-ABI should reject malformed JSON {bad_json:?}, got {c_res}"
            );

            // 2. JNI path (also verifies both JString buffers are released)
            let mut j_cmd = MockJString::new("reverse_utf8");
            let mut j_args = MockJString::new(bad_json);
            let j_res = take_mock_jstring(
                Java_com_openeasy_mobile_core_MiniErtNative_nativeInvokeEdkTextCmd(
                    env,
                    ptr::null_mut(),
                    1,
                    j_cmd.as_jstring(),
                    j_args.as_jstring(),
                ),
            );
            assert_eq!(j_cmd.released, 1);
            assert_eq!(j_args.released, 1);
            assert!(
                j_res.contains("\"ok\":false") && j_res.contains("\"error\":"),
                "JNI should reject malformed JSON {bad_json:?}, got {j_res}"
            );
        }
    }
}

#[test]
fn test_jni_null_env_null_vtable_null_args_and_invalid_lengths() {
    let _guard = GLOBAL_STATE_LOCK.lock().unwrap_or_else(|e| e.into_inner());

    // 1. Null JNIEnv and non-null JNIEnv pointing to null vtable
    let mut null_vtable: JNIEnv = ptr::null();
    let bad_envs = [ptr::null_mut(), &mut null_vtable as *mut JNIEnv];

    for bad_env in bad_envs {
        unsafe {
            assert!(
                Java_com_openeasy_mobile_core_MiniErtNative_nativeVersion(
                    bad_env,
                    ptr::null_mut(),
                )
                .is_null()
            );
            assert!(
                Java_com_openeasy_mobile_core_MiniErtNative_nativeAbiSelfCheck(
                    bad_env,
                    ptr::null_mut(),
                )
                .is_null()
            );
            assert!(
                Java_com_openeasy_mobile_core_MiniErtNative_nativeAllocStatsJson(
                    bad_env,
                    ptr::null_mut(),
                )
                .is_null()
            );
            assert!(
                Java_com_openeasy_mobile_core_MiniErtNative_nativeSha256Hex(
                    bad_env,
                    ptr::null_mut(),
                    ptr::null_mut(),
                )
                .is_null()
            );
            assert!(
                Java_com_openeasy_mobile_core_MiniErtNative_nativeEvalPostureScore(
                    bad_env,
                    ptr::null_mut(),
                    1.0,
                    1.0,
                    50.0,
                    30.0,
                    8.0,
                )
                .is_null()
            );
            assert!(
                Java_com_openeasy_mobile_core_MiniErtNative_nativeLoadEdkLib(
                    bad_env,
                    ptr::null_mut(),
                    ptr::null_mut(),
                )
                .is_null()
            );
            assert!(
                Java_com_openeasy_mobile_core_MiniErtNative_nativeInvokeEdkTextCmd(
                    bad_env,
                    ptr::null_mut(),
                    1,
                    ptr::null_mut(),
                    ptr::null_mut(),
                )
                .is_null()
            );
            assert_eq!(
                Java_com_openeasy_mobile_core_MiniErtNative_nativeUnloadEdkLib(
                    bad_env,
                    ptr::null_mut(),
                    0,
                ),
                JNI_FALSE
            );
            assert!(
                Java_com_openeasy_mobile_core_MiniErtNative_nativeLoadedEdkCount(
                    bad_env,
                    ptr::null_mut(),
                ) >= 0
            );
        }
    }

    // 2. Valid mock JNIEnv with null/empty/invalid-length inputs
    let vtable = make_mock_jni_vtable();
    let mut env_slot: JNIEnv = &vtable as *const JNINativeInterface;
    let env: *mut JNIEnv = &mut env_slot as *mut JNIEnv;

    unsafe {
        // Null byte array & empty byte array hash to SHA-256("")
        let null_sha = take_mock_jstring(
            Java_com_openeasy_mobile_core_MiniErtNative_nativeSha256Hex(
                env,
                ptr::null_mut(),
                ptr::null_mut(),
            ),
        );
        assert_eq!(null_sha, sha256_hex(&[]));

        let mut empty_arr = MockByteArray {
            bytes: Vec::new(),
            released: false,
        };
        let empty_sha = take_mock_jstring(
            Java_com_openeasy_mobile_core_MiniErtNative_nativeSha256Hex(
                env,
                ptr::null_mut(),
                (&mut empty_arr as *mut MockByteArray) as JByteArray,
            ),
        );
        assert_eq!(empty_sha, sha256_hex(&[]));
        assert!(
            !empty_arr.released,
            "zero-length ByteArray should not acquire/release elements"
        );

        // Negative GetArrayLength returns null cleanly
        unsafe extern "system" fn mock_neg_len(_env: *mut JNIEnv, _arr: JArray) -> JSize {
            -1
        }
        let mut neg_vtable = make_mock_jni_vtable();
        neg_vtable.get_array_length = mock_neg_len;
        let mut neg_env_slot: JNIEnv = &neg_vtable as *const JNINativeInterface;
        let neg_env: *mut JNIEnv = &mut neg_env_slot as *mut JNIEnv;
        let mut dummy_arr = MockByteArray {
            bytes: b"abc".to_vec(),
            released: false,
        };
        assert!(
            Java_com_openeasy_mobile_core_MiniErtNative_nativeSha256Hex(
                neg_env,
                ptr::null_mut(),
                (&mut dummy_arr as *mut MockByteArray) as JByteArray,
            )
            .is_null()
        );
        assert!(!dummy_arr.released);

        // GetByteArrayElements returning null (JVM OOM) returns null without releasing
        unsafe extern "system" fn mock_null_elems(
            _env: *mut JNIEnv,
            _arr: JByteArray,
            _is_copy: *mut JBoolean,
        ) -> *mut JByte {
            ptr::null_mut()
        }
        let mut oom_arr_vtable = make_mock_jni_vtable();
        oom_arr_vtable.get_byte_array_elements = mock_null_elems;
        let mut oom_arr_slot: JNIEnv = &oom_arr_vtable as *const JNINativeInterface;
        let oom_arr_env: *mut JNIEnv = &mut oom_arr_slot as *mut JNIEnv;
        assert!(
            Java_com_openeasy_mobile_core_MiniErtNative_nativeSha256Hex(
                oom_arr_env,
                ptr::null_mut(),
                (&mut dummy_arr as *mut MockByteArray) as JByteArray,
            )
            .is_null()
        );
        assert!(!dummy_arr.released);

        // Null path / null cmd / null args / non-positive handles
        let load_null = take_mock_jstring(
            Java_com_openeasy_mobile_core_MiniErtNative_nativeLoadEdkLib(
                env,
                ptr::null_mut(),
                ptr::null_mut(),
            ),
        );
        assert!(load_null.contains("\"ok\":false"));
        assert!(load_null.contains("\"handle\":0"));

        let inv_neg_handle = take_mock_jstring(
            Java_com_openeasy_mobile_core_MiniErtNative_nativeInvokeEdkTextCmd(
                env,
                ptr::null_mut(),
                i64::MIN,
                ptr::null_mut(),
                ptr::null_mut(),
            ),
        );
        assert!(inv_neg_handle.contains("\"ok\":false"));

        let inv_null_cmd = take_mock_jstring(
            Java_com_openeasy_mobile_core_MiniErtNative_nativeInvokeEdkTextCmd(
                env,
                ptr::null_mut(),
                1,
                ptr::null_mut(),
                ptr::null_mut(),
            ),
        );
        assert!(inv_null_cmd.contains("EDK command name is null"));

        let mut j_cmd = MockJString::new("reverse_utf8");
        let inv_null_args = take_mock_jstring(
            Java_com_openeasy_mobile_core_MiniErtNative_nativeInvokeEdkTextCmd(
                env,
                ptr::null_mut(),
                777_777,
                j_cmd.as_jstring(),
                ptr::null_mut(),
            ),
        );
        assert_eq!(j_cmd.released, 1);
        assert!(inv_null_args.contains("\"ok\":false"));

        // GetStringUTFChars returning null (JVM OOM) is reported explicitly
        unsafe extern "system" fn mock_null_chars(
            _env: *mut JNIEnv,
            _string: JString,
            _is_copy: *mut JBoolean,
        ) -> *const c_char {
            ptr::null()
        }
        let mut oom_str_vtable = make_mock_jni_vtable();
        oom_str_vtable.get_string_utf_chars = mock_null_chars;
        let mut oom_str_slot: JNIEnv = &oom_str_vtable as *const JNINativeInterface;
        let oom_str_env: *mut JNIEnv = &mut oom_str_slot as *mut JNIEnv;

        let mut non_null_path = MockJString::new("libfoo.so");
        let load_oom = take_mock_jstring(
            Java_com_openeasy_mobile_core_MiniErtNative_nativeLoadEdkLib(
                oom_str_env,
                ptr::null_mut(),
                non_null_path.as_jstring(),
            ),
        );
        assert_eq!(non_null_path.released, 0);
        assert!(load_oom.contains("failed to read EDK library path"));

        let mut non_null_cmd = MockJString::new("reverse_utf8");
        let inv_cmd_oom = take_mock_jstring(
            Java_com_openeasy_mobile_core_MiniErtNative_nativeInvokeEdkTextCmd(
                oom_str_env,
                ptr::null_mut(),
                1,
                non_null_cmd.as_jstring(),
                ptr::null_mut(),
            ),
        );
        assert_eq!(non_null_cmd.released, 0);
        assert!(inv_cmd_oom.contains("failed to read EDK command name"));

        // Non-finite floats in JNI posture evaluator
        let posture = take_mock_jstring(
            Java_com_openeasy_mobile_core_MiniErtNative_nativeEvalPostureScore(
                env,
                ptr::null_mut(),
                f32::NAN,
                f32::INFINITY,
                f32::NEG_INFINITY,
                f32::NAN,
                f32::NAN,
            ),
        );
        assert!(posture.contains("\"engine\":\"MiniERT-Rust-Native\""));
        assert!(!posture.contains("NaN"));
    }
}

#[test]
fn test_notify_sys_invalid_lengths_corrupted_arrays_and_zero_leak() {
    let _guard = GLOBAL_STATE_LOCK.lock().unwrap_or_else(|e| e.into_inner());
    let baseline = alloc_stats();

    unsafe {
        // Oversized allocations return null cleanly
        assert_eq!(mini_ert_notify_sys(NRS_MALLOC, usize::MAX, 0), 0);
        assert_eq!(mini_ert_notify_sys(NRS_MALLOC, isize::MAX as usize, 0), 0);
        assert_eq!(mini_ert_notify_sys(NRS_MREALLOC, 0, usize::MAX), 0);
        assert_eq!(mini_ert_notify_sys(NRS_MREALLOC, 0xDEAD_BEEF, 64), 0);

        // Null / untracked free and array free are safe no-ops
        assert_eq!(mini_ert_notify_sys(NRS_MFREE, 0, 0), NR_OK);
        assert_eq!(mini_ert_notify_sys(NRS_MFREE, 0xDEAD_BEEF, 0), NR_OK);
        assert_eq!(
            mini_ert_notify_sys(NRS_FREE_ARY, (SDT_TEXT | DT_IS_ARY) as usize, 0),
            NR_OK
        );
        assert_eq!(
            mini_ert_notify_sys(NRS_FREE_ARY, (SDT_TEXT | DT_IS_ARY) as usize, 0xDEAD_BEEF),
            NR_OK
        );

        // Corrupted / undersized tracked array headers must never read out of bounds or leak
        let tiny = mini_ert_notify_sys(NRS_MALLOC, 2, 0) as *mut u8;
        assert!(!tiny.is_null());
        assert_eq!(
            mini_ert_notify_sys(NRS_FREE_ARY, (SDT_TEXT | DT_IS_ARY) as usize, tiny as usize),
            NR_OK
        );

        // dims = 65 (> 64)
        let bad_dims = mini_ert_notify_sys(NRS_MALLOC, 8, 0) as *mut u8;
        assert!(!bad_dims.is_null());
        ptr::write_unaligned(bad_dims as *mut i32, 65);
        assert_eq!(
            mini_ert_notify_sys(
                NRS_FREE_ARY,
                (SDT_TEXT | DT_IS_ARY) as usize,
                bad_dims as usize,
            ),
            NR_OK
        );

        // dims = 1, extent = 1000 inside an 8-byte buffer (claimed elements exceed buffer!)
        let oversized_extent = mini_ert_notify_sys(NRS_MALLOC, 8, 0) as *mut u8;
        assert!(!oversized_extent.is_null());
        ptr::write_unaligned(oversized_extent as *mut i32, 1);
        ptr::write_unaligned((oversized_extent as *mut i32).add(1), 1000);
        assert_eq!(
            mini_ert_notify_sys(
                NRS_FREE_ARY,
                (SDT_TEXT | DT_IS_ARY) as usize,
                oversized_extent as usize,
            ),
            NR_OK
        );

        // dims = 2, extent = [i32::MAX, i32::MAX] (product overflow)
        let overflow_extent = mini_ert_notify_sys(NRS_MALLOC, 12, 0) as *mut u8;
        assert!(!overflow_extent.is_null());
        ptr::write_unaligned(overflow_extent as *mut i32, 2);
        ptr::write_unaligned((overflow_extent as *mut i32).add(1), i32::MAX);
        ptr::write_unaligned((overflow_extent as *mut i32).add(2), i32::MAX);
        assert_eq!(
            mini_ert_notify_sys(
                NRS_FREE_ARY,
                (SDT_BIN | DT_IS_ARY) as usize,
                overflow_extent as usize,
            ),
            NR_OK
        );

        // SDT_BIN with payload length > i32::MAX is rejected and buffer is still freed
        let bad_bin = mini_ert_notify_sys(NRS_MALLOC, SDT_BIN_HEADER_BYTES, 0) as *mut u8;
        assert!(!bad_bin.is_null());
        ptr::copy_nonoverlapping(SDT_BIN_HEADER_MAGIC.to_ne_bytes().as_ptr(), bad_bin, 4);
        ptr::copy_nonoverlapping(u32::MAX.to_ne_bytes().as_ptr(), bad_bin.add(4), 4);
        let bad_bin_slot = MDataInf {
            value: MDataValue { bin_ptr: bad_bin },
            dt_data_type: SDT_BIN,
        };
        assert!(decode_and_free_return(bad_bin_slot).is_err());

        // Null runtime error string & unknown notification codes
        clear_last_runtime_error();
        assert_eq!(mini_ert_notify_sys(NRS_RUNTIME_ERR, 0, 0), NR_OK);
        assert_eq!(last_runtime_error().as_deref(), Some(""));
        assert_eq!(mini_ert_notify_sys(-1, 0, 0), 0);
        assert_eq!(mini_ert_notify_sys(0, 0, 0), 0);
        assert_eq!(mini_ert_notify_sys(i32::MAX, 0, 0), 0);
        assert_eq!(mini_ert_notify_sys(i32::MIN, 0, 0), 0);
    }

    let after = alloc_stats();
    assert_eq!(after.active_blocks, baseline.active_blocks);
    assert_eq!(after.active_bytes, baseline.active_bytes);
    assert!(after.failed_allocs > baseline.failed_allocs);
}

#[test]
fn test_ffi_guard_panic_isolation_c_abi() {
    // 1. Primitive / zero-value panic isolation
    assert_eq!(catch_ffi_or(0i32, || 42), 42);
    assert_eq!(catch_ffi_or(0i32, || panic!("str panic")), 0);
    assert_eq!(
        catch_ffi_or(0usize, || panic!("owned panic {}", 99)),
        0usize
    );
    assert_eq!(
        catch_ffi_or(JNI_FALSE, || std::panic::panic_any(12345u32)),
        JNI_FALSE
    );

    // 2. Unit panic isolation
    catch_ffi_unit(|| panic!("unit panic"));

    // 3. Double-panic safety when both body and error handler panic
    let double_fallback = catch_ffi_else(
        -7i32,
        || panic!("primary panic"),
        |_| panic!("secondary panic"),
    );
    assert_eq!(double_fallback, -7);

    // 4. Structured error JSON C-strings on panic (with JSON escaping & interior NUL handling)
    unsafe {
        let p_err = catch_cstr_error_json("miniert_alloc_stats_json", || {
            panic!("boom \"quoted\" \\path\nline2")
        });
        let err_json = take_cstr(p_err);
        assert!(err_json.contains("\"ok\":false"), "err_json={err_json}");
        assert!(err_json.contains("internal panic in miniert_alloc_stats_json"));
        assert!(err_json.contains("\\\"quoted\\\""));
        assert!(err_json.contains("\\\\path\\nline2"));

        let p_non_str = catch_cstr_error_json("miniert_eval_posture_score", || {
            std::panic::panic_any(404u32)
        });
        let non_str_json = take_cstr(p_non_str);
        assert!(non_str_json.contains("\"ok\":false"));
        assert!(non_str_json.contains("unexpected internal panic"));

        let p_load = catch_cstr_edk_load_json("miniert_load_edk_lib_json", || {
            panic!("loader fault {}", 7)
        });
        let load_json = take_cstr(p_load);
        assert!(load_json.contains("\"ok\":false"));
        assert!(load_json.contains("\"handle\":0"));
        assert!(load_json.contains("loader fault 7"));

        let p_check = catch_cstr_self_check_json("miniert_abi_self_check_json", || {
            panic!("self check fault")
        });
        let check_json = take_cstr(p_check);
        assert!(check_json.contains("\"passed\":false"));
        assert!(check_json.contains("\"ok\":false"));
        assert!(check_json.contains("self check fault"));

        // string_to_c_ptr preserves content when stripping interior NUL bytes
        let cleaned = take_cstr(string_to_c_ptr("ab\0cd".to_owned()));
        assert_eq!(cleaned, "abcd");
    }
}

#[test]
fn test_jni_panic_isolation_and_raii_resource_cleanup() {
    let vtable = make_mock_jni_vtable();
    let mut env_slot: JNIEnv = &vtable as *const JNINativeInterface;
    let env: *mut JNIEnv = &mut env_slot as *mut JNIEnv;

    unsafe {
        // 1. JNI JSON panic guards return structured error JSON JStrings
        let err_jstr = take_mock_jstring(catch_jni_error_json(
            env,
            "nativeInvokeEdkTextCmd",
            || panic!("jni invoke boom"),
        ));
        assert!(err_jstr.contains("\"ok\":false"));
        assert!(err_jstr.contains("jni invoke boom"));

        let load_jstr = take_mock_jstring(catch_jni_edk_load_json(
            env,
            "nativeLoadEdkLib",
            || panic!("jni load boom"),
        ));
        assert!(load_jstr.contains("\"ok\":false"));
        assert!(load_jstr.contains("\"handle\":0"));
        assert!(load_jstr.contains("jni load boom"));

        let check_jstr = take_mock_jstring(catch_jni_self_check_json(
            env,
            "nativeAbiSelfCheck",
            || panic!("jni self-check boom"),
        ));
        assert!(check_jstr.contains("\"passed\":false"));
        assert!(check_jstr.contains("\"ok\":false"));
        assert!(check_jstr.contains("jni self-check boom"));

        // 2. Null JNIEnv / null vtable returns null even when body panics
        assert!(catch_jni_error_json(ptr::null_mut(), "nativeAllocStatsJson", || {
            panic!("null env panic")
        })
        .is_null());
        let mut null_vtable: JNIEnv = ptr::null();
        assert!(catch_jni_error_json(
            &mut null_vtable as *mut JNIEnv,
            "nativeAllocStatsJson",
            || panic!("null vtable panic"),
        )
        .is_null());

        // 3. Panic while holding a JniStringCharsGuard MUST call ReleaseStringUTFChars
        let mut mock_jstr = MockJString::new("payload-before-panic");
        let str_panic_res = take_mock_jstring(catch_jni_error_json(
            env,
            "nativeLoadEdkLib",
            || {
                let _ = with_jni_string_chars(env, mock_jstr.as_jstring(), |bytes| -> String {
                    assert_eq!(bytes, b"payload-before-panic");
                    panic!("panic while holding JNI string chars");
                });
                ptr::null_mut()
            },
        ));
        assert_eq!(
            mock_jstr.released, 1,
            "ReleaseStringUTFChars must run on panic unwind"
        );
        assert!(str_panic_res.contains("\"ok\":false"));
        assert!(str_panic_res.contains("panic while holding JNI string chars"));

        // 4. Panic while holding a JniByteArrayElementsGuard MUST call ReleaseByteArrayElements
        let mut mock_arr = MockByteArray {
            bytes: b"miniert-bytes".to_vec(),
            released: false,
        };
        let arr_ptr = (&mut mock_arr as *mut MockByteArray) as JByteArray;
        let arr_panic_res: JString = catch_ffi_or(ptr::null_mut(), || {
            let _ = with_jni_byte_array(env, arr_ptr, |slice| -> String {
                assert_eq!(slice, b"miniert-bytes");
                panic!("panic while holding JNI byte array elements");
            });
            ptr::null_mut()
        });
        assert!(arr_panic_res.is_null());
        assert!(
            mock_arr.released,
            "ReleaseByteArrayElements(JNI_ABORT) must run on panic unwind"
        );
    }
}
