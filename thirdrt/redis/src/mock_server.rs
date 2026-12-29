//! 轻量内存 Mock RESP2 TCP 服务器（仅用于 `#[cfg(test)]` 端到端集成测试）。
//!
//! 完整支持：`AUTH`、`SELECT`、`PING`、`SET`(+`NX`/`EX`/`PX`)、`GET`、`DEL`、`EXISTS`、`EXPIRE`、
//! `PEXPIRE`、`TTL`、`INCR`/`INCRBY`/`DECR`/`DECRBY`、`HSET`/`HGET`/`HDEL`/`HGETALL`、
//! `LPUSH`/`RPUSH`/`LPOP`/`RPOP`/`LRANGE`/`LLEN`、`SADD`/`SREM`/`SISMEMBER`/`SMEMBERS`、
//! `ZADD`/`ZSCORE`/`ZRANGE`/`ZREVRANGE`/`ZREM`、`EVAL`（锁续期/释放）、`PUBLISH`、`SUBSCRIBE`、
//! `PSUBSCRIBE`、多命令 Pipeline 以及 `DEBUG_DROP`（用于测试连接池断线自动重连）。

use std::collections::{BTreeSet, HashMap, VecDeque};
use std::sync::atomic::{AtomicUsize, Ordering};
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};

use tokio::io::{AsyncWriteExt, BufReader};
use tokio::net::{TcpListener, TcpStream};
use tokio::sync::{mpsc, watch};

use crate::resp::{glob_match, read_resp_value, RespValue};
use crate::runtime::tokio_handle;

#[derive(Clone)]
enum EntryVal {
    Str(Vec<u8>),
    Hash(HashMap<String, String>),
    List(VecDeque<String>),
    Set(BTreeSet<String>),
    ZSet(HashMap<String, f64>),
}

#[derive(Clone)]
struct Entry {
    val: EntryVal,
    expires_at: Option<Instant>,
}

impl Entry {
    fn is_expired(&self) -> bool {
        self.expires_at
            .map(|t| Instant::now() >= t)
            .unwrap_or(false)
    }
}

#[derive(Default)]
struct Db {
    map: HashMap<String, Entry>,
}

impl Db {
    fn purge_if_expired(&mut self, key: &str) {
        let expired = self.map.get(key).map(Entry::is_expired).unwrap_or(false);
        if expired {
            self.map.remove(key);
        }
    }

    fn get(&mut self, key: &str) -> Option<&Entry> {
        self.purge_if_expired(key);
        self.map.get(key)
    }

    fn get_mut(&mut self, key: &str) -> Option<&mut Entry> {
        self.purge_if_expired(key);
        self.map.get_mut(key)
    }
}

struct Subscriber {
    id: usize,
    tx: mpsc::UnboundedSender<Vec<u8>>,
    channels: BTreeSet<String>,
    patterns: BTreeSet<String>,
}

struct ServerState {
    password: Option<String>,
    username: Option<String>,
    dbs: HashMap<i32, Db>,
    subs: Vec<Subscriber>,
    next_sub_id: usize,
}

impl ServerState {
    fn new(username: Option<String>, password: Option<String>) -> Self {
        Self {
            password,
            username,
            dbs: HashMap::new(),
            subs: Vec::new(),
            next_sub_id: 1,
        }
    }

    fn db(&mut self, idx: i32) -> &mut Db {
        self.dbs.entry(idx).or_default()
    }
}

pub struct MockRedisServer {
    pub port: u16,
    pub conn_count: Arc<AtomicUsize>,
    stop_tx: watch::Sender<bool>,
}

