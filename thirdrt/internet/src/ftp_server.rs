//! 嵌入式异步 FTP 服务器（FTP服务器），带根目录路径沙箱校验。

use std::collections::HashMap;
use std::net::{IpAddr, Ipv4Addr, SocketAddr};
use std::path::{Component, Path, PathBuf};
use std::sync::atomic::{AtomicBool, AtomicI32, AtomicU16, Ordering};
use std::sync::{Arc, Mutex, RwLock};
use std::time::{Duration, SystemTime, UNIX_EPOCH};

use chrono::{DateTime, Utc};
use tokio::io::{AsyncBufReadExt, AsyncReadExt, AsyncWriteExt, BufReader};
use tokio::net::{TcpListener, TcpStream};
use tokio::sync::Notify;
use tokio::task::JoinHandle;
use tokio::time::timeout;

use crate::runtime::tokio_rt;

#[derive(Clone)]
struct FtpUser {
    password: String,
    root: Option<PathBuf>,
    writable: bool,
}

#[derive(Clone)]
struct ServerConfig {
    root: PathBuf,
    users: HashMap<String, FtpUser>,
    allow_anonymous: bool,
    anonymous_writable: bool,
    passive_ip: Option<Ipv4Addr>,
}

impl Default for ServerConfig {
    fn default() -> Self {
        Self {
            root: std::env::temp_dir(),
            users: HashMap::new(),
            allow_anonymous: false,
            anonymous_writable: false,
            passive_ip: None,
        }
    }
}

pub struct FtpServerInner {
    cfg: RwLock<ServerConfig>,
    running: AtomicBool,
    bound_port: AtomicU16,
    online_count: AtomicI32,
    stop_notify: Arc<Notify>,
    accept_task: Mutex<Option<JoinHandle<()>>>,
    last_error: RwLock<String>,
}

impl FtpServerInner {
    pub fn new() -> Self {
        Self {
            cfg: RwLock::new(ServerConfig::default()),
            running: AtomicBool::new(false),
            bound_port: AtomicU16::new(0),
            online_count: AtomicI32::new(0),
            stop_notify: Arc::new(Notify::new()),
            accept_task: Mutex::new(None),
            last_error: RwLock::new(String::new()),
        }
    }

    fn set_last_error(&self, msg: &str) {
        if let Ok(mut g) = self.last_error.write() {
            *g = msg.to_string();
        }
    }

    pub fn last_error(&self) -> String {
        self.last_error
            .read()
            .map(|g| g.clone())
            .unwrap_or_default()
    }

    pub fn set_root_dir(&self, dir: &str) -> bool {
        let trimmed = dir.trim();
        if trimmed.is_empty() {
            self.set_last_error("根目录路径不能为空");
            return false;
        }
        let p = PathBuf::from(trimmed);
        if !p.exists() {
            if let Err(e) = std::fs::create_dir_all(&p) {
                self.set_last_error(&format!("创建根目录失败: {e}"));
                return false;
            }
        }
        let canon = std::fs::canonicalize(&p).unwrap_or(p);
        if !canon.is_dir() {
            self.set_last_error("指定路径不是目录");
            return false;
        }
        if let Ok(mut g) = self.cfg.write() {
            g.root = canon;
            self.set_last_error("");
            true
        } else {
            false
        }
    }

    pub fn add_user(&self, username: &str, password: &str, root: &str, writable: bool) {
        let u = username.trim();
        if u.is_empty() {
            return;
        }
        let user_root = if root.trim().is_empty() {
            None
        } else {
            let p = PathBuf::from(root.trim());
            let _ = std::fs::create_dir_all(&p);
            Some(std::fs::canonicalize(&p).unwrap_or(p))
        };
        if let Ok(mut g) = self.cfg.write() {
            g.users.insert(
                u.to_string(),
                FtpUser {
                    password: password.to_string(),
                    root: user_root,
                    writable,
                },
            );
        }
    }

