//! Tokio 异步 FTP/FTPS 客户端（FTP客户端）。

use std::net::{IpAddr, Ipv4Addr, SocketAddr};
use std::sync::atomic::{AtomicBool, AtomicI32, Ordering};
use std::sync::{Arc, RwLock};
use std::time::Duration;

use base64::Engine as _;
use chrono::{Datelike, Utc};
use rustls::pki_types::ServerName;
use serde_json::{json, Value};
use tokio::io::{AsyncBufReadExt, AsyncRead, AsyncReadExt, AsyncWrite, AsyncWriteExt, BufReader};
use tokio::net::{TcpListener, TcpStream};
use tokio::sync::Mutex as AsyncMutex;
use tokio::time::timeout;
use tokio_rustls::client::TlsStream;
use tokio_rustls::TlsConnector;

use crate::runtime::{
    build_tls_client_config, complete_async_error, complete_async_ok_json, complete_async_ok_void,
    tokio_rt,
};

#[derive(Clone, Default)]
struct ProxyCfg {
    server: String,
    user: String,
    pass: String,
}

enum CtrlStream {
    Plain(BufReader<TcpStream>),
    Tls(BufReader<TlsStream<TcpStream>>),
}

enum DataStream {
    Plain(TcpStream),
    Tls(TlsStream<TcpStream>),
}

impl DataStream {
    async fn read_all(mut self, dur: Duration) -> Result<Vec<u8>, String> {
        let mut buf = Vec::new();
        timeout(dur, async {
            match &mut self {
                DataStream::Plain(s) => s.read_to_end(&mut buf).await,
                DataStream::Tls(s) => s.read_to_end(&mut buf).await,
            }
        })
        .await
        .map_err(|_| "FTP 数据读取超时".to_string())?
        .map_err(|e| format!("FTP 数据读取失败: {e}"))?;
        Ok(buf)
    }

    async fn write_all_and_shutdown(mut self, data: &[u8], dur: Duration) -> Result<(), String> {
        timeout(dur, async {
            match &mut self {
                DataStream::Plain(s) => {
                    s.write_all(data).await?;
                    s.flush().await?;
                    s.shutdown().await
                }
                DataStream::Tls(s) => {
                    s.write_all(data).await?;
                    s.flush().await?;
                    s.shutdown().await
                }
            }
        })
        .await
        .map_err(|_| "FTP 数据写入超时".to_string())?
        .map_err(|e| format!("FTP 数据写入失败: {e}"))
    }
}

impl CtrlStream {
    fn local_addr(&self) -> Option<SocketAddr> {
        match self {
            CtrlStream::Plain(r) => r.get_ref().local_addr().ok(),
            CtrlStream::Tls(r) => r.get_ref().get_ref().0.local_addr().ok(),
        }
    }

    async fn read_line_str(&mut self, buf: &mut String) -> Result<usize, String> {
        buf.clear();
        match self {
            CtrlStream::Plain(r) => r.read_line(buf).await.map_err(|e| e.to_string()),
            CtrlStream::Tls(r) => r.read_line(buf).await.map_err(|e| e.to_string()),
        }
    }

    async fn write_all_flush(&mut self, data: &[u8]) -> Result<(), String> {
        match self {
            CtrlStream::Plain(r) => {
                let s = r.get_mut();
                s.write_all(data).await.map_err(|e| e.to_string())?;
                s.flush().await.map_err(|e| e.to_string())
            }
            CtrlStream::Tls(r) => {
                let s = r.get_mut();
                s.write_all(data).await.map_err(|e| e.to_string())?;
                s.flush().await.map_err(|e| e.to_string())
            }
        }
    }

    async fn read_reply(&mut self, dur: Duration) -> Result<(u16, String), String> {
        timeout(dur, async {
            let mut full = String::new();
            let mut line = String::new();
            let mut first_code: Option<u16> = None;
            loop {
                let n = self.read_line_str(&mut line).await?;
                if n == 0 {
                    return Err("FTP 控制连接已断开".to_string());
                }
                let trimmed = line.trim_end_matches(&['\r', '\n'][..]);
                if !full.is_empty() {
                    full.push('\n');
                }
                full.push_str(trimmed);
                if trimmed.len() >= 3 {
                    if let Ok(c) = trimmed[..3].parse::<u16>() {
                        let is_cont = trimmed.len() >= 4 && trimmed.as_bytes()[3] == b'-';
                        match first_code {
                            None if is_cont => {
                                first_code = Some(c);
                                continue;
                            }
                            None => return Ok((c, full)),
                            Some(fc) => {
                                if c == fc && !is_cont {
                                    return Ok((c, full));
                                }
                                continue;
                            }
                        }
                    }
                }
                if first_code.is_none() {
                    return Ok((0, full));
                }
            }
        })
        .await
        .map_err(|_| "FTP 控制响应超时".to_string())?
    }

