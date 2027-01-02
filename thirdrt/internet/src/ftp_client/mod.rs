//! Tokio 异步 FTP/FTPS 客户端（FTP客户端）。

mod async_bridge;
mod list_parser;
mod protocol;

use std::net::{IpAddr, Ipv4Addr};
use std::sync::atomic::{AtomicBool, AtomicI32, Ordering};
use std::sync::RwLock;
use std::time::Duration;

use serde_json::Value;
use tokio::io::BufReader;
use tokio::net::TcpStream;
use tokio::sync::Mutex as AsyncMutex;
use tokio::time::timeout;

use crate::runtime::tokio_rt;

use list_parser::parse_list_item_json;
use protocol::{connect_via_http_proxy, AsyncFtpSession, CtrlStream, ProxyCfg};

pub struct FtpClientInner {
    session: AsyncMutex<Option<AsyncFtpSession>>,
    connected: AtomicBool,
    timeout_ms: AtomicI32,
    passive: AtomicBool,
    tls_mode: AtomicI32,
    insecure_tls: AtomicBool,
    proxy: RwLock<ProxyCfg>,
    last_error: RwLock<String>,
}

impl FtpClientInner {
    pub fn new() -> Self {
        Self {
            session: AsyncMutex::new(None),
            connected: AtomicBool::new(false),
            timeout_ms: AtomicI32::new(20_000),
            passive: AtomicBool::new(true),
            tls_mode: AtomicI32::new(0),
            insecure_tls: AtomicBool::new(false),
            proxy: RwLock::new(ProxyCfg::default()),
            last_error: RwLock::new(String::new()),
        }
    }

    pub fn set_timeout(&self, ms: i32) {
        self.timeout_ms.store(ms.clamp(500, 300_000), Ordering::Release);
    }

    pub fn set_passive(&self, passive: bool) {
        self.passive.store(passive, Ordering::Release);
    }

    pub fn set_proxy(&self, server: &str, user: &str, pass: &str) {
        if let Ok(mut g) = self.proxy.write() {
            let s = server.trim();
            if s.is_empty() {
                *g = ProxyCfg::default();
            } else {
                g.server = s.to_string();
                g.user = user.trim().to_string();
                g.pass = pass.to_string();
            }
        }
    }

    pub fn set_tls_mode(&self, mode: i32, insecure: bool) {
        self.tls_mode.store(mode.clamp(0, 1), Ordering::Release);
        self.insecure_tls.store(insecure, Ordering::Release);
    }

    pub fn is_connected(&self) -> bool {
        self.connected.load(Ordering::Acquire)
    }

    pub fn last_error(&self) -> String {
        self.last_error
            .read()
            .map(|g| g.clone())
            .unwrap_or_default()
    }

    fn set_last_error(&self, msg: &str) {
        if let Ok(mut g) = self.last_error.write() {
            *g = msg.to_string();
        }
    }

    fn dur(&self) -> Duration {
        Duration::from_millis(self.timeout_ms.load(Ordering::Acquire).max(500) as u64)
    }

    pub async fn connect_impl(
        &self,
        host: String,
        user: String,
        pass: String,
        port: i32,
    ) -> Result<(), (i32, String)> {
        let host = host.trim().to_string();
        if host.is_empty() {
            return Err((400, "FTP 服务器地址不能为空".to_string()));
        }
        let user = if user.trim().is_empty() {
            "anonymous".to_string()
        } else {
            user.trim().to_string()
        };
        let port = port.clamp(1, 65535) as u16;
        let dur = self.dur();
        let passive = self.passive.load(Ordering::Acquire);
        let tls_mode = self.tls_mode.load(Ordering::Acquire);
        let insecure = self.insecure_tls.load(Ordering::Acquire);
        let proxy = self.proxy.read().map(|g| g.clone()).unwrap_or_default();

        self.disconnect_impl().await;

        let tcp = if !proxy.server.is_empty() {
            connect_via_http_proxy(&proxy, &host, port, dur)
                .await
                .map_err(|e| (502, e))?
        } else {
            timeout(dur, TcpStream::connect((host.as_str(), port)))
                .await
                .map_err(|_| (408, format!("连接 FTP 服务器 {host}:{port} 超时")))?
                .map_err(|e| (503, format!("连接 FTP 服务器 {host}:{port} 失败: {e}")))?
        };
        let peer_ip = tcp
            .peer_addr()
            .map(|a| a.ip())
            .unwrap_or(IpAddr::V4(Ipv4Addr::LOCALHOST));

        let mut ctrl = CtrlStream::Plain(BufReader::new(tcp));
        let (c0, m0) = ctrl.read_reply(dur).await.map_err(|e| (502, e))?;
        if c0 != 220 {
            return Err((c0 as i32, format!("FTP 服务器拒绝连接: {m0}")));
        }

        let mut use_tls_data = false;
        if tls_mode == 1 {
            let (ac, am) = ctrl.cmd("AUTH TLS", dur).await.map_err(|e| (502, e))?;
            if ac != 234 {
                return Err((ac as i32, format!("FTPS AUTH TLS 失败 ({ac}): {am}")));
            }
            ctrl = ctrl
                .upgrade_tls(&host, insecure, dur)
                .await
                .map_err(|e| (502, e))?;
            let _ = ctrl.cmd("PBSZ 0", dur).await;
            if matches!(ctrl.cmd("PROT P", dur).await, Ok((200, _))) {
                use_tls_data = true;
            }
        }

        match ctrl.cmd(&format!("USER {user}"), dur).await {
            Ok((230, _)) => {}
            Ok((331, _)) => match ctrl.cmd(&format!("PASS {pass}"), dur).await {
                Ok((230, _)) => {}
                Ok((c, m)) => return Err((401, format!("FTP 密码认证失败 ({c}): {m}"))),
                Err(e) => return Err((401, e)),
            },
            Ok((c, m)) => return Err((401, format!("FTP 用户名认证失败 ({c}): {m}"))),
            Err(e) => return Err((502, e)),
        }

        let _ = ctrl.cmd("OPTS UTF8 ON", dur).await;
        let _ = ctrl.cmd("TYPE I", dur).await;

        let mut g = self.session.lock().await;
        *g = Some(AsyncFtpSession {
            ctrl,
            host,
            peer_ip,
            passive,
            use_tls_data,
            insecure_tls: insecure,
            proxy,
        });
        self.connected.store(true, Ordering::Release);
        self.set_last_error("");
        Ok(())
    }