    pub fn remove_user(&self, username: &str) {
        if let Ok(mut g) = self.cfg.write() {
            g.users.remove(username.trim());
        }
    }

    pub fn set_allow_anonymous(&self, allow: bool, writable: bool) {
        if let Ok(mut g) = self.cfg.write() {
            g.allow_anonymous = allow;
            g.anonymous_writable = writable;
        }
    }

    pub fn set_passive_ip(&self, ip_str: &str) {
        let parsed = ip_str.trim().parse::<Ipv4Addr>().ok();
        if let Ok(mut g) = self.cfg.write() {
            g.passive_ip = parsed;
        }
    }

    pub fn is_running(&self) -> bool {
        self.running.load(Ordering::Acquire)
    }

    pub fn bound_port(&self) -> i32 {
        self.bound_port.load(Ordering::Acquire) as i32
    }

    pub fn online_count(&self) -> i32 {
        self.online_count.load(Ordering::Acquire)
    }

    pub fn start(self: &Arc<Self>, port: i32, bind_ip: &str) -> bool {
        if self.running.load(Ordering::Acquire) {
            return true;
        }
        let host = if bind_ip.trim().is_empty() {
            "0.0.0.0"
        } else {
            bind_ip.trim()
        };
        let port_u16 = port.clamp(0, 65535) as u16;
        let bind_addr = format!("{host}:{port_u16}");

        let listener = match tokio_rt().block_on(TcpListener::bind(&bind_addr)) {
            Ok(l) => l,
            Err(e) => {
                self.set_last_error(&format!("FTP 服务器绑定 {bind_addr} 失败: {e}"));
                return false;
            }
        };
        let actual_port = listener.local_addr().map(|a| a.port()).unwrap_or(port_u16);
        self.bound_port.store(actual_port, Ordering::Release);
        self.running.store(true, Ordering::Release);
        self.set_last_error("");

        let srv = Arc::clone(self);
        let notify = Arc::clone(&self.stop_notify);
        let handle = tokio_rt().spawn(async move {
            loop {
                tokio::select! {
                    _ = notify.notified() => {
                        break;
                    }
                    res = listener.accept() => {
                        match res {
                            Ok((stream, _peer)) => {
                                let srv_c = Arc::clone(&srv);
                                tokio::spawn(async move {
                                    srv_c.online_count.fetch_add(1, Ordering::AcqRel);
                                    handle_ftp_client(srv_c.clone(), stream).await;
                                    srv_c.online_count.fetch_sub(1, Ordering::AcqRel);
                                });
                            }
                            Err(_) => {
                                if !srv.running.load(Ordering::Acquire) {
                                    break;
                                }
                                tokio::time::sleep(Duration::from_millis(20)).await;
                            }
                        }
                    }
                }
            }
            srv.running.store(false, Ordering::Release);
            srv.bound_port.store(0, Ordering::Release);
        });

        if let Ok(mut g) = self.accept_task.lock() {
            *g = Some(handle);
        }
        true
    }

    pub fn stop(&self) {
        self.running.store(false, Ordering::Release);
        self.stop_notify.notify_waiters();
        if let Ok(mut g) = self.accept_task.lock() {
            if let Some(h) = g.take() {
                h.abort();
            }
        }
        self.bound_port.store(0, Ordering::Release);
    }
}

impl Drop for FtpServerInner {
    fn drop(&mut self) {
        self.stop();
    }
}

enum PendingData {
    None,
    Passive(TcpListener),
    Active(SocketAddr),
}

impl PendingData {
    async fn accept_or_connect(self) -> Result<TcpStream, String> {
        let dur = Duration::from_secs(15);
        match self {
            PendingData::None => Err("未建立数据通道（请先发送 PASV 或 PORT）".to_string()),
            PendingData::Passive(listener) => {
                let (s, _) = timeout(dur, listener.accept())
                    .await
                    .map_err(|_| "被动数据连接超时".to_string())?
                    .map_err(|e| e.to_string())?;
                Ok(s)
            }
            PendingData::Active(addr) => timeout(dur, TcpStream::connect(addr))
                .await
                .map_err(|_| "主动数据连接超时".to_string())?
                .map_err(|e| e.to_string()),
        }
    }
}

