use core::ffi::c_void;
use core::ptr;

use edk::abi::*;

use crate::{commands, dialect, pool};

use super::mock_host::{
    mk_i32_arg, mk_text_arg, mock_notify_sys, take_ret_json, take_ret_text, wait_task,
    HOST_TEST_LOCK,
};

// ----------------------------------------------------------------------------
// Slow SQL Monitoring (Threshold, Recording, Privacy, Ring Buffer & Clear)
// ----------------------------------------------------------------------------

#[test]
fn slow_sql_monitoring_threshold_privacy_ring_buffer_and_clear() {
    let _lock = HOST_TEST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
    edk::host::set_notify_sys(Some(mock_notify_sys));

    let mut pool_slot: *mut c_void = ptr::null_mut();
    let mut pool_box: *mut c_void = (&mut pool_slot as *mut *mut c_void) as *mut c_void;
    let mut pool_self = MDataInf::zeroed();
    pool_self.dt_data_type = DT_IS_VAR | local_type(0);
    pool_self.value.pp_compound_data = &mut pool_box as *mut *mut c_void;

    let mut ret = MDataInf::zeroed();
    unsafe {
        (commands::COMMANDS[0].func)(&mut ret, 1, &mut pool_self);
        let dsn = std::ffi::CString::new("sqlite::memory:").unwrap();
        let mut c_args = [pool_self, mk_text_arg(&dsn)];
        (commands::COMMANDS[3].func)(&mut ret, c_args.len() as i32, c_args.as_mut_ptr());
        assert_eq!({ ret.value.bool_val }, 1);

        // Default threshold = 0 (disabled): heavy CTE query MUST NOT be recorded
        let heavy_sql = std::ffi::CString::new(
            "WITH RECURSIVE cnt(x) AS (SELECT 1 UNION ALL SELECT x+1 FROM cnt WHERE x < 200000) \
             SELECT COUNT(*) AS n, ? AS tag FROM cnt",
        )
        .unwrap();
        let secret_param = std::ffi::CString::new(r#"["SUPER_SECRET_PASSWORD_999"]"#).unwrap();
        let mut q_args = [pool_self, mk_text_arg(&heavy_sql), mk_text_arg(&secret_param)];
        (commands::COMMANDS[13].func)(&mut ret, q_args.len() as i32, q_args.as_mut_ptr());
        let _ = take_ret_text(&ret);

        (commands::COMMANDS[39].func)(&mut ret, 1, &mut pool_self);
        assert_eq!(take_ret_json(&ret), "[]");

        // Enable slow SQL threshold = 1ms (slot 38)
        let mut th_args = [pool_self, mk_i32_arg(1)];
        (commands::COMMANDS[38].func)(&mut ret, th_args.len() as i32, th_args.as_mut_ptr());

        // Run heavy parameterized query -> MUST exceed 1ms and be recorded
        (commands::COMMANDS[13].func)(&mut ret, q_args.len() as i32, q_args.as_mut_ptr());
        let res_txt = take_ret_text(&ret);
        assert!(res_txt.contains("200000"));

        // Also run via 异步查询JSON (slot 14) -> MUST also be recorded
        (commands::COMMANDS[14].func)(&mut ret, q_args.len() as i32, q_args.as_mut_ptr());
        let t = wait_task(ret.value.int64_val);
        assert!(t.error.is_none());

        // 取慢SQL日志 (slot 39)
        (commands::COMMANDS[39].func)(&mut ret, 1, &mut pool_self);
        let logs_raw = take_ret_json(&ret);
        // Privacy check: raw parameter value MUST NEVER appear in slow SQL log!
        assert!(!logs_raw.contains("SUPER_SECRET_PASSWORD_999"));
        let logs: serde_json::Value = serde_json::from_str(&logs_raw).unwrap();
        let arr = logs.as_array().unwrap();
        assert!(arr.len() >= 2, "expected >=2 slow sql logs, got: {logs_raw}");
        assert!(arr[0]["sql"].as_str().unwrap().contains("WITH RECURSIVE"));
        assert!(arr[0]["elapsed_ms"].as_u64().unwrap() >= 1);
        assert_eq!(arr[0]["dialect"], "sqlite");
        assert_eq!(arr[0]["param_count"], 1);
        assert!(!arr[0]["timestamp"].as_str().unwrap().is_empty());
        assert_eq!(arr[0]["ok"], true);
        assert_eq!(arr[0]["error"], "");

        // 取慢SQL日志 with max_count = 1
        let mut lim_args = [pool_self, mk_i32_arg(1)];
        (commands::COMMANDS[39].func)(&mut ret, lim_args.len() as i32, lim_args.as_mut_ptr());
        let limited: serde_json::Value = serde_json::from_str(&take_ret_json(&ret)).unwrap();
        assert_eq!(limited.as_array().unwrap().len(), 1);

        // 清空慢SQL日志 (slot 40)
        (commands::COMMANDS[40].func)(&mut ret, 1, &mut pool_self);
        (commands::COMMANDS[39].func)(&mut ret, 1, &mut pool_self);
        assert_eq!(take_ret_json(&ret), "[]");

        // Disable with <= 0
        let mut off_args = [pool_self, mk_i32_arg(0)];
        (commands::COMMANDS[38].func)(&mut ret, off_args.len() as i32, off_args.as_mut_ptr());
        (commands::COMMANDS[13].func)(&mut ret, q_args.len() as i32, q_args.as_mut_ptr());
        let _ = take_ret_text(&ret);
        (commands::COMMANDS[39].func)(&mut ret, 1, &mut pool_self);
        assert_eq!(take_ret_json(&ret), "[]");

        (commands::COMMANDS[1].func)(&mut ret, 1, &mut pool_self);
        assert!(pool_slot.is_null());
    }

    // Verify bounded ring buffer cap at 500 entries
    let p = pool::SqlPoolInner::new();
    p.set_slow_sql_threshold(10);
    for i in 0..550 {
        p.slow_sql_monitor().record_elapsed(
            &format!("SELECT {i}"),
            25,
            dialect::Dialect::Sqlite,
            2,
            i % 2 == 0,
            if i % 2 == 0 { None } else { Some("mock err") },
        );
    }
    let all: serde_json::Value = serde_json::from_str(&p.slow_sql_logs_json(0)).unwrap();
    let arr = all.as_array().unwrap();
    assert_eq!(arr.len(), 500);
    assert_eq!(arr[0]["sql"], "SELECT 50");
    assert_eq!(arr[499]["sql"], "SELECT 549");
    assert_eq!(arr[499]["ok"], false);
    assert_eq!(arr[499]["error"], "mock err");
}
