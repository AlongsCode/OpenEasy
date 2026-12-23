//! 原版「互联网支持库」（`internet.fne` 槽位 `0..=24`）全局命令跨平台实现：
//! - 槽位 `0..=5`：SMTP 邮件发送（支持明文、465 隐式 TLS、STARTTLS、AUTH LOGIN/PLAIN、UTF-8 编码与 MIME 附件）
//! - 槽位 `6..=7`：全局代理设置（仅作用于原版 `HTTP读文件` 与 `连接FTP服务器`，不干扰现代 `HTTP客户端`）+ `HTTP读文件`
//! - 槽位 `8..=18`：FTP 客户端（支持主动 PORT / 被动 PASV、ASCII/二进制传输、目录增删改查与 Unix/DOS 目录列表通配解析）
//! - 槽位 `19..=24`：拨号上网（Windows 动态绑定 `rasapi32.dll` / `wininet.dll`，Linux 提供安全降级与网卡在线检测）

use std::fs::{self, File};
use std::io::{self, BufRead, BufReader, Read, Write};
use std::net::{IpAddr, SocketAddr, TcpListener, TcpStream, ToSocketAddrs};
use std::path::Path;
use std::sync::{Arc, Mutex, OnceLock, RwLock};
use std::time::Duration;

use base64::Engine as _;
use chrono::{Datelike, NaiveDate, NaiveDateTime, NaiveTime, Utc};
use edk::abi::*;
use rustls::pki_types::ServerName;

use crate::runtime::tokio_rt;

// ============================================================================
// 0. 共享 TLS 配置 & 进程退出清理
// ============================================================================

fn legacy_tls_config() -> Arc<rustls::ClientConfig> {
    static CFG: OnceLock<Arc<rustls::ClientConfig>> = OnceLock::new();
    Arc::clone(CFG.get_or_init(|| {
        let _ = rustls::crypto::ring::default_provider().install_default();
        let mut roots = rustls::RootCertStore::empty();
        roots.extend(webpki_roots::TLS_SERVER_ROOTS.iter().cloned());
        Arc::new(
            rustls::ClientConfig::builder()
                .with_root_certificates(roots)
                .with_no_client_auth(),
        )
    }))
}

pub fn shutdown() {
    disconnect_smtp_server();
    disconnect_ftp_server();
    ras_hang_up();
}

// ============================================================================
// 1. 全局代理（槽位 6）与 HTTP读文件（槽位 7）
// ============================================================================

#[derive(Clone, Default)]
struct LegacyProxy {
    server: String,
    user: String,
    pass: String,
}

static LEGACY_PROXY: OnceLock<RwLock<LegacyProxy>> = OnceLock::new();

fn proxy_lock() -> &'static RwLock<LegacyProxy> {
    LEGACY_PROXY.get_or_init(|| RwLock::new(LegacyProxy::default()))
}

pub fn set_proxy_name(server: Option<&str>, user: Option<&str>, pass: Option<&str>) {
    let srv = server.unwrap_or("").trim().to_string();
    let u = user.unwrap_or("").trim().to_string();
    let p = pass.unwrap_or("").to_string();
    if let Ok(mut g) = proxy_lock().write() {
        if srv.is_empty() {
            *g = LegacyProxy::default();
        } else {
            g.server = srv;
            g.user = u;
            g.pass = p;
        }
    }
}

fn current_proxy() -> LegacyProxy {
    proxy_lock()
        .read()
        .map(|g| g.clone())
        .unwrap_or_default()
}

pub fn get_http_file(raw_url: &str) -> Vec<u8> {
    let trimmed = raw_url.trim();
    if trimmed.is_empty() {
        return Vec::new();
    }
    let url = if trimmed.starts_with("http://") || trimmed.starts_with("https://") {
        trimmed.to_string()
    } else {
        format!("http://{trimmed}")
    };
    let proxy = current_proxy();

    tokio_rt().block_on(async move {
        let mut builder = reqwest::Client::builder()
            .timeout(Duration::from_secs(30))
            .connect_timeout(Duration::from_secs(15));

        if !proxy.server.is_empty() {
            let p_url = if proxy.server.contains("://") {
                proxy.server.clone()
            } else {
                format!("http://{}", proxy.server)
            };
            if let Ok(mut p) = reqwest::Proxy::all(&p_url) {
                if !proxy.user.is_empty() {
                    p = p.basic_auth(&proxy.user, &proxy.pass);
                }
                builder = builder.proxy(p);
            }
        } else {
            builder = builder.no_proxy();
        }

        let Ok(client) = builder.build() else {
            return Vec::new();
        };
        let Ok(resp) = client.get(&url).send().await else {
            return Vec::new();
        };
        if !resp.status().is_success() {
            return Vec::new();
        }
        resp.bytes().await.map(|b| b.to_vec()).unwrap_or_default()
    })
}

// ============================================================================
// 2. SMTP 邮件发送（槽位 0..=5）
// ============================================================================

enum SmtpStream {
    Plain(BufReader<TcpStream>),
    Tls(BufReader<rustls::StreamOwned<rustls::ClientConnection, TcpStream>>),
}

impl SmtpStream {
    fn read_line_str(&mut self, buf: &mut String) -> io::Result<usize> {
        buf.clear();
        match self {
            SmtpStream::Plain(r) => r.read_line(buf),
            SmtpStream::Tls(r) => r.read_line(buf),
        }
    }

    fn write_all_flush(&mut self, data: &[u8]) -> io::Result<()> {
        match self {
            SmtpStream::Plain(r) => {
                let s = r.get_mut();
                s.write_all(data)?;
                s.flush()
            }
            SmtpStream::Tls(r) => {
                let s = r.get_mut();
                s.write_all(data)?;
                s.flush()
            }
        }
    }

    fn read_reply(&mut self) -> io::Result<(u16, String)> {
        let mut full = String::new();
        let mut line = String::new();
        let mut code = 0u16;
        loop {
            let n = self.read_line_str(&mut line)?;
            if n == 0 {
                return Err(io::Error::new(io::ErrorKind::UnexpectedEof, "SMTP 连接意外断开"));
            }
            let trimmed = line.trim_end_matches(&['\r', '\n'][..]);
            if trimmed.len() >= 3 {
                if let Ok(c) = trimmed[..3].parse::<u16>() {
                    code = c;
                }
            }
            if !full.is_empty() {
                full.push('\n');
            }
            full.push_str(trimmed);
            // 多行响应以 "NNN-" 延续，末行以 "NNN " 或仅 3 位数字结束
            if trimmed.len() < 4 || trimmed.as_bytes()[3] != b'-' {
                break;
            }
        }
        Ok((code, full))
    }

    fn cmd(&mut self, line: &str) -> io::Result<(u16, String)> {
        let mut wire = Vec::with_capacity(line.len() + 2);
        wire.extend_from_slice(line.as_bytes());
        wire.extend_from_slice(b"\r\n");
        self.write_all_flush(&wire)?;
        self.read_reply()
    }