/// 将虚拟路径（相对 `cwd` 或 `/`）严格映射到 `root` 沙箱之内，杜绝 `..` 越权访问。
fn resolve_sandbox_path(root: &Path, cwd: &str, arg: &str) -> (String, PathBuf) {
    let raw = arg.trim().replace('\\', "/");
    let combined = if raw.is_empty() {
        cwd.to_string()
    } else if raw.starts_with('/') {
        raw
    } else if cwd == "/" {
        format!("/{raw}")
    } else {
        format!("{cwd}/{raw}")
    };

    let mut segs: Vec<String> = Vec::new();
    for comp in Path::new(&combined).components() {
        match comp {
            Component::Normal(os) => {
                if let Some(s) = os.to_str() {
                    if !s.is_empty() {
                        segs.push(s.to_string());
                    }
                }
            }
            Component::ParentDir => {
                segs.pop();
            }
            Component::RootDir | Component::CurDir | Component::Prefix(_) => {}
        }
    }

    let virt = if segs.is_empty() {
        "/".to_string()
    } else {
        format!("/{}", segs.join("/"))
    };
    let mut real = root.to_path_buf();
    for s in &segs {
        real.push(s);
    }
    (virt, real)
}

fn format_unix_list_entry(name: &str, meta: &std::fs::Metadata) -> String {
    let is_dir = meta.is_dir();
    let perms = if is_dir { "drwxr-xr-x" } else { "-rw-r--r--" };
    let size = if is_dir { 0 } else { meta.len() };
    let mtime = meta.modified().unwrap_or(UNIX_EPOCH);
    let dt: DateTime<Utc> = mtime.into();
    let date_str = dt.format("%b %e %H:%M").to_string();
    format!("{perms} 1 ftp ftp {size:>12} {date_str} {name}\r\n")
}

async fn send_line(w: &mut tokio::net::tcp::OwnedWriteHalf, s: &str) -> bool {
    let mut buf = Vec::with_capacity(s.len() + 2);
    buf.extend_from_slice(s.as_bytes());
    buf.extend_from_slice(b"\r\n");
    w.write_all(&buf).await.is_ok() && w.flush().await.is_ok()
}

