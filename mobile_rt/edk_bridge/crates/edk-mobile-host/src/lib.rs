//! OpenEasy EDK-ABI ↔ MiniERT Mobile Host Bridge.
//!
//! Connects standalone, zero-MiniERT-dependency EDK support libraries
//! (such as `openeasy-edk-sample-fne`) to `openeasy-miniert` through the
//! authentic OpenEasy EDK C-ABI protocol (`GetNewInf`, `NotifyLib`,
//! `NL_SYS_NOTIFY_FUNCTION`, `NL_FREE_LIB_DATA`, `PfnNotifySys`, packed
//! `MDataInf`, `NRS_MALLOC`, `NRS_MREALLOC`, `NRS_MFREE`, `NAS_GET_LANG_ID`,
//! `NRS_RUNTIME_ERR`).

pub mod host;
pub mod value;

pub use host::{AllocDelta, BoundCommandInfo, EdkLibraryHost, HostError, TrackedCall};
pub use value::{ArgMarshalError, EdkHostArg, EdkHostResult, EASY_BIN_HEADER_LEN, EASY_BIN_HEADER_MAGIC};

#[cfg(test)]
mod tests {
    use std::sync::Mutex;

    use openeasy_edk_sample_fne::{
        is_host_bound, lib_bind_count, lib_free_count, parse_packed_record, PackedRecord,
        RECORD_HEADER_BYTES,
    };
    use openeasy_miniert::abi::{LANG_UTF8, SDT_BIN, SDT_NULL, SDT_TEXT};
    use openeasy_miniert::allocator::alloc_stats;
    use openeasy_miniert::notify::{
        clear_last_runtime_error, last_runtime_error, runtime_error_count,
    };

    use crate::{EdkHostArg, EdkLibraryHost, HostError, EASY_BIN_HEADER_MAGIC};

    // Serialize tests that inspect global MiniERT allocator, runtime error slot,
    // or support library static host callback state.
    static HOST_TEST_LOCK: Mutex<()> = Mutex::new(());

    #[test]
    fn test_lifecycle_bind_introspect_and_drop_frees_lib_data() {
        let _guard = HOST_TEST_LOCK.lock().unwrap_or_else(|e| e.into_inner());

        let binds_before = lib_bind_count();
        let frees_before = lib_free_count();
        let alloc_before = alloc_stats();

        {
            let host = EdkLibraryHost::bind_sample_lib().expect("bind sample EDK library");
            assert!(is_host_bound());
            assert_eq!(lib_bind_count(), binds_before + 1);
            assert_eq!(host.name(), "edk_sample_mobile");
            assert_eq!(host.guid().len(), 32);
            assert_eq!(host.version(), (1, 0));
            assert_eq!(host.lang_id(), LANG_UTF8);
            assert_eq!(host.commands().len(), 3);
            assert_eq!(host.find_command_index("reverse_utf8"), Some(0));
            assert_eq!(host.find_command_index("join_grow_text"), Some(1));
            assert_eq!(host.find_command_index("pack_record_bin"), Some(2));
            assert_eq!(host.find_command_index("nonexistent"), None);
        }

        // Dropping EdkLibraryHost must send NL_FREE_LIB_DATA cleanly.
        assert!(!is_host_bound());
        assert_eq!(lib_free_count(), frees_before + 1);

        let alloc_after = alloc_stats();
        assert_eq!(alloc_after.active_blocks, alloc_before.active_blocks);
        assert_eq!(alloc_after.active_bytes, alloc_before.active_bytes);
    }

