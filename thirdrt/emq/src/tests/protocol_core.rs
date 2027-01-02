use std::sync::Arc;
use std::time::{Duration, Instant};

use tokio::io::BufReader;

use crate::protocol::{self, nats_subject_match};
use crate::{client, types};

use super::mock_nats::MockNatsServer;

// ============================================================================
// URL Parser, Wire Codec, Header Parsing & Subject Matching
// ============================================================================

#[test]
fn url_parser_wire_codec_and_subject_matching() {
    let c1 = protocol::parse_nats_url("127.0.0.1:4223", None).unwrap();
    assert_eq!(c1.primary().host, "127.0.0.1");
    assert_eq!(c1.primary().port, 4223);
    assert!(!c1.primary().tls);

    let c2 = protocol::parse_nats_url("nats://tok%40123@10.0.0.1:4222?timeout=2500", None).unwrap();
    assert_eq!(c2.primary().token.as_deref(), Some("tok@123"));
    assert_eq!(c2.timeout_ms, 2500);

    let c3 = protocol::parse_nats_url(
        "nats+tls://alice:s3cr3t@[::1]:4443?insecure=1&tls_first=1,tls://backup:4222",
        Some(9000),
    )
    .unwrap();
    assert_eq!(c3.servers.len(), 2);
    assert!(c3.primary().tls);
    assert!(c3.tls_insecure);
    assert!(c3.tls_first);
    assert_eq!(c3.primary().user.as_deref(), Some("alice"));
    assert_eq!(c3.primary().pass.as_deref(), Some("s3cr3t"));
    assert_eq!(c3.primary().host, "::1");
    assert_eq!(c3.primary().port, 4443);
    assert_eq!(c3.timeout_ms, 9000);

    // NATS wire frames including binary CRLF/NUL payload & HMSG headers
    let hdr_wire = b"NATS/1.0\r\nNats-Msg-Id: id-42\r\nX-Trace: abc\r\n\r\n";
    let bin_body = b"a\r\n\0b\r\n";
    let mut wire = Vec::new();
    wire.extend_from_slice(b"INFO {\"server_id\":\"S1\",\"jetstream\":true}\r\n");
    wire.extend_from_slice(b"PING\r\nPONG\r\n+OK\r\n-ERR 'Slow Consumer'\r\n");
    wire.extend_from_slice(format!("MSG raw.bin 9 {}\r\n", bin_body.len()).as_bytes());
    wire.extend_from_slice(bin_body);
    wire.extend_from_slice(b"\r\n");
    wire.extend_from_slice(
        format!(
            "HMSG orders.new 12 $JS.ACK.ORD.W.1.77.77.1000.0 {} {}\r\n",
            hdr_wire.len(),
            hdr_wire.len() + 5
        )
        .as_bytes(),
    );
    wire.extend_from_slice(hdr_wire);
    wire.extend_from_slice(b"hello\r\n");

    types::block_on(async {
        let mut r = BufReader::new(wire.as_slice());
        assert!(matches!(
            protocol::read_server_op(&mut r).await.unwrap(),
            protocol::ServerOp::Info(info) if info.server_id == "S1" && info.jetstream
        ));
        assert!(matches!(
            protocol::read_server_op(&mut r).await.unwrap(),
            protocol::ServerOp::Ping
        ));
        assert!(matches!(
            protocol::read_server_op(&mut r).await.unwrap(),
            protocol::ServerOp::Pong
        ));
        assert!(matches!(
            protocol::read_server_op(&mut r).await.unwrap(),
            protocol::ServerOp::Ok
        ));
        assert!(matches!(
            protocol::read_server_op(&mut r).await.unwrap(),
            protocol::ServerOp::Err(ref e) if e == "Slow Consumer"
        ));
        match protocol::read_server_op(&mut r).await.unwrap() {
            protocol::ServerOp::Msg(m) => {
                assert_eq!(m.subject, "raw.bin");
                assert_eq!(m.sid, 9);
                assert_eq!(m.payload, bin_body);
            }
            other => panic!("expected MSG, got {other:?}"),
        }
        match protocol::read_server_op(&mut r).await.unwrap() {
            protocol::ServerOp::Msg(m) => {
                assert_eq!(m.subject, "orders.new");
                assert_eq!(m.headers.get("Nats-Msg-Id"), Some("id-42"));
                assert_eq!(m.headers.get("X-Trace"), Some("abc"));
                assert_eq!(m.payload, b"hello");
                assert_eq!(m.jetstream_sequence(), 77);
            }
            other => panic!("expected HMSG, got {other:?}"),
        }
    });

    // 11-token domain JetStream ACK reply subject sequence extraction
    assert_eq!(
        protocol::parse_js_ack_sequence("$JS.ACK.dom.acc.ORD.C1.2.1234.55.9999.0"),
        Some(1234)
    );

    // NATS wildcard matching
    assert!(nats_subject_match("orders.*", "orders.created"));
    assert!(!nats_subject_match("orders.*", "orders.us.created"));
    assert!(nats_subject_match("orders.>", "orders.us.created"));
    assert!(!nats_subject_match("orders.>", "orders"));
    assert!(nats_subject_match("a.*.c.>", "a.b.c.d.e"));
}