    pub async fn disconnect_impl(&self) {
        let mut g = self.session.lock().await;
        if let Some(mut s) = g.take() {
            let _ = s.ctrl.cmd("QUIT", Duration::from_secs(2)).await;
        }
        self.connected.store(false, Ordering::Release);
    }

    pub fn disconnect_sync(&self) {
        let _ = tokio_rt().block_on(self.disconnect_impl());
    }

    pub async fn download_bytes_impl(
        &self,
        remote: String,
        ascii: bool,
    ) -> Result<Vec<u8>, (i32, String)> {
        let remote = remote.trim().to_string();
        if remote.is_empty() {
            return Err((400, "远端文件路径不能为空".to_string()));
        }
        let dur = self.dur();
        let mut g = self.session.lock().await;
        let Some(sess) = g.as_mut() else {
            return Err((503, "FTP 客户端尚未连接".to_string()));
        };
        let mode = if ascii { "TYPE A" } else { "TYPE I" };
        let _ = sess.ctrl.cmd(mode, dur).await;
        let ds = sess.open_data_and_cmd(&format!("RETR {remote}"), dur).await?;
        let bytes = ds.read_all(dur).await.map_err(|e| (502, e))?;
        sess.finish_data(dur).await?;
        self.set_last_error("");
        Ok(bytes)
    }

    pub async fn download_file_impl(
        &self,
        remote: String,
        local: String,
        ascii: bool,
    ) -> Result<(), (i32, String)> {
        let local = local.trim().to_string();
        if local.is_empty() {
            return Err((400, "本地保存路径不能为空".to_string()));
        }
        let bytes = self.download_bytes_impl(remote, ascii).await?;
        tokio::fs::write(&local, &bytes)
            .await
            .map_err(|e| (500, format!("写入本地文件失败: {e}")))?;
        Ok(())
    }

    pub async fn upload_bytes_impl(
        &self,
        data: Vec<u8>,
        remote: String,
        ascii: bool,
    ) -> Result<(), (i32, String)> {
        let remote = remote.trim().to_string();
        if remote.is_empty() {
            return Err((400, "远端文件路径不能为空".to_string()));
        }
        let dur = self.dur();
        let mut g = self.session.lock().await;
        let Some(sess) = g.as_mut() else {
            return Err((503, "FTP 客户端尚未连接".to_string()));
        };
        let mode = if ascii { "TYPE A" } else { "TYPE I" };
        let _ = sess.ctrl.cmd(mode, dur).await;
        let ds = sess.open_data_and_cmd(&format!("STOR {remote}"), dur).await?;
        let payload = if ascii {
            let mut v = Vec::with_capacity(data.len() + 64);
            let mut prev_cr = false;
            for &b in &data {
                if b == b'\n' && !prev_cr {
                    v.extend_from_slice(b"\r\n");
                } else {
                    v.push(b);
                }
                prev_cr = b == b'\r';
            }
            v
        } else {
            data
        };
        ds.write_all_and_shutdown(&payload, dur)
            .await
            .map_err(|e| (502, e))?;
        sess.finish_data(dur).await?;
        self.set_last_error("");
        Ok(())
    }