    #[test]
    fn test_cmd_reverse_utf8_ascii_chinese_and_empty() {
        let _guard = HOST_TEST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
        let host = EdkLibraryHost::bind_sample_lib().unwrap();

        // 1. Chinese UTF-8 multi-byte reversal
        let (reversed_zh, delta_zh) = host
            .call_checked(
                "reverse_utf8",
                &[EdkHostArg::text("易镜移动原生运行时")],
                |res| {
                    assert_eq!(res.data_type(), SDT_TEXT);
                    res.as_text().unwrap().to_owned()
                },
            )
            .unwrap();
        assert_eq!(reversed_zh, "时行运生原动移镜易");
        assert!(delta_zh.is_zero_leak());
        assert_eq!(delta_zh.allocs(), 1);
        assert_eq!(delta_zh.frees(), 1);

        // 2. Mixed ASCII + Chinese + Emoji (4-byte UTF-8 scalar values)
        let (reversed_mix, delta_mix) = host
            .call_checked(
                "reverse_utf8",
                &[EdkHostArg::text("OpenEasy-易镜🚀2026")],
                |res| res.as_text().unwrap().to_owned(),
            )
            .unwrap();
        assert_eq!(reversed_mix, "6202🚀镜易-ysaEnepO");
        assert!(delta_mix.is_zero_leak());

        // 3. Empty string edge case
        let (reversed_empty, delta_empty) = host
            .call_checked("reverse_utf8", &[EdkHostArg::text("")], |res| {
                assert_eq!(res.data_type(), SDT_TEXT);
                res.as_text().unwrap().to_owned()
            })
            .unwrap();
        assert_eq!(reversed_empty, "");
        assert!(delta_empty.is_zero_leak());

        // 4. Verify live allocation tracking before Drop vs zero-leak after Drop
        let tracked = host
            .call_tracked("reverse_utf8", &[EdkHostArg::text("hello MiniERT")])
            .unwrap();
        assert_eq!(tracked.result.as_text(), Some("TREiniM olleh"));
        assert_eq!(tracked.while_live.active_blocks, tracked.before.active_blocks + 1);
        assert_eq!(
            tracked.while_live.active_bytes,
            tracked.before.active_bytes + ("hello MiniERT".len() + 1) as u64
        );
        let released = tracked.release_and_verify_zero_leak().unwrap();
        assert!(released.is_zero_leak());
    }

    #[test]
    fn test_cmd_join_grow_text_exercises_multi_step_realloc_and_zero_tail() {
        let _guard = HOST_TEST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
        let host = EdkLibraryHost::bind_sample_lib().unwrap();

        // Starts at 4 bytes and grows across 4 -> 8 -> 16 -> 32 -> 64 -> 128 bytes via NRS_MREALLOC.
        let args = [
            EdkHostArg::text(" | "),
            EdkHostArg::text("OpenEasy"),
            EdkHostArg::text("易镜移动原生运行时"),
            EdkHostArg::text("EDK-ABI"),
            EdkHostArg::text("MiniERT"),
            EdkHostArg::text("16KB-Page-Aligned"),
        ];
        let (joined, delta) = host
            .call_checked("join_grow_text", &args, |res| {
                assert_eq!(res.data_type(), SDT_TEXT);
                res.as_text().unwrap().to_owned()
            })
            .unwrap();

        assert_eq!(
            joined,
            "OpenEasy | 易镜移动原生运行时 | EDK-ABI | MiniERT | 16KB-Page-Aligned"
        );
        assert!(delta.is_zero_leak());
        assert_eq!(delta.allocs(), 1);
        assert_eq!(delta.frees(), 1);
        assert!(
            delta.reallocs() >= 3,
            "expected multi-step NRS_MREALLOC growth, got {}",
            delta.reallocs()
        );

        // 2-argument minimum (separator + single part)
        let (single, delta_single) = host
            .call_checked(
                "join_grow_text",
                &[EdkHostArg::text(","), EdkHostArg::text("单一参数测试")],
                |res| res.as_text().unwrap().to_owned(),
            )
            .unwrap();
        assert_eq!(single, "单一参数测试");
        assert!(delta_single.is_zero_leak());
        assert!(delta_single.reallocs() >= 1);
    }

