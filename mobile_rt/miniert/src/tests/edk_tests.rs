//! Dynamic EDK loader, JSON string-array parser, return-value decoding, and FFI end-to-end tests.

use core::ffi::c_char;
use core::ptr;
use std::ffi::{CStr, CString};

use super::{make_mock_jni_vtable, MockJString, GLOBAL_STATE_LOCK};
use crate::abi::*;
use crate::allocator::alloc_stats;
use crate::c_api::*;
use crate::edk_loader::*;
use crate::jni_bridge::*;
use crate::notify::*;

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
        parse_json_string_array(
            r#"["he said \"hi\"", "a\\b\/c", "line1\nline2\t\r\b\f", "p1|p2"]"#
        )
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
        parse_json_string_array(
            "[\"易镜内核实测\", \"🚀✨你好\", \"\\u6613\\u955C\", \"\\uD83D\\uDE80\"]"
        )
        .unwrap(),
        vec![
            "易镜内核实测".to_owned(),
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
/// inside a temporary or target fixture directory (never modifying `edk_bridge/`).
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

    let temp_base = std::env::temp_dir();
    let out_dir: PathBuf = if temp_base.to_str().is_some_and(str::is_ascii) {
        temp_base.join("openeasy_miniert_test_edk_fixture")
    } else {
        manifest_dir.join("target").join("test_edk_fixture")
    };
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

    // 2. Invoke `reverse_utf8("易镜内核实测")` via canonical name & `edk_cmd_` alias
    let rev = invoke_edk_text_command(
        summary.handle,
        "reverse_utf8",
        &["易镜内核实测".to_owned()],
    )
    .expect("reverse_utf8 failed");
    assert_eq!(rev.text.as_deref(), Some("测实核内镜易"));
    assert_eq!(rev.bin_hex, None);
    assert_eq!(rev.data_type, SDT_TEXT);
    assert_eq!(rev.active_blocks_delta, 0);
    assert_eq!(rev.active_bytes_delta, 0);

    let rev_alias = invoke_edk_text_command(
        summary.handle,
        "edk_cmd_reverse_utf8",
        &["易镜内核实测".to_owned()],
    )
    .expect("edk_cmd_reverse_utf8 alias failed");
    assert_eq!(rev_alias.text.as_deref(), Some("测实核内镜易"));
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

    // 6. Unload cleanly
    unload_edk_library(summary.handle).expect("unload_edk_library failed");
    assert_eq!(loaded_edk_count(), baseline_count);
    assert!(unload_edk_library(summary.handle).is_err());

    // 7. Verify C-ABI exports end-to-end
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
        let c_args = CString::new(r#"["易镜内核实测"]"#).unwrap();
        let inv_ptr = miniert_invoke_edk_text_cmd_json(c_handle, c_cmd.as_ptr(), c_args.as_ptr());
        let inv_json = CStr::from_ptr(inv_ptr).to_str().unwrap().to_owned();
        miniert_free_cstr(inv_ptr);
        assert!(inv_json.contains("\"ok\":true"), "inv_json={inv_json}");
        assert!(inv_json.contains("\"text\":\"测实核内镜易\""));
        assert!(inv_json.contains("\"active_blocks_delta\":0"));
        assert!(inv_json.contains("\"active_bytes_delta\":0"));

        assert_eq!(miniert_unload_edk_lib(c_handle), 1);
        assert_eq!(miniert_loaded_edk_count() as usize, baseline_count);
    }

    // 8. Verify JNI bridge end-to-end with mock JNIEnv (JSON array & \u{001F} args)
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
        let mut j_args1 = MockJString::new(r#"["易镜内核实测"]"#);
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
        assert!(inv1_json.contains("\"text\":\"测实核内镜易\""));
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
