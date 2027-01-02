//! Core ABI, allocator, notify_sys, SHA-256, posture evaluator, C-ABI, and JNI bridge tests.

use core::mem::{align_of, offset_of, size_of};
use core::ptr;
use std::ffi::{CStr, CString};
use std::sync::atomic::{AtomicBool, Ordering};

use super::{make_mock_jni_vtable, MockByteArray, MockJString, GLOBAL_STATE_LOCK};
use crate::abi::*;
use crate::allocator::{alloc_stats, TrackedAllocator};
use crate::c_api::*;
use crate::crypto_algo::*;
use crate::edk_loader::{EdkCmdDescriptor, EdkLibDescriptor, PfnGetNewInf};
use crate::jni_bridge::*;
use crate::notify::*;

#[test]
fn test_edk_abi_constants_and_layout() {
    assert_eq!(NRS_FREE_ARY, 2023);
    assert_eq!(NRS_MALLOC, 2024);
    assert_eq!(NRS_MFREE, 2025);
    assert_eq!(NRS_MREALLOC, 2026);
    assert_eq!(NRS_RUNTIME_ERR, 2027);
    assert_eq!(NRS_GET_PRG_TYPE, 2030);
    assert_eq!(NAS_GET_LANG_ID, 1004);
    assert_eq!(NAS_GET_VER, 1005);
    assert_eq!(NL_SYS_NOTIFY_FUNCTION, 1);
    assert_eq!(LANG_UTF8, 5);
    assert_eq!(LIB_FORMAT_VER, 2026_0101);

    let info = MiniErtPlatformInfo::current();
    assert_eq!(info.lib_format_ver, LIB_FORMAT_VER);
    assert_eq!(info.lang_id, LANG_UTF8);
    assert_eq!(info.prg_type, PT_RELEASE_RUN_VER);

    #[cfg(target_pointer_width = "64")]
    {
        assert_eq!(size_of::<MDataInf>(), 20);
        assert_eq!(offset_of!(MDataInf, dt_data_type), 16);
        assert_eq!(info.mdata_inf_size, 20);
        assert_eq!(info.mdata_inf_dt_offset, 16);
    }
    #[cfg(target_pointer_width = "32")]
    {
        assert_eq!(size_of::<MDataInf>(), 12);
        assert_eq!(offset_of!(MDataInf, dt_data_type), 8);
        assert_eq!(info.mdata_inf_size, 12);
        assert_eq!(info.mdata_inf_dt_offset, 8);
    }
}

