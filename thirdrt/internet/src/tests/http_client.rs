//! HTTP 客户端高并发异步/同步 `HTTP客户端响应` 对象与智能请求头/自动 Content-Type/表单编码测试。

use core::ffi::{c_void, CStr};
use std::sync::Arc;

use edk::abi::*;
use tokio::io::{AsyncReadExt, AsyncWriteExt};

use crate::{commands, http_client, runtime};

use super::harness::{mock_notify_sys, wait_mock_task_arc_or_err};

#[test]
fn test_http_client_concurrent_async_and_sync_request_response() {
    edk::host::set_notify_sys(Some(mock_notify_sys));
    runtime::ensure_rustls_provider();

    let (stop_tx, mut stop_rx) = tokio::sync::watch::channel(false);
    let rt = runtime::tokio_rt();
    let listener = rt
        .block_on(tokio::net::TcpListener::bind("127.0.0.1:0"))
        .expect("bind test http listener");
    let port = listener.local_addr().unwrap().port();

    // Keep-alive HTTP/1.1 test server:
    // - /item/<3k>   -> 200 OK JSON body
    // - /item/<3k+1> -> 201 Created raw binary body with NUL & non-UTF8 bytes
    // - /item/<3k+2> -> 404 Not Found text body (HTTP error, NOT transport error)
    // - /slow        -> sleeps 600ms to test client timeout (408 FALLIBLE)
    rt.spawn(async move {
        loop {
            tokio::select! {
                _ = stop_rx.changed() => break,
                acc = listener.accept() => {
                    let Ok((mut tcp, _)) = acc else { break };
                    let _ = tcp.set_nodelay(true);
                    tokio::spawn(async move {
                        let mut buf = vec![0u8; 4096];
                        loop {
                            let n = match tcp.read(&mut buf).await {
                                Ok(0) | Err(_) => break,
                                Ok(n) => n,
                            };
                            let req_str = String::from_utf8_lossy(&buf[..n]);
                            let first_line = req_str.lines().next().unwrap_or("");
                            let path = first_line.split_whitespace().nth(1).unwrap_or("/");
                            if path == "/slow" {
                                tokio::time::sleep(std::time::Duration::from_millis(600)).await;
                                let _ = tcp
                                    .write_all(b"HTTP/1.1 200 OK\r\nContent-Length: 4\r\nConnection: close\r\n\r\nslow")
                                    .await;
                                break;
                            }
                            let id_str = path.trim_start_matches("/item/");
                            let id: usize = id_str.parse().unwrap_or(0);
                            let (code, reason, ct, body): (u16, &str, &str, Vec<u8>) = match id % 3 {
                                0 => (
                                    200,
                                    "OK",
                                    "application/json",
                                    format!("{{\"id\":{id},\"ok\":true}}").into_bytes(),
                                ),
                                1 => (
                                    201,
                                    "Created",
                                    "application/octet-stream",
                                    vec![0x89, 0x50, 0x4E, 0x47, 0x00, 0xFF, (id & 0xFF) as u8],
                                ),
                                _ => (
                                    404,
                                    "Not Found",
                                    "text/plain",
                                    format!("not-found-{id}").into_bytes(),
                                ),
                            };
                            let head = format!(
                                "HTTP/1.1 {code} {reason}\r\nContent-Type: {ct}\r\nX-Req-Id: {id}\r\nContent-Length: {}\r\nConnection: keep-alive\r\n\r\n",
                                body.len()
                            );
                            if tcp.write_all(head.as_bytes()).await.is_err()
                                || tcp.write_all(&body).await.is_err()
                            {
                                break;
                            }
                        }
                    });
                }
            }
        }
    });

    // 1. Share ONE HttpClientInner across 64 concurrent async requests -> zero clobbering, exact binary/JSON/404!
    let cli = Arc::new(http_client::HttpClientInner::new());
    cli.set_timeout(5000);
    cli.set_default_header("X-Client", "openeasy-test");

    const N: usize = 64;
    let mut tids = Vec::with_capacity(N);
    for i in 0..N {
        let url = format!("http://127.0.0.1:{port}/item/{i}");
        let tid = cli.request_response_async("GET", &url, Vec::new(), "", "");
        assert!(tid > 0);
        tids.push((i, tid));
    }

    for (i, tid) in tids {
        let resp = wait_mock_task_arc_or_err::<http_client::HttpClientResponseInner>(tid)
            .unwrap_or_else(|e| panic!("req #{i} unexpected transport err: {e:?}"));
        assert_eq!(resp.header("X-Req-Id"), i.to_string());
        assert_eq!(resp.protocol(), "HTTP/1.1");
        assert_eq!(resp.error(), "");
        match i % 3 {
            0 => {
                assert!(resp.is_ok());
                assert_eq!(resp.status(), 200);
                let v: serde_json::Value = serde_json::from_slice(resp.bytes()).unwrap();
                assert_eq!(v["id"].as_u64(), Some(i as u64));
                assert_eq!(v["ok"].as_bool(), Some(true));
            }
            1 => {
                assert!(resp.is_ok());
                assert_eq!(resp.status(), 201);
                assert_eq!(
                    resp.bytes(),
                    &[0x89, 0x50, 0x4E, 0x47, 0x00, 0xFF, (i & 0xFF) as u8]
                );
            }
            _ => {
                // HTTP 404 is returned normally as HttpClientResponseInner (NOT a transport error!)
                assert!(!resp.is_ok());
                assert_eq!(resp.status(), 404);
                assert_eq!(resp.text().as_ref(), format!("not-found-{i}"));
            }
        }
    }

    // 2. Transport failure (unreachable port) triggers FALLIBLE complete_error(503)
    let err_tid = cli.request_response_async(
        "GET",
        "http://127.0.0.1:1/unreachable",
        Vec::new(),
        "",
        "",
    );
    let (err_code, err_msg) =
        wait_mock_task_arc_or_err::<http_client::HttpClientResponseInner>(err_tid)
            .expect_err("unreachable port must trigger FALLIBLE error");
    assert_eq!(err_code, 503);
    assert!(!err_msg.is_empty());

    // 3. Timeout triggers FALLIBLE complete_error(408)
    let fast_cli = Arc::new(http_client::HttpClientInner::new());
    fast_cli.set_timeout(180);
    let to_tid = fast_cli.request_response_async(
        "GET",
        &format!("http://127.0.0.1:{port}/slow"),
        Vec::new(),
        "",
        "",
    );
    let (to_code, to_msg) =
        wait_mock_task_arc_or_err::<http_client::HttpClientResponseInner>(to_tid)
            .expect_err("slow endpoint must trigger 408 timeout error");
    assert_eq!(to_code, 408);
    assert!(to_msg.contains("请求超时"), "unexpected timeout msg: {to_msg}");

    // 4. Synchronous request_response_sync: OK + transport error without throwing
    let sync_ok = cli.request_response_sync(
        "GET",
        &format!("http://127.0.0.1:{port}/item/1"),
        Vec::new(),
        "",
        "",
    );
    assert!(sync_ok.is_ok());
    assert_eq!(sync_ok.status(), 201);
    assert_eq!(sync_ok.bytes(), &[0x89, 0x50, 0x4E, 0x47, 0x00, 0xFF, 1]);

    let sync_err = cli.request_response_sync(
        "GET",
        "http://127.0.0.1:1/unreachable",
        Vec::new(),
        "",
        "",
    );
    assert!(!sync_err.is_ok());
    assert_eq!(sync_err.status(), 0);
    assert!(!sync_err.error().is_empty());

    // 5. Verify EDK C ABI dispatch for slots 340 (sync 请求响应) and 330..=339 (HTTP客户端响应 getters)
    unsafe {
        let mut cli_slot: *mut c_void = core::ptr::null_mut();
        let mut cli_arg = MDataInf::zeroed();
        cli_arg.dt_data_type = local_type(3); // HttpClient
        cli_arg.value.compound_data = (&mut cli_slot as *mut *mut c_void) as *mut c_void;
        let mut ret = MDataInf::zeroed();
        (commands::COMMANDS[66].func)(&mut ret, 1, &mut cli_arg); // ctor
        assert!(!cli_slot.is_null());

        let p_m = edk::host::clone_text("GET");
        let p_u = edk::host::clone_text(&format!("http://127.0.0.1:{port}/item/0"));
        let mut args_340 = [cli_arg, MDataInf::zeroed(), MDataInf::zeroed()];
        args_340[1].dt_data_type = SDT_TEXT;
        args_340[1].value.text_ptr = p_m;
        args_340[2].dt_data_type = SDT_TEXT;
        args_340[2].value.text_ptr = p_u;
        let mut ret_340 = MDataInf::zeroed();
        (commands::COMMANDS[340].func)(&mut ret_340, 3, args_340.as_mut_ptr());
        assert_eq!({ ret_340.dt_data_type }, http_client::HTTP_CLIENT_RESP_TYPE);
        let resp_box = { ret_340.value.compound_data };
        assert!(!resp_box.is_null());

        let mut resp_arg = MDataInf::zeroed();
        resp_arg.dt_data_type = http_client::HTTP_CLIENT_RESP_TYPE;
        resp_arg.value.compound_data = resp_box;

        // Slot 330: 是否成功 -> true
        let mut r_ok = MDataInf::zeroed();
        (commands::COMMANDS[330].func)(&mut r_ok, 1, &mut resp_arg);
        assert_eq!({ r_ok.value.bool_val }, 1);

        // Slot 331: 取状态码 -> 200
        let mut r_st = MDataInf::zeroed();
        (commands::COMMANDS[331].func)(&mut r_st, 1, &mut resp_arg);
        assert_eq!({ r_st.value.int_val }, 200);

        // Slot 332: 取正文 -> {"id":0,"ok":true}
        let mut r_txt = MDataInf::zeroed();
        (commands::COMMANDS[332].func)(&mut r_txt, 1, &mut resp_arg);
        let s = CStr::from_ptr(r_txt.value.text_ptr).to_str().unwrap();
        assert_eq!(s, "{\"id\":0,\"ok\":true}");
        edk::host::free({ r_txt.value.text_ptr } as *mut c_void);

        // Slot 335: 取响应头("x-req-id") -> "0"
        let p_hk = edk::host::clone_text("x-req-id");
        let mut args_335 = [resp_arg, MDataInf::zeroed()];
        args_335[1].dt_data_type = SDT_TEXT;
        args_335[1].value.text_ptr = p_hk;
        let mut r_hv = MDataInf::zeroed();
        (commands::COMMANDS[335].func)(&mut r_hv, 2, args_335.as_mut_ptr());
        assert_eq!(CStr::from_ptr(r_hv.value.text_ptr).to_str().unwrap(), "0");
        edk::host::free({ r_hv.value.text_ptr } as *mut c_void);
        edk::host::free(p_hk as *mut c_void);

        // Destruct response via slot 328 and free box + destruct client via slot 67
        (commands::COMMANDS[328].func)(&mut ret, 1, &mut resp_arg);
        edk::host::free(resp_box);
        (commands::COMMANDS[67].func)(&mut ret, 1, &mut cli_arg);
        edk::host::free(p_m as *mut c_void);
        edk::host::free(p_u as *mut c_void);
    }

    let _ = stop_tx.send(true);
}