    async fn cmd(&mut self, line: &str, dur: Duration) -> Result<(u16, String), String> {
        let mut wire = Vec::with_capacity(line.len() + 2);
        wire.extend_from_slice(line.as_bytes());
        wire.extend_from_slice(b"\r\n");
        timeout(dur, self.write_all_flush(&wire))
            .await
            .map_err(|_| "FTP 发送指令超时".to_string())??;
        self.read_reply(dur).await
    }

    async fn upgrade_tls(self, host: &str, insecure: bool, dur: Duration) -> Result<Self, String> {
        let tcp = match self {
            CtrlStream::Plain(r) => r.into_inner(),
            CtrlStream::Tls(_) => return Ok(self),
        };
        let sni = ServerName::try_from(host.to_string())
            .map_err(|_| format!("无效的 FTP 主机名: {host}"))?;
        let connector = TlsConnector::from(build_tls_client_config(insecure));
        let tls = timeout(dur, connector.connect(sni, tcp))
            .await
            .map_err(|_| "FTPS TLS 握手超时".to_string())?
            .map_err(|e| format!("FTPS TLS 握手失败: {e}"))?;
        Ok(CtrlStream::Tls(BufReader::new(tls)))
    }
}

struct AsyncFtpSession {
    ctrl: CtrlStream,
    host: String,
    peer_ip: IpAddr,
    passive: bool,
    use_tls_data: bool,
    insecure_tls: bool,
    proxy: ProxyCfg,
}

impl AsyncFtpSession {
    async fn wrap_data(&self, tcp: TcpStream, dur: Duration) -> Result<DataStream, String> {
        if !self.use_tls_data {
            return Ok(DataStream::Plain(tcp));
        }
        let sni = ServerName::try_from(self.host.clone())
            .map_err(|_| format!("无效的 FTPS 主机名: {}", self.host))?;
        let connector = TlsConnector::from(build_tls_client_config(self.insecure_tls));
        let tls = timeout(dur, connector.connect(sni, tcp))
            .await
            .map_err(|_| "FTPS 数据通道 TLS 握手超时".to_string())?
            .map_err(|e| format!("FTPS 数据通道 TLS 握手失败: {e}"))?;
        Ok(DataStream::Tls(tls))
    }

    async fn open_pasv(&mut self, dur: Duration) -> Result<DataStream, (i32, String)> {
        let (code, msg) = self.ctrl.cmd("PASV", dur).await.map_err(|e| (502, e))?;
        if code != 227 {
            return Err((code as i32, format!("PASV 失败 ({code}): {msg}")));
        }
        let (ip, port) = parse_pasv_addr(&msg, self.peer_ip)
            .ok_or_else(|| (502, format!("无法解析 PASV 地址: {msg}")))?;
        let tcp = if !self.proxy.server.is_empty() {
            connect_via_http_proxy(&self.proxy, &ip.to_string(), port, dur)
                .await
                .map_err(|e| (502, e))?
        } else {
            timeout(dur, TcpStream::connect(SocketAddr::new(ip, port)))
                .await
                .map_err(|_| (408, "FTP PASV 数据连接超时".to_string()))?
                .map_err(|e| (503, format!("FTP PASV 数据连接失败: {e}")))?
        };
        self.wrap_data(tcp, dur).await.map_err(|e| (502, e))
    }

