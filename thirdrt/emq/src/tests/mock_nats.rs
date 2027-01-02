use std::collections::{HashMap, HashSet, VecDeque};
use std::sync::atomic::{AtomicU64, AtomicUsize, Ordering};
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};

use tokio::io::{AsyncBufReadExt, AsyncReadExt, AsyncWriteExt, BufReader};
use tokio::net::TcpListener;
use tokio::sync::{mpsc, watch};

use crate::protocol::{nats_subject_match, NatsHeaders};
use crate::types;

// ============================================================================
// Local Mock NATS Core + JetStream TCP Server
// ============================================================================

#[derive(Clone)]
struct MockSub {
    conn_id: u64,
    sid: u64,
    subject: String,
    queue_group: Option<String>,
    remaining: Option<u64>,
    tx: mpsc::UnboundedSender<Vec<u8>>,
}

#[derive(Clone)]
struct JsStoredMsg {
    seq: u64,
    subject: String,
    headers: NatsHeaders,
    payload: Vec<u8>,
}

struct JsStream {
    name: String,
    subjects: Vec<String>,
    max_msgs: i64,
    _max_age_ns: i64,
    next_seq: u64,
    messages: Vec<JsStoredMsg>,
    dedup_ids: HashMap<String, u64>,
    consumers: HashMap<String, JsConsumer>,
}

struct JsConsumer {
    _durable_name: String,
    filter_subject: Option<String>,
    max_deliver: i32,
    next_cursor_seq: u64,
    deliver_counts: HashMap<u64, u32>,
    in_flight: HashSet<u64>,
    redeliver_queue: VecDeque<(u64, Instant)>,
    acked: HashSet<u64>,
    terminated: HashSet<u64>,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub(super) struct AckRecord {
    #[allow(dead_code)]
    pub(super) stream: String,
    pub(super) consumer: String,
    pub(super) seq: u64,
    pub(super) action: String,
}

struct MockNatsState {
    auth_token: Option<String>,
    auth_user: Option<String>,
    auth_pass: Option<String>,
    subs: Vec<MockSub>,
    queue_rr: HashMap<String, usize>,
    streams: HashMap<String, JsStream>,
    ack_log: Vec<AckRecord>,
    conn_drops: HashMap<u64, watch::Sender<bool>>,
}

pub(super) struct MockNatsServer {
    pub(super) port: u16,
    state: Arc<Mutex<MockNatsState>>,
    accepted: Arc<AtomicUsize>,
    shutdown_tx: watch::Sender<bool>,
}

impl MockNatsServer {
    pub(super) fn start(
        auth_token: Option<&str>,
        auth_user: Option<&str>,
        auth_pass: Option<&str>,
    ) -> Self {
        let state = Arc::new(Mutex::new(MockNatsState {
            auth_token: auth_token.map(ToString::to_string),
            auth_user: auth_user.map(ToString::to_string),
            auth_pass: auth_pass.map(ToString::to_string),
            subs: Vec::new(),
            queue_rr: HashMap::new(),
            streams: HashMap::new(),
            ack_log: Vec::new(),
            conn_drops: HashMap::new(),
        }));
        let accepted = Arc::new(AtomicUsize::new(0));
        let (shutdown_tx, mut shutdown_rx) = watch::channel(false);

        let port = types::block_on(async {
            let listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
            let port = listener.local_addr().unwrap().port();
            let st_bg = Arc::clone(&state);
            let acc_bg = Arc::clone(&accepted);
            let next_cid = Arc::new(AtomicU64::new(1));

            types::tokio_handle().spawn(async move {
                loop {
                    tokio::select! {
                        _ = shutdown_rx.changed() => {
                            if *shutdown_rx.borrow() {
                                break;
                            }
                        }
                        res = listener.accept() => {
                            let Ok((sock, _)) = res else { break; };
                            acc_bg.fetch_add(1, Ordering::SeqCst);
                            let cid = next_cid.fetch_add(1, Ordering::Relaxed);
                            let st_c = Arc::clone(&st_bg);
                            let mut sd_c = shutdown_rx.clone();
                            types::tokio_handle().spawn(async move {
                                let _ = handle_mock_nats_conn(sock, cid, port, st_c, &mut sd_c).await;
                            });
                        }
                    }
                }
            });
            port
        });

        Self {
            port,
            state,
            accepted,
            shutdown_tx,
        }
    }