// ============================================================================
// Handshake/Auth, PUB/HPUB/SUB/UNSUB, Queue Groups, Request-Reply & Auto-Reconnect
// ============================================================================

#[test]
fn nats_core_handshake_auth_pubsub_queue_group_and_request_reply() {
    let srv = MockNatsServer::start(None, Some("nats_user"), Some("nats_pass"));
    let cli1 = client::MqClientInner::new();
    let cli2 = client::MqClientInner::new();

    // Wrong credentials fail cleanly
    assert!(!cli1.connect_sync(
        &format!("nats://nats_user:wrong@127.0.0.1:{}", srv.port),
        Some(2000)
    ));
    assert!(!cli1.is_connected());
    assert!(cli1.last_error().contains("Authorization"));

    // Correct user+pass connects and pings
    let ok_url = format!("nats://nats_user:nats_pass@127.0.0.1:{}", srv.port);
    assert!(cli1.connect_sync(&ok_url, Some(3000)));
    assert!(cli2.connect_sync(&ok_url, Some(3000)));
    assert!(cli1.is_connected());
    assert!(cli1.ping_sync());

    // Subscribe with HPUB headers + binary payload safety
    let sid_bin = cli1.subscribe_sync("bin.*", None);
    assert!(sid_bin > 0);
    let bin_data = vec![0u8, 1, 2, b'\r', b'\n', 0xFF, 0xFE, 0];
    assert!(cli2.publish_bytes_sync(
        "bin.packet",
        &bin_data,
        None,
        Some(r#"{"X-Env":"prod","X-Seq":"9"}"#)
    ));
    let received = cli1.next_sub_msg_sync(sid_bin, Some(2000));
    assert!(received.is_valid());
    assert_eq!(received.subject(), "bin.packet");
    assert_eq!(received.bytes(), bin_data.as_slice());
    let hjson: serde_json::Value = serde_json::from_str(&received.headers_json()).unwrap();
    assert_eq!(hjson["X-Env"], "prod");
    assert_eq!(hjson["X-Seq"], "9");
    assert!(cli1.unsubscribe_sync(sid_bin, None));

    // Queue group load balancing across cli1 & cli2
    let q1 = cli1.subscribe_sync("jobs.run", Some("workers"));
    let q2 = cli2.subscribe_sync("jobs.run", Some("workers"));
    assert!(q1 > 0 && q2 > 0);
    for i in 0..4 {
        assert!(cli1.publish_bytes_sync("jobs.run", format!("job-{i}").as_bytes(), None, None));
    }
    let mut got1 = Vec::new();
    let mut got2 = Vec::new();
    for _ in 0..2 {
        let m1 = cli1.next_sub_msg_sync(q1, Some(1000));
        assert!(m1.is_valid());
        got1.push(m1.text());
        let m2 = cli2.next_sub_msg_sync(q2, Some(1000));
        assert!(m2.is_valid());
        got2.push(m2.text());
    }
    assert_eq!(got1.len(), 2);
    assert_eq!(got2.len(), 2);
    // No extra duplicates left in either queue
    assert!(!cli1.next_sub_msg_sync(q1, Some(80)).is_valid());
    assert!(!cli2.next_sub_msg_sync(q2, Some(80)).is_valid());

    // Request-Reply with responder + 503 No Responders check
    assert_eq!(cli1.request_text_sync("rpc.nobody", "ping", Some(1000)), "");
    assert!(cli1.last_error().contains("503"));

    let rpc_sid = cli2.subscribe_sync("rpc.echo", None);
    let cli2_arc = Arc::new(cli2);
    let responder_cli = Arc::clone(&cli2_arc);
    let resp_thr = std::thread::spawn(move || {
        let req = responder_cli.next_sub_msg_sync(rpc_sid, Some(3000));
        assert!(req.is_valid());
        assert!(req.reply_sync(&format!("echo:{}", req.text())));
    });
    assert_eq!(
        cli1.request_text_sync("rpc.echo", "你好NATS", Some(3000)),
        "echo:你好NATS"
    );
    resp_thr.join().unwrap();

    // Auto-reconnect + automatic subscription restoration after forced drop
    let recon_sid = cli1.subscribe_sync("after.drop", None);
    let conns_before = srv.connections_accepted();
    srv.drop_all_connections();
    let deadline = Instant::now() + Duration::from_secs(3);
    while Instant::now() < deadline {
        if srv.connections_accepted() > conns_before && cli1.is_connected() {
            break;
        }
        std::thread::sleep(Duration::from_millis(25));
    }
    assert!(
        cli1.is_connected(),
        "client should auto-reconnect after TCP drop"
    );
    assert!(cli1.ping_sync());
    assert!(cli1.publish_bytes_sync("after.drop", b"recovered!", None, None));
    let rec_msg = cli1.next_sub_msg_sync(recon_sid, Some(2000));
    assert!(rec_msg.is_valid());
    assert_eq!(rec_msg.text(), "recovered!");

    cli1.close();
    cli2_arc.close();
}
