use core::ffi::CStr;
use std::fs;
use std::path::Path;
use std::sync::Arc;
use std::thread;

use chrono::{Local, TimeZone};
use edk::abi::*;
use serde_json::Value;

use crate::commands;
use crate::logger::{
    clear_trace_id, format_log_line, generate_trace_id, get_trace_id, parse_log_filename,
    set_trace_id, LogFormat, LogLevel, LoggerConfig, LoggerInner,
};
use crate::{edk_lib_info, eobs_on_notify, EXPORTED_COMMANDS, EXPORTED_TYPES};

use super::mock_host::TempDirGuard;

// ========================================================================
// Test 1: Metadata, Android Flags & commands.tsv 1-to-1 Parity
// ========================================================================

#[test]
fn verify_metadata_types_and_commands_tsv_parity() {
    let info = unsafe { &*edk_lib_info() };
    let guid = unsafe { CStr::from_ptr(info.guid).to_str().unwrap() };
    let name = unsafe { CStr::from_ptr(info.name).to_str().unwrap() };
    assert_eq!(guid, "b4d7c2905f3a4e189a6c8e2d1b7f4a04");
    assert_eq!(name, "可观测性支持库");
    assert_eq!(
        (info.major_version, info.minor_version, info.build_number),
        (1, 0, 0)
    );
    assert_eq!((info.rq_sys_major_ver, info.rq_sys_minor_ver), (6, 0));
    assert_eq!(
        (info.rq_sys_krnl_lib_major_ver, info.rq_sys_krnl_lib_minor_ver),
        (1, 0)
    );
    assert!(info.state.contains(LibState::OS_WIN));
    assert!(info.state.contains(LibState::OS_LINUX));
    assert!(info.state.contains(LibState::OS_ANDROID));
    assert_eq!(info.data_type_count, 2);
    assert_eq!(info.cmd_count, 29);
    assert_eq!(commands::COMMANDS.len(), 29);

    // Verify Android opt-in on all exported types and commands
    for ty in &EXPORTED_TYPES {
        assert!(ty.state.contains(DataTypeState::OS_WIN));
        assert!(ty.state.contains(DataTypeState::OS_LINUX));
        assert!(ty.state.contains(DataTypeState::OS_ANDROID));
        assert_eq!(ty.element_count, 1);
        unsafe {
            assert_eq!((*ty.element_begin).data_type, SDT_INT_PTR);
        }
    }
    for cmd in &EXPORTED_COMMANDS {
        assert!(cmd.info.state.contains(CommandState::OS_WIN));
        assert!(cmd.info.state.contains(CommandState::OS_LINUX));
        assert!(cmd.info.state.contains(CommandState::OS_ANDROID));
    }

    // Type 0: 日志记录器 (slots 0..=11)
    let log_ty = &EXPORTED_TYPES[0];
    assert_eq!(
        unsafe { CStr::from_ptr(log_ty.name).to_str().unwrap() },
        "日志记录器"
    );
    assert_eq!(log_ty.cmd_count, 12);
    unsafe {
        let slots = core::slice::from_raw_parts(log_ty.cmds_index, log_ty.cmd_count as usize);
        for (i, &slot) in slots.iter().enumerate() {
            assert_eq!(slot, i as i32);
        }
    }
    assert!(commands::COMMANDS[0]
        .info
        .state
        .contains(CommandState::OBJECT_CONSTRUCT));
    assert!(commands::COMMANDS[1]
        .info
        .state
        .contains(CommandState::OBJECT_FREE));
    assert!(commands::COMMANDS[2]
        .info
        .state
        .contains(CommandState::OBJECT_COPY));

    // Type 1: 指标注册表 (slots 12..=24)
    let met_ty = &EXPORTED_TYPES[1];
    assert_eq!(
        unsafe { CStr::from_ptr(met_ty.name).to_str().unwrap() },
        "指标注册表"
    );
    assert_eq!(met_ty.cmd_count, 13);
    unsafe {
        let slots = core::slice::from_raw_parts(met_ty.cmds_index, met_ty.cmd_count as usize);
        for (i, &slot) in slots.iter().enumerate() {
            assert_eq!(slot, (12 + i) as i32);
        }
    }
    assert!(commands::COMMANDS[12]
        .info
        .state
        .contains(CommandState::OBJECT_CONSTRUCT));
    assert!(commands::COMMANDS[13]
        .info
        .state
        .contains(CommandState::OBJECT_FREE));
    assert!(commands::COMMANDS[14]
        .info
        .state
        .contains(CommandState::OBJECT_COPY));

    // Verify commands.tsv 1-to-1 symbol & metadata parity
    let tsv_path = Path::new(env!("CARGO_MANIFEST_DIR")).join("commands.tsv");
    let tsv = fs::read_to_string(&tsv_path).expect("read commands.tsv");
    let rows: Vec<Vec<&str>> = tsv
        .lines()
        .skip(1)
        .filter(|l| !l.trim().is_empty())
        .map(|l| l.split('\t').collect())
        .collect();
    assert_eq!(rows.len(), commands::COMMANDS.len());
    for (idx, cmd) in commands::COMMANDS.iter().enumerate() {
        let sym = unsafe { CStr::from_ptr(cmd.symbol).to_str().unwrap() };
        let cname = unsafe { CStr::from_ptr(cmd.info.name).to_str().unwrap() };
        let eg = unsafe { CStr::from_ptr(cmd.info.eg_name).to_str().unwrap() };
        assert!(
            sym.starts_with("eobs_fn"),
            "symbol {sym} must start with eobs_fn"
        );
        assert_eq!(rows[idx][0], idx.to_string(), "slot mismatch at {idx}");
        assert_eq!(rows[idx][1], cname, "name mismatch at {idx}");
        assert_eq!(rows[idx][2], eg, "eg_name mismatch at {idx}");
        assert_eq!(rows[idx][3], sym, "symbol mismatch at {idx}");
        let expected_owner = if idx <= 11 {
            "0"
        } else if idx <= 24 {
            "1"
        } else {
            "-"
        };
        assert_eq!(rows[idx][5], expected_owner, "owner_type mismatch at {idx}");
    }
}