    async fn open_data_and_cmd(
        &mut self,
        command: &str,
        dur: Duration,
    ) -> Result<DataStream, (i32, String)> {
        if !self.passive && self.proxy.server.is_empty() {
            let local_ip = self
                .ctrl
                .local_addr()
                .map(|a| a.ip())
                .unwrap_or(IpAddr::V4(Ipv4Addr::LOCALHOST));
            if let IpAddr::V4(v4) = local_ip {
                if let Ok(listener) = TcpListener::bind(SocketAddr::new(IpAddr::V4(v4), 0)).await {
                    if let Ok(bound) = listener.local_addr() {
                        let oct = v4.octets();
                        let p = bound.port();
                        let port_cmd = format!(
                            "PORT {},{},{},{},{},{}",
                            oct[0],
                            oct[1],
                            oct[2],
                            oct[3],
                            p >> 8,
                            p & 0xFF
                        );
                        if let Ok((200, _)) = self.ctrl.cmd(&port_cmd, dur).await {
                            let (c1, m1) =
                                self.ctrl.cmd(command, dur).await.map_err(|e| (502, e))?;
                            if c1 != 150 && c1 != 125 {
                                return Err((c1 as i32, format!("FTP {command} 失败 ({c1}): {m1}")));
                            }
                            let (tcp, _) = timeout(dur, listener.accept())
                                .await
                                .map_err(|_| (408, "等待 FTP 主动数据连接超时".to_string()))?
                                .map_err(|e| (502, format!("接受 FTP 数据连接失败: {e}")))?;
                            return self.wrap_data(tcp, dur).await.map_err(|e| (502, e));
                        }
                    }
                }
            }
        }

        // PASV 模式（默认，也是主动模式失败时的自动回退）
        let ds = self.open_pasv(dur).await?;
        let (c1, m1) = self.ctrl.cmd(command, dur).await.map_err(|e| (502, e))?;
        if c1 != 150 && c1 != 125 {
            return Err((c1 as i32, format!("FTP {command} 失败 ({c1}): {m1}")));
        }
        Ok(ds)
    }

    async fn finish_data(&mut self, dur: Duration) -> Result<(), (i32, String)> {
        let (c2, m2) = self.ctrl.read_reply(dur).await.map_err(|e| (502, e))?;
        if c2 != 226 && c2 != 250 {
            return Err((c2 as i32, format!("FTP 传输未正常完成 ({c2}): {m2}")));
        }
        Ok(())
    }
}

async fn connect_via_http_proxy(
    proxy: &ProxyCfg,
    target_host: &str,
    target_port: u16,
    dur: Duration,
) -> Result<TcpStream, String> {
    let stripped = proxy
        .server
        .trim()
        .strip_prefix("http://")
        .or_else(|| proxy.server.trim().strip_prefix("https://"))
        .unwrap_or(proxy.server.trim());
    let stripped = stripped.split('/').next().unwrap_or(stripped);
    let (phost, pport) = match stripped.rsplit_once(':') {
        Some((h, p)) => (h, p.parse::<u16>().unwrap_or(8080)),
        None => (stripped, 8080),
    };
    let mut tcp = timeout(dur, TcpStream::connect((phost, pport)))
        .await
        .map_err(|_| "连接 FTP 代理服务器超时".to_string())?
        .map_err(|e| format!("连接 FTP 代理服务器失败: {e}"))?;

    let auth_hdr = if !proxy.user.is_empty() {
        let cred = format!("{}:{}", proxy.user, proxy.pass);
        let b64 = base64::engine::general_purpose::STANDARD.encode(cred.as_bytes());
        format!("Proxy-Authorization: Basic {b64}\r\n")
    } else {
        String::new()
    };
    let req = format!(
        "CONNECT {target_host}:{target_port} HTTP/1.1\r\nHost: {target_host}:{target_port}\r\n{auth_hdr}\r\n"
    );
    timeout(dur, tcp.write_all(req.as_bytes()))
        .await
        .map_err(|_| "发送代理 CONNECT 超时".to_string())?
        .map_err(|e| format!("发送代理 CONNECT 失败: {e}"))?;

    let mut reader = BufReader::new(tcp);
    let mut status_line = String::new();
    timeout(dur, reader.read_line(&mut status_line))
        .await
        .map_err(|_| "读取代理响应超时".to_string())?
        .map_err(|e| format!("读取代理响应失败: {e}"))?;
    if !status_line.contains(" 200") {
        return Err(format!("代理服务器拒绝 CONNECT: {}", status_line.trim()));
    }
    let mut hdr = String::new();
    loop {
        hdr.clear();
        let n = timeout(dur, reader.read_line(&mut hdr))
            .await
            .map_err(|_| "读取代理响应头超时".to_string())?
            .map_err(|e| e.to_string())?;
        if n == 0 || hdr == "\r\n" || hdr == "\n" {
            break;
        }
    }
    Ok(reader.into_inner())
}

