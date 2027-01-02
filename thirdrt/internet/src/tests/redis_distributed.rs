//! 轻量级 Mock RESP2 Redis 服务器与分布式 Session / 分布式限流 / 断线降级 / TLS `rediss://` 测试。

use core::ffi::{c_void, CStr};
use std::collections::HashMap;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex};

use edk::abi::*;
use tokio::io::{AsyncBufReadExt, AsyncReadExt, AsyncWriteExt, BufStream};
use tokio::net::TcpListener;

use crate::{commands, http_client, http_server, redis_store, runtime};

use super::harness::mock_notify_sys;

/// 轻量级内存 Mock RESP2 Redis 服务器（用于集成验证分布式 Session、分布式限流、EVAL/INCR 回退与断线降级）。
struct MockRedisHandle {
    port: u16,
    disable_eval: Arc<AtomicBool>,
    stop_tx: tokio::sync::watch::Sender<bool>,
}

impl MockRedisHandle {
    fn start(expected_pass: &'static str, tls: Option<tokio_rustls::TlsAcceptor>) -> Self {
        #[derive(Default)]
        struct Store {
            kv: HashMap<String, (String, Option<std::time::Instant>)>,
            buckets: HashMap<String, (f64, u64)>,
        }

        let store = Arc::new(Mutex::new(Store::default()));
        let disable_eval = Arc::new(AtomicBool::new(false));
        let (stop_tx, mut stop_rx) = tokio::sync::watch::channel(false);

        let rt = runtime::tokio_rt();
        let listener = rt
            .block_on(TcpListener::bind("127.0.0.1:0"))
            .expect("bind mock redis");
        let port = listener.local_addr().unwrap().port();

        let store_srv = Arc::clone(&store);
        let eval_flag = Arc::clone(&disable_eval);

        async fn read_resp_cmd<R: tokio::io::AsyncBufRead + Unpin>(
            r: &mut R,
        ) -> Option<Vec<String>> {
            let mut line = String::new();
            let n = r.read_line(&mut line).await.ok()?;
            if n == 0 {
                return None;
            }
            let trimmed = line.trim();
            let count: usize = trimmed.strip_prefix('*')?.parse().ok()?;
            let mut args = Vec::with_capacity(count);
            for _ in 0..count {
                line.clear();
                r.read_line(&mut line).await.ok()?;
                let len: usize = line.trim().strip_prefix('$')?.parse().ok()?;
                let mut buf = vec![0u8; len];
                if len > 0 {
                    r.read_exact(&mut buf).await.ok()?;
                }
                let mut crlf = [0u8; 2];
                r.read_exact(&mut crlf).await.ok()?;
                args.push(String::from_utf8_lossy(&buf).into_owned());
            }
            Some(args)
        }

        async fn serve_mock_stream<S>(
            stream: S,
            store: Arc<Mutex<Store>>,
            eval_flag: Arc<AtomicBool>,
            expected_pass: &'static str,
            mut stop_rx: tokio::sync::watch::Receiver<bool>,
        ) where
            S: tokio::io::AsyncRead + tokio::io::AsyncWrite + Unpin,
        {
            let mut io = BufStream::new(stream);
            loop {
                let args = tokio::select! {
                    changed = stop_rx.changed() => {
                        if changed.is_err() || *stop_rx.borrow() {
                            break;
                        }
                        continue;
                    }
                    cmd = read_resp_cmd(&mut io) => {
                        match cmd {
                            Some(a) => a,
                            None => break,
                        }
                    }
                };
                if args.is_empty() {
                    continue;
                }
                let cmd = args[0].to_ascii_uppercase();
                let reply: Vec<u8> = match cmd.as_str() {
                    "PING" => b"+PONG\r\n".to_vec(),
                    "AUTH" => {
                        let provided = args.last().map(|s| s.as_str()).unwrap_or("");
                        if expected_pass.is_empty() || provided == expected_pass {
                            b"+OK\r\n".to_vec()
                        } else {
                            b"-WRONGPASS invalid password\r\n".to_vec()
                        }
                    }
                    "SELECT" => b"+OK\r\n".to_vec(),
                    "GET" => {
                        let key = args.get(1).cloned().unwrap_or_default();
                        let mut st = store.lock().unwrap();
                        let now = std::time::Instant::now();
                        if let Some((_, Some(exp))) = st.kv.get(&key) {
                            if now >= *exp {
                                st.kv.remove(&key);
                            }
                        }
                        if let Some((val, _)) = st.kv.get(&key) {
                            format!("${}\r\n{}\r\n", val.len(), val).into_bytes()
                        } else {
                            b"$-1\r\n".to_vec()
                        }
                    }
                    "SETEX" => {
                        let key = args.get(1).cloned().unwrap_or_default();
                        let ttl: u64 = args
                            .get(2)
                            .and_then(|s| s.parse().ok())
                            .unwrap_or(60);
                        let val = args.get(3).cloned().unwrap_or_default();
                        let exp = std::time::Instant::now()
                            + std::time::Duration::from_secs(ttl.max(1));
                        store.lock().unwrap().kv.insert(key, (val, Some(exp)));
                        b"+OK\r\n".to_vec()
                    }
                    "DEL" => {
                        let key = args.get(1).cloned().unwrap_or_default();
                        let removed = store.lock().unwrap().kv.remove(&key).is_some();
                        format!(":{}\r\n", if removed { 1 } else { 0 }).into_bytes()
                    }
                    "INCR" => {
                        let key = args.get(1).cloned().unwrap_or_default();
                        let mut st = store.lock().unwrap();
                        let now = std::time::Instant::now();
                        if let Some((_, Some(exp))) = st.kv.get(&key) {
                            if now >= *exp {
                                st.kv.remove(&key);
                            }
                        }
                        let cur: i64 = st
                            .kv
                            .get(&key)
                            .and_then(|(v, _)| v.parse().ok())
                            .unwrap_or(0);
                        let next = cur + 1;
                        let prev_exp = st.kv.get(&key).and_then(|(_, e)| *e);
                        st.kv.insert(key, (next.to_string(), prev_exp));
                        format!(":{next}\r\n").into_bytes()
                    }
                    "PEXPIRE" => {
                        let key = args.get(1).cloned().unwrap_or_default();
                        let ms: u64 = args
                            .get(2)
                            .and_then(|s| s.parse().ok())
                            .unwrap_or(1000);
                        let mut st = store.lock().unwrap();
                        if let Some(entry) = st.kv.get_mut(&key) {
                            entry.1 = Some(
                                std::time::Instant::now()
                                    + std::time::Duration::from_millis(ms),
                            );
                            b":1\r\n".to_vec()
                        } else {
                            b":0\r\n".to_vec()
                        }
                    }
                    "PTTL" => {
                        let key = args.get(1).cloned().unwrap_or_default();
                        let st = store.lock().unwrap();
                        if let Some((_, Some(exp))) = st.kv.get(&key) {
                            let rem = exp
                                .saturating_duration_since(std::time::Instant::now())
                                .as_millis() as i64;
                            format!(":{}\r\n", rem.max(1)).into_bytes()
                        } else {
                            b":-1\r\n".to_vec()
                        }
                    }
                    "EVAL" => {
                        if eval_flag.load(Ordering::Acquire) {
                            b"-ERR unknown command 'EVAL'\r\n".to_vec()
                        } else {
                            // EVAL script numkeys key rate burst now_ms ttl_ms
                            let key = args.get(3).cloned().unwrap_or_default();
                            let rate: f64 = args
                                .get(4)
                                .and_then(|s| s.parse().ok())
                                .unwrap_or(1.0);
                            let burst: f64 = args
                                .get(5)
                                .and_then(|s| s.parse().ok())
                                .unwrap_or(1.0);
                            let now_ms: u64 = args
                                .get(6)
                                .and_then(|s| s.parse().ok())
                                .unwrap_or(0);
                            let mut st = store.lock().unwrap();
                            let (mut tokens, last_ts) =
                                st.buckets.get(&key).copied().unwrap_or((burst, now_ms));
                            let delta = now_ms.saturating_sub(last_ts) as f64 / 1000.0;
                            tokens = (tokens + delta * rate).min(burst);
                            let (allowed, retry_ms) = if tokens >= 1.0 {
                                tokens -= 1.0;
                                (1i64, 0i64)
                            } else {
                                let r = (((1.0 - tokens) / rate) * 1000.0).ceil() as i64;
                                (0i64, r.max(1))
                            };
                            st.buckets.insert(key, (tokens, now_ms));
                            format!("*2\r\n:{allowed}\r\n:{retry_ms}\r\n").into_bytes()
                        }
                    }
                    _ => b"-ERR unknown command\r\n".to_vec(),
                };
                if io.write_all(&reply).await.is_err() || io.flush().await.is_err() {
                    break;
                }
            }
        }

        rt.spawn(async move {
            loop {
                tokio::select! {
                    changed = stop_rx.changed() => {
                        if changed.is_err() || *stop_rx.borrow() {
                            break;
                        }
                    }
                    accepted = listener.accept() => {
                        let Ok((tcp, _)) = accepted else { break; };
                        let st = Arc::clone(&store_srv);
                        let ef = Arc::clone(&eval_flag);
                        let tls_c = tls.clone();
                        let conn_stop_rx = stop_rx.clone();
                        tokio::spawn(async move {
                            if let Some(acc) = tls_c {
                                if let Ok(tls_s) = acc.accept(tcp).await {
                                    serve_mock_stream(tls_s, st, ef, expected_pass, conn_stop_rx).await;
                                }
                            } else {
                                serve_mock_stream(tcp, st, ef, expected_pass, conn_stop_rx).await;
                            }
                        });
                    }
                }
            }
        });

        Self {
            port,
            disable_eval,
            stop_tx,
        }
    }