async fn handle_ftp_client(srv: Arc<FtpServerInner>, stream: TcpStream) {
    let local_ip = stream
        .local_addr()
        .map(|a| a.ip())
        .unwrap_or(IpAddr::V4(Ipv4Addr::LOCALHOST));
    let (rd, mut wr) = stream.into_split();
    let mut reader = BufReader::new(rd);

    if !send_line(&mut wr, "220 EasyFTP Server v3.0 ready").await {
        return;
    }

    let mut pending_user: Option<String> = None;
    let mut authed = false;
    let mut writable = false;
    let mut root_dir = srv
        .cfg
        .read()
        .map(|g| g.root.clone())
        .unwrap_or_else(|_| std::env::temp_dir());
    let mut cwd = "/".to_string();
    let mut data_chan = PendingData::None;
    let mut rename_from: Option<PathBuf> = None;
    let mut line = String::new();

    loop {
        line.clear();
        let read_res = timeout(Duration::from_secs(300), reader.read_line(&mut line)).await;
        let Ok(Ok(n)) = read_res else {
            break;
        };
        if n == 0 {
            break;
        }
        let trimmed = line.trim_end_matches(&['\r', '\n'][..]);
        if trimmed.is_empty() {
            continue;
        }
        let (verb, arg) = match trimmed.split_once(' ') {
            Some((v, a)) => (v.to_ascii_uppercase(), a.trim().to_string()),
            None => (trimmed.to_ascii_uppercase(), String::new()),
        };

        match verb.as_str() {
            "USER" => {
                pending_user = Some(arg);
                authed = false;
                if !send_line(&mut wr, "331 Password required").await {
                    break;
                }
            }
            "PASS" => {
                let uname = pending_user.clone().unwrap_or_default();
                let cfg = srv.cfg.read().map(|g| g.clone()).unwrap_or_default();
                let is_anon =
                    uname.eq_ignore_ascii_case("anonymous") || uname.eq_ignore_ascii_case("ftp");
                if let Some(u) = cfg.users.get(&uname) {
                    if u.password == arg {
                        authed = true;
                        writable = u.writable;
                        root_dir = u.root.clone().unwrap_or(cfg.root);
                        cwd = "/".to_string();
                    }
                } else if is_anon && cfg.allow_anonymous {
                    authed = true;
                    writable = cfg.anonymous_writable;
                    root_dir = cfg.root;
                    cwd = "/".to_string();
                }
                if authed {
                    if !send_line(&mut wr, "230 User logged in").await {
                        break;
                    }
                } else if !send_line(&mut wr, "530 Login incorrect").await {
                    break;
                }
            }
            "SYST" => {
                let _ = send_line(&mut wr, "215 UNIX Type: L8").await;
            }
            "FEAT" => {
                let _ = send_line(&mut wr, "211-Features:\r\n UTF8\r\n SIZE\r\n PASV\r\n EPSV\r\n211 End").await;
            }
            "OPTS" => {
                let _ = send_line(&mut wr, "200 OK").await;
            }
            "NOOP" => {
                let _ = send_line(&mut wr, "200 NOOP OK").await;
            }
            "TYPE" => {
                let _ = send_line(&mut wr, "200 Type set").await;
            }
            "QUIT" => {
                let _ = send_line(&mut wr, "221 Goodbye").await;
                break;
            }
            _ if !authed => {
                let _ = send_line(&mut wr, "530 Please login with USER and PASS").await;
            }
            "PWD" | "XPWD" => {
                let escaped = cwd.replace('"', "\"\"");
                let _ = send_line(&mut wr, &format!("257 \"{escaped}\" is current directory")).await;
            }
            "CWD" | "XCWD" => {
                let (virt, real) = resolve_sandbox_path(&root_dir, &cwd, &arg);
                if real.is_dir() {
                    cwd = virt;
                    let _ = send_line(&mut wr, "250 Directory changed").await;
                } else {
                    let _ = send_line(&mut wr, "550 Directory not found").await;
                }
            }
            "CDUP" | "XCUP" => {
                let (virt, real) = resolve_sandbox_path(&root_dir, &cwd, "..");
                if real.is_dir() {
                    cwd = virt;
                }
                let _ = send_line(&mut wr, "250 Directory changed").await;
            }
            "PASV" => {
                let bind_v4 = match local_ip {
                    IpAddr::V4(v4) => v4,
                    IpAddr::V6(_) => Ipv4Addr::LOCALHOST,
                };
                match TcpListener::bind(SocketAddr::new(IpAddr::V4(bind_v4), 0)).await {
                    Ok(dl) => {
                        let port = dl.local_addr().map(|a| a.port()).unwrap_or(0);
                        let adv_ip = srv
                            .cfg
                            .read()
                            .ok()
                            .and_then(|g| g.passive_ip)
                            .unwrap_or(bind_v4);
                        let oct = adv_ip.octets();
                        data_chan = PendingData::Passive(dl);
                        let _ = send_line(
                            &mut wr,
                            &format!(
                                "227 Entering Passive Mode ({},{},{},{},{},{})",
                                oct[0],
                                oct[1],
                                oct[2],
                                oct[3],
                                port >> 8,
                                port & 0xFF
                            ),
                        )
                        .await;
                    }
                    Err(_) => {
                        let _ = send_line(&mut wr, "425 Cannot open passive connection").await;
                    }
                }
            }
            "EPSV" => {
                match TcpListener::bind(SocketAddr::new(local_ip, 0)).await {
                    Ok(dl) => {
                        let port = dl.local_addr().map(|a| a.port()).unwrap_or(0);
                        data_chan = PendingData::Passive(dl);
                        let _ = send_line(
                            &mut wr,
                            &format!("229 Entering Extended Passive Mode (|||{port}|)"),
                        )
                        .await;
                    }
                    Err(_) => {
                        let _ = send_line(&mut wr, "425 Cannot open passive connection").await;
                    }
                }
            }
            "PORT" => {
                let nums: Vec<u8> = arg
                    .split(',')
                    .filter_map(|p| p.trim().parse::<u8>().ok())
                    .collect();
                if nums.len() == 6 {
                    let ip = Ipv4Addr::new(nums[0], nums[1], nums[2], nums[3]);
                    let port = ((nums[4] as u16) << 8) | (nums[5] as u16);
                    data_chan = PendingData::Active(SocketAddr::new(IpAddr::V4(ip), port));
                    let _ = send_line(&mut wr, "200 PORT command successful").await;
                } else {
                    let _ = send_line(&mut wr, "501 Invalid PORT syntax").await;
                }
            }
            "SIZE" => {
                let (_, real) = resolve_sandbox_path(&root_dir, &cwd, &arg);
                match tokio::fs::metadata(&real).await {
                    Ok(m) if m.is_file() => {
                        let _ = send_line(&mut wr, &format!("213 {}", m.len())).await;
                    }
                    _ => {
                        let _ = send_line(&mut wr, "550 File not found").await;
                    }
                }
            }
            "LIST" | "NLST" => {
                let clean_arg = if arg.starts_with('-') { "" } else { arg.as_str() };
                let (_, real) = resolve_sandbox_path(&root_dir, &cwd, clean_arg);
                let pending = std::mem::replace(&mut data_chan, PendingData::None);
                let _ = send_line(&mut wr, "150 Opening data connection").await;
                match pending.accept_or_connect().await {
                    Ok(mut ds) => {
                        let mut listing = String::new();
                        if real.is_dir() {
                            if let Ok(mut rd_dir) = tokio::fs::read_dir(&real).await {
                                while let Ok(Some(ent)) = rd_dir.next_entry().await {
                                    let name = ent.file_name().to_string_lossy().into_owned();
                                    if verb == "NLST" {
                                        listing.push_str(&name);
                                        listing.push_str("\r\n");
                                    } else if let Ok(meta) = ent.metadata().await {
                                        listing.push_str(&format_unix_list_entry(&name, &meta));
                                    }
                                }
                            }
                        } else if real.is_file() {
                            if let Ok(meta) = tokio::fs::metadata(&real).await {
                                let name = real
                                    .file_name()
                                    .and_then(|s| s.to_str())
                                    .unwrap_or("file");
                                if verb == "NLST" {
                                    listing.push_str(name);
                                    listing.push_str("\r\n");
                                } else {
                                    listing.push_str(&format_unix_list_entry(name, &meta));
                                }
                            }
                        }
                        let _ = ds.write_all(listing.as_bytes()).await;
                        let _ = ds.shutdown().await;
                        let _ = send_line(&mut wr, "226 Transfer complete").await;
                    }
                    Err(_) => {
                        let _ = send_line(&mut wr, "425 Failed to open data connection").await;
                    }
                }
            }
            "RETR" => {
                let (_, real) = resolve_sandbox_path(&root_dir, &cwd, &arg);
                let pending = std::mem::replace(&mut data_chan, PendingData::None);
                match tokio::fs::read(&real).await {
                    Ok(bytes) => {
                        let _ = send_line(&mut wr, "150 Opening data connection").await;
                        match pending.accept_or_connect().await {
                            Ok(mut ds) => {
                                if ds.write_all(&bytes).await.is_ok() && ds.shutdown().await.is_ok()
                                {
                                    let _ = send_line(&mut wr, "226 Transfer complete").await;
                                } else {
                                    let _ = send_line(&mut wr, "426 Transfer aborted").await;
                                }
                            }
                            Err(_) => {
                                let _ = send_line(&mut wr, "425 Cannot open data connection").await;
                            }
                        }
                    }
                    Err(_) => {
                        let _ = send_line(&mut wr, "550 File not found").await;
                    }
                }
            }
            "STOR" => {
                let pending = std::mem::replace(&mut data_chan, PendingData::None);
                if !writable {
                    let _ = send_line(&mut wr, "550 Permission denied (read-only)").await;
                    continue;
                }
                let (_, real) = resolve_sandbox_path(&root_dir, &cwd, &arg);
                if let Some(parent) = real.parent() {
                    let _ = tokio::fs::create_dir_all(parent).await;
                }
                let _ = send_line(&mut wr, "150 Opening data connection").await;
                match pending.accept_or_connect().await {
                    Ok(mut ds) => {
                        let mut buf = Vec::new();
                        if ds.read_to_end(&mut buf).await.is_ok()
                            && tokio::fs::write(&real, &buf).await.is_ok()
                        {
                            let _ = send_line(&mut wr, "226 Transfer complete").await;
                        } else {
                            let _ = send_line(&mut wr, "451 Failed to write file").await;
                        }
                    }
                    Err(_) => {
                        let _ = send_line(&mut wr, "425 Cannot open data connection").await;
                    }
                }
            }
            "DELE" => {
                if !writable {
                    let _ = send_line(&mut wr, "550 Permission denied").await;
                    continue;
                }
                let (_, real) = resolve_sandbox_path(&root_dir, &cwd, &arg);
                if tokio::fs::remove_file(&real).await.is_ok() {
                    let _ = send_line(&mut wr, "250 File deleted").await;
                } else {
                    let _ = send_line(&mut wr, "550 Delete failed").await;
                }
            }
            "MKD" | "XMKD" => {
                if !writable {
                    let _ = send_line(&mut wr, "550 Permission denied").await;
                    continue;
                }
                let (virt, real) = resolve_sandbox_path(&root_dir, &cwd, &arg);
                if tokio::fs::create_dir_all(&real).await.is_ok() {
                    let _ = send_line(&mut wr, &format!("257 \"{virt}\" created")).await;
                } else {
                    let _ = send_line(&mut wr, "550 Create directory failed").await;
                }
            }
            "RMD" | "XRMD" => {
                if !writable {
                    let _ = send_line(&mut wr, "550 Permission denied").await;
                    continue;
                }
                let (_, real) = resolve_sandbox_path(&root_dir, &cwd, &arg);
                if real == root_dir {
                    let _ = send_line(&mut wr, "550 Cannot remove root directory").await;
                } else if tokio::fs::remove_dir(&real).await.is_ok() {
                    let _ = send_line(&mut wr, "250 Directory removed").await;
                } else {
                    let _ = send_line(&mut wr, "550 Remove directory failed").await;
                }
            }
            "RNFR" => {
                if !writable {
                    let _ = send_line(&mut wr, "550 Permission denied").await;
                    continue;
                }
                let (_, real) = resolve_sandbox_path(&root_dir, &cwd, &arg);
                if real.exists() {
                    rename_from = Some(real);
                    let _ = send_line(&mut wr, "350 Ready for RNTO").await;
                } else {
                    let _ = send_line(&mut wr, "550 File or directory not found").await;
                }
            }
            "RNTO" => {
                if !writable {
                    let _ = send_line(&mut wr, "550 Permission denied").await;
                    continue;
                }
                let Some(from_p) = rename_from.take() else {
                    let _ = send_line(&mut wr, "503 Bad sequence of commands").await;
                    continue;
                };
                let (_, to_p) = resolve_sandbox_path(&root_dir, &cwd, &arg);
                if tokio::fs::rename(&from_p, &to_p).await.is_ok() {
                    let _ = send_line(&mut wr, "250 Rename successful").await;
                } else {
                    let _ = send_line(&mut wr, "550 Rename failed").await;
                }
            }
            _ => {
                let _ = send_line(&mut wr, "502 Command not implemented").await;
            }
        }
    }
}

#[allow(dead_code)]
fn _unused_sys_time(_: SystemTime) {}