impl MockRedisServer {
    pub fn start(username: Option<&str>, password: Option<&str>) -> Self {
        let state = Arc::new(Mutex::new(ServerState::new(
            username.map(str::to_string),
            password.map(str::to_string),
        )));
        let conn_count = Arc::new(AtomicUsize::new(0));
        let (stop_tx, mut stop_rx) = watch::channel(false);

        let port = crate::runtime::block_on(async {
            let listener = TcpListener::bind("127.0.0.1:0").await.expect("bind mock redis");
            let port = listener.local_addr().unwrap().port();
            let state_bg = Arc::clone(&state);
            let cnt_bg = Arc::clone(&conn_count);

            tokio_handle().spawn(async move {
                loop {
                    tokio::select! {
                        _ = stop_rx.changed() => {
                            if *stop_rx.borrow() {
                                break;
                            }
                        }
                        accepted = listener.accept() => {
                            let Ok((stream, _)) = accepted else {
                                break;
                            };
                            cnt_bg.fetch_add(1, Ordering::SeqCst);
                            let st = Arc::clone(&state_bg);
                            let mut conn_stop = stop_rx.clone();
                            tokio_handle().spawn(async move {
                                let _ = handle_conn(stream, st, &mut conn_stop).await;
                            });
                        }
                    }
                }
            });

            port
        });

        Self {
            port,
            conn_count,
            stop_tx,
        }
    }

    pub fn url(&self) -> String {
        format!("redis://127.0.0.1:{}", self.port)
    }

    pub fn connections_accepted(&self) -> usize {
        self.conn_count.load(Ordering::SeqCst)
    }
}

impl Drop for MockRedisServer {
    fn drop(&mut self) {
        let _ = self.stop_tx.send(true);
    }
}

fn enc_simple(s: &str) -> Vec<u8> {
    format!("+{s}\r\n").into_bytes()
}

fn enc_err(s: &str) -> Vec<u8> {
    format!("-{s}\r\n").into_bytes()
}

fn enc_int(n: i64) -> Vec<u8> {
    format!(":{n}\r\n").into_bytes()
}

fn enc_null() -> Vec<u8> {
    b"$-1\r\n".to_vec()
}

fn enc_bulk(b: &[u8]) -> Vec<u8> {
    let mut out = Vec::with_capacity(b.len() + 16);
    out.extend_from_slice(format!("${}\r\n", b.len()).as_bytes());
    out.extend_from_slice(b);
    out.extend_from_slice(b"\r\n");
    out
}

fn enc_array(parts: &[Vec<u8>]) -> Vec<u8> {
    let mut out = format!("*{}\r\n", parts.len()).into_bytes();
    for p in parts {
        out.extend_from_slice(p);
    }
    out
}

fn normalize_range(len: usize, start: i64, stop: i64) -> Option<(usize, usize)> {
    if len == 0 {
        return None;
    }
    let ilen = len as i64;
    let mut s = if start < 0 { ilen + start } else { start };
    let mut e = if stop < 0 { ilen + stop } else { stop };
    if s < 0 {
        s = 0;
    }
    if e >= ilen {
        e = ilen - 1;
    }
    if s > e || s >= ilen || e < 0 {
        return None;
    }
    Some((s as usize, e as usize))
}