fn parse_pasv_addr(resp: &str, fallback_ip: IpAddr) -> Option<(IpAddr, u16)> {
    let l = resp.find('(')?;
    let r = resp[l + 1..].find(')')? + l + 1;
    let nums: Vec<u8> = resp[l + 1..r]
        .split(',')
        .filter_map(|p| p.trim().parse::<u8>().ok())
        .collect();
    if nums.len() != 6 {
        return None;
    }
    let port = ((nums[4] as u16) << 8) | (nums[5] as u16);
    let ip = if nums[0] == 0 && nums[1] == 0 && nums[2] == 0 && nums[3] == 0 {
        fallback_ip
    } else {
        IpAddr::V4(Ipv4Addr::new(nums[0], nums[1], nums[2], nums[3]))
    };
    Some((ip, port))
}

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

    // ---- AsyncVTable 任务桥接入口 ----

    pub fn connect_async(
        self: &Arc<Self>,
        host: String,
        user: String,
        pass: String,
        port: i32,
    ) -> i64 {
        self.spawn_void_task("FTP客户端.连接", move |me| async move {
            me.connect_impl(host, user, pass, port).await
        })
    }

    pub fn download_file_async(
        self: &Arc<Self>,
        remote: String,
        local: String,
        ascii: bool,
    ) -> i64 {
        self.spawn_void_task("FTP客户端.下载文件", move |me| async move {
            me.download_file_impl(remote, local, ascii).await
        })
    }

    pub fn upload_file_async(
        self: &Arc<Self>,
        local: String,
        remote: String,
        ascii: bool,
    ) -> i64 {
        self.spawn_void_task("FTP客户端.上传文件", move |me| async move {
            me.upload_file_impl(local, remote, ascii).await
        })
    }

    pub fn download_bytes_async(self: &Arc<Self>, remote: String) -> i64 {
        let Some(avt) = (unsafe { edk::host::async_vtable().as_ref() }) else {
            return 0;
        };
        let tid = unsafe { (avt.create_task)() };
        if tid <= 0 {
            return 0;
        }
        let me = Arc::clone(self);
        tokio_rt().spawn(async move {
            match me.download_bytes_impl(remote, false).await {
                Ok(bytes) => unsafe { (avt.complete_bin)(tid, bytes.as_ptr(), bytes.len()) },
                Err((code, msg)) => {
                    me.set_last_error(&msg);
                    unsafe { complete_async_error(avt, tid, code, &msg, "FTP客户端.下载字节集") };
                }
            }
        });
        tid
    }

    pub fn upload_bytes_async(self: &Arc<Self>, data: Vec<u8>, remote: String) -> i64 {
        self.spawn_void_task("FTP客户端.上传字节集", move |me| async move {
            me.upload_bytes_impl(data, remote, false).await
        })
    }

    pub fn delete_file_async(self: &Arc<Self>, remote: String) -> i64 {
        self.spawn_void_task("FTP客户端.删除文件", move |me| async move {
            let r = remote.trim().to_string();
            if r.is_empty() {
                return Err((400, "远端文件路径不能为空".to_string()));
            }
            me.simple_cmd_impl(format!("DELE {r}"), &[250]).await?;
            Ok(())
        })
    }

    pub fn rename_async(self: &Arc<Self>, old_path: String, new_name: String) -> i64 {
        self.spawn_void_task("FTP客户端.重命名", move |me| async move {
            me.rename_impl(old_path, new_name).await
        })
    }

    pub fn create_dir_async(self: &Arc<Self>, dir: String) -> i64 {
        self.spawn_void_task("FTP客户端.创建目录", move |me| async move {
            let d = dir.trim().to_string();
            if d.is_empty() {
                return Err((400, "目录路径不能为空".to_string()));
            }
            me.simple_cmd_impl(format!("MKD {d}"), &[257, 250]).await?;
            Ok(())
        })
    }

    pub fn remove_dir_async(self: &Arc<Self>, dir: String) -> i64 {
        self.spawn_void_task("FTP客户端.删除目录", move |me| async move {
            let d = dir.trim().to_string();
            if d.is_empty() {
                return Err((400, "目录路径不能为空".to_string()));
            }
            me.simple_cmd_impl(format!("RMD {d}"), &[250]).await?;
            Ok(())
        })
    }

    pub fn set_cwd_async(self: &Arc<Self>, dir: String) -> i64 {
        self.spawn_void_task("FTP客户端.置现行目录", move |me| async move {
            let d = dir.trim().to_string();
            if d.is_empty() {
                return Err((400, "目录路径不能为空".to_string()));
            }
            me.simple_cmd_impl(format!("CWD {d}"), &[250]).await?;
            Ok(())
        })
    }

    pub fn get_cwd_async(self: &Arc<Self>) -> i64 {
        let Some(avt) = (unsafe { edk::host::async_vtable().as_ref() }) else {
            return 0;
        };
        let tid = unsafe { (avt.create_task)() };
        if tid <= 0 {
            return 0;
        }
        let me = Arc::clone(self);
        tokio_rt().spawn(async move {
            match me.pwd_impl().await {
                Ok(dir) => unsafe { (avt.complete_text_utf8)(tid, dir.as_ptr(), dir.len()) },
                Err((code, msg)) => {
                    me.set_last_error(&msg);
                    unsafe { complete_async_error(avt, tid, code, &msg, "FTP客户端.取现行目录") };
                }
            }
        });
        tid
    }

    pub fn list_json_async(self: &Arc<Self>, pattern: String) -> i64 {
        let Some(avt) = (unsafe { edk::host::async_vtable().as_ref() }) else {
            return 0;
        };
        let tid = unsafe { (avt.create_task)() };
        if tid <= 0 {
            return 0;
        }
        let me = Arc::clone(self);
        tokio_rt().spawn(async move {
            match me.list_json_impl(pattern).await {
                Ok(val) => unsafe { complete_async_ok_json(avt, tid, &val) },
                Err((code, msg)) => {
                    me.set_last_error(&msg);
                    unsafe { complete_async_error(avt, tid, code, &msg, "FTP客户端.列目录JSON") };
                }
            }
        });
        tid
    }

    pub fn get_size_async(self: &Arc<Self>, remote: String) -> i64 {
        let Some(avt) = (unsafe { edk::host::async_vtable().as_ref() }) else {
            return 0;
        };
        let tid = unsafe { (avt.create_task)() };
        if tid <= 0 {
            return 0;
        }
        let me = Arc::clone(self);
        tokio_rt().spawn(async move {
            match me.size_impl(remote).await {
                Ok(sz) => unsafe { (avt.complete_i64)(tid, sz) },
                Err((code, msg)) => {
                    me.set_last_error(&msg);
                    unsafe { complete_async_error(avt, tid, code, &msg, "FTP客户端.取文件大小") };
                }
            }
        });
        tid
    }

    fn spawn_void_task<F, Fut>(self: &Arc<Self>, src: &'static str, work: F) -> i64
    where
        F: FnOnce(Arc<Self>) -> Fut + Send + 'static,
        Fut: std::future::Future<Output = Result<(), (i32, String)>> + Send + 'static,
    {
        let Some(avt) = (unsafe { edk::host::async_vtable().as_ref() }) else {
            return 0;
        };
        let tid = unsafe { (avt.create_task)() };
        if tid <= 0 {
            return 0;
        }
        let me = Arc::clone(self);
        let me_err = Arc::clone(self);
        tokio_rt().spawn(async move {
            match work(me).await {
                Ok(()) => unsafe { complete_async_ok_void(avt, tid) },
                Err((code, msg)) => {
                    me_err.set_last_error(&msg);
                    unsafe { complete_async_error(avt, tid, code, &msg, src) };
                }
            }
        });
        tid
    }
}

