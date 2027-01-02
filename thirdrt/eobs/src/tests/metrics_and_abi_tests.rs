use core::ffi::{c_char, c_void};
use core::ptr;
use std::ffi::CString;
use std::fs;
use std::sync::Arc;
use std::thread;

use chrono::Local;
use edk::abi::*;
use serde_json::Value;

use crate::commands;
use crate::metrics::{MetricsRegistryInner, DEFAULT_HTTP_BUCKETS};

use super::mock_host::{
    init_mock_host, make_bool_arg, make_f64_arg, make_i32_arg, make_null_arg, make_text_arg,
    mock_json_parse, mock_json_release, take_ret_bool, take_ret_json, take_ret_text, TempDirGuard,
};

// ========================================================================
// Test 4: Prometheus Counter / Gauge / Histogram, 0.0.4 Format & JSON Export
// ========================================================================

#[test]
fn metrics_counter_gauge_histogram_prometheus_004_and_json() {
    let reg = MetricsRegistryInner::new();

    // Validation & type-conflict checks
    assert!(!reg.register_counter("", Some("empty")));
    assert!(!reg.register_counter("bad name!", Some("invalid")));
    assert!(reg.register_counter(
        "http_requests_total",
        Some("Total HTTP\nrequests \\ count")
    ));
    assert!(reg.register_counter(
        "http_requests_total",
        Some("Total HTTP\nrequests \\ count")
    )); // idempotent
    assert!(!reg.register_gauge("http_requests_total", Some("conflict")));
    assert!(!reg.register_histogram("http_requests_total", None, None));

    // Counter increments with canonical label ordering + escaping
    reg.counter_inc(
        "http_requests_total",
        1.0,
        Some(r#"{"status":"200","method":"GET","path":"/a\"b\\c\nd"}"#),
    );
    reg.counter_inc(
        "http_requests_total",
        2.5,
        Some(r#"{"path":"/a\"b\\c\nd","method":"GET","status":200}"#),
    );
    // Negative / NaN increments are ignored for monotonic counter
    reg.counter_inc(
        "http_requests_total",
        -5.0,
        Some(r#"{"method":"GET","status":"200","path":"/a\"b\\c\nd"}"#),
    );
    reg.counter_inc("http_requests_total", f64::NAN, None);

    // Gauge set + add/sub
    assert!(reg.register_gauge("active_connections", Some("Current active connections")));
    reg.gauge_set("active_connections", 10.0, None);
    reg.gauge_add("active_connections", -3.5, None);
    reg.gauge_add("active_connections", 1.5, Some(r#"{"pool":"main"}"#));

    // Histogram with custom unsorted/duplicate buckets + invalid bucket rejection
    assert!(!reg.register_histogram("bad_hist", None, Some("not-json")));
    assert!(reg.register_histogram(
        "http_latency_seconds",
        Some("Request latency"),
        Some("[0.5, 0.1, 0.5, 1.0]"),
    ));
    // Observations: 0.05 (<=0.1), 0.1 (<=0.1), 0.3 (<=0.5), 2.0 (>1.0)
    // Also ensure user "le" label is stripped so it never collides with bucket le
    for v in [0.05, 0.1, 0.3, 2.0] {
        reg.histogram_observe(
            "http_latency_seconds",
            v,
            Some(r#"{"route":"/pay","le":"bogus"}"#),
        );
    }

    // Default HTTP buckets histogram
    assert!(reg.register_histogram("default_http_dur", Some("Default buckets"), None));
    reg.histogram_observe("default_http_dur", 0.02, None);

    // Verify strict Prometheus 0.0.4 exposition text
    let prom = reg.export_prometheus();
    assert!(!prom.contains('\r'), "Prometheus 0.0.4 requires LF only");
    assert!(prom.ends_with('\n'));

    // Exact lines check
    assert!(prom.contains("# HELP active_connections Current active connections\n"));
    assert!(prom.contains("# TYPE active_connections gauge\n"));
    assert!(prom.contains("active_connections 6.5\n"));
    assert!(prom.contains("active_connections{pool=\"main\"} 1.5\n"));

    assert!(prom.contains("# HELP http_requests_total Total HTTP\\nrequests \\\\ count\n"));
    assert!(prom.contains("# TYPE http_requests_total counter\n"));
    assert!(prom.contains(
        "http_requests_total{method=\"GET\",path=\"/a\\\"b\\\\c\\nd\",status=\"200\"} 3.5\n"
    ));

    let expected_hist = concat!(
        "# HELP http_latency_seconds Request latency\n",
        "# TYPE http_latency_seconds histogram\n",
        "http_latency_seconds_bucket{route=\"/pay\",le=\"0.1\"} 2\n",
        "http_latency_seconds_bucket{route=\"/pay\",le=\"0.5\"} 3\n",
        "http_latency_seconds_bucket{route=\"/pay\",le=\"1\"} 3\n",
        "http_latency_seconds_bucket{route=\"/pay\",le=\"+Inf\"} 4\n",
        "http_latency_seconds_sum{route=\"/pay\"} 2.45\n",
        "http_latency_seconds_count{route=\"/pay\"} 4\n",
    );
    assert!(
        prom.contains(expected_hist),
        "histogram output mismatch:\n{prom}"
    );

    // Verify default HTTP buckets appear
    for b in DEFAULT_HTTP_BUCKETS {
        assert!(prom.contains(&format!("default_http_dur_bucket{{le=\"{b}\"}}")));
    }
    assert!(prom.contains("default_http_dur_bucket{le=\"0.01\"} 0\n"));
    assert!(prom.contains("default_http_dur_bucket{le=\"0.025\"} 1\n"));
    assert!(prom.contains("default_http_dur_bucket{le=\"+Inf\"} 1\n"));
    assert!(prom.contains("default_http_dur_count 1\n"));

    // Verify structured JSON snapshot
    let snap: Value = serde_json::from_str(&reg.export_json_string()).unwrap();
    assert_eq!(
        snap["counters"]["http_requests_total"]["series"][0]["value"],
        3.5
    );
    assert_eq!(
        snap["counters"]["http_requests_total"]["series"][0]["labels"]["status"],
        "200"
    );
    assert_eq!(
        snap["gauges"]["active_connections"]["series"][0]["value"],
        6.5
    );
    assert_eq!(
        snap["gauges"]["active_connections"]["series"][1]["value"],
        1.5
    );
    let h_series = &snap["histograms"]["http_latency_seconds"]["series"][0];
    assert_eq!(h_series["count"], 4);
    assert!((h_series["sum"].as_f64().unwrap() - 2.45).abs() < 1e-9);
    assert_eq!(h_series["buckets"][0]["le"], "0.1");
    assert_eq!(h_series["buckets"][0]["count"], 2);
    assert_eq!(h_series["buckets"][3]["le"], "+Inf");
    assert_eq!(h_series["buckets"][3]["count"], 4);

    // Reset clears all metrics
    reg.reset();
    assert_eq!(reg.export_prometheus(), "");
    assert_eq!(
        reg.export_json_string(),
        r#"{"counters":{},"gauges":{},"histograms":{}}"#
    );
}

// ========================================================================
// Test 5: High-Concurrency Multi-Thread Metrics Updates
// ========================================================================

#[test]
fn metrics_concurrent_multithread_updates() {
    let reg = Arc::new(MetricsRegistryInner::new());
    assert!(reg.register_counter("conc_req", Some("concurrent counter")));
    assert!(reg.register_gauge("conc_gauge", Some("concurrent gauge")));
    assert!(reg.register_histogram(
        "conc_hist",
        Some("concurrent hist"),
        Some("[0.1, 0.5, 1.0]")
    ));

    let mut handles = Vec::new();
    for t in 0..8 {
        let r = Arc::clone(&reg);
        handles.push(thread::spawn(move || {
            for i in 0..500 {
                r.counter_inc("conc_req", 1.0, Some(r#"{"svc":"api"}"#));
                r.gauge_add("conc_gauge", 1.0, None);
                r.gauge_add("conc_gauge", -1.0, None);
                let sample = match (t + i) % 4 {
                    0 => 0.05,
                    1 => 0.25,
                    2 => 0.75,
                    _ => 2.0,
                };
                r.histogram_observe("conc_hist", sample, Some(r#"{"svc":"api"}"#));
            }
        }));
    }
    for h in handles {
        h.join().unwrap();
    }

    let snap: Value = serde_json::from_str(&reg.export_json_string()).unwrap();
    assert_eq!(snap["counters"]["conc_req"]["series"][0]["value"], 4000.0);
    assert_eq!(snap["gauges"]["conc_gauge"]["series"][0]["value"], 0.0);
    let hs = &snap["histograms"]["conc_hist"]["series"][0];
    assert_eq!(hs["count"], 4000);
    assert_eq!(hs["buckets"][0]["count"], 1000); // 0.05 <= 0.1
    assert_eq!(hs["buckets"][1]["count"], 2000); // <= 0.5
    assert_eq!(hs["buckets"][2]["count"], 3000); // <= 1.0
    assert_eq!(hs["buckets"][3]["count"], 4000); // +Inf
}

// ========================================================================
// Test 6: Raw EDK ABI End-to-End (Logger + Trace + Metrics + Native JSON)
// ========================================================================

#[test]
fn edk_abi_end_to_end_logger_metrics_trace_and_native_json() {
    init_mock_host();
    let tmp = TempDirGuard::new("edk_abi");

    // --- Part A: Trace ID Global Commands (slots 25..=28) ---
    let mut ret = MDataInf::zeroed();
    unsafe {
        (commands::COMMANDS[25].func)(&mut ret, 0, ptr::null_mut());
        let gen_tid = take_ret_text(&ret);
        assert_eq!(gen_tid.len(), 32);

        let tid_cs = CString::new(gen_tid.clone()).unwrap();
        let mut set_arg = make_text_arg(&tid_cs);
        (commands::COMMANDS[26].func)(&mut ret, 1, &mut set_arg);

        (commands::COMMANDS[27].func)(&mut ret, 0, ptr::null_mut());
        assert_eq!(take_ret_text(&ret), gen_tid);

        // --- Part B: 日志记录器 (slots 0..=11) ---
        let mut log_slot_a: *mut c_void = ptr::null_mut();
        let mut log_ptr_a: *mut c_void = (&mut log_slot_a as *mut *mut c_void) as *mut c_void;
        let mut self_a = MDataInf::zeroed();
        self_a.dt_data_type = DT_IS_VAR | local_type(0);
        self_a.value.pp_compound_data = &mut log_ptr_a as *mut *mut c_void;

        // Ctor (slot 0)
        (commands::COMMANDS[0].func)(&mut ret, 1, &mut self_a);
        assert!(!log_slot_a.is_null());

        // Copy (slot 2) — shares same Arc
        let mut log_slot_b: *mut c_void = log_slot_a; // simulates shallow memcpy before OBJECT_COPY
        let mut log_ptr_b: *mut c_void = (&mut log_slot_b as *mut *mut c_void) as *mut c_void;
        let mut self_b = MDataInf::zeroed();
        self_b.dt_data_type = DT_IS_VAR | local_type(0);
        self_b.value.pp_compound_data = &mut log_ptr_b as *mut *mut c_void;
        let mut copy_args = [self_b, self_a];
        (commands::COMMANDS[2].func)(&mut ret, 2, copy_args.as_mut_ptr());
        assert_eq!(log_slot_a, log_slot_b);

        // Configure (slot 3) on handle A
        let dir_cs = CString::new(tmp.path().to_str().unwrap()).unwrap();
        let pfx_cs = CString::new("abi").unwrap();
        let fmt_cs = CString::new("json").unwrap();
        let lvl_cs = CString::new("info").unwrap();
        let mut cfg_args = [
            self_a,
            make_text_arg(&dir_cs),
            make_text_arg(&pfx_cs),
            make_text_arg(&fmt_cs),
            make_text_arg(&lvl_cs),
            make_i32_arg(10),
            make_i32_arg(5),
            make_bool_arg(false),
        ];
        (commands::COMMANDS[3].func)(&mut ret, cfg_args.len() as i32, cfg_args.as_mut_ptr());
        assert!(take_ret_bool(&ret));

        // Log via copied handle B (slot 6 = 信息, slot 9 = 记录)
        let msg1 = CString::new("via-copy-handle").unwrap();
        let extra1 = CString::new(r#"{"via":"abi"}"#).unwrap();
        let mut info_args = [self_b, make_text_arg(&msg1), make_text_arg(&extra1)];
        (commands::COMMANDS[6].func)(&mut ret, 3, info_args.as_mut_ptr());

        let lvl_err = CString::new("错误").unwrap();
        let msg2 = CString::new("via-generic-log").unwrap();
        let mut log_args = [self_a, make_text_arg(&lvl_err), make_text_arg(&msg2)];
        (commands::COMMANDS[9].func)(&mut ret, 3, log_args.as_mut_ptr());

        // Flush (slot 10) & Close (slot 11)
        (commands::COMMANDS[10].func)(&mut ret, 1, &mut self_a);
        (commands::COMMANDS[11].func)(&mut ret, 1, &mut self_a);

        // Dtor both handles cleanly (slot 1)
        (commands::COMMANDS[1].func)(&mut ret, 1, &mut self_b);
        (commands::COMMANDS[1].func)(&mut ret, 1, &mut self_a);
        assert!(log_slot_a.is_null());
        assert!(log_slot_b.is_null());

        // Clear trace ID (slot 28)
        (commands::COMMANDS[28].func)(&mut ret, 0, ptr::null_mut());
        (commands::COMMANDS[27].func)(&mut ret, 0, ptr::null_mut());
        assert_eq!(take_ret_text(&ret), "");

        let today = Local::now().format("%Y-%m-%d").to_string();
        let log_txt = fs::read_to_string(tmp.path().join(format!("abi-{today}.log"))).unwrap();
        let entries: Vec<Value> = log_txt
            .lines()
            .map(|l| serde_json::from_str(l).unwrap())
            .collect();
        assert_eq!(entries.len(), 2);
        assert_eq!(entries[0]["msg"], "via-copy-handle");
        assert_eq!(entries[0]["trace_id"], gen_tid);
        assert_eq!(entries[0]["via"], "abi");
        assert_eq!(entries[1]["level"], "error");
        assert_eq!(entries[1]["msg"], "via-generic-log");

        // --- Part C: 指标注册表 (slots 12..=24) including native JSON_DATA_TYPE ---
        let mut met_slot: *mut c_void = ptr::null_mut();
        let mut met_ptr: *mut c_void = (&mut met_slot as *mut *mut c_void) as *mut c_void;
        let mut self_m = MDataInf::zeroed();
        self_m.dt_data_type = DT_IS_VAR | local_type(1);
        self_m.value.pp_compound_data = &mut met_ptr as *mut *mut c_void;

        // Ctor (slot 12)
        (commands::COMMANDS[12].func)(&mut ret, 1, &mut self_m);
        assert!(!met_slot.is_null());

        // 注册计数器 (slot 15)
        let cname = CString::new("abi_hits_total").unwrap();
        let chelp = CString::new("ABI hits").unwrap();
        let mut rc_args = [self_m, make_text_arg(&cname), make_text_arg(&chelp)];
        (commands::COMMANDS[15].func)(&mut ret, 3, rc_args.as_mut_ptr());
        assert!(take_ret_bool(&ret));

        // 计数器递增 (slot 16) with omitted increment (default 1.0) & native JSON_DATA_TYPE labels!
        let mut lbl_handle: *mut JsonHandle = ptr::null_mut();
        let lbl_src = br#"{"env":"prod"}"#;
        assert_eq!(
            mock_json_parse(
                &mut lbl_handle,
                lbl_src.as_ptr() as *const c_char,
                lbl_src.len(),
                None,
                ptr::null_mut()
            ),
            1
        );
        let mut lbl_box = JsonBox { handle: lbl_handle };
        let mut lbl_arg = MDataInf::zeroed();
        lbl_arg.dt_data_type = JSON_DATA_TYPE;
        lbl_arg.value.compound_data = (&mut lbl_box as *mut JsonBox) as *mut c_void;

        let mut inc_args = [self_m, make_text_arg(&cname), make_null_arg(), lbl_arg];
        (commands::COMMANDS[16].func)(&mut ret, 4, inc_args.as_mut_ptr());
        mock_json_release(lbl_handle);

        // 注册仪表盘 (slot 17) + 仪表盘置值 (slot 18) + 仪表盘增减 (slot 19)
        let gname = CString::new("abi_mem_mb").unwrap();
        let mut rg_args = [self_m, make_text_arg(&gname)];
        (commands::COMMANDS[17].func)(&mut ret, 2, rg_args.as_mut_ptr());
        assert!(take_ret_bool(&ret));

        let mut gs_args = [self_m, make_text_arg(&gname), make_f64_arg(128.0)];
        (commands::COMMANDS[18].func)(&mut ret, 3, gs_args.as_mut_ptr());
        let mut ga_args = [self_m, make_text_arg(&gname), make_f64_arg(32.5)];
        (commands::COMMANDS[19].func)(&mut ret, 3, ga_args.as_mut_ptr());

        // 注册直方图 (slot 20) + 直方图观测 (slot 21)
        let hname = CString::new("abi_dur_s").unwrap();
        let mut rh_args = [self_m, make_text_arg(&hname)];
        (commands::COMMANDS[20].func)(&mut ret, 2, rh_args.as_mut_ptr());
        assert!(take_ret_bool(&ret));

        let mut ho_args = [self_m, make_text_arg(&hname), make_f64_arg(0.08)];
        (commands::COMMANDS[21].func)(&mut ret, 3, ho_args.as_mut_ptr());

        // 导出Prometheus文本 (slot 22)
        (commands::COMMANDS[22].func)(&mut ret, 1, &mut self_m);
        let prom = take_ret_text(&ret);
        assert!(prom.contains("abi_hits_total{env=\"prod\"} 1\n"));
        assert!(prom.contains("abi_mem_mb 160.5\n"));
        assert!(prom.contains("abi_dur_s_bucket{le=\"0.1\"} 1\n"));
        assert!(prom.contains("abi_dur_s_count 1\n"));

        // 导出JSON (slot 23) — native JSON_DATA_TYPE via JsonVTable
        (commands::COMMANDS[23].func)(&mut ret, 1, &mut self_m);
        let json_out = take_ret_json(&ret);
        let parsed_out: Value = serde_json::from_str(&json_out).unwrap();
        assert_eq!(
            parsed_out["counters"]["abi_hits_total"]["series"][0]["value"],
            1.0
        );
        assert_eq!(
            parsed_out["counters"]["abi_hits_total"]["series"][0]["labels"]["env"],
            "prod"
        );
        assert_eq!(parsed_out["gauges"]["abi_mem_mb"]["series"][0]["value"], 160.5);
        assert_eq!(
            parsed_out["histograms"]["abi_dur_s"]["series"][0]["count"],
            1
        );

        // 重置 (slot 24)
        (commands::COMMANDS[24].func)(&mut ret, 1, &mut self_m);
        (commands::COMMANDS[22].func)(&mut ret, 1, &mut self_m);
        assert_eq!(take_ret_text(&ret), "");

        // Dtor (slot 13)
        (commands::COMMANDS[13].func)(&mut ret, 1, &mut self_m);
        assert!(met_slot.is_null());
    }
}