    pub(super) fn url(&self) -> String {
        format!("nats://127.0.0.1:{}", self.port)
    }

    pub(super) fn connections_accepted(&self) -> usize {
        self.accepted.load(Ordering::SeqCst)
    }

    pub(super) fn drop_all_connections(&self) {
        let st = self.state.lock().unwrap();
        for tx in st.conn_drops.values() {
            let _ = tx.send(true);
        }
    }

    pub(super) fn ack_log(&self) -> Vec<AckRecord> {
        self.state.lock().unwrap().ack_log.clone()
    }
}

impl Drop for MockNatsServer {
    fn drop(&mut self) {
        let _ = self.shutdown_tx.send(true);
        self.drop_all_connections();
    }
}

fn format_msg_frame(
    subject: &str,
    sid: u64,
    reply_to: Option<&str>,
    headers: &NatsHeaders,
    payload: &[u8],
) -> Vec<u8> {
    let mut out = Vec::with_capacity(64 + subject.len() + payload.len());
    if !headers.is_empty() {
        let hwire = headers.encode_wire();
        let total = hwire.len() + payload.len();
        if let Some(r) = reply_to {
            out.extend_from_slice(
                format!("HMSG {subject} {sid} {r} {} {total}\r\n", hwire.len()).as_bytes(),
            );
        } else {
            out.extend_from_slice(
                format!("HMSG {subject} {sid} {} {total}\r\n", hwire.len()).as_bytes(),
            );
        }
        out.extend_from_slice(&hwire);
        out.extend_from_slice(payload);
        out.extend_from_slice(b"\r\n");
    } else {
        if let Some(r) = reply_to {
            out.extend_from_slice(
                format!("MSG {subject} {sid} {r} {}\r\n", payload.len()).as_bytes(),
            );
        } else {
            out.extend_from_slice(format!("MSG {subject} {sid} {}\r\n", payload.len()).as_bytes());
        }
        out.extend_from_slice(payload);
        out.extend_from_slice(b"\r\n");
    }
    out
}

fn send_status_hmsg(
    tx: &mpsc::UnboundedSender<Vec<u8>>,
    subject: &str,
    sid: u64,
    status: u16,
    desc: &str,
) {
    let mut h = NatsHeaders::new();
    h.status = Some(status);
    h.description = Some(desc.to_string());
    let frame = format_msg_frame(subject, sid, None, &h, &[]);
    let _ = tx.send(frame);
}

fn deliver_to_matching_subs(
    st: &mut MockNatsState,
    match_subject: &str,
    wire_subject: &str,
    reply_to: Option<&str>,
    headers: &NatsHeaders,
    payload: &[u8],
) -> usize {
    // Group matching subs into non-queue and per-queue-group buckets
    let mut direct_indices = Vec::new();
    let mut queue_groups: HashMap<String, Vec<usize>> = HashMap::new();
    for (i, sub) in st.subs.iter().enumerate() {
        if nats_subject_match(&sub.subject, match_subject) {
            match &sub.queue_group {
                Some(g) => queue_groups.entry(g.clone()).or_default().push(i),
                None => direct_indices.push(i),
            }
        }
    }

    let mut chosen = direct_indices;
    for (grp, idxs) in queue_groups {
        if !idxs.is_empty() {
            let rr = st.queue_rr.entry(grp).or_insert(0);
            let pick = idxs[*rr % idxs.len()];
            *rr = rr.wrapping_add(1);
            chosen.push(pick);
        }
    }

    let mut delivered = 0usize;
    let mut to_remove = Vec::new();
    for idx in chosen {
        let sub = &mut st.subs[idx];
        let frame = format_msg_frame(wire_subject, sub.sid, reply_to, headers, payload);
        if sub.tx.send(frame).is_ok() {
            delivered += 1;
            if let Some(ref mut rem) = sub.remaining {
                *rem = rem.saturating_sub(1);
                if *rem == 0 {
                    to_remove.push((sub.conn_id, sub.sid));
                }
            }
        }
    }
    if !to_remove.is_empty() {
        st.subs
            .retain(|s| !to_remove.contains(&(s.conn_id, s.sid)));
    }
    delivered
}

fn try_pop_consumer_msg(
    stream: &mut JsStream,
    consumer_name: &str,
) -> Option<(JsStoredMsg, u32, usize)> {
    let now = Instant::now();
    let cons = stream.consumers.get_mut(consumer_name)?;

    // First check redelivery queue for entries whose delay has elapsed
    let mut ready_idx = None;
    for (i, (_seq, due)) in cons.redeliver_queue.iter().enumerate() {
        if *due <= now {
            ready_idx = Some(i);
            break;
        }
    }
    if let Some(idx) = ready_idx {
        let (seq, _) = cons.redeliver_queue.remove(idx).unwrap();
        if !cons.acked.contains(&seq) && !cons.terminated.contains(&seq) {
            let cnt = cons.deliver_counts.entry(seq).or_insert(0);
            if cons.max_deliver <= 0 || (*cnt as i32) < cons.max_deliver {
                *cnt += 1;
                let delivered = *cnt;
                cons.in_flight.insert(seq);
                if let Some(msg) = stream.messages.iter().find(|m| m.seq == seq).cloned() {
                    let pending = stream
                        .messages
                        .iter()
                        .filter(|m| m.seq >= cons.next_cursor_seq)
                        .count();
                    return Some((msg, delivered, pending));
                }
            }
        }
    }

    // Otherwise pull next unseen message matching filter_subject
    while let Some(pos) = stream
        .messages
        .iter()
        .position(|m| m.seq >= cons.next_cursor_seq)
    {
        let msg = stream.messages[pos].clone();
        cons.next_cursor_seq = msg.seq + 1;
        if let Some(ref flt) = cons.filter_subject {
            if !nats_subject_match(flt, &msg.subject) {
                continue;
            }
        }
        let cnt = cons.deliver_counts.entry(msg.seq).or_insert(0);
        *cnt += 1;
        let delivered = *cnt;
        cons.in_flight.insert(msg.seq);
        let pending = stream
            .messages
            .iter()
            .filter(|m| m.seq >= cons.next_cursor_seq)
            .count();
        return Some((msg, delivered, pending));
    }

    None
}

async fn handle_mock_nats_conn(
    sock: tokio::net::TcpStream,
    conn_id: u64,
    port: u16,
    state: Arc<Mutex<MockNatsState>>,
    shutdown_rx: &mut watch::Receiver<bool>,
) -> std::io::Result<()> {
    let (rd_half, mut wr_half) = sock.into_split();
    let (out_tx, mut out_rx) = mpsc::unbounded_channel::<Vec<u8>>();
    let (drop_tx, mut drop_rx) = watch::channel(false);

    state.lock().unwrap().conn_drops.insert(conn_id, drop_tx);

    // Send initial INFO frame
    let info = format!(
        "INFO {{\"server_id\":\"MOCK_NATS\",\"server_name\":\"mock\",\"version\":\"2.10.0\",\"proto\":1,\"host\":\"127.0.0.1\",\"port\":{port},\"headers\":true,\"max_payload\":1048576,\"jetstream\":true}}\r\n"
    );
    wr_half.write_all(info.as_bytes()).await?;
    wr_half.flush().await?;

    let writer = tokio::spawn(async move {
        while let Some(chunk) = out_rx.recv().await {
            if wr_half.write_all(&chunk).await.is_err() || wr_half.flush().await.is_err() {
                break;
            }
        }
    });

    let mut reader = BufReader::new(rd_half);
    let mut line = String::new();
    loop {
        line.clear();
        let n = tokio::select! {
            _ = shutdown_rx.changed() => {
                if *shutdown_rx.borrow() { break; }
                continue;
            }
            _ = drop_rx.changed() => {
                if *drop_rx.borrow() { break; }
                continue;
            }
            r = reader.read_line(&mut line) => r?,
        };
        if n == 0 {
            break;
        }
        let trimmed = line.trim();
        if trimmed.is_empty() {
            continue;
        }
        let (op, rest) = match trimmed.split_once(|c: char| c.is_ascii_whitespace()) {
            Some((o, r)) => (o, r.trim()),
            None => (trimmed, ""),
        };

        if op.eq_ignore_ascii_case("CONNECT") {
            let parsed: serde_json::Value =
                serde_json::from_str(rest).unwrap_or(serde_json::Value::Null);
            let auth_ok = {
                let st = state.lock().unwrap();
                let tok_ok = match &st.auth_token {
                    Some(exp) => {
                        parsed.get("auth_token").and_then(|v| v.as_str()) == Some(exp.as_str())
                    }
                    None => true,
                };
                let user_ok = match (&st.auth_user, &st.auth_pass) {
                    (Some(eu), Some(ep)) => {
                        parsed.get("user").and_then(|v| v.as_str()) == Some(eu.as_str())
                            && parsed.get("pass").and_then(|v| v.as_str()) == Some(ep.as_str())
                    }
                    _ => true,
                };
                tok_ok && user_ok
            };
            if !auth_ok {
                let _ = out_tx.send(b"-ERR 'Authorization Violation'\r\n".to_vec());
                tokio::time::sleep(Duration::from_millis(20)).await;
                break;
            }
        } else if op.eq_ignore_ascii_case("PING") {
            let _ = out_tx.send(b"PONG\r\n".to_vec());
        } else if op.eq_ignore_ascii_case("PONG") {
            // ignore
        } else if op.eq_ignore_ascii_case("SUB") {
            let parts: Vec<&str> = rest.split_whitespace().collect();
            let (subj, grp, sid_s) = match parts.len() {
                2 => (parts[0], None, parts[1]),
                3 => (parts[0], Some(parts[1].to_string()), parts[2]),
                _ => continue,
            };
            if let Ok(sid) = sid_s.parse::<u64>() {
                state.lock().unwrap().subs.push(MockSub {
                    conn_id,
                    sid,
                    subject: subj.to_string(),
                    queue_group: grp,
                    remaining: None,
                    tx: out_tx.clone(),
                });
            }
        } else if op.eq_ignore_ascii_case("UNSUB") {
            let parts: Vec<&str> = rest.split_whitespace().collect();
            if let Some(sid) = parts.first().and_then(|s| s.parse::<u64>().ok()) {
                let max = parts.get(1).and_then(|s| s.parse::<u64>().ok());
                let mut st = state.lock().unwrap();
                match max {
                    Some(m) if m > 0 => {
                        for sub in &mut st.subs {
                            if sub.conn_id == conn_id && sub.sid == sid {
                                sub.remaining = Some(m);
                            }
                        }
                    }
                    _ => {
                        st.subs
                            .retain(|s| !(s.conn_id == conn_id && s.sid == sid));
                    }
                }
            }
        } else if op.eq_ignore_ascii_case("PUB") || op.eq_ignore_ascii_case("HPUB") {
            let is_hpub = op.eq_ignore_ascii_case("HPUB");
            let parts: Vec<&str> = rest.split_whitespace().collect();
            let (subject, reply_to, hdr_len, total_len) = if is_hpub {
                match parts.len() {
                    3 => (
                        parts[0].to_string(),
                        None,
                        parts[1].parse::<usize>().unwrap_or(0),
                        parts[2].parse::<usize>().unwrap_or(0),
                    ),
                    4 => (
                        parts[0].to_string(),
                        Some(parts[1].to_string()),
                        parts[2].parse::<usize>().unwrap_or(0),
                        parts[3].parse::<usize>().unwrap_or(0),
                    ),
                    _ => continue,
                }
            } else {
                match parts.len() {
                    2 => (
                        parts[0].to_string(),
                        None,
                        0,
                        parts[1].parse::<usize>().unwrap_or(0),
                    ),
                    3 => (
                        parts[0].to_string(),
                        Some(parts[1].to_string()),
                        0,
                        parts[2].parse::<usize>().unwrap_or(0),
                    ),
                    _ => continue,
                }
            };

            let mut raw = vec![0u8; total_len];
            if total_len > 0 {
                reader.read_exact(&mut raw).await?;
            }
            let mut crlf = [0u8; 2];
            reader.read_exact(&mut crlf).await?;

            let (headers, payload) = if is_hpub && hdr_len <= total_len {
                let h = NatsHeaders::parse_wire(&raw[..hdr_len]).unwrap_or_default();
                (h, raw[hdr_len..].to_vec())
            } else {
                (NatsHeaders::new(), raw)
            };

            handle_mock_publish(&state, &subject, reply_to.as_deref(), &headers, &payload);
        }
    }

    {
        let mut st = state.lock().unwrap();
        st.subs.retain(|s| s.conn_id != conn_id);
        st.conn_drops.remove(&conn_id);
    }
    writer.abort();
    Ok(())
}

fn handle_mock_publish(
    state: &Arc<Mutex<MockNatsState>>,
    subject: &str,
    reply_to: Option<&str>,
    headers: &NatsHeaders,
    payload: &[u8],
) {
    // 1. JetStream STREAM.CREATE.<stream>
    if let Some(stream_name) = subject.strip_prefix("$JS.API.STREAM.CREATE.") {
        let mut st = state.lock().unwrap();
        let req: serde_json::Value =
            serde_json::from_slice(payload).unwrap_or(serde_json::Value::Null);
        let subjects: Vec<String> = req
            .get("subjects")
            .and_then(|v| v.as_array())
            .map(|arr| {
                arr.iter()
                    .filter_map(|x| x.as_str().map(ToString::to_string))
                    .collect()
            })
            .unwrap_or_default();
        let max_msgs = req.get("max_msgs").and_then(|v| v.as_i64()).unwrap_or(-1);
        let max_age_ns = req.get("max_age").and_then(|v| v.as_i64()).unwrap_or(0);
        st.streams.insert(
            stream_name.to_string(),
            JsStream {
                name: stream_name.to_string(),
                subjects: subjects.clone(),
                max_msgs,
                _max_age_ns: max_age_ns,
                next_seq: 1,
                messages: Vec::new(),
                dedup_ids: HashMap::new(),
                consumers: HashMap::new(),
            },
        );
        if let Some(r) = reply_to {
            let resp = serde_json::json!({
                "type": "io.nats.jetstream.api.v1.stream_create_response",
                "config": {
                    "name": stream_name,
                    "subjects": subjects,
                    "max_msgs": max_msgs,
                    "max_age": max_age_ns
                },
                "state": { "messages": 0 }
            })
            .to_string();
            deliver_to_matching_subs(&mut st, r, r, None, &NatsHeaders::new(), resp.as_bytes());
        }
        return;
    }

    // 2. JetStream STREAM.DELETE.<stream>
    if let Some(stream_name) = subject.strip_prefix("$JS.API.STREAM.DELETE.") {
        let mut st = state.lock().unwrap();
        let existed = st.streams.remove(stream_name).is_some();
        if let Some(r) = reply_to {
            let resp = if existed {
                serde_json::json!({ "success": true }).to_string()
            } else {
                serde_json::json!({
                    "error": { "code": 404, "err_code": 10059, "description": "stream not found" }
                })
                .to_string()
            };
            deliver_to_matching_subs(&mut st, r, r, None, &NatsHeaders::new(), resp.as_bytes());
        }
        return;
    }

    // 3. JetStream CONSUMER.CREATE.<stream>.<durable>
    if let Some(rest) = subject.strip_prefix("$JS.API.CONSUMER.CREATE.") {
        let mut st = state.lock().unwrap();
        let mut parts = rest.splitn(2, '.');
        let stream_name = parts.next().unwrap_or("");
        let durable_name = parts.next().unwrap_or("");
        let req: serde_json::Value =
            serde_json::from_slice(payload).unwrap_or(serde_json::Value::Null);
        let cfg = req.get("config").unwrap_or(&serde_json::Value::Null);
        let filter_subject = cfg
            .get("filter_subject")
            .and_then(|v| v.as_str())
            .map(ToString::to_string);
        let max_deliver = cfg.get("max_deliver").and_then(|v| v.as_i64()).unwrap_or(-1) as i32;

        let resp = if let Some(stream) = st.streams.get_mut(stream_name) {
            stream
                .consumers
                .entry(durable_name.to_string())
                .or_insert_with(|| JsConsumer {
                    _durable_name: durable_name.to_string(),
                    filter_subject: filter_subject.clone(),
                    max_deliver,
                    next_cursor_seq: 1,
                    deliver_counts: HashMap::new(),
                    in_flight: HashSet::new(),
                    redeliver_queue: VecDeque::new(),
                    acked: HashSet::new(),
                    terminated: HashSet::new(),
                });
            serde_json::json!({
                "stream_name": stream_name,
                "name": durable_name,
                "config": {
                    "durable_name": durable_name,
                    "ack_policy": "explicit",
                    "deliver_policy": "all",
                    "max_deliver": max_deliver
                }
            })
            .to_string()
        } else {
            serde_json::json!({
                "error": { "code": 404, "err_code": 10059, "description": "stream not found" }
            })
            .to_string()
        };
        if let Some(r) = reply_to {
            deliver_to_matching_subs(&mut st, r, r, None, &NatsHeaders::new(), resp.as_bytes());
        }
        return;
    }

    // 4. JetStream CONSUMER.MSG.NEXT.<stream>.<durable> (long-poll pull)
    if let Some(rest) = subject.strip_prefix("$JS.API.CONSUMER.MSG.NEXT.") {
        let mut parts = rest.splitn(2, '.');
        let stream_name = parts.next().unwrap_or("").to_string();
        let durable_name = parts.next().unwrap_or("").to_string();
        let Some(reply_subj) = reply_to.map(ToString::to_string) else {
            return;
        };
        let req: serde_json::Value =
            serde_json::from_slice(payload).unwrap_or(serde_json::Value::Null);
        let expires_ns = req
            .get("expires")
            .and_then(|v| v.as_u64())
            .unwrap_or(500_000_000);
        let deadline = Instant::now() + Duration::from_nanos(expires_ns);

        let st_clone = Arc::clone(state);
        types::tokio_handle().spawn(async move {
            loop {
                let result = {
                    let mut st = st_clone.lock().unwrap();
                    if let Some(stream) = st.streams.get_mut(&stream_name) {
                        if !stream.consumers.contains_key(&durable_name) {
                            Err((404u16, "Consumer Not Found"))
                        } else if let Some((msg, delivered, pending)) =
                            try_pop_consumer_msg(stream, &durable_name)
                        {
                            let ack_subj = format!(
                                "$JS.ACK.{stream_name}.{durable_name}.{delivered}.{}.{}.1700000000.{pending}",
                                msg.seq, msg.seq
                            );
                            // 严格还原真实 nats-server JetStream Pull 线格式：
                            // 路由匹配 pull_inbox 的订阅 sid，但线上 MSG/HMSG 主题保留原始流主题 msg.subject！
                            deliver_to_matching_subs(
                                &mut st,
                                &reply_subj,
                                &msg.subject,
                                Some(&ack_subj),
                                &msg.headers,
                                &msg.payload,
                            );
                            Ok(true)
                        } else {
                            Ok(false)
                        }
                    } else {
                        Err((404u16, "Stream Not Found"))
                    }
                };

                match result {
                    Ok(true) => return,
                    Err((code, desc)) => {
                        let st = st_clone.lock().unwrap();
                        for sub in &st.subs {
                            if nats_subject_match(&sub.subject, &reply_subj) {
                                send_status_hmsg(&sub.tx, &reply_subj, sub.sid, code, desc);
                            }
                        }
                        return;
                    }
                    Ok(false) => {
                        if Instant::now() >= deadline {
                            let st = st_clone.lock().unwrap();
                            for sub in &st.subs {
                                if nats_subject_match(&sub.subject, &reply_subj) {
                                    send_status_hmsg(
                                        &sub.tx,
                                        &reply_subj,
                                        sub.sid,
                                        408,
                                        "Request Timeout",
                                    );
                                }
                            }
                            return;
                        }
                        tokio::time::sleep(Duration::from_millis(10)).await;
                    }
                }
            }
        });
        return;
    }

    // 5. JetStream Explicit ACK / NAK / TERM / WPI on `$JS.ACK.<stream>.<consumer>.<del>.<seq>...`
    if subject.starts_with("$JS.ACK.") {
        let tokens: Vec<&str> = subject.split('.').collect();
        if tokens.len() >= 9 {
            let stream_name = tokens[2].to_string();
            let consumer_name = tokens[3].to_string();
            let seq = tokens[5].parse::<u64>().unwrap_or(0);
            let act_text = String::from_utf8_lossy(payload).trim().to_string();
            let mut st = state.lock().unwrap();
            st.ack_log.push(AckRecord {
                stream: stream_name.clone(),
                consumer: consumer_name.clone(),
                seq,
                action: act_text.clone(),
            });
            if let Some(stream) = st.streams.get_mut(&stream_name) {
                if let Some(cons) = stream.consumers.get_mut(&consumer_name) {
                    if act_text.starts_with("+ACK") {
                        cons.in_flight.remove(&seq);
                        cons.acked.insert(seq);
                    } else if act_text.starts_with("+TERM") {
                        cons.in_flight.remove(&seq);
                        cons.terminated.insert(seq);
                    } else if act_text.starts_with("-NAK") {
                        cons.in_flight.remove(&seq);
                        let delay_ns = act_text
                            .strip_prefix("-NAK")
                            .map(str::trim)
                            .filter(|s| s.starts_with('{'))
                            .and_then(|j| serde_json::from_str::<serde_json::Value>(j).ok())
                            .and_then(|v| v.get("delay").and_then(|d| d.as_u64()))
                            .unwrap_or(0);
                        cons.redeliver_queue
                            .push_back((seq, Instant::now() + Duration::from_nanos(delay_ns)));
                    } else if act_text.starts_with("+WPI") {
                        // keep in_flight
                    }
                }
            }
        }
        return;
    }

    // 6. Check if subject matches any JetStream Stream (for persistent publish!)
    let mut st = state.lock().unwrap();
    let matching_stream_name = st
        .streams
        .values()
        .find(|s| s.subjects.iter().any(|p| nats_subject_match(p, subject)))
        .map(|s| s.name.clone());

    if let Some(sname) = matching_stream_name {
        let mut pub_ack: Option<String> = None;
        if let Some(stream) = st.streams.get_mut(&sname) {
            let msg_id = headers.get("Nats-Msg-Id").map(ToString::to_string);
            if let Some(ref mid) = msg_id {
                if let Some(&existing_seq) = stream.dedup_ids.get(mid) {
                    pub_ack = Some(
                        serde_json::json!({
                            "stream": stream.name,
                            "seq": existing_seq,
                            "duplicate": true
                        })
                        .to_string(),
                    );
                }
            }
            if pub_ack.is_none() {
                let seq = stream.next_seq;
                stream.next_seq += 1;
                if let Some(mid) = msg_id {
                    stream.dedup_ids.insert(mid, seq);
                }
                stream.messages.push(JsStoredMsg {
                    seq,
                    subject: subject.to_string(),
                    headers: headers.clone(),
                    payload: payload.to_vec(),
                });
                if stream.max_msgs > 0 && (stream.messages.len() as i64) > stream.max_msgs {
                    stream.messages.remove(0);
                }
                pub_ack = Some(
                    serde_json::json!({
                        "stream": stream.name,
                        "seq": seq,
                        "duplicate": false
                    })
                    .to_string(),
                );
            }
        }
        if let (Some(r), Some(ack)) = (reply_to, pub_ack) {
            deliver_to_matching_subs(&mut st, r, r, None, &NatsHeaders::new(), ack.as_bytes());
            return;
        }
    }

    // 7. Standard Core NATS delivery (with 503 No Responders for unmatched requests!)
    let delivered =
        deliver_to_matching_subs(&mut st, subject, subject, reply_to, headers, payload);
    if delivered == 0 {
        if let Some(r) = reply_to {
            for sub in &st.subs {
                if nats_subject_match(&sub.subject, r) {
                    send_status_hmsg(&sub.tx, r, sub.sid, 503, "No Responders");
                }
            }
        }
    }
}