fn find_nth_field_end(s: &str, n: usize) -> Option<usize> {
    let bytes = s.as_bytes();
    let mut i = 0usize;
    let mut count = 0usize;
    while i < bytes.len() {
        while i < bytes.len() && bytes[i].is_ascii_whitespace() {
            i += 1;
        }
        if i >= bytes.len() {
            break;
        }
        while i < bytes.len() && !bytes[i].is_ascii_whitespace() {
            i += 1;
        }
        count += 1;
        if count == n {
            return Some(i);
        }
    }
    None
}

fn wildcard_match(pattern: &str, text: &str) -> bool {
    if pattern.is_empty() || pattern == "*" || pattern == "*.*" {
        return true;
    }
    let p: Vec<char> = pattern.to_lowercase().chars().collect();
    let t: Vec<char> = text.to_lowercase().chars().collect();
    let (mut pi, mut ti) = (0usize, 0usize);
    let (mut star_pi, mut star_ti) = (None, 0usize);
    while ti < t.len() {
        if pi < p.len() && (p[pi] == '?' || p[pi] == t[ti]) {
            pi += 1;
            ti += 1;
        } else if pi < p.len() && p[pi] == '*' {
            star_pi = Some(pi);
            pi += 1;
            star_ti = ti;
        } else if let Some(sp) = star_pi {
            pi = sp + 1;
            star_ti += 1;
            ti = star_ti;
        } else {
            return false;
        }
    }
    while pi < p.len() && p[pi] == '*' {
        pi += 1;
    }
    pi == p.len()
}

