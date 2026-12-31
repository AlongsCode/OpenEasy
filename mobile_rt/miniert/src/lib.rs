//! OpenEasy MiniERT — Lightweight Native Mobile Runtime.
//!
//! Provides an EDK-ABI-aligned, zero-dependency mobile runtime compiled as
//! `libopeneasy_miniert.so` (`cdylib` + `rlib`):
//! - `abi`: EDK notification codes, `MDataInf` C-ABI layout, platform info
//! - `allocator`: Thread-safe tracked allocator backing `NRS_MALLOC` / `NRS_MFREE` / `NRS_MREALLOC`
//! - `notify`: `mini_ert_notify_sys` host callback & `miniert_bind_support_lib` binder
//! - `edk_loader`: Real dynamic EDK `.so`/`.dll` host (`dlopen` / `LoadLibraryA`) & command dispatcher
//! - `crypto_algo`: Pure-Rust RFC 6234 SHA-256 & native posture evaluator
//! - `c_api`: Clean `extern "C"` FFI exports for HarmonyOS NAPI / C / Swift
//! - `jni_bridge`: Zero-dependency JNI 1.6 bridge for `com.openeasy.mobile.core.MiniErtNative`

pub mod abi;
pub mod allocator;
pub mod c_api;
pub mod crypto_algo;
pub mod edk_loader;
pub mod jni_bridge;
pub mod notify;

#[cfg(test)]
mod tests {
    use core::ffi::c_char;
    use core::mem::{offset_of, size_of};
    use core::ptr;
    use std::ffi::{CStr, CString};
    use std::sync::atomic::{AtomicBool, Ordering};
    use std::sync::Mutex;

    use crate::abi::*;
    use crate::allocator::{alloc_stats, TrackedAllocator};
    use crate::c_api::*;
    use crate::crypto_algo::*;
    use crate::edk_loader::*;
    use crate::jni_bridge::*;
    use crate::notify::*;

    // Serialize tests that inspect global allocator or global runtime error state.
    static GLOBAL_STATE_LOCK: Mutex<()> = Mutex::new(());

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
        assert_eq!(digest, sha256_bytes(b"abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"));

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

    struct MockByteArray {
        bytes: Vec<u8>,
        released: bool,
    }

    struct MockJString {
        cstr: CString,
        released: usize,
    }

    impl MockJString {
        fn new(s: &str) -> Self {
            Self {
                cstr: CString::new(s).unwrap(),
                released: 0,
            }
        }

        fn as_jstring(&mut self) -> JString {
            (self as *mut Self) as JString
        }
    }