#[test]
fn test_miniert_notify_and_sdt_codes_match_edk_abi() {
    // Library format, system version, language, program type, and OS bitmasks
    assert_eq!(LEGACY_LIB_FORMAT_VER, 2000_0101);
    assert_eq!(LIB_FORMAT_VER, 2026_0101);
    assert_eq!(OPENEASY_SYSTEM_MAJOR_VER, 6);
    assert_eq!(OPENEASY_SYSTEM_MINOR_VER, 0);
    assert_eq!(ERT_MAJOR_VER, 1);
    assert_eq!(ERT_MINOR_VER, 0);

    assert_eq!(LANG_GBK, 1);
    assert_eq!(LANG_ENGLISH, 2);
    assert_eq!(LANG_BIG5, 3);
    assert_eq!(LANG_SHIFT_JIS, 4);
    assert_eq!(LANG_UTF8, 5);

    assert_eq!(PT_EDIT_VER, 1);
    assert_eq!(PT_DEBUG_RUN_VER, 2);
    assert_eq!(PT_RELEASE_RUN_VER, 3);

    assert_eq!(OS_WINDOWS, 0x8000_0000);
    assert_eq!(OS_LINUX, 0x4000_0000);
    assert_eq!(OS_UNIX, 0x2000_0000);
    assert_eq!(OS_ANDROID, 0x1000_0000);
    assert_eq!(OS_ALL, OS_WINDOWS | OS_LINUX | OS_UNIX | OS_ANDROID);
    assert_eq!(OS_ALL, 0xF000_0000);

    // NotifyLib codes (edk-abi::NotifyLib)
    assert_eq!(NotifyLib::SYS_NOTIFY_FUNCTION.raw(), 1);
    assert_eq!(NotifyLib::FREE_LIB_DATA.raw(), 6);
    assert_eq!(NotifyLib::GET_CMD_FUNC_NAMES.raw(), 14);
    assert_eq!(NotifyLib::GET_NOTIFY_LIB_FUNC_NAME.raw(), 15);
    assert_eq!(NotifyLib::GET_DEPENDENT_LIBS.raw(), 16);
    assert_eq!(NL_SYS_NOTIFY_FUNCTION, NotifyLib::SYS_NOTIFY_FUNCTION.raw());
    assert_eq!(NL_FREE_LIB_DATA, NotifyLib::FREE_LIB_DATA.raw());

    // NotifySys codes (edk-abi::NotifySys)
    assert_eq!(NotifySys::NAS_GET_LANG_ID.raw(), 1004);
    assert_eq!(NotifySys::NAS_GET_VER.raw(), 1005);
    assert_eq!(NotifySys::NAS_GET_PATH.raw(), 1006);
    assert_eq!(NotifySys::NRS_FREE_ARY.raw(), 2023);
    assert_eq!(NotifySys::NRS_MALLOC.raw(), 2024);
    assert_eq!(NotifySys::NRS_MFREE.raw(), 2025);
    assert_eq!(NotifySys::NRS_MREALLOC.raw(), 2026);
    assert_eq!(NotifySys::NRS_RUNTIME_ERR.raw(), 2027);
    assert_eq!(NotifySys::NRS_EXIT_PROGRAM.raw(), 2028);
    assert_eq!(NotifySys::NRS_GET_DATA_TYPE_KIND.raw(), 2029);
    assert_eq!(NotifySys::NRS_GET_PRG_TYPE.raw(), 2030);

    assert_eq!(NAS_GET_LANG_ID, NotifySys::NAS_GET_LANG_ID.raw());
    assert_eq!(NAS_GET_VER, NotifySys::NAS_GET_VER.raw());
    assert_eq!(NAS_GET_PATH, NotifySys::NAS_GET_PATH.raw());
    assert_eq!(NRS_FREE_ARY, NotifySys::NRS_FREE_ARY.raw());
    assert_eq!(NRS_MALLOC, NotifySys::NRS_MALLOC.raw());
    assert_eq!(NRS_MFREE, NotifySys::NRS_MFREE.raw());
    assert_eq!(NRS_MREALLOC, NotifySys::NRS_MREALLOC.raw());
    assert_eq!(NRS_RUNTIME_ERR, NotifySys::NRS_RUNTIME_ERR.raw());
    assert_eq!(NRS_EXIT_PROGRAM, NotifySys::NRS_EXIT_PROGRAM.raw());
    assert_eq!(NRS_GET_DATA_TYPE_KIND, NotifySys::NRS_GET_DATA_TYPE_KIND.raw());
    assert_eq!(NRS_GET_PRG_TYPE, NotifySys::NRS_GET_PRG_TYPE.raw());

    // NotifyResult codes
    assert_eq!(NR_OK, 0);
    assert_eq!(NR_ERR, !0usize);
    assert_eq!(NR_DELAY_FREE, 2015);

    // All 19 SDT_* system data type codes + DT_IS_* flags (edk-abi::SDT_*)
    assert_eq!(SDT_NULL, 0x0000_0000);
    assert_eq!(SDT_ALL, 0x8000_0000);
    assert_eq!(SDT_BYTE, 0x8000_0101);
    assert_eq!(SDT_SHORT, 0x8000_0201);
    assert_eq!(SDT_INT, 0x8000_0301);
    assert_eq!(SDT_INT64, 0x8000_0401);
    assert_eq!(SDT_FLOAT, 0x8000_0501);
    assert_eq!(SDT_DOUBLE, 0x8000_0601);
    assert_eq!(SDT_UINT32, 0x8000_0701);
    assert_eq!(SDT_UINT64, 0x8000_0801);
    assert_eq!(SDT_UINT16, 0x8000_0901);
    assert_eq!(SDT_INT_PTR, 0x8000_0A01);
    assert_eq!(SDT_PTR, 0x8000_0B01);
    assert_eq!(SDT_BOOL, 0x8000_0002);
    assert_eq!(SDT_DATE_TIME, 0x8000_0003);
    assert_eq!(SDT_TEXT, 0x8000_0004);
    assert_eq!(SDT_BIN, 0x8000_0005);
    assert_eq!(SDT_SUB_PTR, 0x8000_0006);
    assert_eq!(SDT_STATEMENT, 0x8000_0008);
    assert_eq!(DT_IS_ARY, 0x2000_0000);
    assert_eq!(DT_IS_VAR, 0x2000_0000);
}

