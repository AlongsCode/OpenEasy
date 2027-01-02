//! WebSocket 服务端/客户端全双工、频道广播、WSS 自动心跳与高并发压测。

use core::ffi::{c_char, c_void, CStr};
use std::sync::atomic::{AtomicI64, AtomicUsize, Ordering};
use std::sync::{Arc, Mutex, OnceLock};

use edk::abi::*;
use futures_util::{SinkExt, StreamExt};
use tokio_tungstenite::tungstenite::Message;

use crate::{commands, runtime, ws_client, ws_server};

use super::harness::{mock_notify_sys, wait_mock_task_i64, wait_mock_task_text};

#[test]
fn ws_server_and_client_full_duplex_and_channels() {
    assert_eq!(
        ws_server::compute_ws_accept("dGhlIHNhbXBsZSBub25jZQ=="),
        "s3pPLMBiTxaQ9kYGzzhZRbK+xOo="
    );

    static LAST_CID: AtomicI64 = AtomicI64::new(0);
    static LAST_SRV: OnceLock<Mutex<Option<Arc<ws_server::WsServerInner>>>> = OnceLock::new();

    extern "system" fn ws_cb(kind: i32, cid: i64, text_ptr: *const c_char) {
        LAST_CID.store(cid, Ordering::SeqCst);
        let msg = if text_ptr.is_null() {
            String::new()
        } else {
            unsafe { CStr::from_ptr(text_ptr).to_string_lossy().into_owned() }
        };
        if let Some(srv) = LAST_SRV.get().and_then(|m| m.lock().unwrap().clone()) {
            if kind == 1 {
                srv.join_channel(cid, "room1");
            } else if kind == 2 {
                srv.broadcast_channel("room1", &format!("echo:{msg}"));
            }
        }
    }

    let srv = Arc::new(ws_server::WsServerInner::new());
    *LAST_SRV.get_or_init(|| Mutex::new(None)).lock().unwrap() = Some(Arc::clone(&srv));
    assert!(srv.start(0, Some(ws_cb), "127.0.0.1"));
    let port = srv.port();

    let cli = Arc::new(ws_client::WsClientInner::new());
    assert!(cli.connect_sync(&format!("ws://127.0.0.1:{port}"), "", 5000));
    assert!(cli.is_connected());
    assert!(cli.send_text("hello-ws"));
    assert_eq!(cli.recv_text_sync(3000), "echo:hello-ws");
    assert_eq!(srv.client_count(), 1);
    assert_eq!(srv.channel_count("room1"), 1);

    let cid = LAST_CID.load(Ordering::SeqCst);
    assert!(srv.send_bin(cid, &[1, 2, 3, 4]));
    assert_eq!(cli.recv_bin_sync(3000), vec![1, 2, 3, 4]);

    cli.close();
    srv.stop();
}