    fn upgrade_tls(self, host: &str) -> io::Result<Self> {
        let tcp = match self {
            SmtpStream::Plain(r) => r.into_inner(),
            SmtpStream::Tls(_) => return Ok(self),
        };
        let server_name = ServerName::try_from(host.to_string())
            .map_err(|_| io::Error::new(io::ErrorKind::InvalidInput, "无效的 SMTP 主机名"))?;
        let conn = rustls::ClientConnection::new(legacy_tls_config(), server_name)
            .map_err(|e| io::Error::new(io::ErrorKind::Other, e.to_string()))?;
        let tls = rustls::StreamOwned::new(conn, tcp);
        Ok(SmtpStream::Tls(BufReader::new(tls)))
    }
}

struct MailAttachment {
    filename: String,
    data: Vec<u8>,
}

#[derive(Default)]
struct SmtpState {
    conn: Option<SmtpStream>,
    attachments: Vec<MailAttachment>,
}

static SMTP_STATE: OnceLock<Mutex<SmtpState>> = OnceLock::new();

fn smtp_state() -> &'static Mutex<SmtpState> {
    SMTP_STATE.get_or_init(|| Mutex::new(SmtpState::default()))
}

fn connect_tcp_with_timeout(host: &str, port: u16, timeout: Duration) -> io::Result<TcpStream> {
    let addrs: Vec<SocketAddr> = (host, port).to_socket_addrs()?.collect();
    if addrs.is_empty() {
        return Err(io::Error::new(io::ErrorKind::NotFound, "无法解析主机地址"));
    }
    let mut last_err = io::Error::new(io::ErrorKind::TimedOut, "连接超时");
    for addr in addrs {
        match TcpStream::connect_timeout(&addr, timeout) {
            Ok(s) => {
                let _ = s.set_read_timeout(Some(timeout));
                let _ = s.set_write_timeout(Some(timeout));
                return Ok(s);
            }
            Err(e) => last_err = e,
        }
    }
    Err(last_err)
}

pub fn connect_smtp_server(
    host: &str,
    port: Option<i32>,
    user: Option<&str>,
    pass: Option<&str>,
    timeout_ms: Option<i32>,
) -> bool {
    let host = host.trim();
    if host.is_empty() {
        return false;
    }
    let port = port.unwrap_or(25).clamp(1, 65535) as u16;
    let user = user.unwrap_or("").trim();
    let pass = pass.unwrap_or("");
    let to_ms = timeout_ms.unwrap_or(2000);
    let timeout = Duration::from_millis(if to_ms <= 0 { 2000 } else { to_ms as u64 });

    // 先断开旧连接
    disconnect_smtp_server();

    let Ok(tcp) = connect_tcp_with_timeout(host, port, timeout) else {
        return false;
    };

    let mut stream = if port == 465 {
        match SmtpStream::Plain(BufReader::new(tcp)).upgrade_tls(host) {
            Ok(s) => s,
            Err(_) => return false,
        }
    } else {
        SmtpStream::Plain(BufReader::new(tcp))
    };

    // 1. 读 220 欢迎头
    let Ok((code, _)) = stream.read_reply() else {
        return false;
    };
    if code != 220 {
        return false;
    }

    // 2. EHLO / HELO
    let (ehlo_code, mut ehlo_resp) = match stream.cmd("EHLO localhost") {
        Ok(r) if r.0 == 250 => r,
        _ => match stream.cmd("HELO localhost") {
            Ok(r) if r.0 == 250 => r,
            _ => return false,
        },
    };
    if ehlo_code != 250 {
        return false;
    }

    // 3. 若支持 STARTTLS（非 465 端口），自动升级加密通道
    if matches!(stream, SmtpStream::Plain(_))
        && ehlo_resp.to_ascii_uppercase().contains("STARTTLS")
    {
        if let Ok((220, _)) = stream.cmd("STARTTLS") {
            match stream.upgrade_tls(host) {
                Ok(tls_stream) => {
                    stream = tls_stream;
                    if let Ok((250, resp2)) = stream.cmd("EHLO localhost") {
                        ehlo_resp = resp2;
                    } else {
                        return false;
                    }
                }
                Err(_) => return false,
            }
        }
    }

    // 4. 登录认证（若提供用户名）
    if !user.is_empty() {
        let upper = ehlo_resp.to_ascii_uppercase();
        let b64 = base64::engine::general_purpose::STANDARD;
        let authed = if upper.contains("PLAIN") && !upper.contains("LOGIN") {
            let mut raw = Vec::with_capacity(user.len() + pass.len() + 2);
            raw.push(0);
            raw.extend_from_slice(user.as_bytes());
            raw.push(0);
            raw.extend_from_slice(pass.as_bytes());
            matches!(
                stream.cmd(&format!("AUTH PLAIN {}", b64.encode(raw))),
                Ok((235, _))
            )
        } else {
            // 优先 AUTH LOGIN，失败再尝试 AUTH PLAIN
            let login_ok = matches!(stream.cmd("AUTH LOGIN"), Ok((334, _)))
                && matches!(stream.cmd(&b64.encode(user.as_bytes())), Ok((334, _)))
                && matches!(stream.cmd(&b64.encode(pass.as_bytes())), Ok((235, _)));
            if login_ok {
                true
            } else {
                let mut raw = Vec::with_capacity(user.len() + pass.len() + 2);
                raw.push(0);
                raw.extend_from_slice(user.as_bytes());
                raw.push(0);
                raw.extend_from_slice(pass.as_bytes());
                matches!(
                    stream.cmd(&format!("AUTH PLAIN {}", b64.encode(raw))),
                    Ok((235, _))
                )
            }
        };
        if !authed {
            return false;
        }
    }

    if let Ok(mut g) = smtp_state().lock() {
        g.conn = Some(stream);
        true
    } else {
        false
    }
}

pub fn disconnect_smtp_server() {
    if let Ok(mut g) = smtp_state().lock() {
        if let Some(mut conn) = g.conn.take() {
            let _ = conn.cmd("QUIT");
        }
    }
}

pub fn attach_file(path: &str) -> bool {
    let trimmed = path.trim();
    if trimmed.is_empty() {
        return false;
    }
    let Ok(data) = fs::read(trimmed) else {
        return false;
    };
    let filename = Path::new(trimmed)
        .file_name()
        .and_then(|s| s.to_str())
        .filter(|s| !s.is_empty())
        .unwrap_or("attachment.bin")
        .to_string();
    if let Ok(mut g) = smtp_state().lock() {
        g.attachments.push(MailAttachment { filename, data });
        true
    } else {
        false
    }
}

pub fn attach_data(data: &[u8], title: &str) -> bool {
    let filename = if title.trim().is_empty() {
        "attachment.bin".to_string()
    } else {
        title.trim().to_string()
    };
    if let Ok(mut g) = smtp_state().lock() {
        g.attachments.push(MailAttachment {
            filename,
            data: data.to_vec(),
        });
        true
    } else {
        false
    }
}

pub fn empty_attachment() {
    if let Ok(mut g) = smtp_state().lock() {
        g.attachments.clear();
    }
}

#[derive(Clone)]
struct ParsedEmail {
    display: String,
    addr: String,
}