async fn handle_conn(
    stream: TcpStream,
    state: Arc<Mutex<ServerState>>,
    stop_rx: &mut watch::Receiver<bool>,
) -> Result<(), ()> {
    let _ = stream.set_nodelay(true);
    let (read_half, mut write_half) = stream.into_split();
    let mut reader = BufReader::new(read_half);

    let need_auth = state.lock().unwrap().password.is_some();
    let mut authed = !need_auth;
    let mut cur_db: i32 = 0;
    let mut sub_id: Option<usize> = None;
    let mut sub_rx: Option<mpsc::UnboundedReceiver<Vec<u8>>> = None;

    loop {
        if let Some(ref mut rx) = sub_rx {
            tokio::select! {
                _ = stop_rx.changed() => {
                    if *stop_rx.borrow() {
                        break;
                    }
                }
                msg = rx.recv() => {
                    let Some(frame) = msg else { break; };
                    if write_half.write_all(&frame).await.is_err() {
                        break;
                    }
                    let _ = write_half.flush().await;
                }
                req = read_resp_value(&mut reader) => {
                    let Ok(val) = req else { break; };
                    let Some(args) = extract_args(val) else { continue; };
                    if args.is_empty() { continue; }
                    let cmd = String::from_utf8_lossy(&args[0]).to_ascii_uppercase();
                    if cmd == "SUBSCRIBE" || cmd == "PSUBSCRIBE" {
                        let sid = sub_id.unwrap();
                        let reply = register_sub_channels(&state, sid, cmd == "PSUBSCRIBE", &args[1..]);
                        if write_half.write_all(&reply).await.is_err() {
                            break;
                        }
                        let _ = write_half.flush().await;
                    } else if cmd == "PING" {
                        let _ = write_half.write_all(&enc_array(&[enc_bulk(b"pong"), enc_bulk(b"")])).await;
                        let _ = write_half.flush().await;
                    } else if cmd == "QUIT" {
                        let _ = write_half.write_all(&enc_simple("OK")).await;
                        break;
                    }
                }
            }
            continue;
        }

        let req = tokio::select! {
            _ = stop_rx.changed() => {
                if *stop_rx.borrow() {
                    break;
                }
                continue;
            }
            r = read_resp_value(&mut reader) => r,
        };
        let Ok(val) = req else { break; };
        let Some(args) = extract_args(val) else {
            let _ = write_half.write_all(&enc_err("ERR protocol error")).await;
            continue;
        };
        if args.is_empty() {
            continue;
        }
        let cmd = String::from_utf8_lossy(&args[0]).to_ascii_uppercase();

        if cmd == "DEBUG_DROP" {
            // 立即切断连接，用于测试客户端连接池断线自动重连
            break;
        }

        if cmd == "AUTH" {
            let ok = {
                let st = state.lock().unwrap();
                match (&st.username, &st.password) {
                    (None, None) => true,
                    (None, Some(pw)) => {
                        (args.len() == 2 && args[1] == pw.as_bytes())
                            || (args.len() == 3 && args[2] == pw.as_bytes())
                    }
                    (Some(u), Some(pw)) => {
                        args.len() == 3 && args[1] == u.as_bytes() && args[2] == pw.as_bytes()
                    }
                    (Some(_), None) => true,
                }
            };
            if ok {
                authed = true;
                let _ = write_half.write_all(&enc_simple("OK")).await;
            } else {
                let _ = write_half
                    .write_all(&enc_err("WRONGPASS invalid username-password pair"))
                    .await;
            }
            let _ = write_half.flush().await;
            continue;
        }

        if !authed {
            let _ = write_half
                .write_all(&enc_err("NOAUTH Authentication required."))
                .await;
            let _ = write_half.flush().await;
            continue;
        }

        if cmd == "SUBSCRIBE" || cmd == "PSUBSCRIBE" {
            let (tx, rx) = mpsc::unbounded_channel();
            let sid = {
                let mut st = state.lock().unwrap();
                let id = st.next_sub_id;
                st.next_sub_id += 1;
                st.subs.push(Subscriber {
                    id,
                    tx,
                    channels: BTreeSet::new(),
                    patterns: BTreeSet::new(),
                });
                id
            };
            sub_id = Some(sid);
            sub_rx = Some(rx);
            let reply = register_sub_channels(&state, sid, cmd == "PSUBSCRIBE", &args[1..]);
            if write_half.write_all(&reply).await.is_err() {
                break;
            }
            let _ = write_half.flush().await;
            continue;
        }

        if cmd == "SELECT" {
            let db_idx = args
                .get(1)
                .and_then(|b| std::str::from_utf8(b).ok())
                .and_then(|s| s.parse::<i32>().ok());
            if let Some(d) = db_idx {
                if d >= 0 {
                    cur_db = d;
                    let _ = write_half.write_all(&enc_simple("OK")).await;
                } else {
                    let _ = write_half.write_all(&enc_err("ERR DB index is out of range")).await;
                }
            } else {
                let _ = write_half.write_all(&enc_err("ERR invalid DB index")).await;
            }
            let _ = write_half.flush().await;
            continue;
        }

        if cmd == "QUIT" {
            let _ = write_half.write_all(&enc_simple("OK")).await;
            let _ = write_half.flush().await;
            break;
        }

        let resp = exec_command(&state, cur_db, &cmd, &args[1..]);
        if write_half.write_all(&resp).await.is_err() {
            break;
        }
        let _ = write_half.flush().await;
    }

    if let Some(sid) = sub_id {
        let mut st = state.lock().unwrap();
        st.subs.retain(|s| s.id != sid);
    }

    Ok(())
}