#[test]
fn test_miniert_ffi_abi_sizes_and_wire_packing_match_edk_abi() {
    let ptr_sz = size_of::<*const core::ffi::c_void>();

    // Primitive FFI alias widths
    assert_eq!(size_of::<DataType>(), 4);
    assert_eq!(size_of::<Dword>(), 4);
    assert_eq!(size_of::<Word>(), 2);
    assert_eq!(size_of::<Byte>(), 1);
    assert_eq!(size_of::<Bool>(), 4);
    assert_eq!(size_of::<NotifyRet>(), ptr_sz);
    assert_eq!(size_of::<NotifyParam>(), ptr_sz);
    assert_eq!(size_of::<NotifyLib>(), 4);
    assert_eq!(size_of::<NotifySys>(), 4);

    // Function pointer FFI sizes & null-pointer niche optimization
    assert_eq!(size_of::<PfnNotifySys>(), ptr_sz);
    assert_eq!(size_of::<PfnNotifyLib>(), ptr_sz);
    assert_eq!(size_of::<PfnExecuteCmd>(), ptr_sz);
    assert_eq!(size_of::<PfnGetNewInf>(), ptr_sz);
    assert_eq!(size_of::<Option<PfnNotifyLib>>(), ptr_sz);
    assert_eq!(size_of::<Option<PfnExecuteCmd>>(), ptr_sz);

    // Core EDK structs & unions
    assert_eq!(size_of::<UnitRef>(), 8);
    assert_eq!(align_of::<UnitRef>(), 4);
    assert_eq!(offset_of!(UnitRef, form_id), 0);
    assert_eq!(offset_of!(UnitRef, unit_id), 4);

    assert_eq!(size_of::<StatementCallData>(), 2 * ptr_sz);
    assert_eq!(align_of::<StatementCallData>(), ptr_sz);
    assert_eq!(offset_of!(StatementCallData, sub_code_adr), 0);
    assert_eq!(offset_of!(StatementCallData, sub_ebp), ptr_sz);

    assert_eq!(size_of::<MDataValue>(), 2 * ptr_sz);
    assert_eq!(size_of::<MDataInf>(), 2 * ptr_sz + 4);
    assert_eq!(align_of::<MDataInf>(), 1);
    assert_eq!(offset_of!(MDataInf, value), 0);
    assert_eq!(offset_of!(MDataInf, dt_data_type), 2 * ptr_sz);

    // Verify exact packed(1) wire bytes of MDataInf match C++ #pragma pack(push, 1)
    let slot = MDataInf::from_int(0x1122_3344);
    let raw_bytes = unsafe {
        core::slice::from_raw_parts(&slot as *const MDataInf as *const u8, size_of::<MDataInf>())
    };
    assert_eq!(&raw_bytes[0..4], &0x1122_3344i32.to_ne_bytes());
    assert_eq!(
        &raw_bytes[2 * ptr_sz..2 * ptr_sz + 4],
        &SDT_INT.to_ne_bytes()
    );

    // MiniErtPlatformInfo & compact loader descriptors
    assert_eq!(size_of::<MiniErtPlatformInfo>(), 36);
    assert_eq!(align_of::<MiniErtPlatformInfo>(), 4);
    assert_eq!(offset_of!(MiniErtPlatformInfo, mdata_inf_size), 24);
    assert_eq!(offset_of!(MiniErtPlatformInfo, mdata_inf_dt_offset), 28);
    assert_eq!(offset_of!(MiniErtPlatformInfo, os_flag), 32);

    #[cfg(target_pointer_width = "64")]
    {
        assert_eq!(size_of::<EdkCmdDescriptor>(), 40);
        assert_eq!(offset_of!(EdkCmdDescriptor, ret_type), 24);
        assert_eq!(offset_of!(EdkCmdDescriptor, func), 32);
        assert_eq!(size_of::<EdkLibDescriptor>(), 64);
        assert_eq!(offset_of!(EdkLibDescriptor, notify_lib), 40);
        assert_eq!(offset_of!(EdkLibDescriptor, cmds), 56);
    }
    #[cfg(target_pointer_width = "32")]
    {
        assert_eq!(size_of::<EdkCmdDescriptor>(), 24);
        assert_eq!(offset_of!(EdkCmdDescriptor, ret_type), 12);
        assert_eq!(offset_of!(EdkCmdDescriptor, func), 20);
        assert_eq!(size_of::<EdkLibDescriptor>(), 36);
        assert_eq!(offset_of!(EdkLibDescriptor, notify_lib), 24);
        assert_eq!(offset_of!(EdkLibDescriptor, cmds), 32);
    }
}