fn parse_single_email(raw: &str) -> Option<ParsedEmail> {
    let s = raw.trim();
    if s.is_empty() {
        return None;
    }
    // 支持半角 <a@b> 与易语言文档中的全角 〈a@b〉 / ＜a@b＞
    let normalized = s
        .replace('〈', "<")
        .replace('〉', ">")
        .replace('＜', "<")
        .replace('＞', ">");
    if let (Some(l), Some(r)) = (normalized.find('<'), normalized.rfind('>')) {
        if r > l + 1 {
            let display = normalized[..l].trim().trim_matches('"').to_string();
            let addr = normalized[l + 1..r].trim().to_string();
            if addr.contains('@') {
                return Some(ParsedEmail { display, addr });
            }
        }
    }
    if normalized.contains('@') {
        Some(ParsedEmail {
            display: String::new(),
            addr: normalized,
        })
    } else {
        None
    }
}

fn parse_email_list(raw: &str) -> Vec<ParsedEmail> {
    raw.split(|c| c == ';' || c == ',' || c == '；' || c == '，')
        .filter_map(parse_single_email)
        .collect()
}

fn encode_rfc2047(s: &str) -> String {
    if s.is_ascii() && !s.contains('\r') && !s.contains('\n') {
        s.to_string()
    } else {
        let b64 = base64::engine::general_purpose::STANDARD.encode(s.as_bytes());
        format!("=?UTF-8?B?{b64}?=")
    }
}

fn format_mailbox(e: &ParsedEmail) -> String {
    if e.display.is_empty() {
        format!("<{}>", e.addr)
    } else {
        format!("{} <{}>", encode_rfc2047(&e.display), e.addr)
    }
}

fn format_mailbox_list(list: &[ParsedEmail]) -> String {
    list.iter()
        .map(format_mailbox)
        .collect::<Vec<_>>()
        .join(", ")
}

fn wrap_base64_76(data: &[u8]) -> String {
    let raw = base64::engine::general_purpose::STANDARD.encode(data);
    let mut out = String::with_capacity(raw.len() + raw.len() / 38 + 4);
    for chunk in raw.as_bytes().chunks(76) {
        if let Ok(s) = std::str::from_utf8(chunk) {
            out.push_str(s);
            out.push_str("\r\n");
        }
    }
    out
}

fn dot_stuff_smtp_data(msg: &str) -> Vec<u8> {
    let mut out = Vec::with_capacity(msg.len() + 16);
    for line in msg.split("\r\n") {
        if line.starts_with('.') {
            out.push(b'.');
        }
        out.extend_from_slice(line.as_bytes());
        out.extend_from_slice(b"\r\n");
    }
    out.extend_from_slice(b".\r\n");
    out
}

pub fn send_mail(
    subject: &str,
    body: &str,
    to: &str,
    cc: Option<&str>,
    bcc: Option<&str>,
    from: &str,
    reply_to: Option<&str>,
) -> String {
    let Some(from_parsed) = parse_single_email(from) else {
        return "发信人邮件地址无效".to_string();
    };
    let to_list = parse_email_list(to);
    let cc_list = cc.map(parse_email_list).unwrap_or_default();
    let bcc_list = bcc.map(parse_email_list).unwrap_or_default();
    if to_list.is_empty() && cc_list.is_empty() && bcc_list.is_empty() {
        return "收信人邮件地址为空或格式无效".to_string();
    }
    let reply_parsed = reply_to
        .and_then(parse_single_email)
        .unwrap_or_else(|| from_parsed.clone());

    let Ok(mut g) = smtp_state().lock() else {
        return "SMTP 状态锁异常".to_string();
    };
    let attachments: Vec<(String, Vec<u8>)> = g
        .attachments
        .iter()
        .map(|a| (a.filename.clone(), a.data.clone()))
        .collect();
    let Some(conn) = g.conn.as_mut() else {
        return "尚未连接发信服务器".to_string();
    };

    // MAIL FROM
    match conn.cmd(&format!("MAIL FROM:<{}>", from_parsed.addr)) {
        Ok((250, _)) => {}
        Ok((c, m)) => {
            let _ = conn.cmd("RSET");
            return format!("MAIL FROM 失败 ({c}): {m}");
        }
        Err(e) => return format!("发送 MAIL FROM 失败: {e}"),
    }

    // RCPT TO (to + cc + bcc)
    for rcpt in to_list.iter().chain(cc_list.iter()).chain(bcc_list.iter()) {
        match conn.cmd(&format!("RCPT TO:<{}>", rcpt.addr)) {
            Ok((250 | 251, _)) => {}
            Ok((c, m)) => {
                let _ = conn.cmd("RSET");
                return format!("RCPT TO <{}> 失败 ({c}): {m}", rcpt.addr);
            }
            Err(e) => return format!("发送 RCPT TO 失败: {e}"),
        }
    }

    // DATA
    match conn.cmd("DATA") {
        Ok((354, _)) => {}
        Ok((c, m)) => {
            let _ = conn.cmd("RSET");
            return format!("DATA 指令失败 ({c}): {m}");
        }
        Err(e) => return format!("发送 DATA 失败: {e}"),
    }

    // 构造 RFC 5322 + MIME 邮件内容
    let date_hdr = Utc::now().to_rfc2822();
    let msg_id = format!("<{}@easy.local>", uuid::Uuid::new_v4());
    let mut mime = String::new();
    mime.push_str(&format!("Date: {date_hdr}\r\n"));
    mime.push_str(&format!("Message-ID: {msg_id}\r\n"));
    mime.push_str(&format!("From: {}\r\n", format_mailbox(&from_parsed)));
    if !to_list.is_empty() {
        mime.push_str(&format!("To: {}\r\n", format_mailbox_list(&to_list)));
    }
    if !cc_list.is_empty() {
        mime.push_str(&format!("Cc: {}\r\n", format_mailbox_list(&cc_list)));
    }
    mime.push_str(&format!("Reply-To: {}\r\n", format_mailbox(&reply_parsed)));
    mime.push_str(&format!("Subject: {}\r\n", encode_rfc2047(subject)));
    mime.push_str("MIME-Version: 1.0\r\n");

    if attachments.is_empty() {
        mime.push_str("Content-Type: text/plain; charset=\"utf-8\"\r\n");
        mime.push_str("Content-Transfer-Encoding: base64\r\n\r\n");
        mime.push_str(&wrap_base64_76(body.as_bytes()));
    } else {
        let boundary = format!("----EasyMail_{}", uuid::Uuid::new_v4().simple());
        mime.push_str(&format!(
            "Content-Type: multipart/mixed; boundary=\"{boundary}\"\r\n\r\n"
        ));
        mime.push_str(&format!("--{boundary}\r\n"));
        mime.push_str("Content-Type: text/plain; charset=\"utf-8\"\r\n");
        mime.push_str("Content-Transfer-Encoding: base64\r\n\r\n");
        mime.push_str(&wrap_base64_76(body.as_bytes()));
        for (fname, data) in &attachments {
            let enc_name = encode_rfc2047(fname);
            mime.push_str(&format!("--{boundary}\r\n"));
            mime.push_str(&format!(
                "Content-Type: application/octet-stream; name=\"{enc_name}\"\r\n"
            ));
            mime.push_str(&format!(
                "Content-Disposition: attachment; filename=\"{enc_name}\"\r\n"
            ));
            mime.push_str("Content-Transfer-Encoding: base64\r\n\r\n");
            mime.push_str(&wrap_base64_76(data));
        }
        mime.push_str(&format!("--{boundary}--\r\n"));
    }

    let payload = dot_stuff_smtp_data(&mime);
    if let Err(e) = conn.write_all_flush(&payload) {
        return format!("写入邮件正文失败: {e}");
    }
    match conn.read_reply() {
        Ok((250, _)) => String::new(),
        Ok((c, m)) => format!("邮件投递失败 ({c}): {m}"),
        Err(e) => format!("读取发信响应失败: {e}"),
    }
}