#[test]
fn test_ws_client_wss_auto_heartbeat_and_mass_concurrency() {
    edk::host::set_notify_sys(Some(mock_notify_sys));
    runtime::ensure_rustls_provider();

    // 1. Verify TLS ClientConfig global OnceLock caching (shared Arc pointer)
    assert!(Arc::ptr_eq(
        &ws_client::secure_tls_config(),
        &ws_client::secure_tls_config()
    ));
    assert!(Arc::ptr_eq(
        &ws_client::insecure_tls_config(),
        &ws_client::insecure_tls_config()
    ));

    // 2. Spin up a local real TLS wss:// server using rcgen self-signed cert
    let certified = rcgen::generate_simple_self_signed(vec![
        "localhost".to_string(),
        "127.0.0.1".to_string(),
    ])
    .expect("generate self-signed cert");
    let cert_der = certified.cert.der().clone();
    let key_der = rustls::pki_types::PrivateKeyDer::Pkcs8(
        certified.key_pair.serialize_der().into(),
    );
    let tls_cfg = rustls::ServerConfig::builder()
        .with_no_client_auth()
        .with_single_cert(vec![cert_der], key_der)
        .expect("build ServerConfig");
    let tls_acceptor = tokio_rustls::TlsAcceptor::from(Arc::new(tls_cfg));

    let ping_count = Arc::new(AtomicUsize::new(0));
    let text_hb_count = Arc::new(AtomicUsize::new(0));
    let active_conns = Arc::new(AtomicUsize::new(0));
    let (stop_tx, mut stop_rx) = tokio::sync::watch::channel(false);

    let rt = runtime::tokio_rt();
    let listener = rt
        .block_on(tokio::net::TcpListener::bind("127.0.0.1:0"))
        .expect("bind wss listener");
    let port = listener.local_addr().unwrap().port();
    let url = format!("wss://127.0.0.1:{port}/ws");

    let ping_srv = Arc::clone(&ping_count);
    let text_srv = Arc::clone(&text_hb_count);
    let active_srv = Arc::clone(&active_conns);
    rt.spawn(async move {
        loop {
            tokio::select! {
                _ = stop_rx.changed() => break,
                acc = listener.accept() => {
                    let Ok((tcp, _)) = acc else { break };
                    let _ = tcp.set_nodelay(true);
                    let acceptor = tls_acceptor.clone();
                    let p_cnt = Arc::clone(&ping_srv);
                    let t_cnt = Arc::clone(&text_srv);
                    let a_cnt = Arc::clone(&active_srv);
                    tokio::spawn(async move {
                        let Ok(tls_stream) = acceptor.accept(tcp).await else { return };
                        let Ok(mut ws) = tokio_tungstenite::accept_async_with_config(
                            tls_stream,
                            Some(ws_client::compact_ws_config()),
                        ).await else { return };
                        a_cnt.fetch_add(1, Ordering::Relaxed);
                        while let Some(Ok(msg)) = ws.next().await {
                            match msg {
                                Message::Ping(p) => {
                                    p_cnt.fetch_add(1, Ordering::Relaxed);
                                    if ws.send(Message::Pong(p)).await.is_err() {
                                        break;
                                    }
                                }
                                Message::Text(t) => {
                                    if t.as_str() == "{\"op\":\"ping\"}" {
                                        t_cnt.fetch_add(1, Ordering::Relaxed);
                                        if ws.send(Message::Text("{\"op\":\"pong\"}".into())).await.is_err() {
                                            break;
                                        }
                                    } else if ws.send(Message::Text(t)).await.is_err() {
                                        break;
                                    }
                                }
                                Message::Close(_) => break,
                                _ => {}
                            }
                        }
                        a_cnt.fetch_sub(1, Ordering::Relaxed);
                    });
                }
            }
        }
    });

    // 3. Single wss:// connection: Ping auto-heartbeat -> live switch to Text heartbeat -> Drop auto-close
    {
        let cli = Arc::new(ws_client::WsClientInner::new());
        cli.set_insecure_tls(true);
        cli.set_auto_heartbeat(100, "hb-ping", false);
        assert!(
            cli.connect_sync(&url, "", 5000),
            "wss connect failed: {}",
            cli.last_error()
        );
        assert!(cli.is_connected());

        std::thread::sleep(std::time::Duration::from_millis(360));
        assert!(
            ping_count.load(Ordering::Relaxed) >= 2,
            "expected >=2 Ping heartbeats, got {}",
            ping_count.load(Ordering::Relaxed)
        );

        // Live hot-switch to JSON text heartbeat while connected
        cli.set_auto_heartbeat(100, "{\"op\":\"ping\"}", true);
        let reply = cli.recv_text_sync(1500);
        assert_eq!(reply, "{\"op\":\"pong\"}");

        // Drop without explicit close() -> Weak refcount must allow immediate shutdown
        drop(cli);
    }
    for _ in 0..40 {
        if active_conns.load(Ordering::Relaxed) == 0 {
            break;
        }
        std::thread::sleep(std::time::Duration::from_millis(25));
    }
    assert_eq!(
        active_conns.load(Ordering::Relaxed),
        0,
        "dropping WsClientInner must cleanly close underlying wss task"
    );

    // 4. Mass concurrency stress: 256 concurrent wss:// connections with native auto-heartbeat
    text_hb_count.store(0, Ordering::Relaxed);
    const CONNS: usize = 256;
    let mut clients = Vec::with_capacity(CONNS);
    let mut connect_tids = Vec::with_capacity(CONNS);
    for _ in 0..CONNS {
        let cli = Arc::new(ws_client::WsClientInner::new());
        cli.set_insecure_tls(true);
        cli.set_auto_heartbeat(150, "{\"op\":\"ping\"}", true);
        let tid = cli.connect_async(&url, "", 10_000);
        assert!(tid > 0);
        clients.push(cli);
        connect_tids.push(tid);
    }
    for (i, tid) in connect_tids.into_iter().enumerate() {
        assert_eq!(
            wait_mock_task_i64(tid),
            1,
            "wss conn #{i} failed: {}",
            clients[i].last_error()
        );
        assert!(clients[i].is_connected());
    }

    // Wait for native auto-heartbeats across all 256 wss connections, then read via recv_text_async
    std::thread::sleep(std::time::Duration::from_millis(320));
    let mut recv_tids = Vec::with_capacity(CONNS);
    for cli in &clients {
        recv_tids.push(cli.recv_text_async(3000));
    }
    for (i, tid) in recv_tids.into_iter().enumerate() {
        assert_eq!(
            wait_mock_task_text(tid),
            "{\"op\":\"pong\"}",
            "wss conn #{i} missing pong heartbeat reply"
        );
    }
    assert!(
        text_hb_count.load(Ordering::Relaxed) >= CONNS,
        "expected >= {CONNS} text heartbeats, got {}",
        text_hb_count.load(Ordering::Relaxed)
    );

    // Verify EDK C ABI dispatch for slot 326 (置自动心跳)
    unsafe {
        let mut obj_slot: *mut c_void = core::ptr::null_mut();
        let mut self_arg = MDataInf::zeroed();
        self_arg.dt_data_type = 0x0001_0006; // WsClient
        self_arg.value.compound_data = (&mut obj_slot as *mut *mut c_void) as *mut c_void;
        let mut ret = MDataInf::zeroed();
        (commands::COMMANDS[157].func)(&mut ret, 1, &mut self_arg); // ctor
        assert!(!obj_slot.is_null());

        let p_hb = edk::host::clone_text("{\"op\":\"ping\"}");
        let mut args_326 = [
            self_arg,
            MDataInf::zeroed(),
            MDataInf::zeroed(),
            MDataInf::zeroed(),
        ];
        args_326[1].dt_data_type = SDT_INT;
        args_326[1].value.int_val = 15000;
        args_326[2].dt_data_type = SDT_TEXT;
        args_326[2].value.text_ptr = p_hb;
        args_326[3].dt_data_type = SDT_BOOL;
        args_326[3].value.bool_val = 1;
        let mut ret_326 = MDataInf::zeroed();
        (commands::COMMANDS[326].func)(&mut ret_326, 4, args_326.as_mut_ptr());
        assert_eq!({ ret_326.value.bool_val }, 1);

        (commands::COMMANDS[158].func)(&mut ret, 1, &mut self_arg); // dtor
        edk::host::free(p_hb as *mut c_void);
    }

    for cli in &clients {
        cli.close();
        assert!(!cli.is_connected());
    }
    drop(clients);
    let _ = stop_tx.send(true);
}