#[test]
fn test_tracked_allocator_zero_leak_and_safety() {
    let alloc = TrackedAllocator::new();

    // 1. Malloc zero-initializes memory
    let p = alloc.malloc(128);
    assert!(!p.is_null());
    unsafe {
        assert!(core::slice::from_raw_parts(p, 128).iter().all(|&b| b == 0));
        ptr::write_bytes(p, 0x5A, 128);
    }
    let s1 = alloc.stats();
    assert_eq!(s1.active_blocks, 1);
    assert_eq!(s1.active_bytes, 128);
    assert_eq!(s1.total_allocs, 1);
    assert_eq!(s1.peak_bytes, 128);

    // 2. Realloc grow preserves data and zero-initializes tail
    let q = alloc.mrealloc(p, 512);
    assert!(!q.is_null());
    unsafe {
        let buf = core::slice::from_raw_parts(q, 512);
        assert!(buf[..128].iter().all(|&b| b == 0x5A));
        assert!(buf[128..].iter().all(|&b| b == 0));
    }
    let s2 = alloc.stats();
    assert_eq!(s2.active_blocks, 1);
    assert_eq!(s2.active_bytes, 512);
    assert_eq!(s2.peak_bytes, 512);
    assert_eq!(s2.total_reallocs, 1);

    // 3. Realloc shrink preserves prefix and reduces active_bytes
    let r = alloc.mrealloc(q, 64);
    assert!(!r.is_null());
    unsafe {
        assert!(core::slice::from_raw_parts(r, 64).iter().all(|&b| b == 0x5A));
    }
    let s3 = alloc.stats();
    assert_eq!(s3.active_blocks, 1);
    assert_eq!(s3.active_bytes, 64);
    assert_eq!(s3.peak_bytes, 512);

    // 4. Zero-size malloc returns valid unique pointer, safely freeable
    let z = alloc.malloc(0);
    assert!(!z.is_null());
    assert_eq!(alloc.stats().active_blocks, 2);
    assert!(alloc.mfree(z));

    // 5. Free and safe double-free rejection
    assert!(alloc.mfree(r));
    assert!(!alloc.mfree(r)); // Double-free must be a safe no-op!
    assert!(!alloc.mfree(ptr::null_mut()));
    assert!(!alloc.mfree(0xDEAD_BEEFusize as *mut u8)); // Foreign pointer rejected safely

    // 6. Realloc(null, n) behaves like malloc(n); realloc(ptr, 0) frees ptr
    let m = alloc.mrealloc(ptr::null_mut(), 48);
    assert!(!m.is_null());
    assert!(alloc.mrealloc(m, 0).is_null());

    let final_stats = alloc.stats();
    assert_eq!(final_stats.active_blocks, 0);
    assert_eq!(final_stats.active_bytes, 0);
    assert_eq!(final_stats.total_allocs, final_stats.total_frees);
}

#[test]
fn test_tracked_allocator_multithreaded_zero_leak() {
    use std::sync::Arc;
    use std::thread;

    let alloc = Arc::new(TrackedAllocator::new());
    let mut handles = Vec::new();
    for tid in 0..8usize {
        let a = Arc::clone(&alloc);
        handles.push(thread::spawn(move || {
            let mut ptrs = Vec::new();
            for i in 0..100usize {
                let sz = ((tid + 1) * 16) + i;
                let p = a.malloc(sz);
                assert!(!p.is_null());
                unsafe {
                    ptr::write(p, (tid ^ i) as u8);
                }
                let q = a.mrealloc(p, sz + 32);
                assert!(!q.is_null());
                assert_eq!(unsafe { ptr::read(q) }, (tid ^ i) as u8);
                ptrs.push(q);
            }
            for p in ptrs {
                assert!(a.mfree(p));
            }
        }));
    }
    for h in handles {
        h.join().unwrap();
    }
    let st = alloc.stats();
    assert_eq!(st.active_blocks, 0);
    assert_eq!(st.active_bytes, 0);
    assert_eq!(st.total_allocs, 800);
    assert_eq!(st.total_frees, 800);
    assert_eq!(st.total_reallocs, 800);
}