    fn make_mock_jni_vtable() -> JNINativeInterface {
        unsafe extern "system" fn mock_get_version(_env: *mut JNIEnv) -> JInt {
            JNI_VERSION_1_6
        }

        unsafe extern "system" fn mock_new_string_utf(
            _env: *mut JNIEnv,
            utf: *const c_char,
        ) -> JString {
            let s = CStr::from_ptr(utf).to_str().unwrap().to_owned();
            Box::into_raw(Box::new(s)) as JString
        }

        unsafe extern "system" fn mock_get_string_utf_length(
            _env: *mut JNIEnv,
            string: JString,
        ) -> JSize {
            let s = &*(string as *const MockJString);
            s.cstr.as_bytes().len() as JSize
        }

        unsafe extern "system" fn mock_get_string_utf_chars(
            _env: *mut JNIEnv,
            string: JString,
            is_copy: *mut JBoolean,
        ) -> *const c_char {
            if !is_copy.is_null() {
                *is_copy = JNI_FALSE;
            }
            let s = &*(string as *const MockJString);
            s.cstr.as_ptr()
        }

        unsafe extern "system" fn mock_release_string_utf_chars(
            _env: *mut JNIEnv,
            string: JString,
            utf: *const c_char,
        ) {
            let s = &mut *(string as *mut MockJString);
            assert_eq!(utf, s.cstr.as_ptr());
            s.released += 1;
        }

        unsafe extern "system" fn mock_get_array_length(
            _env: *mut JNIEnv,
            array: JArray,
        ) -> JSize {
            let arr = &*(array as *const MockByteArray);
            arr.bytes.len() as JSize
        }

        unsafe extern "system" fn mock_get_byte_array_elements(
            _env: *mut JNIEnv,
            array: JByteArray,
            is_copy: *mut JBoolean,
        ) -> *mut JByte {
            if !is_copy.is_null() {
                *is_copy = JNI_FALSE;
            }
            let arr = &mut *(array as *mut MockByteArray);
            arr.bytes.as_mut_ptr() as *mut JByte
        }

        unsafe extern "system" fn mock_release_byte_array_elements(
            _env: *mut JNIEnv,
            array: JByteArray,
            _elems: *mut JByte,
            mode: JInt,
        ) {
            assert_eq!(mode, JNI_ABORT);
            let arr = &mut *(array as *mut MockByteArray);
            arr.released = true;
        }

        JNINativeInterface {
            _pad0: [ptr::null(); 4],
            get_version: mock_get_version,
            _pad1: [ptr::null(); 162],
            new_string_utf: mock_new_string_utf,
            get_string_utf_length: mock_get_string_utf_length,
            get_string_utf_chars: mock_get_string_utf_chars,
            release_string_utf_chars: mock_release_string_utf_chars,
            get_array_length: mock_get_array_length,
            _pad3: [ptr::null(); 12],
            get_byte_array_elements: mock_get_byte_array_elements,
            _pad4: [ptr::null(); 7],
            release_byte_array_elements: mock_release_byte_array_elements,
            _pad5: [ptr::null(); 40],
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

            // New EDK JNI methods: null/invalid error paths + ReleaseStringUTFChars verification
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
    fn test_edk_loader_error_handling() {
        let _guard = GLOBAL_STATE_LOCK.lock().unwrap();
        let initial_count = loaded_edk_count();

        // Empty / whitespace / interior NUL / nonexistent paths
        assert!(load_edk_library("").is_err());
        assert!(load_edk_library("   \t\n ").is_err());
        assert!(load_edk_library("invalid\0path.dll").is_err());
        let missing_err = load_edk_library("Z:/nonexistent_miniert_dir/missing_edk_lib.dll")
            .expect_err("non-existent path must fail");
        assert!(!missing_err.is_empty());

        // Invalid handles
        assert!(invoke_edk_text_command(0, "reverse_utf8", &["abc".to_owned()]).is_err());
        assert!(invoke_edk_text_command(999_999, "reverse_utf8", &["abc".to_owned()]).is_err());
        assert!(invoke_edk_text_command(1, "", &[]).is_err());
        assert!(invoke_edk_text_command(1, "reverse_utf8", &["a\0b".to_owned()]).is_err());
        assert!(unload_edk_library(0).is_err());
        assert!(unload_edk_library(999_999).is_err());

        // JSON formatting & C-ABI error handling
        let err_json = load_edk_library_json("");
        assert!(err_json.contains("\"ok\":false"));
        assert!(err_json.contains("\"handle\":0"));

        let inv_json = invoke_edk_text_command_json(424_242, "reverse_utf8", &[]);
        assert!(inv_json.contains("\"ok\":false"));

        unsafe {
            let p1 = miniert_load_edk_lib_json(ptr::null());
            let s1 = CStr::from_ptr(p1).to_str().unwrap().to_owned();
            miniert_free_cstr(p1);
            assert!(s1.contains("\"ok\":false"));

            let p2 = miniert_invoke_edk_text_cmd_json(0, ptr::null(), ptr::null());
            let s2 = CStr::from_ptr(p2).to_str().unwrap().to_owned();
            miniert_free_cstr(p2);
            assert!(s2.contains("\"ok\":false"));

            let bad_cmd = CString::new("reverse_utf8").unwrap();
            let bad_args = CString::new("[123]").unwrap();
            let p3 = miniert_invoke_edk_text_cmd_json(1, bad_cmd.as_ptr(), bad_args.as_ptr());
            let s3 = CStr::from_ptr(p3).to_str().unwrap().to_owned();
            miniert_free_cstr(p3);
            assert!(s3.contains("\"ok\":false"));

            assert_eq!(miniert_unload_edk_lib(0), 0);
            assert_eq!(miniert_unload_edk_lib(999_999), 0);
            assert_eq!(miniert_loaded_edk_count() as usize, initial_count);
        }

        assert_eq!(loaded_edk_count(), initial_count);
    }

    #[test]
    fn test_json_string_array_parser_edge_cases() {
        // Empty arrays & whitespace
        assert_eq!(parse_json_string_array("[]").unwrap(), Vec::<String>::new());
        assert_eq!(
            parse_json_string_array(" \t\r\n [  \n\t ] \r\n ").unwrap(),
            Vec::<String>::new()
        );

        // Escaped quotes, slashes, control escapes, pipes, newlines
        assert_eq!(
            parse_json_string_array(r#"["he said \"hi\"", "a\\b\/c", "line1\nline2\t\r\b\f", "p1|p2"]"#)
                .unwrap(),
            vec![
                "he said \"hi\"".to_owned(),
                "a\\b/c".to_owned(),
                "line1\nline2\t\r\u{08}\u{0C}".to_owned(),
                "p1|p2".to_owned(),
            ]
        );

        // Chinese UTF-8, raw emoji, \uXXXX BMP, and UTF-16 surrogate pair emoji
        assert_eq!(
            parse_json_string_array("[\"易镜底座实测\", \"🚀✨你好\", \"\\u6613\\u955C\", \"\\uD83D\\uDE80\"]")
                .unwrap(),
            vec![
                "易镜底座实测".to_owned(),
                "🚀✨你好".to_owned(),
                "易镜".to_owned(),
                "🚀".to_owned(),
            ]
        );

        // Malformed inputs MUST be rejected cleanly
        let bad_cases = [
            "",
            "   ",
            "\"not_an_array\"",
            "[",
            "]",
            "[\"unterminated",
            "[\"a\",]",
            "[,\"a\"]",
            "[123]",
            "[true]",
            "[null]",
            "[\"a\" \"b\"]",
            "[\"a\"] trailing",
            "[\"bad\\xescape\"]",
            "[\"\\u123\"]",
            "[\"\\uZZZZ\"]",
            "[\"raw\nnewline\"]",
            "[\"\\uD83D\"]",
            "[\"\\uD83D\\u0041\"]",
            "[\"\\uDC00\"]",
        ];
        for bad in bad_cases {
            assert!(
                parse_json_string_array(bad).is_err(),
                "malformed JSON input should fail: {bad:?}"
            );
        }

        // Combined spec parser: empty, JSON array, and \u{001F}-separated
        assert_eq!(parse_edk_args_spec("").unwrap(), Vec::<String>::new());
        assert_eq!(
            parse_edk_args_spec("  [\"易镜\", \"a|b\\nc\"]").unwrap(),
            vec!["易镜".to_owned(), "a|b\nc".to_owned()]
        );
        assert_eq!(
            parse_edk_args_spec("alpha\u{001F}易镜\u{001F}gamma").unwrap(),
            vec!["alpha".to_owned(), "易镜".to_owned(), "gamma".to_owned()]
        );
        assert!(parse_edk_args_spec("[123]").is_err());
    }

    #[test]
    fn test_edk_return_decoding_all_types_zero_leak() {
        let _guard = GLOBAL_STATE_LOCK.lock().unwrap();
        let baseline = alloc_stats();

        unsafe {
            // 1. SDT_TEXT allocated via NRS_MALLOC is decoded & freed immediately
            let payload = b"MiniERT-\xE6\x98\x93\xE9\x95\x9C\0";
            let txt_ptr = mini_ert_notify_sys(NRS_MALLOC, payload.len(), 0) as *mut u8;
            assert!(!txt_ptr.is_null());
            ptr::copy_nonoverlapping(payload.as_ptr(), txt_ptr, payload.len());
            let (text, bin_hex, dt) =
                decode_and_free_return(MDataInf::from_text(txt_ptr as *mut c_char)).unwrap();
            assert_eq!(text.as_deref(), Some("MiniERT-易镜"));
            assert_eq!(bin_hex, None);
            assert_eq!(dt, SDT_TEXT);

            // 2. SDT_BIN valid header [u32=1][u32=len][payload] is hex-encoded & freed
            let bin_payload = [0xDEu8, 0xAD, 0xBE, 0xEF, 0x01, 0x23];
            let bin_ptr = mini_ert_notify_sys(
                NRS_MALLOC,
                SDT_BIN_HEADER_BYTES + bin_payload.len(),
                0,
            ) as *mut u8;
            assert!(!bin_ptr.is_null());
            ptr::copy_nonoverlapping(SDT_BIN_HEADER_MAGIC.to_ne_bytes().as_ptr(), bin_ptr, 4);
            ptr::copy_nonoverlapping(
                (bin_payload.len() as u32).to_ne_bytes().as_ptr(),
                bin_ptr.add(4),
                4,
            );
            ptr::copy_nonoverlapping(
                bin_payload.as_ptr(),
                bin_ptr.add(SDT_BIN_HEADER_BYTES),
                bin_payload.len(),
            );
            let bin_slot = MDataInf {
                value: MDataValue { bin_ptr },
                dt_data_type: SDT_BIN,
            };
            let (text, bin_hex, dt) = decode_and_free_return(bin_slot).unwrap();
            assert_eq!(text, None);
            assert_eq!(bin_hex.as_deref(), Some("deadbeef0123"));
            assert_eq!(dt, SDT_BIN);

            // 3. SDT_BIN with bad header magic still frees host buffer cleanly (zero leak!)
            let bad_bin_ptr = mini_ert_notify_sys(NRS_MALLOC, SDT_BIN_HEADER_BYTES, 0) as *mut u8;
            assert!(!bad_bin_ptr.is_null());
            ptr::copy_nonoverlapping(0x9999u32.to_ne_bytes().as_ptr(), bad_bin_ptr, 4);
            let bad_bin_slot = MDataInf {
                value: MDataValue {
                    bin_ptr: bad_bin_ptr,
                },
                dt_data_type: SDT_BIN,
            };
            assert!(decode_and_free_return(bad_bin_slot).is_err());

            // 4. SDT_INT & SDT_DOUBLE & SDT_NULL
            let (t_int, b_int, dt_int) = decode_and_free_return(MDataInf::from_int(-42)).unwrap();
            assert_eq!(t_int.as_deref(), Some("-42"));
            assert_eq!(b_int, None);
            assert_eq!(dt_int, SDT_INT);

            let (t_dbl, b_dbl, dt_dbl) =
                decode_and_free_return(MDataInf::from_double(3.5)).unwrap();
            assert_eq!(t_dbl.as_deref(), Some("3.5"));
            assert_eq!(b_dbl, None);
            assert_eq!(dt_dbl, SDT_DOUBLE);

            let (t_null, b_null, dt_null) = decode_and_free_return(MDataInf::zeroed()).unwrap();
            assert_eq!(t_null, None);
            assert_eq!(b_null, None);
            assert_eq!(dt_null, SDT_NULL);
        }

        let after = alloc_stats();
        assert_eq!(after.active_blocks, baseline.active_blocks);
        assert_eq!(after.active_bytes, baseline.active_bytes);
    }

    /// Resolves an existing `openeasy_edk_sample_fne` dynamic library or builds one
    /// strictly inside `miniert/target/` (never modifying `edk_bridge/`).
    fn resolve_or_build_sample_edk_lib() -> Option<std::path::PathBuf> {
        use std::path::{Path, PathBuf};
        use std::process::Command;

        let manifest_dir = Path::new(env!("CARGO_MANIFEST_DIR"));
        let lib_file = if cfg!(windows) {
            "openeasy_edk_sample_fne.dll"
        } else if cfg!(target_os = "macos") {
            "libopeneasy_edk_sample_fne.dylib"
        } else {
            "libopeneasy_edk_sample_fne.so"
        };

        let prebuilt_candidates = [
            manifest_dir
                .join("..")
                .join("edk_bridge")
                .join("target")
                .join("debug")
                .join(lib_file),
            manifest_dir
                .join("..")
                .join("edk_bridge")
                .join("target")
                .join("release")
                .join(lib_file),
        ];
        for cand in prebuilt_candidates {
            if cand.is_file() {
                return Some(cand);
            }
        }

        let sample_src = manifest_dir
            .join("..")
            .join("edk_bridge")
            .join("crates")
            .join("edk-sample-fne")
            .join("src")
            .join("lib.rs");
        if !sample_src.is_file() {
            return None;
        }

        let out_dir: PathBuf = manifest_dir.join("target").join("test_edk_fixture");
        let _ = std::fs::create_dir_all(&out_dir);
        let out_path = out_dir.join(lib_file);

        let status = Command::new("rustc")
            .arg("--edition=2021")
            .arg("--crate-type=cdylib")
            .arg("--crate-name=openeasy_edk_sample_fne")
            .arg(&sample_src)
            .arg("-o")
            .arg(&out_path)
            .status()
            .ok()?;

        if status.success() && out_path.is_file() {
            Some(out_path)
        } else {
            None
        }
    }

    #[test]
    fn test_edk_dynamic_load_sample_fne_end_to_end() {
        let _guard = GLOBAL_STATE_LOCK.lock().unwrap();
        let Some(lib_path) = resolve_or_build_sample_edk_lib() else {
            // Gracefully skip if sibling sample crate is unavailable.
            return;
        };
        let lib_path_str = lib_path.to_str().expect("fixture path must be UTF-8");

        let baseline_stats = alloc_stats();
        let baseline_count = loaded_edk_count();

        // 1. Real OS dynamic load (`LoadLibraryA` on Windows / `dlopen` on Unix)
        let summary = load_edk_library(lib_path_str).expect("dynamic EDK load failed");
        assert!(summary.handle > 0);
        assert_eq!(summary.name, "edk_sample_mobile");
        assert_eq!(summary.guid.len(), 32);
        assert_eq!(summary.major_ver, 1);
        assert_eq!(summary.minor_ver, 0);
        assert_eq!(
            summary.commands,
            vec!["reverse_utf8", "join_grow_text", "pack_record_bin"]
        );
        assert_eq!(loaded_edk_count(), baseline_count + 1);

        // 2. Invoke `reverse_utf8("易镜底座实测")` via canonical name & `edk_cmd_` alias
        let rev = invoke_edk_text_command(
            summary.handle,
            "reverse_utf8",
            &["易镜底座实测".to_owned()],
        )
        .expect("reverse_utf8 failed");
        assert_eq!(rev.text.as_deref(), Some("测实座底镜易"));
        assert_eq!(rev.bin_hex, None);
        assert_eq!(rev.data_type, SDT_TEXT);
        assert_eq!(rev.active_blocks_delta, 0);
        assert_eq!(rev.active_bytes_delta, 0);

        let rev_alias = invoke_edk_text_command(
            summary.handle,
            "edk_cmd_reverse_utf8",
            &["易镜底座实测".to_owned()],
        )
        .expect("edk_cmd_reverse_utf8 alias failed");
        assert_eq!(rev_alias.text.as_deref(), Some("测实座底镜易"));
        assert_eq!(rev_alias.active_blocks_delta, 0);
        assert_eq!(rev_alias.active_bytes_delta, 0);

        // 3. Invoke `join_grow_text` triggering cross-DLL NRS_MREALLOC growth + zero-tail checks
        let reallocs_before = alloc_stats().total_reallocs;
        let joined = invoke_edk_text_command(
            summary.handle,
            "edk_cmd_join_grow_text",
            &[
                " | ".to_owned(),
                "易镜".to_owned(),
                "MiniERT".to_owned(),
                "动态加载".to_owned(),
                "零泄漏验证-长文本触发MREALLOC动态扩容".to_owned(),
            ],
        )
        .expect("join_grow_text failed");
        assert_eq!(
            joined.text.as_deref(),
            Some("易镜 | MiniERT | 动态加载 | 零泄漏验证-长文本触发MREALLOC动态扩容")
        );
        assert_eq!(joined.data_type, SDT_TEXT);
        assert_eq!(joined.active_blocks_delta, 0);
        assert_eq!(joined.active_bytes_delta, 0);
        assert!(
            alloc_stats().total_reallocs > reallocs_before,
            "join_grow_text must exercise host NRS_MREALLOC"
        );

        // 4. Concurrent multi-threaded invocations across the real DLL boundary
        {
            use std::thread;
            let h = summary.handle;
            let mut workers = Vec::new();
            for tid in 0..4usize {
                workers.push(thread::spawn(move || {
                    for iter in 0..50usize {
                        let input = format!("易镜-{tid}-{iter}");
                        let expected: String = input.chars().rev().collect();
                        let out = invoke_edk_text_command(h, "reverse_utf8", &[input])
                            .expect("concurrent reverse_utf8 failed");
                        assert_eq!(out.text.as_deref(), Some(expected.as_str()));
                        assert_eq!(out.active_blocks_delta, 0);
                        assert_eq!(out.active_bytes_delta, 0);
                    }
                }));
            }
            for w in workers {
                w.join().expect("concurrent EDK worker panicked");
            }
        }

        // 5. Reject unknown command & invalid arity without leaking
        assert!(invoke_edk_text_command(summary.handle, "nonexistent_cmd", &[]).is_err());
        assert!(invoke_edk_text_command(summary.handle, "reverse_utf8", &[]).is_err());

        // 5. Unload cleanly
        unload_edk_library(summary.handle).expect("unload_edk_library failed");
        assert_eq!(loaded_edk_count(), baseline_count);
        assert!(unload_edk_library(summary.handle).is_err());

        // 6. Verify C-ABI exports end-to-end
        unsafe {
            let c_path = CString::new(lib_path_str).unwrap();
            let load_ptr = miniert_load_edk_lib_json(c_path.as_ptr());
            let load_json = CStr::from_ptr(load_ptr).to_str().unwrap().to_owned();
            miniert_free_cstr(load_ptr);
            assert!(load_json.contains("\"ok\":true"), "load_json={load_json}");
            assert!(load_json.contains("\"name\":\"edk_sample_mobile\""));
            assert_eq!(miniert_loaded_edk_count() as usize, baseline_count + 1);

            let h_start = load_json.find("\"handle\":").unwrap() + "\"handle\":".len();
            let h_end = load_json[h_start..].find(',').unwrap() + h_start;
            let c_handle: u64 = load_json[h_start..h_end].parse().unwrap();

            let c_cmd = CString::new("reverse_utf8").unwrap();
            let c_args = CString::new(r#"["易镜底座实测"]"#).unwrap();
            let inv_ptr = miniert_invoke_edk_text_cmd_json(c_handle, c_cmd.as_ptr(), c_args.as_ptr());
            let inv_json = CStr::from_ptr(inv_ptr).to_str().unwrap().to_owned();
            miniert_free_cstr(inv_ptr);
            assert!(inv_json.contains("\"ok\":true"), "inv_json={inv_json}");
            assert!(inv_json.contains("\"text\":\"测实座底镜易\""));
            assert!(inv_json.contains("\"active_blocks_delta\":0"));
            assert!(inv_json.contains("\"active_bytes_delta\":0"));

            assert_eq!(miniert_unload_edk_lib(c_handle), 1);
            assert_eq!(miniert_loaded_edk_count() as usize, baseline_count);
        }

        // 7. Verify JNI bridge end-to-end with mock JNIEnv (JSON array & \u{001F} args)
        let vtable = make_mock_jni_vtable();
        let mut env_slot: JNIEnv = &vtable as *const JNINativeInterface;
        let env: *mut JNIEnv = &mut env_slot as *mut JNIEnv;

        unsafe {
            let mut j_path = MockJString::new(lib_path_str);
            let load_obj = Java_com_openeasy_mobile_core_MiniErtNative_nativeLoadEdkLib(
                env,
                ptr::null_mut(),
                j_path.as_jstring(),
            );
            let load_json = *Box::from_raw(load_obj as *mut String);
            assert_eq!(j_path.released, 1);
            assert!(load_json.contains("\"ok\":true"), "jni load_json={load_json}");
            assert_eq!(
                Java_com_openeasy_mobile_core_MiniErtNative_nativeLoadedEdkCount(
                    env,
                    ptr::null_mut()
                ) as usize,
                baseline_count + 1
            );

            let h_start = load_json.find("\"handle\":").unwrap() + "\"handle\":".len();
            let h_end = load_json[h_start..].find(',').unwrap() + h_start;
            let j_handle: JLong = load_json[h_start..h_end].parse().unwrap();

            let mut j_cmd1 = MockJString::new("reverse_utf8");
            let mut j_args1 = MockJString::new(r#"["易镜底座实测"]"#);
            let inv1_obj = Java_com_openeasy_mobile_core_MiniErtNative_nativeInvokeEdkTextCmd(
                env,
                ptr::null_mut(),
                j_handle,
                j_cmd1.as_jstring(),
                j_args1.as_jstring(),
            );
            let inv1_json = *Box::from_raw(inv1_obj as *mut String);
            assert_eq!(j_cmd1.released, 1);
            assert_eq!(j_args1.released, 1);
            assert!(inv1_json.contains("\"text\":\"测实座底镜易\""));
            assert!(inv1_json.contains("\"active_blocks_delta\":0"));

            let mut j_cmd2 = MockJString::new("join_grow_text");
            let mut j_args2 = MockJString::new("-\u{001F}易镜\u{001F}JNI\u{001F}直通");
            let inv2_obj = Java_com_openeasy_mobile_core_MiniErtNative_nativeInvokeEdkTextCmd(
                env,
                ptr::null_mut(),
                j_handle,
                j_cmd2.as_jstring(),
                j_args2.as_jstring(),
            );
            let inv2_json = *Box::from_raw(inv2_obj as *mut String);
            assert_eq!(j_cmd2.released, 1);
            assert_eq!(j_args2.released, 1);
            assert!(inv2_json.contains("\"text\":\"易镜-JNI-直通\""));
            assert!(inv2_json.contains("\"active_blocks_delta\":0"));

            assert_eq!(
                Java_com_openeasy_mobile_core_MiniErtNative_nativeUnloadEdkLib(
                    env,
                    ptr::null_mut(),
                    j_handle
                ),
                JNI_TRUE
            );
            assert_eq!(
                Java_com_openeasy_mobile_core_MiniErtNative_nativeLoadedEdkCount(
                    env,
                    ptr::null_mut()
                ) as usize,
                baseline_count
            );
        }

        // Strict global zero-leak assertion
        let after_stats = alloc_stats();
        assert_eq!(after_stats.active_blocks, baseline_stats.active_blocks);
        assert_eq!(after_stats.active_bytes, baseline_stats.active_bytes);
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
}