// ============================================================================
// 3. FTP 客户端（槽位 8..=18）
// ============================================================================

struct FtpSession {
    ctrl: BufReader<TcpStream>,
    peer_ip: IpAddr,
    passive: bool,
    timeout: Duration,
}

impl FtpSession {
    fn read_reply(&mut self) -> io::Result<(u16, String)> {
        let mut full = String::new();
        let mut line = String::new();
        let mut first_code: Option<u16> = None;
        loop {
            line.clear();
            let n = self.ctrl.read_line(&mut line)?;
            if n == 0 {
                return Err(io::Error::new(io::ErrorKind::UnexpectedEof, "FTP 连接已断开"));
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
    }

    fn cmd(&mut self, line: &str) -> io::Result<(u16, String)> {
        let mut wire = Vec::with_capacity(line.len() + 2);
        wire.extend_from_slice(line.as_bytes());
        wire.extend_from_slice(b"\r\n");
        let s = self.ctrl.get_mut();
        s.write_all(&wire)?;
        s.flush()?;
        self.read_reply()
    }

    fn open_pasv(&mut self) -> io::Result<TcpStream> {
        let (code, msg) = self.cmd("PASV")?;
        if code != 227 {
            return Err(io::Error::new(io::ErrorKind::Other, msg));
        }
        let (ip, port) = parse_pasv_addr(&msg, self.peer_ip)
            .ok_or_else(|| io::Error::new(io::ErrorKind::InvalidData, "无法解析 PASV 地址"))?;
        let addr = SocketAddr::new(ip, port);
        let stream = TcpStream::connect_timeout(&addr, self.timeout)?;
        let _ = stream.set_read_timeout(Some(self.timeout));
        let _ = stream.set_write_timeout(Some(self.timeout));
        Ok(stream)
    }

    fn run_data_transfer<F, R>(&mut self, command: &str, transfer: F) -> io::Result<R>
    where
        F: FnOnce(TcpStream) -> io::Result<R>,
    {
        if self.passive {
            let data_stream = self.open_pasv()?;
            let (c1, m1) = self.cmd(command)?;
            if c1 != 150 && c1 != 125 {
                return Err(io::Error::new(io::ErrorKind::Other, m1));
            }
            let res = transfer(data_stream)?;
            let (c2, m2) = self.read_reply()?;
            if c2 != 226 && c2 != 250 {
                return Err(io::Error::new(io::ErrorKind::Other, m2));
            }
            return Ok(res);
        }

        // 主动 PORT 模式（若服务端拒绝 PORT 或 IPv6 则自动回退 PASV）
        let local_ip = self
            .ctrl
            .get_ref()
            .local_addr()
            .map(|a| a.ip())
            .unwrap_or(IpAddr::V4(std::net::Ipv4Addr::LOCALHOST));
        if let IpAddr::V4(v4) = local_ip {
            if let Ok(listener) = TcpListener::bind(SocketAddr::new(IpAddr::V4(v4), 0)) {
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
                    if let Ok((200, _)) = self.cmd(&port_cmd) {
                        let (c1, m1) = self.cmd(command)?;
                        if c1 != 150 && c1 != 125 {
                            return Err(io::Error::new(io::ErrorKind::Other, m1));
                        }
                        let (data_stream, _) = listener.accept()?;
                        let _ = data_stream.set_read_timeout(Some(self.timeout));
                        let _ = data_stream.set_write_timeout(Some(self.timeout));
                        let res = transfer(data_stream)?;
                        let (c2, m2) = self.read_reply()?;
                        if c2 != 226 && c2 != 250 {
                            return Err(io::Error::new(io::ErrorKind::Other, m2));
                        }
                        return Ok(res);
                    }
                }
            }
        }

        // 回退到被动 PASV
        let data_stream = self.open_pasv()?;
        let (c1, m1) = self.cmd(command)?;
        if c1 != 150 && c1 != 125 {
            return Err(io::Error::new(io::ErrorKind::Other, m1));
        }
        let res = transfer(data_stream)?;
        let (c2, m2) = self.read_reply()?;
        if c2 != 226 && c2 != 250 {
            return Err(io::Error::new(io::ErrorKind::Other, m2));
        }
        Ok(res)
    }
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
        IpAddr::V4(std::net::Ipv4Addr::new(nums[0], nums[1], nums[2], nums[3]))
    };
    Some((ip, port))
}

fn connect_via_http_proxy(
    proxy: &LegacyProxy,
    target_host: &str,
    target_port: u16,
    timeout: Duration,
) -> io::Result<TcpStream> {
    let proxy_spec = proxy.server.as_str();
    let stripped = proxy_spec
        .trim()
        .strip_prefix("http://")
        .or_else(|| proxy_spec.trim().strip_prefix("https://"))
        .unwrap_or(proxy_spec.trim());
    let stripped = stripped.split('/').next().unwrap_or(stripped);
    let (phost, pport) = match stripped.rsplit_once(':') {
        Some((h, p)) => (h, p.parse::<u16>().unwrap_or(8080)),
        None => (stripped, 8080),
    };
    let mut tcp = connect_tcp_with_timeout(phost, pport, timeout)?;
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
    tcp.write_all(req.as_bytes())?;
    tcp.flush()?;
    let mut reader = BufReader::new(tcp);
    let mut status_line = String::new();
    reader.read_line(&mut status_line)?;
    if !status_line.contains(" 200") {
        return Err(io::Error::new(io::ErrorKind::ConnectionRefused, status_line));
    }
    let mut hdr = String::new();
    loop {
        hdr.clear();
        let n = reader.read_line(&mut hdr)?;
        if n == 0 || hdr == "\r\n" || hdr == "\n" {
            break;
        }
    }
    Ok(reader.into_inner())
}

static FTP_STATE: OnceLock<Mutex<Option<FtpSession>>> = OnceLock::new();

fn ftp_state() -> &'static Mutex<Option<FtpSession>> {
    FTP_STATE.get_or_init(|| Mutex::new(None))
}