    #[test]
    fn test_cmd_pack_record_bin_and_runtime_err_reporting() {
        let _guard = HOST_TEST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
        let host = EdkLibraryHost::bind_sample_lib().unwrap();

        clear_last_runtime_error();

        // 1. Valid call with Chinese UTF-8 tag and negative/positive score
        let tag = "姿态评估-脊柱健康";
        let score: i32 = 98;
        let ((header, payload), delta) = host
            .call_checked(
                "pack_record_bin",
                &[EdkHostArg::text(tag), EdkHostArg::int(score)],
                |res| {
                    assert_eq!(res.data_type(), SDT_BIN);
                    let hdr = res.raw_bin_header().expect("SDT_BIN 8-byte header");
                    let bytes = res.as_bin().expect("SDT_BIN payload").to_vec();
                    (hdr, bytes)
                },
            )
            .unwrap();

        assert_eq!(header.0, EASY_BIN_HEADER_MAGIC);
        assert_eq!(header.1 as usize, RECORD_HEADER_BYTES + tag.len());
        assert_eq!(payload.len(), header.1 as usize);
        assert_eq!(
            parse_packed_record(&payload),
            Some(PackedRecord {
                lang_id: LANG_UTF8 as u32,
                score,
                tag,
            })
        );
        assert!(delta.is_zero_leak());
        assert_eq!(delta.allocs(), 1);
        assert_eq!(delta.frees(), 1);
        assert_eq!(last_runtime_error(), None);

        // 2. Invalid arg count triggers NRS_RUNTIME_ERR(2027) gracefully without leaking
        let err_count_before = runtime_error_count();
        let (was_null, err_delta) = host
            .call_checked("pack_record_bin", &[EdkHostArg::text("only-one-arg")], |res| {
                assert_eq!(res.data_type(), SDT_NULL);
                res.is_null()
            })
            .unwrap();
        assert!(was_null);
        assert!(err_delta.is_zero_leak());
        assert_eq!(err_delta.allocs(), 0);
        assert_eq!(runtime_error_count(), err_count_before + 1);
        let msg = last_runtime_error().expect("NRS_RUNTIME_ERR must record error message");
        assert!(
            msg.contains("pack_record_bin") && msg.contains("invalid arg count"),
            "unexpected runtime error message: {msg}"
        );

        // 3. Invalid argument type also triggers NRS_RUNTIME_ERR cleanly with zero leak
        clear_last_runtime_error();
        let (was_null_ty, err_ty_delta) = host
            .call_checked(
                "pack_record_bin",
                &[EdkHostArg::text("tag"), EdkHostArg::double(3.14)],
                |res| res.is_null(),
            )
            .unwrap();
        assert!(was_null_ty);
        assert!(err_ty_delta.is_zero_leak());
        assert!(last_runtime_error()
            .as_deref()
            .unwrap_or_default()
            .contains("SDT_INT"));

        // 4. Missing command name / out-of-bounds index return clean HostError
        assert!(matches!(
            host.call_by_name("unknown_cmd", &[]),
            Err(HostError::CommandNotFound(_))
        ));
        assert!(matches!(
            host.call_by_index(99, &[]),
            Err(HostError::CommandIndexOutOfBounds { index: 99, count: 3 })
        ));
    }

    #[test]
    fn test_error_paths_and_value_marshaling_variants() {
        let _guard = HOST_TEST_LOCK.lock().unwrap_or_else(|e| e.into_inner());

        // Host binding validation errors
        assert!(matches!(
            unsafe { EdkLibraryHost::bind(core::ptr::null()) },
            Err(HostError::NullDescriptor)
        ));

        // Arg marshaling variants & interior NUL rejection
        assert_eq!(
            EdkHostArg::try_text("bad\0text"),
            Err(crate::ArgMarshalError::InteriorNul)
        );
        let bin_arg = EdkHostArg::from(&b"raw-bytes"[..]);
        assert_eq!(bin_arg.data_type(), SDT_BIN);
        let null_arg = EdkHostArg::null();
        assert_eq!(null_arg.data_type(), SDT_NULL);

        let host = EdkLibraryHost::bind_sample_lib().unwrap();

        // reverse_utf8 wrong arg count & wrong type report NRS_RUNTIME_ERR with zero leaks
        clear_last_runtime_error();
        let (is_null, d1) = host
            .call_checked("reverse_utf8", &[], |res| res.is_null())
            .unwrap();
        assert!(is_null);
        assert!(d1.is_zero_leak());
        assert!(last_runtime_error()
            .as_deref()
            .unwrap_or_default()
            .contains("edk_cmd_reverse_utf8"));

        // join_grow_text with only 1 arg or non-text arg reports NRS_RUNTIME_ERR with zero leaks
        clear_last_runtime_error();
        let (is_null2, d2) = host
            .call_checked("join_grow_text", &[EdkHostArg::text(",")], |res| res.is_null())
            .unwrap();
        assert!(is_null2);
        assert!(d2.is_zero_leak());
        assert!(last_runtime_error()
            .as_deref()
            .unwrap_or_default()
            .contains("edk_cmd_join_grow_text"));

        clear_last_runtime_error();
        let (is_null3, d3) = host
            .call_checked(
                "join_grow_text",
                &[EdkHostArg::text(","), EdkHostArg::int(42)],
                |res| res.is_null(),
            )
            .unwrap();
        assert!(is_null3);
        assert!(d3.is_zero_leak());
        assert!(last_runtime_error()
            .as_deref()
            .unwrap_or_default()
            .contains("SDT_TEXT"));
    }