    fn stop(&self) {
        let _ = self.stop_tx.send(true);
    }
}

#[test]
fn redis_distributed_session_and_rate_limit_with_fallback() {
    edk::host::set_notify_sys(Some(mock_notify_sys));

    // 0. Validate Redis URL parsing (plain, TLS, auth, db, IPv6, invalid)
    let cfg1 = redis_store::RedisConfig::parse("redis://:my%40pass@127.0.0.1:6380/3").unwrap();
    assert!(!cfg1.tls);
    assert_eq!(cfg1.host, "127.0.0.1");
    assert_eq!(cfg1.port, 6380);
    assert_eq!(cfg1.password.as_deref(), Some("my@pass"));
    assert_eq!(cfg1.db, 3);

    let cfg2 =
        redis_store::RedisConfig::parse("rediss://admin:pw@[::1]:6381/1?insecure=1").unwrap();
    assert!(cfg2.tls);
    assert!(cfg2.insecure_tls);
    assert_eq!(cfg2.host, "::1");
    assert_eq!(cfg2.port, 6381);
    assert_eq!(cfg2.username.as_deref(), Some("admin"));
    assert_eq!(cfg2.password.as_deref(), Some("pw"));
    assert_eq!(cfg2.db, 1);

    assert!(redis_store::RedisConfig::parse("http://127.0.0.1:6379").is_err());
    assert!(redis_store::RedisConfig::parse("redis://").is_err());

    // Start local mock RESP2 Redis server requiring password "secret"
    let mock_redis = MockRedisHandle::start("secret", None);
    let redis_url = format!("redis://:secret@127.0.0.1:{}/2?timeout=800", mock_redis.port);

    // Shared route handlers for TWO independent HttpServerInner instances
    extern "system" fn sess_set_h(req_ptr: isize, resp_ptr: isize) {
        let req = unsafe { &*(req_ptr as *const runtime::HttpRequestInner) };
        let resp = unsafe { &*(resp_ptr as *const runtime::HttpResponseInner) };
        let k = req.query_params.get("k").cloned().unwrap_or_default();
        let v = req.query_params.get("v").cloned().unwrap_or_default();
        req.set_session(&k, &v);
        resp.write_text("ok", "");
    }
    extern "system" fn sess_get_h(req_ptr: isize, resp_ptr: isize) {
        let req = unsafe { &*(req_ptr as *const runtime::HttpRequestInner) };
        let resp = unsafe { &*(resp_ptr as *const runtime::HttpResponseInner) };
        let k = req.query_params.get("k").cloned().unwrap_or_default();
        let v = req.get_session(&k).unwrap_or_default();
        resp.write_text(&v, "");
    }
    extern "system" fn sess_del_h(req_ptr: isize, resp_ptr: isize) {
        let req = unsafe { &*(req_ptr as *const runtime::HttpRequestInner) };
        let resp = unsafe { &*(resp_ptr as *const runtime::HttpResponseInner) };
        let k = req.query_params.get("k").cloned().unwrap_or_default();
        let ok = req.remove_session_key(&k);
        resp.write_text(if ok { "deleted" } else { "missing" }, "");
    }
    extern "system" fn sess_destroy_h(req_ptr: isize, resp_ptr: isize) {
        let req = unsafe { &*(req_ptr as *const runtime::HttpRequestInner) };
        let resp = unsafe { &*(resp_ptr as *const runtime::HttpResponseInner) };
        let _ = req.destroy_session();
        resp.write_text("destroyed", "");
    }
    extern "system" fn ping_h(_req_ptr: isize, resp_ptr: isize) {
        let resp = unsafe { &*(resp_ptr as *const runtime::HttpResponseInner) };
        resp.write_text("pong", "");
    }

    let srv1 = Arc::new(http_server::HttpServerInner::new());
    let srv2 = Arc::new(http_server::HttpServerInner::new());

    // Invalid URL must be rejected cleanly
    assert!(!srv1.enable_redis_session("invalid://bad", "DIST_SID", 600, "sess:"));
    assert!(!srv1.enable_redis_rate_limit("invalid://bad", 1.0, 2.0, "rl:"));

    for srv in [&srv1, &srv2] {
        srv.add_manual_route("GET", "/sess/set", sess_set_h, "session");
        srv.add_manual_route("GET", "/sess/get", sess_get_h, "session");
        srv.add_manual_route("GET", "/sess/del", sess_del_h, "session");
        srv.add_manual_route("GET", "/sess/destroy", sess_destroy_h, "session");
        srv.add_manual_route("GET", "/ping", ping_h, "health");
        assert!(srv.enable_redis_session(&redis_url, "DIST_SID", 600, "sess:"));
        assert!(srv.start(0, "127.0.0.1", false));
    }

    let base1 = format!("http://127.0.0.1:{}", srv1.port());
    let base2 = format!("http://127.0.0.1:{}", srv2.port());

    // 1. Verify two separate HTTP服务器 instances share the SAME Session via Redis!
    let cli1 = Arc::new(http_client::HttpClientInner::new());
    cli1.enable_cookies(false);
    assert_eq!(
        cli1.request_sync("GET", &format!("{base1}/sess/set?k=role&v=admin"), "", "", ""),
        "ok"
    );
    let set_cookie = cli1.last_header("set-cookie");
    let sid_cookie = set_cookie
        .split(';')
        .next()
        .expect("Set-Cookie header should contain DIST_SID")
        .trim()
        .to_string();
    assert!(sid_cookie.starts_with("DIST_SID="));

    // Completely fresh client reads session from srv2 (which never saw the first request!)
    let cli2 = Arc::new(http_client::HttpClientInner::new());
    cli2.enable_cookies(false);
    let cookie_hdr = format!("Cookie: {sid_cookie}");
    assert_eq!(
        cli2.request_sync("GET", &format!("{base2}/sess/get?k=role"), "", "", &cookie_hdr),
        "admin"
    );

    // Update another key on srv2, read it back on srv1
    assert_eq!(
        cli2.request_sync(
            "GET",
            &format!("{base2}/sess/set?k=theme&v=dark"),
            "",
            "",
            &cookie_hdr
        ),
        "ok"
    );
    assert_eq!(
        cli1.request_sync("GET", &format!("{base1}/sess/get?k=theme"), "", "", &cookie_hdr),
        "dark"
    );
    assert_eq!(
        cli1.request_sync("GET", &format!("{base1}/sess/get?k=role"), "", "", &cookie_hdr),
        "admin"
    );

    // Delete a single key on srv2 -> gone on srv1, other key intact
    assert_eq!(
        cli2.request_sync("GET", &format!("{base2}/sess/del?k=role"), "", "", &cookie_hdr),
        "deleted"
    );
    assert_eq!(
        cli1.request_sync("GET", &format!("{base1}/sess/get?k=role"), "", "", &cookie_hdr),
        ""
    );
    assert_eq!(
        cli1.request_sync("GET", &format!("{base1}/sess/get?k=theme"), "", "", &cookie_hdr),
        "dark"
    );

    // Destroy whole session on srv1 -> gone on srv2
    assert_eq!(
        cli1.request_sync("GET", &format!("{base1}/sess/destroy"), "", "", &cookie_hdr),
        "destroyed"
    );
    assert_eq!(
        cli2.request_sync("GET", &format!("{base2}/sess/get?k=theme"), "", "", &cookie_hdr),
        ""
    );

    // 2. Verify Distributed Rate Limiter across BOTH instances (EVAL Lua token bucket)
    assert!(srv1.enable_redis_rate_limit(&redis_url, 0.5, 2.0, "rl:"));
    assert!(srv2.enable_redis_rate_limit(&redis_url, 0.5, 2.0, "rl:"));

    let ip_a = "X-Forwarded-For: 10.20.30.40";
    assert_eq!(
        cli1.request_sync("GET", &format!("{base1}/ping"), "", "", ip_a),
        "pong"
    );
    assert_eq!(cli1.last_status(), 200);
    assert_eq!(
        cli2.request_sync("GET", &format!("{base2}/ping"), "", "", ip_a),
        "pong"
    );
    assert_eq!(cli2.last_status(), 200);
    // 3rd request for same IP hits srv1 -> cluster-wide burst=2 exhausted -> 429 + Retry-After!
    let _ = cli1.request_sync("GET", &format!("{base1}/ping"), "", "", ip_a);
    assert_eq!(cli1.last_status(), 429);
    assert!(!cli1.last_header("retry-after").is_empty());

    // Different IP is unaffected
    let ip_b = "X-Forwarded-For: 10.20.30.41";
    assert_eq!(
        cli2.request_sync("GET", &format!("{base2}/ping"), "", "", ip_b),
        "pong"
    );
    assert_eq!(cli2.last_status(), 200);

    // 3. Verify automatic INCR+PEXPIRE fallback when Redis server does not support EVAL
    mock_redis.disable_eval.store(true, Ordering::Release);
    let ip_c = "X-Forwarded-For: 10.20.30.50";
    assert_eq!(
        cli1.request_sync("GET", &format!("{base1}/ping"), "", "", ip_c),
        "pong"
    );
    assert_eq!(cli1.last_status(), 200);
    assert_eq!(
        cli2.request_sync("GET", &format!("{base2}/ping"), "", "", ip_c),
        "pong"
    );
    assert_eq!(cli2.last_status(), 200);
    let _ = cli1.request_sync("GET", &format!("{base1}/ping"), "", "", ip_c);
    assert_eq!(cli1.last_status(), 429);
    assert!(!cli1.last_header("retry-after").is_empty());

    // 4. Disconnect live mock Redis mid-flight -> verify srv1 (with pooled connections!)
    //    gracefully falls back to local DashMap for BOTH Session & RateLimit without crashing!
    mock_redis.stop();
    std::thread::sleep(std::time::Duration::from_millis(60));

    let mid_ip = "X-Forwarded-For: 10.88.0.1";
    assert_eq!(
        cli1.request_sync(
            "GET",
            &format!("{base1}/sess/set?k=mid&v=survived"),
            "",
            "",
            mid_ip
        ),
        "ok"
    );
    assert_eq!(cli1.last_status(), 200);
    let mid_cookie = cli1
        .last_header("set-cookie")
        .split(';')
        .next()
        .unwrap()
        .trim()
        .to_string();
    assert_eq!(
        cli1.request_sync(
            "GET",
            &format!("{base1}/sess/get?k=mid"),
            "",
            "",
            &format!("Cookie: {mid_cookie}\r\n{mid_ip}")
        ),
        "survived"
    );
    assert_eq!(cli1.last_status(), 200);
    // 3rd request on srv1 from mid_ip triggers local fallback rate limiter -> 429!
    let _ = cli1.request_sync("GET", &format!("{base1}/ping"), "", "", mid_ip);
    assert_eq!(cli1.last_status(), 429);
    assert!(!cli1.last_header("retry-after").is_empty());

    // Also verify initial-startup unreachable Redis fallback
    let dead_port = {
        let l = std::net::TcpListener::bind("127.0.0.1:0").unwrap();
        l.local_addr().unwrap().port()
    };
    let dead_url = format!("redis://127.0.0.1:{dead_port}/0?timeout=250");
    let srv_fallback = Arc::new(http_server::HttpServerInner::new());
    srv_fallback.add_manual_route("GET", "/sess/set", sess_set_h, "");
    srv_fallback.add_manual_route("GET", "/sess/get", sess_get_h, "");
    srv_fallback.add_manual_route("GET", "/ping", ping_h, "");
    assert!(srv_fallback.enable_redis_session(&dead_url, "FB_SID", 600, "fb:"));
    assert!(srv_fallback.enable_redis_rate_limit(&dead_url, 0.5, 2.0, "fbrl:"));
    assert!(srv_fallback.start(0, "127.0.0.1", false));
    let base_fb = format!("http://127.0.0.1:{}", srv_fallback.port());

    // Session gracefully falls back to local DashMap without crashing
    let fb_ip1 = "X-Forwarded-For: 10.99.0.1";
    assert_eq!(
        cli1.request_sync(
            "GET",
            &format!("{base_fb}/sess/set?k=mode&v=local_fb"),
            "",
            "",
            fb_ip1
        ),
        "ok"
    );
    assert_eq!(cli1.last_status(), 200);
    let fb_cookie = cli1
        .last_header("set-cookie")
        .split(';')
        .next()
        .unwrap()
        .trim()
        .to_string();
    assert_eq!(
        cli1.request_sync(
            "GET",
            &format!("{base_fb}/sess/get?k=mode"),
            "",
            "",
            &format!("Cookie: {fb_cookie}\r\n{fb_ip1}")
        ),
        "local_fb"
    );
    assert_eq!(cli1.last_status(), 200);
    // 3rd request from fb_ip1 triggers local fallback rate limiter -> 429!
    let _ = cli1.request_sync("GET", &format!("{base_fb}/ping"), "", "", fb_ip1);
    assert_eq!(cli1.last_status(), 429);
    assert!(!cli1.last_header("retry-after").is_empty());

    // 5. Verify rediss:// TLS client transport against mock TLS RESP2 server
    let tmp_dir = std::env::temp_dir().join(format!(
        "internet_rediss_test_{}",
        uuid::Uuid::new_v4().simple()
    ));
    let _ = std::fs::create_dir_all(&tmp_dir);
    let cert_path = tmp_dir.join("redis_cert.pem");
    let key_path = tmp_dir.join("redis_key.pem");
    http_server::generate_self_signed_cert(
        "localhost,127.0.0.1",
        cert_path.to_str().unwrap(),
        key_path.to_str().unwrap(),
    )
    .expect("gen tls cert for mock rediss");
    runtime::ensure_rustls_provider();
    let certs: Vec<_> = rustls_pemfile::certs(&mut std::io::BufReader::new(
        std::fs::File::open(&cert_path).unwrap(),
    ))
    .collect::<Result<_, _>>()
    .unwrap();
    let key = rustls_pemfile::private_key(&mut std::io::BufReader::new(
        std::fs::File::open(&key_path).unwrap(),
    ))
    .unwrap()
    .unwrap();
    let tls_srv_cfg = rustls::ServerConfig::builder()
        .with_no_client_auth()
        .with_single_cert(certs, key)
        .unwrap();
    let tls_acceptor = tokio_rustls::TlsAcceptor::from(Arc::new(tls_srv_cfg));
    let mock_rediss = MockRedisHandle::start("tlspass", Some(tls_acceptor));
    let rediss_url = format!(
        "rediss://:tlspass@127.0.0.1:{}/0?insecure=1&timeout=1500",
        mock_rediss.port
    );
    let tls_cli = redis_store::RedisClient::from_url(&rediss_url).unwrap();
    runtime::tokio_rt().block_on(async {
        tls_cli.ping().await.expect("rediss PING");
        tls_cli
            .setex("k_tls", 60, "v_tls")
            .await
            .expect("rediss SETEX");
        assert_eq!(
            tls_cli.get("k_tls").await.expect("rediss GET").as_deref(),
            Some("v_tls")
        );
        assert_eq!(tls_cli.del("k_tls").await.expect("rediss DEL"), 1);
    });
    mock_rediss.stop();

    // 6. Verify EDK C ABI dispatch for slots 321..=324 directly via COMMANDS[]
    unsafe {
        let mut obj_slot: *mut c_void = core::ptr::null_mut();
        let mut self_arg = MDataInf::zeroed();
        self_arg.dt_data_type = 0x0001_0001; // library compound data type (HttpServer)
        self_arg.value.compound_data = (&mut obj_slot as *mut *mut c_void) as *mut c_void;

        // Construct HttpServer via slot 25
        let mut ret = MDataInf::zeroed();
        (commands::COMMANDS[25].func)(&mut ret, 1, &mut self_arg);
        assert!(!obj_slot.is_null());

        // Slot 322: 挂载OpenAPI文档("/api-docs", "ABI Spec", "3.2.0", "desc")
        let p_path = edk::host::clone_text("/api-docs");
        let p_title = edk::host::clone_text("ABI Spec");
        let p_ver = edk::host::clone_text("3.2.0");
        let p_desc = edk::host::clone_text("desc");
        let mut args_322 = [
            self_arg,
            MDataInf::zeroed(),
            MDataInf::zeroed(),
            MDataInf::zeroed(),
            MDataInf::zeroed(),
        ];
        args_322[1].dt_data_type = SDT_TEXT;
        args_322[1].value.text_ptr = p_path;
        args_322[2].dt_data_type = SDT_TEXT;
        args_322[2].value.text_ptr = p_title;
        args_322[3].dt_data_type = SDT_TEXT;
        args_322[3].value.text_ptr = p_ver;
        args_322[4].dt_data_type = SDT_TEXT;
        args_322[4].value.text_ptr = p_desc;
        let mut ret_322 = MDataInf::zeroed();
        (commands::COMMANDS[322].func)(&mut ret_322, 5, args_322.as_mut_ptr());
        assert_eq!({ ret_322.value.bool_val }, 1);

        // Slot 321: 生成OpenAPIJSON("ABI Spec", "3.2.0", "desc", "https://abi.test")
        let p_url = edk::host::clone_text("https://abi.test");
        let mut args_321 = [
            self_arg,
            args_322[2],
            args_322[3],
            args_322[4],
            MDataInf::zeroed(),
        ];
        args_321[4].dt_data_type = SDT_TEXT;
        args_321[4].value.text_ptr = p_url;
        let mut ret_321 = MDataInf::zeroed();
        (commands::COMMANDS[321].func)(&mut ret_321, 5, args_321.as_mut_ptr());
        assert_eq!({ ret_321.dt_data_type }, SDT_TEXT);
        let spec_ptr = { ret_321.value.text_ptr };
        let spec_str = CStr::from_ptr(spec_ptr).to_str().unwrap();
        let parsed: serde_json::Value = serde_json::from_str(spec_str).unwrap();
        assert_eq!(parsed["openapi"], "3.0.3");
        assert_eq!(parsed["info"]["title"], "ABI Spec");
        assert_eq!(parsed["servers"][0]["url"], "https://abi.test");
        edk::host::free(spec_ptr as *mut c_void);

        // Slot 323 & 324: reject invalid URL via ABI -> returns false (0)
        let p_bad = edk::host::clone_text("bad://url");
        let mut args_323 = [self_arg, MDataInf::zeroed()];
        args_323[1].dt_data_type = SDT_TEXT;
        args_323[1].value.text_ptr = p_bad;
        let mut ret_323 = MDataInf::zeroed();
        (commands::COMMANDS[323].func)(&mut ret_323, 2, args_323.as_mut_ptr());
        assert_eq!({ ret_323.value.bool_val }, 0);

        let mut args_324 = [
            self_arg,
            args_323[1],
            MDataInf::zeroed(),
            MDataInf::zeroed(),
        ];
        args_324[2].dt_data_type = SDT_DOUBLE;
        args_324[2].value.double_val = 10.0;
        args_324[3].dt_data_type = SDT_DOUBLE;
        args_324[3].value.double_val = 20.0;
        let mut ret_324 = MDataInf::zeroed();
        (commands::COMMANDS[324].func)(&mut ret_324, 4, args_324.as_mut_ptr());
        assert_eq!({ ret_324.value.bool_val }, 0);

        // Destruct HttpServer via slot 26
        (commands::COMMANDS[26].func)(&mut ret, 1, &mut self_arg);
        edk::host::free(p_path as *mut c_void);
        edk::host::free(p_title as *mut c_void);
        edk::host::free(p_ver as *mut c_void);
        edk::host::free(p_desc as *mut c_void);
        edk::host::free(p_url as *mut c_void);
        edk::host::free(p_bad as *mut c_void);
    }

    srv_fallback.graceful_stop(1000);
    srv1.graceful_stop(1000);
    srv2.graceful_stop(1000);
    let _ = std::fs::remove_dir_all(&tmp_dir);
}