fn register_sub_channels(
    state: &Arc<Mutex<ServerState>>,
    sid: usize,
    is_pattern: bool,
    names: &[Vec<u8>],
) -> Vec<u8> {
    let mut st = state.lock().unwrap();
    let Some(sub) = st.subs.iter_mut().find(|s| s.id == sid) else {
        return Vec::new();
    };
    let mut out = Vec::new();
    let kind: &[u8] = if is_pattern { b"psubscribe" } else { b"subscribe" };
    for raw in names {
        let name = String::from_utf8_lossy(raw).into_owned();
        if is_pattern {
            sub.patterns.insert(name.clone());
        } else {
            sub.channels.insert(name.clone());
        }
        let total = (sub.channels.len() + sub.patterns.len()) as i64;
        out.extend_from_slice(&enc_array(&[
            enc_bulk(kind),
            enc_bulk(name.as_bytes()),
            enc_int(total),
        ]));
    }
    out
}

fn extract_args(v: RespValue) -> Option<Vec<Vec<u8>>> {
    let RespValue::Array(items) = v else {
        return None;
    };
    let mut out = Vec::with_capacity(items.len());
    for item in items {
        out.push(item.into_bytes().unwrap_or_default());
    }
    Some(out)
}

fn arg_str(args: &[Vec<u8>], i: usize) -> String {
    args.get(i)
        .map(|b| String::from_utf8_lossy(b).into_owned())
        .unwrap_or_default()
}

fn arg_i64(args: &[Vec<u8>], i: usize) -> Option<i64> {
    args.get(i)
        .and_then(|b| std::str::from_utf8(b).ok())
        .and_then(|s| s.trim().parse::<i64>().ok())
}

fn arg_f64(args: &[Vec<u8>], i: usize) -> Option<f64> {
    args.get(i)
        .and_then(|b| std::str::from_utf8(b).ok())
        .and_then(|s| s.trim().parse::<f64>().ok())
}