fn parse_month(s: &str) -> u32 {
    match s.to_ascii_lowercase().as_str() {
        "jan" => 1,
        "feb" => 2,
        "mar" => 3,
        "apr" => 4,
        "may" => 5,
        "jun" => 6,
        "jul" => 7,
        "aug" => 8,
        "sep" => 9,
        "oct" => 10,
        "nov" => 11,
        "dec" => 12,
        _ => 1,
    }
}

fn parse_list_item_json(line: &str, pattern: &str) -> Option<Value> {
    let trimmed = line.trim();
    if trimmed.is_empty() || trimmed.starts_with("total ") {
        return None;
    }
    let bytes = trimmed.as_bytes();
    if bytes.len() >= 10 && matches!(bytes[0], b'-' | b'd' | b'l' | b'c' | b'b') {
        let mut parts = trimmed.split_whitespace();
        let perms = parts.next()?;
        let _links = parts.next()?;
        let _owner = parts.next()?;
        let _group = parts.next()?;
        let size = parts.next()?.parse::<u64>().unwrap_or(0);
        let mon = parse_month(parts.next()?);
        let day = parts.next()?.parse::<u32>().unwrap_or(1);
        let ty = parts.next()?;
        let (yr, hr, mn) = if let Some((h, m)) = ty.split_once(':') {
            (
                Utc::now().year(),
                h.parse::<u32>().unwrap_or(0),
                m.parse::<u32>().unwrap_or(0),
            )
        } else {
            (ty.parse::<i32>().unwrap_or(Utc::now().year()), 0, 0)
        };
        let name_idx = find_nth_field_end(trimmed, 8)?;
        let mut name = trimmed[name_idx..].trim_start().to_string();
        if perms.starts_with('l') {
            if let Some((ln, _)) = name.split_once(" -> ") {
                name = ln.to_string();
            }
        }
        if name.is_empty() || name == "." || name == ".." || !wildcard_match(pattern, &name) {
            return None;
        }
        let is_dir = perms.starts_with('d');
        return Some(json!({
            "name": name,
            "is_dir": is_dir,
            "size": size,
            "mtime": format!("{yr:04}-{mon:02}-{day:02} {hr:02}:{mn:02}:00")
        }));
    }

    let parts: Vec<&str> = trimmed.split_whitespace().collect();
    if parts.len() >= 4 && parts[0].contains('-') {
        let dp: Vec<&str> = parts[0].split('-').collect();
        if dp.len() == 3 {
            let mon = dp[0].parse::<u32>().unwrap_or(1);
            let day = dp[1].parse::<u32>().unwrap_or(1);
            let mut yr = dp[2].parse::<i32>().unwrap_or(2000);
            if yr < 100 {
                yr += if yr >= 70 { 1900 } else { 2000 };
            }
            let is_dir = parts[2].eq_ignore_ascii_case("<DIR>");
            let size = if is_dir {
                0
            } else {
                parts[2].parse::<u64>().unwrap_or(0)
            };
            let name_idx = find_nth_field_end(trimmed, 3)?;
            let name = trimmed[name_idx..].trim_start().to_string();
            if name.is_empty() || name == "." || name == ".." || !wildcard_match(pattern, &name) {
                return None;
            }
            return Some(json!({
                "name": name,
                "is_dir": is_dir,
                "size": size,
                "mtime": format!("{yr:04}-{mon:02}-{day:02} 00:00:00")
            }));
        }
    }
    None
}

// Keep trait imports used only if needed
#[allow(dead_code)]
fn _assert_traits<T: AsyncRead + AsyncWrite + Unpin>() {}