pub fn connect_ftp_server(
    host: &str,
    user: Option<&str>,
    pass: Option<&str>,
    port: Option<i32>,
    passive: Option<bool>,
) -> bool {
    let host = host.trim();
    if host.is_empty() {
        return false;
    }
    let user = user
        .map(|s| s.trim())
        .filter(|s| !s.is_empty())
        .unwrap_or("anonymous");
    let pass = pass.unwrap_or("");
    let port = port.unwrap_or(21).clamp(1, 65535) as u16;
    let passive = passive.unwrap_or(false);
    let timeout = Duration::from_secs(15);

    disconnect_ftp_server();

    let proxy = current_proxy();
    let tcp = if !proxy.server.is_empty() {
        match connect_via_http_proxy(&proxy, host, port, timeout) {
            Ok(s) => s,
            Err(_) => return false,
        }
    } else {
        match connect_tcp_with_timeout(host, port, timeout) {
            Ok(s) => s,
            Err(_) => return false,
        }
    };

    let peer_ip = tcp
        .peer_addr()
        .map(|a| a.ip())
        .unwrap_or(IpAddr::V4(std::net::Ipv4Addr::LOCALHOST));
    let mut sess = FtpSession {
        ctrl: BufReader::new(tcp),
        peer_ip,
        passive,
        timeout,
    };

    // 读 220 欢迎信息
    if !matches!(sess.read_reply(), Ok((220, _))) {
        return false;
    }

    // USER / PASS
    match sess.cmd(&format!("USER {user}")) {
        Ok((230, _)) => {}
        Ok((331, _)) => {
            if !matches!(sess.cmd(&format!("PASS {pass}")), Ok((230, _))) {
                return false;
            }
        }
        _ => return false,
    }

    let _ = sess.cmd("TYPE I");

    if let Ok(mut g) = ftp_state().lock() {
        *g = Some(sess);
        true
    } else {
        false
    }
}

pub fn disconnect_ftp_server() {
    if let Ok(mut g) = ftp_state().lock() {
        if let Some(mut sess) = g.take() {
            let _ = sess.cmd("QUIT");
        }
    }
}

pub fn get_ftp_file(remote: &str, local: &str, ascii: Option<bool>) -> bool {
    let remote = remote.trim();
    let local = local.trim();
    if remote.is_empty() || local.is_empty() {
        return false;
    }
    let Ok(mut g) = ftp_state().lock() else {
        return false;
    };
    let Some(sess) = g.as_mut() else {
        return false;
    };
    let mode = if ascii.unwrap_or(false) { "TYPE A" } else { "TYPE I" };
    if !matches!(sess.cmd(mode), Ok((200, _))) {
        return false;
    }
    sess.run_data_transfer(&format!("RETR {remote}"), |mut data_stream| {
        let mut file = File::create(local)?;
        io::copy(&mut data_stream, &mut file)?;
        file.flush()?;
        Ok(())
    })
    .is_ok()
}

pub fn put_ftp_file(local: &str, remote: &str, ascii: Option<bool>) -> bool {
    let local = local.trim();
    let remote = remote.trim();
    if local.is_empty() || remote.is_empty() {
        return false;
    }
    let Ok(bytes) = fs::read(local) else {
        return false;
    };
    let Ok(mut g) = ftp_state().lock() else {
        return false;
    };
    let Some(sess) = g.as_mut() else {
        return false;
    };
    let is_ascii = ascii.unwrap_or(false);
    let mode = if is_ascii { "TYPE A" } else { "TYPE I" };
    if !matches!(sess.cmd(mode), Ok((200, _))) {
        return false;
    }
    sess.run_data_transfer(&format!("STOR {remote}"), |mut data_stream| {
        if is_ascii {
            // 规范化为 CRLF
            let mut prev_cr = false;
            for &b in &bytes {
                if b == b'\n' && !prev_cr {
                    data_stream.write_all(b"\r\n")?;
                } else {
                    data_stream.write_all(&[b])?;
                }
                prev_cr = b == b'\r';
            }
        } else {
            data_stream.write_all(&bytes)?;
        }
        data_stream.flush()?;
        Ok(())
    })
    .is_ok()
}

pub fn delete_ftp_file(remote: &str) -> bool {
    let remote = remote.trim();
    if remote.is_empty() {
        return false;
    }
    let Ok(mut g) = ftp_state().lock() else {
        return false;
    };
    let Some(sess) = g.as_mut() else {
        return false;
    };
    matches!(sess.cmd(&format!("DELE {remote}")), Ok((250, _)))
}

pub fn rename_ftp_file(old_path: &str, new_name: &str) -> bool {
    let old_path = old_path.trim();
    let new_name = new_name.trim();
    if old_path.is_empty() || new_name.is_empty() {
        return false;
    }
    let Ok(mut g) = ftp_state().lock() else {
        return false;
    };
    let Some(sess) = g.as_mut() else {
        return false;
    };
    matches!(sess.cmd(&format!("RNFR {old_path}")), Ok((350, _)))
        && matches!(sess.cmd(&format!("RNTO {new_name}")), Ok((250, _)))
}

pub fn create_ftp_dir(dir: &str) -> bool {
    let dir = dir.trim();
    if dir.is_empty() {
        return false;
    }
    let Ok(mut g) = ftp_state().lock() else {
        return false;
    };
    let Some(sess) = g.as_mut() else {
        return false;
    };
    matches!(sess.cmd(&format!("MKD {dir}")), Ok((257 | 250, _)))
}

pub fn remove_ftp_dir(dir: &str) -> bool {
    let dir = dir.trim();
    if dir.is_empty() {
        return false;
    }
    let Ok(mut g) = ftp_state().lock() else {
        return false;
    };
    let Some(sess) = g.as_mut() else {
        return false;
    };
    matches!(sess.cmd(&format!("RMD {dir}")), Ok((250, _)))
}

pub fn set_current_ftp_dir(dir: &str) -> bool {
    let dir = dir.trim();
    if dir.is_empty() {
        return false;
    }
    let Ok(mut g) = ftp_state().lock() else {
        return false;
    };
    let Some(sess) = g.as_mut() else {
        return false;
    };
    matches!(sess.cmd(&format!("CWD {dir}")), Ok((250, _)))
}

pub fn get_current_ftp_dir() -> String {
    let Ok(mut g) = ftp_state().lock() else {
        return String::new();
    };
    let Some(sess) = g.as_mut() else {
        return String::new();
    };
    let Ok((257, msg)) = sess.cmd("PWD") else {
        return String::new();
    };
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
        return out;
    }
    String::new()
}

pub struct FtpEntry {
    pub name: String,
    pub attr: i32,
    pub size: i32,
    pub mtime_ole: f64,
}

fn ole_date_from_ymd_hms(year: i32, month: u32, day: u32, hour: u32, min: u32, sec: u32) -> f64 {
    let Some(date) = NaiveDate::from_ymd_opt(year, month, day) else {
        return 0.0;
    };
    let Some(time) = NaiveTime::from_hms_opt(hour, min, sec) else {
        return 0.0;
    };
    let dt = NaiveDateTime::new(date, time);
    let epoch = NaiveDate::from_ymd_opt(1899, 12, 30)
        .unwrap()
        .and_hms_opt(0, 0, 0)
        .unwrap();
    let secs = (dt - epoch).num_seconds();
    (secs as f64) / 86400.0
}