fn exec_command(state: &Arc<Mutex<ServerState>>, db_idx: i32, cmd: &str, args: &[Vec<u8>]) -> Vec<u8> {
    let mut st = state.lock().unwrap();
    match cmd {
        "PING" => {
            if let Some(a) = args.first() {
                enc_bulk(a)
            } else {
                enc_simple("PONG")
            }
        }
        "SET" => {
            if args.len() < 2 {
                return enc_err("ERR wrong number of arguments for 'set'");
            }
            let key = arg_str(args, 0);
            let val = args[1].clone();
            let mut nx = false;
            let mut expires_at = None;
            let mut i = 2usize;
            while i < args.len() {
                let opt = arg_str(args, i).to_ascii_uppercase();
                match opt.as_str() {
                    "NX" => {
                        nx = true;
                        i += 1;
                    }
                    "EX" => {
                        if let Some(sec) = arg_i64(args, i + 1) {
                            expires_at = Some(Instant::now() + Duration::from_secs(sec.max(0) as u64));
                        }
                        i += 2;
                    }
                    "PX" => {
                        if let Some(ms) = arg_i64(args, i + 1) {
                            expires_at = Some(Instant::now() + Duration::from_millis(ms.max(0) as u64));
                        }
                        i += 2;
                    }
                    _ => i += 1,
                }
            }
            let db = st.db(db_idx);
            if nx && db.get(&key).is_some() {
                return enc_null();
            }
            db.map.insert(
                key,
                Entry {
                    val: EntryVal::Str(val),
                    expires_at,
                },
            );
            enc_simple("OK")
        }
        "GET" => {
            let key = arg_str(args, 0);
            let db = st.db(db_idx);
            match db.get(&key) {
                Some(Entry {
                    val: EntryVal::Str(b),
                    ..
                }) => enc_bulk(b),
                None => enc_null(),
                _ => enc_err("WRONGTYPE Operation against a key holding the wrong kind of value"),
            }
        }
        "DEL" => {
            let db = st.db(db_idx);
            let mut removed = 0i64;
            for raw in args {
                let k = String::from_utf8_lossy(raw).into_owned();
                db.purge_if_expired(&k);
                if db.map.remove(&k).is_some() {
                    removed += 1;
                }
            }
            enc_int(removed)
        }
        "EXISTS" => {
            let db = st.db(db_idx);
            let mut cnt = 0i64;
            for raw in args {
                let k = String::from_utf8_lossy(raw).into_owned();
                if db.get(&k).is_some() {
                    cnt += 1;
                }
            }
            enc_int(cnt)
        }
        "EXPIRE" => {
            let key = arg_str(args, 0);
            let sec = arg_i64(args, 1).unwrap_or(0);
            let db = st.db(db_idx);
            if let Some(e) = db.get_mut(&key) {
                e.expires_at = Some(Instant::now() + Duration::from_secs(sec.max(0) as u64));
                enc_int(1)
            } else {
                enc_int(0)
            }
        }
        "PEXPIRE" => {
            let key = arg_str(args, 0);
            let ms = arg_i64(args, 1).unwrap_or(0);
            let db = st.db(db_idx);
            if let Some(e) = db.get_mut(&key) {
                e.expires_at = Some(Instant::now() + Duration::from_millis(ms.max(0) as u64));
                enc_int(1)
            } else {
                enc_int(0)
            }
        }
        "TTL" => {
            let key = arg_str(args, 0);
            let db = st.db(db_idx);
            match db.get(&key) {
                None => enc_int(-2),
                Some(e) => match e.expires_at {
                    None => enc_int(-1),
                    Some(t) => {
                        let rem = t.saturating_duration_since(Instant::now());
                        enc_int(rem.as_secs() as i64)
                    }
                },
            }
        }
        "INCR" | "INCRBY" | "DECR" | "DECRBY" => {
            let key = arg_str(args, 0);
            let delta = match cmd {
                "INCR" => 1,
                "DECR" => -1,
                "INCRBY" => arg_i64(args, 1).unwrap_or(1),
                "DECRBY" => -arg_i64(args, 1).unwrap_or(1),
                _ => 0,
            };
            let db = st.db(db_idx);
            let cur = match db.get(&key) {
                None => 0i64,
                Some(Entry {
                    val: EntryVal::Str(b),
                    ..
                }) => std::str::from_utf8(b)
                    .ok()
                    .and_then(|s| s.trim().parse::<i64>().ok())
                    .unwrap_or(0),
                _ => return enc_err("WRONGTYPE"),
            };
            let next = cur.saturating_add(delta);
            let exp = db.map.get(&key).and_then(|e| e.expires_at);
            db.map.insert(
                key,
                Entry {
                    val: EntryVal::Str(next.to_string().into_bytes()),
                    expires_at: exp,
                },
            );
            enc_int(next)
        }
        "HSET" => {
            let key = arg_str(args, 0);
            let field = arg_str(args, 1);
            let val = arg_str(args, 2);
            let db = st.db(db_idx);
            db.purge_if_expired(&key);
            let entry = db.map.entry(key).or_insert_with(|| Entry {
                val: EntryVal::Hash(HashMap::new()),
                expires_at: None,
            });
            match &mut entry.val {
                EntryVal::Hash(h) => {
                    let is_new = h.insert(field, val).is_none();
                    enc_int(if is_new { 1 } else { 0 })
                }
                _ => enc_err("WRONGTYPE"),
            }
        }
        "HGET" => {
            let key = arg_str(args, 0);
            let field = arg_str(args, 1);
            let db = st.db(db_idx);
            match db.get(&key) {
                Some(Entry {
                    val: EntryVal::Hash(h),
                    ..
                }) => match h.get(&field) {
                    Some(v) => enc_bulk(v.as_bytes()),
                    None => enc_null(),
                },
                None => enc_null(),
                _ => enc_err("WRONGTYPE"),
            }
        }
        "HDEL" => {
            let key = arg_str(args, 0);
            let db = st.db(db_idx);
            match db.get_mut(&key) {
                Some(Entry {
                    val: EntryVal::Hash(h),
                    ..
                }) => {
                    let mut n = 0i64;
                    for raw in &args[1..] {
                        let f = String::from_utf8_lossy(raw).into_owned();
                        if h.remove(&f).is_some() {
                            n += 1;
                        }
                    }
                    enc_int(n)
                }
                None => enc_int(0),
                _ => enc_err("WRONGTYPE"),
            }
        }
        "HGETALL" => {
            let key = arg_str(args, 0);
            let db = st.db(db_idx);
            match db.get(&key) {
                Some(Entry {
                    val: EntryVal::Hash(h),
                    ..
                }) => {
                    let mut parts = Vec::with_capacity(h.len() * 2);
                    for (k, v) in h {
                        parts.push(enc_bulk(k.as_bytes()));
                        parts.push(enc_bulk(v.as_bytes()));
                    }
                    enc_array(&parts)
                }
                None => enc_array(&[]),
                _ => enc_err("WRONGTYPE"),
            }
        }
        "LPUSH" | "RPUSH" => {
            let key = arg_str(args, 0);
            let db = st.db(db_idx);
            db.purge_if_expired(&key);
            let entry = db.map.entry(key).or_insert_with(|| Entry {
                val: EntryVal::List(VecDeque::new()),
                expires_at: None,
            });
            match &mut entry.val {
                EntryVal::List(list) => {
                    for raw in &args[1..] {
                        let v = String::from_utf8_lossy(raw).into_owned();
                        if cmd == "LPUSH" {
                            list.push_front(v);
                        } else {
                            list.push_back(v);
                        }
                    }
                    enc_int(list.len() as i64)
                }
                _ => enc_err("WRONGTYPE"),
            }
        }
        "LPOP" | "RPOP" => {
            let key = arg_str(args, 0);
            let db = st.db(db_idx);
            match db.get_mut(&key) {
                Some(Entry {
                    val: EntryVal::List(list),
                    ..
                }) => {
                    let popped = if cmd == "LPOP" {
                        list.pop_front()
                    } else {
                        list.pop_back()
                    };
                    match popped {
                        Some(v) => enc_bulk(v.as_bytes()),
                        None => enc_null(),
                    }
                }
                None => enc_null(),
                _ => enc_err("WRONGTYPE"),
            }
        }
        "LRANGE" => {
            let key = arg_str(args, 0);
            let start = arg_i64(args, 1).unwrap_or(0);
            let stop = arg_i64(args, 2).unwrap_or(-1);
            let db = st.db(db_idx);
            match db.get(&key) {
                Some(Entry {
                    val: EntryVal::List(list),
                    ..
                }) => {
                    if let Some((s, e)) = normalize_range(list.len(), start, stop) {
                        let parts: Vec<Vec<u8>> = (s..=e)
                            .map(|idx| enc_bulk(list[idx].as_bytes()))
                            .collect();
                        enc_array(&parts)
                    } else {
                        enc_array(&[])
                    }
                }
                None => enc_array(&[]),
                _ => enc_err("WRONGTYPE"),
            }
        }
        "LLEN" => {
            let key = arg_str(args, 0);
            let db = st.db(db_idx);
            match db.get(&key) {
                Some(Entry {
                    val: EntryVal::List(list),
                    ..
                }) => enc_int(list.len() as i64),
                None => enc_int(0),
                _ => enc_err("WRONGTYPE"),
            }
        }
        "SADD" => {
            let key = arg_str(args, 0);
            let db = st.db(db_idx);
            db.purge_if_expired(&key);
            let entry = db.map.entry(key).or_insert_with(|| Entry {
                val: EntryVal::Set(BTreeSet::new()),
                expires_at: None,
            });
            match &mut entry.val {
                EntryVal::Set(set) => {
                    let mut added = 0i64;
                    for raw in &args[1..] {
                        if set.insert(String::from_utf8_lossy(raw).into_owned()) {
                            added += 1;
                        }
                    }
                    enc_int(added)
                }
                _ => enc_err("WRONGTYPE"),
            }
        }
        "SREM" => {
            let key = arg_str(args, 0);
            let db = st.db(db_idx);
            match db.get_mut(&key) {
                Some(Entry {
                    val: EntryVal::Set(set),
                    ..
                }) => {
                    let mut rem = 0i64;
                    for raw in &args[1..] {
                        if set.remove(&String::from_utf8_lossy(raw).into_owned()) {
                            rem += 1;
                        }
                    }
                    enc_int(rem)
                }
                None => enc_int(0),
                _ => enc_err("WRONGTYPE"),
            }
        }
        "SISMEMBER" => {
            let key = arg_str(args, 0);
            let m = arg_str(args, 1);
            let db = st.db(db_idx);
            match db.get(&key) {
                Some(Entry {
                    val: EntryVal::Set(set),
                    ..
                }) => enc_int(if set.contains(&m) { 1 } else { 0 }),
                None => enc_int(0),
                _ => enc_err("WRONGTYPE"),
            }
        }
        "SMEMBERS" => {
            let key = arg_str(args, 0);
            let db = st.db(db_idx);
            match db.get(&key) {
                Some(Entry {
                    val: EntryVal::Set(set),
                    ..
                }) => {
                    let parts: Vec<Vec<u8>> = set.iter().map(|m| enc_bulk(m.as_bytes())).collect();
                    enc_array(&parts)
                }
                None => enc_array(&[]),
                _ => enc_err("WRONGTYPE"),
            }
        }
        "ZADD" => {
            let key = arg_str(args, 0);
            let score = arg_f64(args, 1).unwrap_or(0.0);
            let member = arg_str(args, 2);
            let db = st.db(db_idx);
            db.purge_if_expired(&key);
            let entry = db.map.entry(key).or_insert_with(|| Entry {
                val: EntryVal::ZSet(HashMap::new()),
                expires_at: None,
            });
            match &mut entry.val {
                EntryVal::ZSet(z) => {
                    let is_new = z.insert(member, score).is_none();
                    enc_int(if is_new { 1 } else { 0 })
                }
                _ => enc_err("WRONGTYPE"),
            }
        }
        "ZSCORE" => {
            let key = arg_str(args, 0);
            let member = arg_str(args, 1);
            let db = st.db(db_idx);
            match db.get(&key) {
                Some(Entry {
                    val: EntryVal::ZSet(z),
                    ..
                }) => match z.get(&member) {
                    Some(sc) => enc_bulk(sc.to_string().as_bytes()),
                    None => enc_null(),
                },
                None => enc_null(),
                _ => enc_err("WRONGTYPE"),
            }
        }
        "ZRANGE" | "ZREVRANGE" => {
            let key = arg_str(args, 0);
            let start = arg_i64(args, 1).unwrap_or(0);
            let stop = arg_i64(args, 2).unwrap_or(-1);
            let db = st.db(db_idx);
            match db.get(&key) {
                Some(Entry {
                    val: EntryVal::ZSet(z),
                    ..
                }) => {
                    let mut items: Vec<(&String, f64)> = z.iter().map(|(m, &s)| (m, s)).collect();
                    items.sort_by(|a, b| {
                        a.1.partial_cmp(&b.1)
                            .unwrap_or(std::cmp::Ordering::Equal)
                            .then_with(|| a.0.cmp(b.0))
                    });
                    if cmd == "ZREVRANGE" {
                        items.reverse();
                    }
                    if let Some((s, e)) = normalize_range(items.len(), start, stop) {
                        let parts: Vec<Vec<u8>> = (s..=e)
                            .map(|idx| enc_bulk(items[idx].0.as_bytes()))
                            .collect();
                        enc_array(&parts)
                    } else {
                        enc_array(&[])
                    }
                }
                None => enc_array(&[]),
                _ => enc_err("WRONGTYPE"),
            }
        }
        "ZREM" => {
            let key = arg_str(args, 0);
            let db = st.db(db_idx);
            match db.get_mut(&key) {
                Some(Entry {
                    val: EntryVal::ZSet(z),
                    ..
                }) => {
                    let mut n = 0i64;
                    for raw in &args[1..] {
                        if z.remove(&String::from_utf8_lossy(raw).into_owned()).is_some() {
                            n += 1;
                        }
                    }
                    enc_int(n)
                }
                None => enc_int(0),
                _ => enc_err("WRONGTYPE"),
            }
        }
        "EVAL" => {
            // Mock support for distributed lock renew (PEXPIRE) and release (DEL) scripts
            let script = arg_str(args, 0);
            let numkeys = arg_i64(args, 1).unwrap_or(0).max(0) as usize;
            if numkeys >= 1 && args.len() >= 2 + numkeys + 1 {
                let key = arg_str(args, 2);
                let token = args[2 + numkeys].clone();
                let db = st.db(db_idx);
                let matches = matches!(
                    db.get(&key),
                    Some(Entry {
                        val: EntryVal::Str(v),
                        ..
                    }) if *v == token
                );
                if !matches {
                    return enc_int(0);
                }
                if script.contains("PEXPIRE") {
                    let ms = arg_i64(args, 2 + numkeys + 1).unwrap_or(1000);
                    if let Some(e) = db.get_mut(&key) {
                        e.expires_at = Some(Instant::now() + Duration::from_millis(ms.max(1) as u64));
                        return enc_int(1);
                    }
                    return enc_int(0);
                } else if script.contains("DEL") {
                    let removed = if db.map.remove(&key).is_some() { 1 } else { 0 };
                    return enc_int(removed);
                }
            }
            enc_err("ERR unsupported EVAL script in mock server")
        }
        "PUBLISH" => {
            let channel = arg_str(args, 0);
            let payload = args.get(1).cloned().unwrap_or_default();
            let mut delivered = 0i64;
            for sub in &st.subs {
                if sub.channels.contains(&channel) {
                    let frame = enc_array(&[
                        enc_bulk(b"message"),
                        enc_bulk(channel.as_bytes()),
                        enc_bulk(&payload),
                    ]);
                    if sub.tx.send(frame).is_ok() {
                        delivered += 1;
                    }
                }
                for pat in &sub.patterns {
                    if glob_match(pat, &channel) {
                        let frame = enc_array(&[
                            enc_bulk(b"pmessage"),
                            enc_bulk(pat.as_bytes()),
                            enc_bulk(channel.as_bytes()),
                            enc_bulk(&payload),
                        ]);
                        if sub.tx.send(frame).is_ok() {
                            delivered += 1;
                        }
                    }
                }
            }
            enc_int(delivered)
        }
        _ => enc_err(&format!("ERR unknown command '{cmd}'")),
    }
}
