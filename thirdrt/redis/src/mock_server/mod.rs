//! 轻量内存 Mock RESP2 TCP 服务器（仅用于 `#[cfg(test)]` 集成测试）。
//!
//! 完整支持：`AUTH`、`SELECT`、`PING`、`SET`(+`NX`/`EX`/`PX`)、`GET`、`DEL`、`EXISTS`、`EXPIRE`、
//! `PEXPIRE`、`TTL`、`INCR`/`INCRBY`/`DECR`/`DECRBY`、`HSET`/`HGET`/`HDEL`/`HGETALL`、
//! `LPUSH`/`RPUSH`/`LPOP`/`RPOP`/`LRANGE`/`LLEN`、`SADD`/`SREM`/`SISMEMBER`/`SMEMBERS`、
//! `ZADD`/`ZSCORE`/`ZRANGE`/`ZREVRANGE`/`ZREM`、`EVAL`（锁续期/释放）、`PUBLISH`、`SUBSCRIBE`、
//! `PSUBSCRIBE`、多命令 Pipeline 以及 `DEBUG_DROP`（用于测试连接池断线自动重连）。

mod commands;

use std::collections::{BTreeSet, HashMap, VecDeque};
use std::sync::atomic::{AtomicUsize, Ordering};
use std::sync::{Arc, Mutex};
use std::time::Instant;

use tokio::io::{AsyncWriteExt, BufReader};
use tokio::net::{TcpListener, TcpStream};
use tokio::sync::{mpsc, watch};

use crate::resp::{read_resp_value, RespValue};
use crate::runtime::tokio_handle;

use commands::exec_command;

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
