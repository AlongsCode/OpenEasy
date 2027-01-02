use crate::client;

use super::mock_nats::MockNatsServer;

// ============================================================================
// JetStream Stream, Deduplicated Persistent Publish, Pull & ACK/NAK/TERM/WPI
// ============================================================================

#[test]
fn jetstream_stream_dedup_publish_pull_and_ack_nak_term_wpi() {
    let srv = MockNatsServer::start(Some("js-secret-tok"), None, None);
    let cli = client::MqClientInner::new();

    // Token auth check
    assert!(!cli.connect_sync(
        &format!("nats://bad-tok@127.0.0.1:{}", srv.port),
        Some(2000)
    ));
    assert!(cli.connect_sync(
        &format!("nats://js-secret-tok@127.0.0.1:{}", srv.port),
        Some(3000)
    ));

    // 1. Create Stream
    assert!(cli.create_stream_sync("ORDERS", r#"["orders.*"]"#, Some(1000), Some(3600)));

    // 2. Persistent Publish + Nats-Msg-Id deduplication
    let ack1_s = cli.jet_publish_sync(
        "orders.created",
        r#"{"order_id":101,"amount":88.5}"#,
        Some("ord-101"),
    );
    let ack1: serde_json::Value = serde_json::from_str(&ack1_s).unwrap();
    assert_eq!(ack1["stream"], "ORDERS");
    assert_eq!(ack1["seq"], 1);
    assert_eq!(ack1["duplicate"], false);

    // Duplicate publish with same Nats-Msg-Id returns duplicate=true & same seq!
    let ack1_dup_s = cli.jet_publish_sync(
        "orders.created",
        r#"{"order_id":101,"amount":88.5}"#,
        Some("ord-101"),
    );
    let ack1_dup: serde_json::Value = serde_json::from_str(&ack1_dup_s).unwrap();
    assert_eq!(ack1_dup["seq"], 1);
    assert_eq!(ack1_dup["duplicate"], true);

    let ack2_s = cli.jet_publish_sync("orders.created", r#"{"order_id":102}"#, Some("ord-102"));
    let ack2: serde_json::Value = serde_json::from_str(&ack2_s).unwrap();
    assert_eq!(ack2["seq"], 2);
    assert_eq!(ack2["duplicate"], false);

    // 3. Create Durable Consumer
    assert!(cli.create_consumer_sync("ORDERS", "billing", Some("orders.created"), Some(5)));

    // 4. Pull msg 1 -> +WPI -> delayed -NAK {"delay": 60ms} -> re-pull -> +ACK
    let m1 = cli.pull_message_sync("ORDERS", "billing", Some(2000));
    assert!(m1.is_valid());
    assert_eq!(m1.subject(), "orders.created");
    assert_eq!(m1.sequence(), 1);
    assert_eq!(m1.text(), r#"{"order_id":101,"amount":88.5}"#);
    assert!(m1.in_progress_sync()); // +WPI
    assert!(!m1.is_settled());
    assert!(m1.nak_sync(Some(60))); // -NAK {"delay":60000000}
    assert!(m1.is_settled());

    // Pull next gets msg 2 while msg 1 is in delayed redelivery; +TERM msg 2 (dead-letter!)
    let m2 = cli.pull_message_sync("ORDERS", "billing", Some(2000));
    assert!(m2.is_valid());
    assert_eq!(m2.sequence(), 2);
    assert!(m2.term_sync()); // +TERM

    // Wait for delayed redelivery of msg 1 & explicitly +ACK it
    let m1_redel = cli.pull_message_sync("ORDERS", "billing", Some(2000));
    assert!(m1_redel.is_valid());
    assert_eq!(m1_redel.sequence(), 1);
    assert!(m1_redel.ack_sync()); // +ACK

    // Flush & verify empty pull returns invalid message (no redelivery of ACKed or TERMed msgs!)
    assert!(cli.ping_sync());
    let empty = cli.pull_message_sync("ORDERS", "billing", Some(120));
    assert!(!empty.is_valid());

    // Verify exact wire ACK/WPI/NAK-delay/TERM records observed on server
    let log = srv.ack_log();
    assert!(log.iter().any(|r| r.seq == 1 && r.action == "+WPI"));
    assert!(log
        .iter()
        .any(|r| r.seq == 1 && r.action == r#"-NAK {"delay":60000000}"#));
    assert!(log.iter().any(|r| r.seq == 2 && r.action == "+TERM"));
    assert!(log.iter().any(|r| r.seq == 1 && r.action == "+ACK"));

    // 5. Delete Stream
    assert!(cli.delete_stream_sync("ORDERS"));
    assert!(!cli.delete_stream_sync("ORDERS"));
    cli.close();
}