#[test]
fn test_notify_sys_edk_compatibility_and_support_lib_binding() {
    let _guard = GLOBAL_STATE_LOCK.lock().unwrap();
    let baseline = alloc_stats();

    unsafe {
        assert_eq!(mini_ert_notify_sys(NAS_GET_LANG_ID, 0, 0), LANG_UTF8 as usize);
        assert_eq!(mini_ert_notify_sys(NAS_GET_VER, 0, 0), ERT_MAJOR_VER as usize);
        assert_eq!(
            mini_ert_notify_sys(NRS_GET_PRG_TYPE, 0, 0),
            PT_RELEASE_RUN_VER as usize
        );

        // Runtime error recording (non-crashing)
        clear_last_runtime_error();
        let err_cstr = CString::new("sample runtime fault").unwrap();
        assert_eq!(
            mini_ert_notify_sys(NRS_RUNTIME_ERR, err_cstr.as_ptr() as usize, 0),
            NR_OK
        );
        assert_eq!(
            last_runtime_error().as_deref(),
            Some("sample runtime fault")
        );
        assert!(runtime_error_count() >= 1);

        // Support library binding simulation
        static RECEIVED_CALLBACK: AtomicBool = AtomicBool::new(false);
        unsafe extern "C" fn fake_support_lib(
            msg: i32,
            p1: NotifyParam,
            _p2: NotifyParam,
        ) -> NotifyRet {
            if msg == NL_SYS_NOTIFY_FUNCTION && p1 != 0 {
                let sys: PfnNotifySys = core::mem::transmute(p1);
                let mem = sys(NRS_MALLOC, 96, 0) as *mut u8;
                if mem.is_null() {
                    return NR_ERR;
                }
                ptr::write_bytes(mem, 0xCC, 96);
                let grown = sys(NRS_MREALLOC, mem as usize, 160) as *mut u8;
                if grown.is_null() {
                    sys(NRS_MFREE, mem as usize, 0);
                    return NR_ERR;
                }
                let slice = core::slice::from_raw_parts(grown, 160);
                let ok = slice[..96].iter().all(|&b| b == 0xCC)
                    && slice[96..].iter().all(|&b| b == 0);
                sys(NRS_MFREE, grown as usize, 0);
                if ok {
                    RECEIVED_CALLBACK.store(true, Ordering::SeqCst);
                    return NR_OK;
                }
            }
            NR_ERR
        }

        assert_eq!(miniert_bind_support_lib(fake_support_lib), NR_OK);
        assert!(RECEIVED_CALLBACK.load(Ordering::SeqCst));
        assert!(bound_support_lib_count() >= 1);
    }

    // End-to-end self-check passes with zero leaks
    let report = run_abi_self_check();
    assert!(report.passed, "ABI self check failed: {:?}", report);
    let after = alloc_stats();
    assert_eq!(after.active_blocks, baseline.active_blocks);
    assert_eq!(after.active_bytes, baseline.active_bytes);
}

#[test]
fn test_sha256_nist_vectors() {
    // FIPS 180-4 / RFC 6234 official test vectors
    assert_eq!(
        sha256_hex(b""),
        "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"
    );
    assert_eq!(
        sha256_hex(b"abc"),
        "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"
    );
    assert_eq!(
        sha256_hex(b"abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"),
        "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"
    );
    // Streaming multi-chunk equivalence
    let mut hasher = Sha256::new();
    hasher.update(b"abcdbcdecdefdefg");
    hasher.update(b"efghfghighijhijkijkl");
    hasher.update(b"jklmklmnlmnomnopnopq");
    let digest = hasher.finalize();
    assert_eq!(
        digest,
        sha256_bytes(b"abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq")
    );

    // 1,000,000 repetitions of 'a'
    let mut million = Sha256::new();
    let chunk = [b'a'; 1000];
    for _ in 0..1000 {
        million.update(&chunk);
    }
    let d = million.finalize();
    let mut hex = String::with_capacity(64);
    for b in d {
        hex.push_str(&format!("{:02x}", b));
    }
    assert_eq!(
        hex,
        "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0"
    );
}