fn parse_month_en(s: &str) -> Option<u32> {
    match s.to_ascii_lowercase().as_str() {
        "jan" => Some(1),
        "feb" => Some(2),
        "mar" => Some(3),
        "apr" => Some(4),
        "may" => Some(5),
        "jun" => Some(6),
        "jul" => Some(7),
        "aug" => Some(8),
        "sep" => Some(9),
        "oct" => Some(10),
        "nov" => Some(11),
        "dec" => Some(12),
        _ => None,
    }
}

fn parse_ftp_list_line(line: &str) -> Option<FtpEntry> {
    let trimmed = line.trim();
    if trimmed.is_empty() || trimmed.starts_with("total ") {
        return None;
    }
    let bytes = trimmed.as_bytes();
    // 1. Unix `ls -l` 格式：drwxr-xr-x 2 user grp 4096 Dec 11 12:00 name
    if bytes.len() >= 10 && matches!(bytes[0], b'-' | b'd' | b'l' | b'c' | b'b') {
        let mut parts = trimmed.split_whitespace();
        let perms = parts.next()?;
        let _links = parts.next()?;
        let _owner = parts.next()?;
        let _group = parts.next()?;
        let size_str = parts.next()?;
        let mon_str = parts.next()?;
        let day_str = parts.next()?;
        let time_or_year = parts.next()?;

        let size = size_str.parse::<i64>().unwrap_or(0).clamp(0, i32::MAX as i64) as i32;
        let month = parse_month_en(mon_str).unwrap_or(1);
        let day = day_str.parse::<u32>().unwrap_or(1);
        let (year, hour, min) = if let Some((h, m)) = time_or_year.split_once(':') {
            (
                Utc::now().year(),
                h.parse::<u32>().unwrap_or(0),
                m.parse::<u32>().unwrap_or(0),
            )
        } else {
            (time_or_year.parse::<i32>().unwrap_or(Utc::now().year()), 0, 0)
        };

        // 保留文件名中的空格：从第 8 个字段之后截取
        let name_idx = find_nth_field_end(trimmed, 8)?;
        let mut name = trimmed[name_idx..].trim_start().to_string();
        if perms.starts_with('l') {
            if let Some((link_name, _)) = name.split_once(" -> ") {
                name = link_name.to_string();
            }
        }
        if name.is_empty() || name == "." || name == ".." {
            return None;
        }
        let mut attr = if perms.starts_with('d') { 16 } else { 32 };
        if name.starts_with('.') {
            attr |= 2;
        }
        if perms.len() >= 3 && perms.as_bytes()[2] == b'-' {
            attr |= 1;
        }
        return Some(FtpEntry {
            name,
            attr,
            size,
            mtime_ole: ole_date_from_ymd_hms(year, month, day, hour, min, 0),
        });
    }

    // 2. DOS/IIS 格式：12-11-26  12:00PM       <DIR>          dirname
    let parts: Vec<&str> = trimmed.split_whitespace().collect();
    if parts.len() >= 4 && parts[0].contains('-') {
        let dparts: Vec<&str> = parts[0].split('-').collect();
        if dparts.len() == 3 {
            let mon = dparts[0].parse::<u32>().unwrap_or(1);
            let day = dparts[1].parse::<u32>().unwrap_or(1);
            let mut yr = dparts[2].parse::<i32>().unwrap_or(2000);
            if yr < 100 {
                yr += if yr >= 70 { 1900 } else { 2000 };
            }
            let (mut hr, mn) = {
                let t = parts[1].to_ascii_uppercase();
                let is_pm = t.ends_with("PM");
                let is_am = t.ends_with("AM");
                let core = t.trim_end_matches("AM").trim_end_matches("PM");
                let (h, m) = core.split_once(':').unwrap_or(("0", "0"));
                let mut h = h.parse::<u32>().unwrap_or(0);
                let m = m.parse::<u32>().unwrap_or(0);
                if is_pm && h < 12 {
                    h += 12;
                } else if is_am && h == 12 {
                    h = 0;
                }
                (h, m)
            };
            if hr >= 24 {
                hr = 0;
            }
            let is_dir = parts[2].eq_ignore_ascii_case("<DIR>");
            let size = if is_dir {
                0
            } else {
                parts[2].parse::<i64>().unwrap_or(0).clamp(0, i32::MAX as i64) as i32
            };
            let name_idx = find_nth_field_end(trimmed, 3)?;
            let name = trimmed[name_idx..].trim_start().to_string();
            if name.is_empty() || name == "." || name == ".." {
                return None;
            }
            return Some(FtpEntry {
                name,
                attr: if is_dir { 16 } else { 32 },
                size,
                mtime_ole: ole_date_from_ymd_hms(yr, mon, day, hr, mn, 0),
            });
        }
    }
    None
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

pub fn list_ftp_dir(pattern: &str, attr_mask: i32) -> Vec<FtpEntry> {
    let Ok(mut g) = ftp_state().lock() else {
        return Vec::new();
    };
    let Some(sess) = g.as_mut() else {
        return Vec::new();
    };
    let _ = sess.cmd("TYPE A");

    let normalized = pattern.trim().replace('\\', "/");
    let (dir_arg, name_pat) = match normalized.rsplit_once('/') {
        Some((d, f)) => (
            if d.is_empty() { "/" } else { d },
            if f.is_empty() { "*" } else { f },
        ),
        None => ("", if normalized.is_empty() { "*" } else { normalized.as_str() }),
    };
    let list_cmd = if dir_arg.is_empty() {
        "LIST".to_string()
    } else {
        format!("LIST {dir_arg}")
    };

    let Ok(raw_list) = sess.run_data_transfer(&list_cmd, |mut data_stream| {
        let mut buf = Vec::new();
        data_stream.read_to_end(&mut buf)?;
        Ok(buf)
    }) else {
        return Vec::new();
    };

    let text = String::from_utf8_lossy(&raw_list);
    let mut out = Vec::new();
    for line in text.lines() {
        if let Some(entry) = parse_ftp_list_line(line) {
            if !wildcard_match(name_pat, &entry.name) {
                continue;
            }
            if attr_mask != 0 && (entry.attr & attr_mask) == 0 {
                continue;
            }
            out.push(entry);
        }
    }
    out
}

/// 安全释放易语言旧数组并写入新数组指针（兼容真实 `krnln` 与单测 mock 宿主）。
unsafe fn free_old_easy_array(old: *mut core::ffi::c_void, is_text: bool) {
    if old.is_null() {
        return;
    }
    if is_text {
        let arr = old as *const u8;
        let dims = i32::from_ne_bytes(core::ptr::read_unaligned(arr as *const [u8; 4]));
        if dims > 0 && dims <= 64 {
            let mut count = 1usize;
            for i in 0..dims as usize {
                let d = i32::from_ne_bytes(core::ptr::read_unaligned(
                    arr.add(4 + i * 4) as *const [u8; 4],
                ));
                if d <= 0 {
                    count = 0;
                    break;
                }
                count = count.saturating_mul(d as usize);
            }
            let slots = arr.add(4 + (dims as usize) * 4) as *const *mut core::ffi::c_void;
            for i in 0..count {
                let item = core::ptr::read_unaligned(slots.add(i));
                if !item.is_null() {
                    edk::host::free(item);
                }
            }
        }
    }
    edk::host::free(old);
}

pub fn write_byref_text_array(args: &[MDataInf], idx: usize, items: &[String]) {
    let Some(a) = args.get(idx) else { return };
    let slot = unsafe { core::ptr::read_unaligned(a as *const MDataInf) };
    if (slot.dt_data_type & !(DT_IS_VAR | DT_IS_ARY)) != SDT_TEXT {
        return;
    }
    unsafe {
        let pp = slot.value.pp_ary_data;
        if pp.is_null() {
            return;
        }
        free_old_easy_array(*pp, true);
        *pp = edk::host::clone_text_array(items);
    }
}

pub fn write_byref_i32_array(args: &[MDataInf], idx: usize, items: &[i32]) {
    let Some(a) = args.get(idx) else { return };
    let slot = unsafe { core::ptr::read_unaligned(a as *const MDataInf) };
    if (slot.dt_data_type & !(DT_IS_VAR | DT_IS_ARY)) != SDT_INT {
        return;
    }
    unsafe {
        let pp = slot.value.pp_ary_data;
        if pp.is_null() {
            return;
        }
        free_old_easy_array(*pp, false);
        *pp = edk::host::clone_array(items);
    }
}

pub fn write_byref_f64_array(args: &[MDataInf], idx: usize, items: &[f64]) {
    let Some(a) = args.get(idx) else { return };
    let slot = unsafe { core::ptr::read_unaligned(a as *const MDataInf) };
    let base = slot.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    if base != SDT_DATE_TIME && base != SDT_DOUBLE {
        return;
    }
    unsafe {
        let pp = slot.value.pp_ary_data;
        if pp.is_null() {
            return;
        }
        free_old_easy_array(*pp, false);
        *pp = edk::host::clone_array(items);
    }
}

// ============================================================================
// 4. 拨号上网与在线检测（槽位 19..=24）
// ============================================================================

#[cfg(windows)]
mod ras_win {
    use core::ffi::{c_char, c_void};
    use core::ptr;
    use std::sync::atomic::{AtomicUsize, Ordering};

    const RAS_MAX_ENTRY_NAME: usize = 256;
    const RAS_MAX_PHONE_NUMBER: usize = 128;
    const RAS_MAX_CALLBACK_NUMBER: usize = 128;
    const UNLEN: usize = 256;
    const PWLEN: usize = 256;
    const DNLEN: usize = 15;
    const ERROR_BUFFER_TOO_SMALL: u32 = 603;

    #[repr(C)]
    struct RasEntryNameW {
        dw_size: u32,
        sz_entry_name: [u16; RAS_MAX_ENTRY_NAME + 1],
        dw_flags: u32,
        sz_phonebook_path: [u16; 261],
    }

    #[repr(C)]
    struct RasDialParamsW {
        dw_size: u32,
        sz_entry_name: [u16; RAS_MAX_ENTRY_NAME + 1],
        sz_phone_number: [u16; RAS_MAX_PHONE_NUMBER + 1],
        sz_callback_number: [u16; RAS_MAX_CALLBACK_NUMBER + 1],
        sz_user_name: [u16; UNLEN + 1],
        sz_password: [u16; PWLEN + 1],
        sz_domain: [u16; DNLEN + 1],
        dw_sub_entry: u32,
        dw_callback_id: usize,
        dw_if_index: u32,
    }

    #[repr(C)]
    struct RasConnW {
        dw_size: u32,
        hrasconn: usize,
        sz_entry_name: [u16; RAS_MAX_ENTRY_NAME + 1],
        sz_device_type: [u16; 17],
        sz_device_name: [u16; 129],
        sz_phonebook: [u16; 260],
        dw_sub_entry: u32,
        guid_entry: [u8; 16],
        dw_flags: u32,
        luid: u64,
        guid_correlation_id: [u8; 16],
    }

    type FnRasEnumEntriesW = unsafe extern "system" fn(
        *const u16,
        *const u16,
        *mut RasEntryNameW,
        *mut u32,
        *mut u32,
    ) -> u32;
    type FnRasGetEntryDialParamsW =
        unsafe extern "system" fn(*const u16, *mut RasDialParamsW, *mut i32) -> u32;
    type FnRasDialW = unsafe extern "system" fn(
        *const c_void,
        *const u16,
        *mut RasDialParamsW,
        u32,
        *const c_void,
        *mut usize,
    ) -> u32;
    type FnRasHangUpW = unsafe extern "system" fn(usize) -> u32;
    type FnRasEnumConnectionsW =
        unsafe extern "system" fn(*mut RasConnW, *mut u32, *mut u32) -> u32;
    type FnInternetGetConnectedState = unsafe extern "system" fn(*mut u32, u32) -> i32;

    #[link(name = "kernel32")]
    extern "system" {
        fn LoadLibraryA(lp_lib_file_name: *const c_char) -> *mut c_void;
        fn GetProcAddress(h_module: *mut c_void, lp_proc_name: *const c_char) -> *mut c_void;
    }

    static ACTIVE_RAS_CONN: AtomicUsize = AtomicUsize::new(0);

    unsafe fn ras_proc(name: &[u8]) -> *mut c_void {
        let h = LoadLibraryA(b"rasapi32.dll\0".as_ptr() as *const c_char);
        if h.is_null() {
            return ptr::null_mut();
        }
        GetProcAddress(h, name.as_ptr() as *const c_char)
    }

    fn utf16_to_string(buf: &[u16]) -> String {
        let end = buf.iter().position(|&c| c == 0).unwrap_or(buf.len());
        String::from_utf16_lossy(&buf[..end])
    }

    fn write_utf16(dst: &mut [u16], s: &str) {
        dst.fill(0);
        let max_len = dst.len().saturating_sub(1);
        for (slot, ch) in dst.iter_mut().take(max_len).zip(s.encode_utf16()) {
            *slot = ch;
        }
    }

    fn enum_entries() -> Vec<String> {
        unsafe {
            let p = ras_proc(b"RasEnumEntriesW\0");
            if p.is_null() {
                return Vec::new();
            }
            let f: FnRasEnumEntriesW = core::mem::transmute(p);
            let mut cb = core::mem::size_of::<RasEntryNameW>() as u32;
            let mut count = 0u32;
            let mut first: RasEntryNameW = core::mem::zeroed();
            first.dw_size = cb;
            let ret = f(ptr::null(), ptr::null(), &mut first, &mut cb, &mut count);
            if ret == 0 {
                if count == 0 {
                    return Vec::new();
                }
                return vec![utf16_to_string(&first.sz_entry_name)];
            }
            if ret != ERROR_BUFFER_TOO_SMALL || cb == 0 {
                return Vec::new();
            }
            let entry_sz = core::mem::size_of::<RasEntryNameW>();
            let n = ((cb as usize) + entry_sz - 1) / entry_sz;
            let mut buf: Vec<RasEntryNameW> = (0..n)
                .map(|_| {
                    let mut e: RasEntryNameW = core::mem::zeroed();
                    e.dw_size = entry_sz as u32;
                    e
                })
                .collect();
            let mut cb2 = (n * entry_sz) as u32;
            let mut count2 = 0u32;
            if f(ptr::null(), ptr::null(), buf.as_mut_ptr(), &mut cb2, &mut count2) != 0 {
                return Vec::new();
            }
            buf.into_iter()
                .take(count2 as usize)
                .map(|e| utf16_to_string(&e.sz_entry_name))
                .collect()
        }
    }

    pub fn get_entries_count() -> i32 {
        enum_entries().len() as i32
    }

    pub fn get_entry_name(idx: i32) -> String {
        if idx < 0 {
            return String::new();
        }
        enum_entries()
            .into_iter()
            .nth(idx as usize)
            .unwrap_or_default()
    }

    pub fn get_user_name(idx: i32) -> String {
        let name = get_entry_name(idx);
        if name.is_empty() {
            return String::new();
        }
        unsafe {
            let p = ras_proc(b"RasGetEntryDialParamsW\0");
            if p.is_null() {
                return String::new();
            }
            let f: FnRasGetEntryDialParamsW = core::mem::transmute(p);
            let mut params: RasDialParamsW = core::mem::zeroed();
            params.dw_size = core::mem::size_of::<RasDialParamsW>() as u32;
            write_utf16(&mut params.sz_entry_name, &name);
            let mut has_pass = 0i32;
            if f(ptr::null(), &mut params, &mut has_pass) != 0 {
                return String::new();
            }
            utf16_to_string(&params.sz_user_name)
        }
    }

    pub fn ras_dial(phone: &str, user: &str, pass: &str, _wait: bool) -> bool {
        let phone = phone.trim();
        if phone.is_empty() {
            return false;
        }
        unsafe {
            let p = ras_proc(b"RasDialW\0");
            if p.is_null() {
                return false;
            }
            let f: FnRasDialW = core::mem::transmute(p);
            let mut params: RasDialParamsW = core::mem::zeroed();
            params.dw_size = core::mem::size_of::<RasDialParamsW>() as u32;
            if let Some(rest) = phone.strip_prefix('@') {
                if let Ok(idx) = rest.trim().parse::<i32>() {
                    let entry = get_entry_name(idx);
                    if entry.is_empty() {
                        return false;
                    }
                    write_utf16(&mut params.sz_entry_name, &entry);
                } else {
                    write_utf16(&mut params.sz_phone_number, phone);
                }
            } else {
                write_utf16(&mut params.sz_phone_number, phone);
            }
            write_utf16(&mut params.sz_user_name, user);
            write_utf16(&mut params.sz_password, pass);
            let mut hconn: usize = 0;
            let ret = f(ptr::null(), ptr::null(), &mut params, 0, ptr::null(), &mut hconn);
            if ret == 0 {
                ACTIVE_RAS_CONN.store(hconn, Ordering::Release);
                true
            } else {
                if hconn != 0 {
                    let p_hang = ras_proc(b"RasHangUpW\0");
                    if !p_hang.is_null() {
                        let fh: FnRasHangUpW = core::mem::transmute(p_hang);
                        let _ = fh(hconn);
                    }
                }
                false
            }
        }
    }

    pub fn is_online() -> bool {
        if ACTIVE_RAS_CONN.load(Ordering::Acquire) != 0 {
            return true;
        }
        unsafe {
            let h = LoadLibraryA(b"wininet.dll\0".as_ptr() as *const c_char);
            if !h.is_null() {
                let p = GetProcAddress(h, b"InternetGetConnectedState\0".as_ptr() as *const c_char);
                if !p.is_null() {
                    let f: FnInternetGetConnectedState = core::mem::transmute(p);
                    let mut flags = 0u32;
                    return f(&mut flags, 0) != 0;
                }
            }
        }
        false
    }

    pub fn ras_hang_up() {
        unsafe {
            let p_hang = ras_proc(b"RasHangUpW\0");
            if p_hang.is_null() {
                return;
            }
            let fh: FnRasHangUpW = core::mem::transmute(p_hang);
            let cur = ACTIVE_RAS_CONN.swap(0, Ordering::AcqRel);
            if cur != 0 {
                let _ = fh(cur);
                return;
            }
            let p_enum = ras_proc(b"RasEnumConnectionsW\0");
            if p_enum.is_null() {
                return;
            }
            let fe: FnRasEnumConnectionsW = core::mem::transmute(p_enum);
            let mut conn: RasConnW = core::mem::zeroed();
            conn.dw_size = core::mem::size_of::<RasConnW>() as u32;
            let mut cb = conn.dw_size;
            let mut count = 0u32;
            if fe(&mut conn, &mut cb, &mut count) == 0 && count > 0 && conn.hrasconn != 0 {
                let _ = fh(conn.hrasconn);
            }
        }
    }
}

#[cfg(not(windows))]
mod ras_unix {
    use std::fs;

    pub fn get_entries_count() -> i32 {
        0
    }
    pub fn get_entry_name(_idx: i32) -> String {
        String::new()
    }
    pub fn get_user_name(_idx: i32) -> String {
        String::new()
    }
    pub fn ras_dial(_phone: &str, _user: &str, _pass: &str, _wait: bool) -> bool {
        false
    }
    pub fn is_online() -> bool {
        if let Ok(entries) = fs::read_dir("/sys/class/net") {
            for ent in entries.flatten() {
                let name = ent.file_name();
                if name == "lo" {
                    continue;
                }
                if let Ok(st) = fs::read_to_string(ent.path().join("operstate")) {
                    if st.trim().eq_ignore_ascii_case("up") {
                        return true;
                    }
                }
            }
        }
        false
    }
    pub fn ras_hang_up() {}
}

pub fn get_entries_count() -> i32 {
    #[cfg(windows)]
    {
        ras_win::get_entries_count()
    }
    #[cfg(not(windows))]
    {
        ras_unix::get_entries_count()
    }
}

pub fn get_entry_name(idx: i32) -> String {
    #[cfg(windows)]
    {
        ras_win::get_entry_name(idx)
    }
    #[cfg(not(windows))]
    {
        ras_unix::get_entry_name(idx)
    }
}

pub fn get_user_name(idx: i32) -> String {
    #[cfg(windows)]
    {
        ras_win::get_user_name(idx)
    }
    #[cfg(not(windows))]
    {
        ras_unix::get_user_name(idx)
    }
}

pub fn ras_dial(phone: &str, user: &str, pass: &str, wait: bool) -> bool {
    #[cfg(windows)]
    {
        ras_win::ras_dial(phone, user, pass, wait)
    }
    #[cfg(not(windows))]
    {
        ras_unix::ras_dial(phone, user, pass, wait)
    }
}

pub fn is_online() -> bool {
    #[cfg(windows)]
    {
        ras_win::is_online()
    }
    #[cfg(not(windows))]
    {
        ras_unix::is_online()
    }
}

pub fn ras_hang_up() {
    #[cfg(windows)]
    {
        ras_win::ras_hang_up()
    }
    #[cfg(not(windows))]
    {
        ras_unix::ras_hang_up()
    }
}