    pub async fn upload_file_impl(
        &self,
        local: String,
        remote: String,
        ascii: bool,
    ) -> Result<(), (i32, String)> {
        let local = local.trim().to_string();
        if local.is_empty() {
            return Err((400, "本地文件路径不能为空".to_string()));
        }
        let bytes = tokio::fs::read(&local)
            .await
            .map_err(|e| (404, format!("读取本地文件失败: {e}")))?;
        self.upload_bytes_impl(bytes, remote, ascii).await
    }

    pub async fn simple_cmd_impl(
        &self,
        cmd_str: String,
        ok_codes: &[u16],
    ) -> Result<String, (i32, String)> {
        let dur = self.dur();
        let mut g = self.session.lock().await;
        let Some(sess) = g.as_mut() else {
            return Err((503, "FTP 客户端尚未连接".to_string()));
        };
        let (c, m) = sess.ctrl.cmd(&cmd_str, dur).await.map_err(|e| (502, e))?;
        if ok_codes.contains(&c) {
            self.set_last_error("");
            Ok(m)
        } else {
            Err((c as i32, format!("FTP 指令失败 ({c}): {m}")))
        }
    }

    pub async fn rename_impl(&self, old_path: String, new_name: String) -> Result<(), (i32, String)> {
        let old_path = old_path.trim().to_string();
        let new_name = new_name.trim().to_string();
        if old_path.is_empty() || new_name.is_empty() {
            return Err((400, "原路径与新名称均不能为空".to_string()));
        }
        let dur = self.dur();
        let mut g = self.session.lock().await;
        let Some(sess) = g.as_mut() else {
            return Err((503, "FTP 客户端尚未连接".to_string()));
        };
        let (c1, m1) = sess
            .ctrl
            .cmd(&format!("RNFR {old_path}"), dur)
            .await
            .map_err(|e| (502, e))?;
        if c1 != 350 {
            return Err((c1 as i32, format!("RNFR 失败 ({c1}): {m1}")));
        }
        let (c2, m2) = sess
            .ctrl
            .cmd(&format!("RNTO {new_name}"), dur)
            .await
            .map_err(|e| (502, e))?;
        if c2 != 250 {
            return Err((c2 as i32, format!("RNTO 失败 ({c2}): {m2}")));
        }
        self.set_last_error("");
        Ok(())
    }

    pub async fn pwd_impl(&self) -> Result<String, (i32, String)> {
        let msg = self.simple_cmd_impl("PWD".to_string(), &[257]).await?;
        if let Some(l) = msg.find('"') {
            let rest = &msg[l + 1..];
            let mut out = String::new();
            let mut chars = rest.chars().peekable();
            while let Some(c) = chars.next() {
                if c == '"' {
                    if chars.peek() == Some(&'"') {
                        chars.next();
                        out.push('"');
                    } else {
                        break;
                    }
                } else {
                    out.push(c);
                }
            }
            return Ok(out);
        }
        Ok("/".to_string())
    }

    pub async fn size_impl(&self, remote: String) -> Result<i64, (i32, String)> {
        let remote = remote.trim().to_string();
        if remote.is_empty() {
            return Err((400, "远端路径不能为空".to_string()));
        }
        let msg = self
            .simple_cmd_impl(format!("SIZE {remote}"), &[213])
            .await?;
        let sz = msg
            .split_whitespace()
            .nth(1)
            .and_then(|s| s.parse::<i64>().ok())
            .unwrap_or(0);
        Ok(sz)
    }

    pub async fn list_json_impl(&self, pattern: String) -> Result<Value, (i32, String)> {
        let dur = self.dur();
        let mut g = self.session.lock().await;
        let Some(sess) = g.as_mut() else {
            return Err((503, "FTP 客户端尚未连接".to_string()));
        };
        let _ = sess.ctrl.cmd("TYPE A", dur).await;

        let norm = pattern.trim().replace('\\', "/");
        let (dir_arg, name_pat) = match norm.rsplit_once('/') {
            Some((d, f)) => (
                if d.is_empty() { "/" } else { d },
                if f.is_empty() { "*" } else { f },
            ),
            None => ("", if norm.is_empty() { "*" } else { norm.as_str() }),
        };
        let list_cmd = if dir_arg.is_empty() {
            "LIST".to_string()
        } else {
            format!("LIST {dir_arg}")
        };

        let ds = sess.open_data_and_cmd(&list_cmd, dur).await?;
        let raw = ds.read_all(dur).await.map_err(|e| (502, e))?;
        sess.finish_data(dur).await?;

        let text = String::from_utf8_lossy(&raw);
        let mut arr = Vec::new();
        for line in text.lines() {
            if let Some(item) = parse_list_item_json(line, name_pat) {
                arr.push(item);
            }
        }
        self.set_last_error("");
        Ok(Value::Array(arr))
    }
}
