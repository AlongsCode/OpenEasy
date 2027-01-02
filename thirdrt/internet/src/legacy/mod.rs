//! 原版「互联网支持库」（`internet.fne` 槽位 `0..=24`）全局命令跨平台实现：
//! - 槽位 `0..=5`：SMTP 邮件发送（支持明文、465 隐式 TLS、STARTTLS、AUTH LOGIN/PLAIN、UTF-8 编码与 MIME 附件）
//! - 槽位 `6..=7`：全局代理设置（仅作用于原版 `HTTP读文件` 与 `连接FTP服务器`，不干扰现代 `HTTP客户端`）+ `HTTP读文件`
//! - 槽位 `8..=18`：FTP 客户端（见 `ftp` 子模块）
//! - 槽位 `19..=24`：拨号上网与在线检测（见 `ras` 子模块）

mod ftp;
mod ras;

pub use self::ftp::*;
pub use self::ras::*;

use std::fs;
use std::io::{self, BufRead, BufReader, Write};
use std::net::{SocketAddr, TcpStream, ToSocketAddrs};
use std::path::Path;
use std::sync::{Arc, Mutex, OnceLock, RwLock};
use std::time::Duration;

use base64::Engine as _;
use chrono::Utc;
use rustls::pki_types::ServerName;

use crate::runtime::tokio_rt;

// ============================================================================
// 0. 共享 TLS 配置 & 进程退出清理
// ============================================================================

fn legacy_tls_config() -> Arc<rustls::ClientConfig> {
    static CFG: OnceLock<Arc<rustls::ClientConfig>> = OnceLock::new();
    Arc::clone(CFG.get_or_init(|| {
        crate::runtime::ensure_rustls_provider();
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
pub(super) struct LegacyProxy {
    pub(super) server: String,
    pub(super) user: String,
    pub(super) pass: String,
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

pub(super) fn current_proxy() -> LegacyProxy {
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

pub(super) fn connect_tcp_with_timeout(host: &str, port: u16, timeout: Duration) -> io::Result<TcpStream> {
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