    #[test]
    fn test_stress_1000_iterations_all_three_commands_strict_zero_leak() {
        let _guard = HOST_TEST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
        let host = EdkLibraryHost::bind_sample_lib().unwrap();

        clear_last_runtime_error();
        let baseline = alloc_stats();

        for iter in 0..1_000usize {
            // Command 1: reverse_utf8 (alternating Chinese + ASCII payloads)
            let rev_res = host
                .call_by_index(
                    0,
                    &[EdkHostArg::text(if iter % 2 == 0 {
                        "易镜移动原生运行时"
                    } else {
                        "OpenEasy-MiniERT-EDK"
                    })],
                )
                .unwrap();
            if iter % 2 == 0 {
                assert_eq!(rev_res.as_text(), Some("时行运生原动移镜易"));
            } else {
                assert_eq!(rev_res.as_text(), Some("KDE-TREiniM-ysaEnepO"));
            }
            drop(rev_res);

            // Command 2: join_grow_text (forces multi-step NRS_MREALLOC on every iteration)
            let iter_tag = format!("iter#{iter:04}");
            let join_res = host
                .call_by_index(
                    1,
                    &[
                        EdkHostArg::text("::"),
                        EdkHostArg::text("易镜"),
                        EdkHostArg::text(&iter_tag),
                        EdkHostArg::text("EDK-Mobile-Bridge"),
                    ],
                )
                .unwrap();
            let expected_join = format!("易镜::{iter_tag}::EDK-Mobile-Bridge");
            assert_eq!(join_res.as_text(), Some(expected_join.as_str()));
            drop(join_res);

            // Command 3: pack_record_bin (SDT_BIN header + NAS_GET_LANG_ID verification)
            let score = (iter as i32) - 500;
            let bin_res = host
                .call_by_index(2, &[EdkHostArg::text(&iter_tag), EdkHostArg::int(score)])
                .unwrap();
            let parsed = parse_packed_record(bin_res.as_bin().expect("SDT_BIN payload"))
                .expect("valid packed record");
            assert_eq!(parsed.lang_id, LANG_UTF8 as u32);
            assert_eq!(parsed.score, score);
            assert_eq!(parsed.tag, iter_tag.as_str());
            drop(bin_res);
        }

        let after = alloc_stats();
        assert_eq!(
            after.active_blocks, baseline.active_blocks,
            "active_blocks leaked after 1,000 iterations: baseline={baseline:?}, after={after:?}"
        );
        assert_eq!(
            after.active_bytes, baseline.active_bytes,
            "active_bytes leaked after 1,000 iterations: baseline={baseline:?}, after={after:?}"
        );
        assert!(
            after.total_allocs > baseline.total_allocs,
            "expected total_allocs to increase"
        );
        assert_eq!(
            after.total_allocs - baseline.total_allocs,
            3_000,
            "expected exactly 3,000 NRS_MALLOC calls across 1,000 x 3 commands"
        );
        assert_eq!(
            after.total_frees - baseline.total_frees,
            3_000,
            "expected exactly 3,000 NRS_MFREE calls via RAII Drop"
        );
        assert!(
            after.total_reallocs > baseline.total_reallocs,
            "expected total_reallocs to increase from join_grow_text"
        );
        assert!(
            after.total_reallocs - baseline.total_reallocs >= 3_000,
            "expected >= 3,000 NRS_MREALLOC calls across 1,000 multi-step joins, got {}",
            after.total_reallocs - baseline.total_reallocs
        );
        assert_eq!(after.failed_allocs, baseline.failed_allocs);
        assert_eq!(last_runtime_error(), None);
    }
}