#[test]
fn test_posture_evaluator_scores_and_json() {
    // Ideal healthy posture -> 100.0, Grade A
    let ideal = eval_posture_score(0.5, 0.5, 52.0, 32.0, 8.0);
    assert_eq!(ideal.front, 100.0);
    assert_eq!(ideal.side, 100.0);
    assert_eq!(ideal.overall, 100.0);
    assert_eq!(ideal.grade, "A");
    assert_eq!(ideal.engine, "MiniERT-Rust-Native");
    assert_eq!(
        ideal.to_json(),
        r#"{"overall":100.0,"front":100.0,"side":100.0,"grade":"A","engine":"MiniERT-Rust-Native"}"#
    );

    // Moderate forward head & thoracic kyphosis
    let moderate = eval_posture_score(5.0, 3.5, 42.0, 48.0, 15.0);
    assert!(moderate.front < 85.0 && moderate.front > 65.0);
    assert!(moderate.side < 75.0 && moderate.side > 55.0);
    assert!(moderate.overall < 80.0 && moderate.overall > 60.0);
    assert!(moderate.to_json().contains("\"engine\":\"MiniERT-Rust-Native\""));

    // Severe deformity clamps cleanly to [0, 100], Grade E
    let severe = eval_posture_score(40.0, 30.0, 20.0, 80.0, 35.0);
    assert_eq!(severe.front, 0.0);
    assert_eq!(severe.side, 0.0);
    assert_eq!(severe.overall, 0.0);
    assert_eq!(severe.grade, "E");

    // Non-finite inputs sanitize safely without NaN in JSON
    let nan_safe = eval_posture_score(f64::NAN, f64::INFINITY, f64::NEG_INFINITY, f64::NAN, f64::NAN);
    assert!(nan_safe.overall.is_finite());
    assert!(!nan_safe.to_json().contains("NaN"));
}

#[test]
fn test_c_api_exports() {
    let _guard = GLOBAL_STATE_LOCK.lock().unwrap();
    unsafe {
        let ver = CStr::from_ptr(miniert_version()).to_str().unwrap();
        assert!(ver.starts_with("openeasy-miniert "));

        assert_eq!(miniert_abi_self_check(), 1);

        let check_json_ptr = miniert_abi_self_check_json();
        assert!(!check_json_ptr.is_null());
        let check_json = CStr::from_ptr(check_json_ptr).to_str().unwrap().to_owned();
        miniert_free_cstr(check_json_ptr);
        assert!(check_json.contains("\"passed\":true"));

        let stats_ptr = miniert_alloc_stats_json();
        assert!(!stats_ptr.is_null());
        let stats_json = CStr::from_ptr(stats_ptr).to_str().unwrap().to_owned();
        miniert_free_cstr(stats_ptr);
        assert!(stats_json.contains("\"active_blocks\":"));
        assert!(stats_json.contains("\"total_allocs\":"));

        let msg = b"OpenEasy MiniERT";
        let hash_ptr = miniert_sha256_hex(msg.as_ptr(), msg.len());
        assert!(!hash_ptr.is_null());
        let hash = CStr::from_ptr(hash_ptr).to_str().unwrap().to_owned();
        miniert_free_cstr(hash_ptr);
        assert_eq!(hash, sha256_hex(msg));

        let empty_hash_ptr = miniert_sha256_hex(ptr::null(), 0);
        let empty_hash = CStr::from_ptr(empty_hash_ptr).to_str().unwrap().to_owned();
        miniert_free_cstr(empty_hash_ptr);
        assert_eq!(empty_hash, sha256_hex(b""));

        let posture_ptr = miniert_eval_posture_score(1.0, 1.0, 51.0, 33.0, 8.0);
        let posture = CStr::from_ptr(posture_ptr).to_str().unwrap().to_owned();
        miniert_free_cstr(posture_ptr);
        assert!(posture.contains("\"grade\":\"A\""));
        assert!(posture.contains("\"engine\":\"MiniERT-Rust-Native\""));

        // Freeing null is safe no-op
        miniert_free_cstr(ptr::null_mut());
    }
}