// ========================================================================
// Test 2: Logger JSON & Text Formatting, Level Filtering, Trace Injection
// ========================================================================

#[test]
fn logger_formatting_levels_and_trace_context() {
    // Level parsing (case-insensitive English + Chinese)
    assert_eq!(LogLevel::parse("debug"), Some(LogLevel::Debug));
    assert_eq!(LogLevel::parse("DEBUG"), Some(LogLevel::Debug));
    assert_eq!(LogLevel::parse("调试"), Some(LogLevel::Debug));
    assert_eq!(LogLevel::parse("info"), Some(LogLevel::Info));
    assert_eq!(LogLevel::parse("信息"), Some(LogLevel::Info));
    assert_eq!(LogLevel::parse("WARN"), Some(LogLevel::Warn));
    assert_eq!(LogLevel::parse("warning"), Some(LogLevel::Warn));
    assert_eq!(LogLevel::parse("警告"), Some(LogLevel::Warn));
    assert_eq!(LogLevel::parse("error"), Some(LogLevel::Error));
    assert_eq!(LogLevel::parse("错误"), Some(LogLevel::Error));
    assert_eq!(LogLevel::parse("bogus"), None);

    // JSON format (single-line NDJSON with extra fields & trace_id)
    let ts = Local::now();
    let json_line = format_log_line(
        LogFormat::Json,
        ts,
        LogLevel::Warn,
        Some("trace-abc-123"),
        "line1\nline2",
        Some(r#"{"user_id":42,"path":"/api/orders","ok":true}"#),
    );
    assert!(json_line.ends_with('\n'));
    assert_eq!(
        json_line.matches('\n').count(),
        1,
        "JSON log entry must be strictly single-line"
    );
    let parsed: Value = serde_json::from_str(json_line.trim()).unwrap();
    assert_eq!(parsed["level"], "warn");
    assert_eq!(parsed["trace_id"], "trace-abc-123");
    assert_eq!(parsed["msg"], "line1\nline2");
    assert_eq!(parsed["user_id"], 42);
    assert_eq!(parsed["path"], "/api/orders");
    assert_eq!(parsed["ok"], true);
    assert!(parsed["timestamp"].as_str().unwrap().contains('T'));

    // Non-JSON extra fields fallback safely into raw_fields
    let bad_extra_line = format_log_line(
        LogFormat::Json,
        ts,
        LogLevel::Error,
        None,
        "oops",
        Some("not-json"),
    );
    let parsed_bad: Value = serde_json::from_str(bad_extra_line.trim()).unwrap();
    assert_eq!(parsed_bad["raw_fields"], "not-json");
    assert!(parsed_bad.get("trace_id").is_none());

    // Text format
    let text_line = format_log_line(
        LogFormat::Text,
        ts,
        LogLevel::Info,
        Some("tid-99"),
        "hello world",
        Some(r#"{"b":"has space","a":7}"#),
    );
    assert!(text_line.contains("[INFO]"));
    assert!(text_line.contains("[trace=tid-99]"));
    assert!(text_line.contains("hello world"));
    assert!(text_line.contains("a=7"));
    assert!(text_line.contains("b=\"has space\""));
    assert!(text_line.ends_with('\n'));

    // Thread-local trace_id isolation + file logging level filtering
    let tmp = TempDirGuard::new("level_trace");
    let logger = LoggerInner::new_arc();
    assert!(logger.configure(
        Some(tmp.path().to_str().unwrap()),
        Some("svc"),
        Some("json"),
        Some("警告"),
        Some(10),
        Some(5),
        Some(false),
    ));

    clear_trace_id();
    assert_eq!(get_trace_id(), "");
    let tid = generate_trace_id();
    assert_eq!(tid.len(), 32);
    assert!(tid.chars().all(|c| c.is_ascii_hexdigit()));
    set_trace_id(&tid);
    assert_eq!(get_trace_id(), tid);

    // Debug & Info should be filtered out at WARN level
    logger.log(LogLevel::Debug, "filtered-debug", None);
    logger.log(LogLevel::Info, "filtered-info", None);
    logger.log(LogLevel::Warn, "kept-warn", Some(r#"{"step":1}"#));

    // Spawn another thread with its own independent trace_id
    let logger_clone = Arc::clone(&logger);
    let h = thread::spawn(move || {
        assert_eq!(get_trace_id(), "");
        set_trace_id("worker-trace-001");
        logger_clone.log(LogLevel::Error, "from-worker", None);
        clear_trace_id();
    });
    h.join().unwrap();

    // Dynamically lower level to debug and verify debug now passes
    assert!(logger.set_level("debug"));
    logger.log(LogLevel::Debug, "now-kept-debug", None);
    clear_trace_id();
    logger.log(LogLevel::Info, "no-trace", None);

    logger.flush();
    logger.close();

    let today = Local::now().format("%Y-%m-%d").to_string();
    let content = fs::read_to_string(tmp.path().join(format!("svc-{today}.log"))).unwrap();
    let lines: Vec<Value> = content
        .lines()
        .map(|l| serde_json::from_str(l).unwrap())
        .collect();
    assert_eq!(lines.len(), 4);
    assert!(lines
        .iter()
        .all(|v| v["msg"] != "filtered-debug" && v["msg"] != "filtered-info"));
    let warn_entry = lines.iter().find(|v| v["msg"] == "kept-warn").unwrap();
    assert_eq!(warn_entry["trace_id"], tid);
    assert_eq!(warn_entry["step"], 1);
    let worker_entry = lines.iter().find(|v| v["msg"] == "from-worker").unwrap();
    assert_eq!(worker_entry["trace_id"], "worker-trace-001");
    let debug_entry = lines.iter().find(|v| v["msg"] == "now-kept-debug").unwrap();
    assert_eq!(debug_entry["level"], "debug");
    assert_eq!(debug_entry["trace_id"], tid);
    let no_trace = lines.iter().find(|v| v["msg"] == "no-trace").unwrap();
    assert!(no_trace.get("trace_id").is_none());
}

// ========================================================================
// Test 3: Size & Daily Rolling Rotation, Pruning, Flush, Close & FREE_LIB_DATA
// ========================================================================

#[test]
fn logger_size_and_daily_rotation_pruning_and_shutdown() {
    assert_eq!(
        parse_log_filename("app-2026-12-30.log", "app"),
        Some(("2026-12-30".to_owned(), 0))
    );
    assert_eq!(
        parse_log_filename("app-2026-12-30.2.log", "app"),
        Some(("2026-12-30".to_owned(), 2))
    );
    assert_eq!(parse_log_filename("other-2026-12-30.log", "app"), None);
    assert_eq!(parse_log_filename("app-2026-12-30.0.log", "app"), None);
    assert_eq!(parse_log_filename("README.txt", "app"), None);

    // 1) Size-based rotation + pruning (keep max 3 files) + preserve unrelated file
    let tmp = TempDirGuard::new("size_roll");
    let unrelated = tmp.path().join("keep_me.txt");
    fs::write(&unrelated, "do not touch").unwrap();

    let logger = LoggerInner::new_arc();
    assert!(logger.apply_config(LoggerConfig {
        log_dir: Some(tmp.path().to_path_buf()),
        prefix: "roll".to_owned(),
        format: LogFormat::Json,
        min_level: LogLevel::Debug,
        max_file_bytes: 300,
        max_files: 3,
        console: false,
    }));

    // Write 30 messages (~100B each => ~3000B total => ~10 rotations)
    for i in 0..30 {
        logger.log(
            LogLevel::Info,
            &format!("rotation-event-{i:02}-payload-padding-xxxxxxxxxxxx"),
            Some(r#"{"kind":"roll_test"}"#),
        );
    }
    logger.flush();

    let today = Local::now().format("%Y-%m-%d").to_string();
    let mut log_files: Vec<String> = fs::read_dir(tmp.path())
        .unwrap()
        .filter_map(|e| e.ok())
        .filter_map(|e| e.file_name().to_str().map(ToOwned::to_owned))
        .filter(|n| n.starts_with("roll-") && n.ends_with(".log"))
        .collect();
    log_files.sort();
    assert_eq!(
        log_files,
        vec![
            format!("roll-{today}.1.log"),
            format!("roll-{today}.2.log"),
            format!("roll-{today}.log"),
        ],
        "must keep exactly active + .1 + .2 and prune .3+"
    );
    assert!(unrelated.exists(), "unrelated file must not be pruned");

    // Every line in every kept file must be valid JSON, and latest message is in active file
    let active_text = fs::read_to_string(tmp.path().join(format!("roll-{today}.log"))).unwrap();
    assert!(active_text.contains("rotation-event-29"));
    for fname in &log_files {
        let body = fs::read_to_string(tmp.path().join(fname)).unwrap();
        assert!(!body.is_empty());
        for line in body.lines() {
            let _: Value = serde_json::from_str(line).expect("valid NDJSON line");
        }
    }

    // Verify FREE_LIB_DATA drains and shuts down active logger cleanly
    logger.log(LogLevel::Info, "final-before-free", None);
    assert_eq!(
        eobs_on_notify(NotifyLib::FREE_LIB_DATA, 0, 0),
        notify_result::OK
    );
    let active_after = fs::read_to_string(tmp.path().join(format!("roll-{today}.log"))).unwrap();
    assert!(active_after.contains("final-before-free"));

    // 2) Daily rotation + pruning across 4 dates (keep max 2 files)
    let tmp_daily = TempDirGuard::new("daily_roll");
    let daily_logger = LoggerInner::new_arc();
    assert!(daily_logger.apply_config(LoggerConfig {
        log_dir: Some(tmp_daily.path().to_path_buf()),
        prefix: "day".to_owned(),
        format: LogFormat::Text,
        min_level: LogLevel::Info,
        max_file_bytes: 1024 * 1024,
        max_files: 2,
        console: false,
    }));

    for day in 26..=29 {
        let ts = Local
            .with_ymd_and_hms(2026, 12, day, 12, 0, 0)
            .single()
            .unwrap();
        daily_logger.log_at(LogLevel::Info, &format!("msg-day-{day}"), None, ts);
    }
    daily_logger.close();
    // Idempotent second close
    daily_logger.close();

    let mut day_files: Vec<String> = fs::read_dir(tmp_daily.path())
        .unwrap()
        .filter_map(|e| e.ok())
        .filter_map(|e| e.file_name().to_str().map(ToOwned::to_owned))
        .filter(|n| n.starts_with("day-") && n.ends_with(".log"))
        .collect();
    day_files.sort();
    // Note: initial open creates today's file; if today > 2026-12-29 it stays newest,
    // otherwise 2026-12-28 & 2026-12-29 stay newest. In all cases total <= 2!
    assert!(
        day_files.len() <= 2,
        "daily pruning must retain at most 2 files, got: {day_files:?}"
    );
    assert!(
        day_files.iter().any(|f| f.contains("2026-12-29")),
        "latest logged date 2026-12-29 must be retained: {day_files:?}"
    );
}