#[test]
fn test_http_client_smart_headers_auto_content_type_and_form_encoding() {
    edk::host::set_notify_sys(Some(mock_notify_sys));
    runtime::ensure_rustls_provider();

    // 1. Unit-check parse_header_pairs (JSON & classic text) + encode_json_to_form_urlencoded
    let j_pairs = runtime::parse_header_pairs(
        r#"{"Authorization":"Bearer tok","X-Num":42,"X-Flag":true,"X-Skip":null}"#,
    );
    assert!(j_pairs
        .iter()
        .any(|(k, v)| k == "Authorization" && v == "Bearer tok"));
    assert!(j_pairs.iter().any(|(k, v)| k == "X-Num" && v == "42"));
    assert!(j_pairs.iter().any(|(k, v)| k == "X-Flag" && v == "true"));
    assert!(!j_pairs.iter().any(|(k, _)| k == "X-Skip"));

    let t_pairs = runtime::parse_header_pairs("Authorization: Bearer raw\r\nX-One: 1\n");
    assert_eq!(t_pairs.len(), 2);
    assert_eq!(
        t_pairs[0],
        ("Authorization".to_string(), "Bearer raw".to_string())
    );

    let form_bytes = runtime::encode_json_to_form_urlencoded(
        r#"{"name":"张三","age":18,"tags":["a","b"],"skip":null}"#.as_bytes(),
    )
    .expect("encode json to form");
    let form_str = String::from_utf8(form_bytes).unwrap();
    assert!(form_str.contains("name=%E5%BC%A0%E4%B8%89"), "got {form_str}");
    assert!(form_str.contains("age=18"), "got {form_str}");
    assert!(form_str.contains("tags=a&tags=b"), "got {form_str}");
    assert!(!form_str.contains("skip"), "got {form_str}");

    // 2. Live HTTP echo server returning {"ct": ..., "x_hdr": ..., "body": ...}
    let (stop_tx, mut stop_rx) = tokio::sync::watch::channel(false);
    let rt = runtime::tokio_rt();
    let listener = rt
        .block_on(tokio::net::TcpListener::bind("127.0.0.1:0"))
        .expect("bind echo listener");
    let port = listener.local_addr().unwrap().port();
    rt.spawn(async move {
        loop {
            tokio::select! {
                _ = stop_rx.changed() => break,
                acc = listener.accept() => {
                    let Ok((mut tcp, _)) = acc else { break };
                    let _ = tcp.set_nodelay(true);
                    tokio::spawn(async move {
                        let mut raw = Vec::new();
                        let mut tmp = [0u8; 2048];
                        let mut header_end = None;
                        let mut content_len = 0usize;
                        while let Ok(n) = tcp.read(&mut tmp).await {
                            if n == 0 { break; }
                            raw.extend_from_slice(&tmp[..n]);
                            if header_end.is_none() {
                                if let Some(pos) = raw.windows(4).position(|w| w == b"\r\n\r\n") {
                                    header_end = Some(pos + 4);
                                    let hdr_str = String::from_utf8_lossy(&raw[..pos]);
                                    for l in hdr_str.lines() {
                                        if let Some((k, v)) = l.split_once(':') {
                                            if k.trim().eq_ignore_ascii_case("content-length") {
                                                content_len = v.trim().parse().unwrap_or(0);
                                            }
                                        }
                                    }
                                }
                            }
                            if let Some(he) = header_end {
                                if raw.len() >= he + content_len {
                                    break;
                                }
                            }
                        }
                        let Some(he) = header_end else { return };
                        let hdr_str = String::from_utf8_lossy(&raw[..he - 4]);
                        let mut ct = String::new();
                        let mut x_hdr = String::new();
                        for l in hdr_str.lines().skip(1) {
                            if let Some((k, v)) = l.split_once(':') {
                                if k.trim().eq_ignore_ascii_case("content-type") {
                                    ct = v.trim().to_string();
                                } else if k.trim().eq_ignore_ascii_case("x-custom") {
                                    x_hdr = v.trim().to_string();
                                }
                            }
                        }
                        let body_str = String::from_utf8_lossy(&raw[he..he + content_len]).into_owned();
                        let json_out = serde_json::json!({
                            "ct": ct,
                            "x_custom": x_hdr,
                            "body": body_str,
                        })
                        .to_string();
                        let resp = format!(
                            "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: {}\r\nConnection: close\r\n\r\n{}",
                            json_out.len(),
                            json_out
                        );
                        let _ = tcp.write_all(resp.as_bytes()).await;
                    });
                }
            }
        }
    });

    let cli = Arc::new(http_client::HttpClientInner::new());
    let url = format!("http://127.0.0.1:{port}/echo");

    // A. Text body + JSON headers -> auto text/plain; charset=utf-8
    let r_txt = cli.request_response_sync_kind(
        "POST",
        &url,
        b"hello world".to_vec(),
        runtime::BodyKind::Text,
        "",
        r#"{"X-Custom":"from-json-hdr"}"#,
    );
    let j_txt: serde_json::Value = serde_json::from_slice(r_txt.bytes()).unwrap();
    assert_eq!(j_txt["ct"], "text/plain; charset=utf-8");
    assert_eq!(j_txt["x_custom"], "from-json-hdr");
    assert_eq!(j_txt["body"], "hello world");

    // B. JSON body without CT -> auto application/json; charset=utf-8
    let r_json = cli.request_response_sync_kind(
        "POST",
        &url,
        br#"{"sku":"PRO"}"#.to_vec(),
        runtime::BodyKind::Json,
        "",
        "X-Custom: from-text-hdr",
    );
    let j_json: serde_json::Value = serde_json::from_slice(r_json.bytes()).unwrap();
    assert_eq!(j_json["ct"], "application/json; charset=utf-8");
    assert_eq!(j_json["x_custom"], "from-text-hdr");
    assert_eq!(j_json["body"], r#"{"sku":"PRO"}"#);

    // C. Binary body without CT -> auto application/octet-stream
    let r_bin = cli.request_response_sync_kind(
        "POST",
        &url,
        vec![1u8, 2, 3, 4],
        runtime::BodyKind::Binary,
        "",
        "",
    );
    let j_bin: serde_json::Value = serde_json::from_slice(r_bin.bytes()).unwrap();
    assert_eq!(j_bin["ct"], "application/octet-stream");

    // D. JSON body + Content-Type: application/x-www-form-urlencoded (passed via JSON headers!) -> auto & form encoding
    let r_form = cli.request_response_sync_kind(
        "POST",
        &url,
        r#"{"user":"张三","role":"admin"}"#.as_bytes().to_vec(),
        runtime::BodyKind::Json,
        "",
        r#"{"Content-Type":"application/x-www-form-urlencoded","X-Custom":"form-mode"}"#,
    );
    let j_form: serde_json::Value = serde_json::from_slice(r_form.bytes()).unwrap();
    assert_eq!(j_form["ct"], "application/x-www-form-urlencoded");
    assert_eq!(j_form["x_custom"], "form-mode");
    let b = j_form["body"].as_str().unwrap();
    assert!(
        b.contains("user=%E5%BC%A0%E4%B8%89") && b.contains("role=admin"),
        "got {b}"
    );

    let _ = stop_tx.send(true);
}