#[test]
fn test_jni_bridge_with_mock_env() {
    let _guard = GLOBAL_STATE_LOCK.lock().unwrap();

    let vtable = make_mock_jni_vtable();
    let mut env_slot: JNIEnv = &vtable as *const JNINativeInterface;
    let env: *mut JNIEnv = &mut env_slot as *mut JNIEnv;

    unsafe {
        assert_eq!(JNI_OnLoad(ptr::null_mut(), ptr::null_mut()), JNI_VERSION_1_6);

        let ver_obj = Java_com_openeasy_mobile_core_MiniErtNative_nativeVersion(env, ptr::null_mut());
        let ver = *Box::from_raw(ver_obj as *mut String);
        assert!(ver.contains("openeasy-miniert/0.1.0"));
        assert!(ver.contains("edk-abi=20260101"));

        let check_obj = Java_com_openeasy_mobile_core_MiniErtNative_nativeAbiSelfCheck(env, ptr::null_mut());
        let check_json = *Box::from_raw(check_obj as *mut String);
        assert!(check_json.contains("\"passed\":true"));
        assert!(check_json.contains("\"lib_format_ver\":20260101"));

        let stats_obj = Java_com_openeasy_mobile_core_MiniErtNative_nativeAllocStatsJson(env, ptr::null_mut());
        let stats = *Box::from_raw(stats_obj as *mut String);
        assert!(stats.contains("\"active_blocks\":"));

        let mut mock_arr = MockByteArray {
            bytes: b"abc".to_vec(),
            released: false,
        };
        let hash_obj = Java_com_openeasy_mobile_core_MiniErtNative_nativeSha256Hex(
            env,
            ptr::null_mut(),
            (&mut mock_arr as *mut MockByteArray) as JByteArray,
        );
        let hash = *Box::from_raw(hash_obj as *mut String);
        assert!(mock_arr.released, "ReleaseByteArrayElements must be called");
        assert_eq!(
            hash,
            "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"
        );

        let posture_obj = Java_com_openeasy_mobile_core_MiniErtNative_nativeEvalPostureScore(
            env,
            ptr::null_mut(),
            0.5f32,
            0.5f32,
            52.0f32,
            32.0f32,
            8.0f32,
        );
        let posture = *Box::from_raw(posture_obj as *mut String);
        assert_eq!(
            posture,
            r#"{"overall":100.0,"front":100.0,"side":100.0,"grade":"A","engine":"MiniERT-Rust-Native"}"#
        );

        // EDK JNI methods: null/invalid error paths + ReleaseStringUTFChars verification
        let mut bad_path = MockJString::new("Z:/does_not_exist/fake_edk.so");
        let load_err_obj = Java_com_openeasy_mobile_core_MiniErtNative_nativeLoadEdkLib(
            env,
            ptr::null_mut(),
            bad_path.as_jstring(),
        );
        let load_err = *Box::from_raw(load_err_obj as *mut String);
        assert_eq!(bad_path.released, 1);
        assert!(load_err.contains("\"ok\":false"));

        let mut cmd = MockJString::new("reverse_utf8");
        let mut args = MockJString::new(r#"["hello"]"#);
        let inv_err_obj = Java_com_openeasy_mobile_core_MiniErtNative_nativeInvokeEdkTextCmd(
            env,
            ptr::null_mut(),
            987_654,
            cmd.as_jstring(),
            args.as_jstring(),
        );
        let inv_err = *Box::from_raw(inv_err_obj as *mut String);
        assert_eq!(cmd.released, 1);
        assert_eq!(args.released, 1);
        assert!(inv_err.contains("\"ok\":false"));

        assert_eq!(
            Java_com_openeasy_mobile_core_MiniErtNative_nativeUnloadEdkLib(
                env,
                ptr::null_mut(),
                987_654
            ),
            JNI_FALSE
        );
        assert_eq!(
            Java_com_openeasy_mobile_core_MiniErtNative_nativeUnloadEdkLib(
                env,
                ptr::null_mut(),
                -1
            ),
            JNI_FALSE
        );
        let count = Java_com_openeasy_mobile_core_MiniErtNative_nativeLoadedEdkCount(
            env,
            ptr::null_mut(),
        );
        assert!(count >= 0);
    }
}

#[test]
fn test_notify_sys_multithreaded_allocator_stress_zero_leak() {
    use std::thread;

    let _guard = GLOBAL_STATE_LOCK.lock().unwrap();
    let baseline = alloc_stats();

    const THREADS: usize = 8;
    const CYCLES_PER_THREAD: usize = 500;

    let mut handles = Vec::with_capacity(THREADS);
    for tid in 0..THREADS {
        handles.push(thread::spawn(move || {
            for iter in 0..CYCLES_PER_THREAD {
                let init_sz = 17 + ((tid * 31 + iter * 13) % 256);
                let grow_sz = init_sz + 64 + ((tid * 19 + iter * 7) % 512);
                let pattern = (((tid * 37 + iter * 11) % 251) + 1) as u8;

                unsafe {
                    // 1. NRS_MALLOC and verify zero-initialization
                    let p = mini_ert_notify_sys(NRS_MALLOC, init_sz, 0) as *mut u8;
                    assert!(!p.is_null(), "NRS_MALLOC returned null");
                    assert!(
                        core::slice::from_raw_parts(p, init_sz)
                            .iter()
                            .all(|&b| b == 0),
                        "NRS_MALLOC buffer was not zero-initialized"
                    );

                    // 2. Write unique per-thread/per-cycle byte pattern
                    ptr::write_bytes(p, pattern, init_sz);

                    // 3. NRS_MREALLOC grow and verify prefix + zero-tail
                    let q = mini_ert_notify_sys(NRS_MREALLOC, p as usize, grow_sz) as *mut u8;
                    assert!(!q.is_null(), "NRS_MREALLOC returned null");
                    let grown = core::slice::from_raw_parts(q, grow_sz);
                    assert!(
                        grown[..init_sz].iter().all(|&b| b == pattern),
                        "NRS_MREALLOC corrupted existing prefix"
                    );
                    assert!(
                        grown[init_sz..].iter().all(|&b| b == 0),
                        "NRS_MREALLOC failed to zero-initialize grown tail"
                    );

                    // 4. NRS_MFREE
                    assert_eq!(mini_ert_notify_sys(NRS_MFREE, q as usize, 0), NR_OK);
                }
            }
        }));
    }

    for h in handles {
        h.join().expect("stress worker thread panicked");
    }

    let after = alloc_stats();
    let expected_ops = (THREADS * CYCLES_PER_THREAD) as u64;
    assert_eq!(
        after.active_blocks, baseline.active_blocks,
        "allocator leaked active_blocks"
    );
    assert_eq!(
        after.active_bytes, baseline.active_bytes,
        "allocator leaked active_bytes"
    );
    assert_eq!(after.total_allocs - baseline.total_allocs, expected_ops);
    assert_eq!(after.total_reallocs - baseline.total_reallocs, expected_ops);
    assert_eq!(after.total_frees - baseline.total_frees, expected_ops);
}

#[test]
fn test_jni_mutf8_decoding_and_null_guards() {
    // Standard UTF-8 fast path
    assert_eq!(decode_mutf8("易镜MiniERT".as_bytes()), "易镜MiniERT");
    // Modified UTF-8 CESU-8 6-byte surrogate pair for U+1F680 ('🚀')
    let cesu8_rocket = [0xEDu8, 0xA0, 0xBD, 0xED, 0xBA, 0x80];
    assert_eq!(decode_mutf8(&cesu8_rocket), "🚀");
    // Modified UTF-8 2-byte NUL (0xC0 0x80)
    assert_eq!(decode_mutf8(&[b'a', 0xC0, 0x80, b'b']), "a\0b");

    // Null JNIEnv guards must never dereference null
    unsafe {
        assert!(
            Java_com_openeasy_mobile_core_MiniErtNative_nativeLoadEdkLib(
                ptr::null_mut(),
                ptr::null_mut(),
                ptr::null_mut(),
            )
            .is_null()
        );
        assert!(
            Java_com_openeasy_mobile_core_MiniErtNative_nativeInvokeEdkTextCmd(
                ptr::null_mut(),
                ptr::null_mut(),
                1,
                ptr::null_mut(),
                ptr::null_mut(),
            )
            .is_null()
        );
    }
}
