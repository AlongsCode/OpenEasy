//! Tokio 异步 SMTP 邮件客户端（邮件客户端）。

use std::path::Path;
use std::sync::atomic::{AtomicBool, AtomicI32, Ordering};
use std::sync::{Arc, Mutex, RwLock};
use std::time::Duration;

use base64::Engine as _;
use chrono::Utc;
use rustls::pki_types::ServerName;
use tokio::io::{AsyncBufReadExt, AsyncWriteExt, BufReader};
use tokio::net::TcpStream;
use tokio::sync::Mutex as AsyncMutex;
use tokio::time::timeout;
use tokio_rustls::client::TlsStream;
use tokio_rustls::TlsConnector;

use crate::runtime::{
    build_tls_client_config, complete_async_error, complete_async_ok_void, tokio_rt,
};

/// TLS 模式：0=自动(465隐式TLS，其余支持STARTTLS则升级)，1=强制STARTTLS，2=隐式TLS，3=纯明文
pub const TLS_AUTO: i32 = 0;
pub const TLS_STARTTLS: i32 = 1;
pub const TLS_IMPLICIT: i32 = 2;
pub const TLS_PLAIN: i32 = 3;

enum AsyncSmtpStream {
    Plain(BufReader<TcpStream>),
    Tls(BufReader<TlsStream<TcpStream>>),
}

impl AsyncSmtpStream {
    async fn read_line_str(&mut self, buf: &mut String) -> Result<usize, String> {
        buf.clear();
        match self {
            AsyncSmtpStream::Plain(r) => r.read_line(buf).await.map_err(|e| e.to_string()),
            AsyncSmtpStream::Tls(r) => r.read_line(buf).await.map_err(|e| e.to_string()),
        }
    }

    async fn write_all_flush(&mut self, data: &[u8]) -> Result<(), String> {
        match self {
            AsyncSmtpStream::Plain(r) => {
                let s = r.get_mut();
                s.write_all(data).await.map_err(|e| e.to_string())?;
                s.flush().await.map_err(|e| e.to_string())
            }
            AsyncSmtpStream::Tls(r) => {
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
            let mut code = 0u16;
            loop {
                let n = self.read_line_str(&mut line).await?;
                if n == 0 {
                    return Err("SMTP 连接意外断开".to_string());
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
                if trimmed.len() < 4 || trimmed.as_bytes()[3] != b'-' {
                    break;
                }
            }
            Ok((code, full))
        })
        .await
        .map_err(|_| "SMTP 等待响应超时".to_string())?
    }

    async fn cmd(&mut self, line: &str, dur: Duration) -> Result<(u16, String), String> {
        let mut wire = Vec::with_capacity(line.len() + 2);
        wire.extend_from_slice(line.as_bytes());
        wire.extend_from_slice(b"\r\n");
        timeout(dur, self.write_all_flush(&wire))
            .await
            .map_err(|_| "SMTP 发送指令超时".to_string())??;
        self.read_reply(dur).await
    }

    async fn upgrade_tls(
        self,
        host: &str,
        insecure: bool,
        dur: Duration,
    ) -> Result<Self, String> {
        let tcp = match self {
            AsyncSmtpStream::Plain(r) => r.into_inner(),
            AsyncSmtpStream::Tls(_) => return Ok(self),
        };
        let sni = ServerName::try_from(host.to_string())
            .map_err(|_| format!("无效的 SMTP 主机名: {host}"))?;
        let connector = TlsConnector::from(build_tls_client_config(insecure));
        let tls = timeout(dur, connector.connect(sni, tcp))
            .await
            .map_err(|_| "SMTP TLS 握手超时".to_string())?
            .map_err(|e| format!("SMTP TLS 握手失败: {e}"))?;
        Ok(AsyncSmtpStream::Tls(BufReader::new(tls)))
    }
}

#[derive(Clone)]
struct Attachment {
    filename: String,
    data: Vec<u8>,
}

pub struct SmtpClientInner {
    conn: AsyncMutex<Option<AsyncSmtpStream>>,
    connected: AtomicBool,
    timeout_ms: AtomicI32,
    tls_mode: AtomicI32,
    insecure_tls: AtomicBool,
    attachments: Mutex<Vec<Attachment>>,
    last_error: RwLock<String>,
}

impl SmtpClientInner {
    pub fn new() -> Self {
        Self {
            conn: AsyncMutex::new(None),
            connected: AtomicBool::new(false),
            timeout_ms: AtomicI32::new(15_000),
            tls_mode: AtomicI32::new(TLS_AUTO),
            insecure_tls: AtomicBool::new(false),
            attachments: Mutex::new(Vec::new()),
            last_error: RwLock::new(String::new()),
        }
    }

    pub fn set_timeout(&self, ms: i32) {
        self.timeout_ms.store(ms.clamp(500, 300_000), Ordering::Release);
    }

    pub fn set_tls_mode(&self, mode: i32) {
        self.tls_mode.store(mode.clamp(0, 3), Ordering::Release);
    }

    pub fn set_insecure_tls(&self, insecure: bool) {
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

    pub fn add_attachment_file(&self, path: &str) -> bool {
        let trimmed = path.trim();
        if trimmed.is_empty() {
            self.set_last_error("附件文件路径为空");
            return false;
        }
        match std::fs::read(trimmed) {
            Ok(data) => {
                let filename = Path::new(trimmed)
                    .file_name()
                    .and_then(|s| s.to_str())
                    .filter(|s| !s.is_empty())
                    .unwrap_or("attachment.bin")
                    .to_string();
                if let Ok(mut g) = self.attachments.lock() {
                    g.push(Attachment { filename, data });
                    true
                } else {
                    false
                }
            }
            Err(e) => {
                self.set_last_error(&format!("读取附件文件失败: {e}"));
                false
            }
        }
    }

    pub fn add_attachment_data(&self, data: &[u8], filename: &str) -> bool {
        let name = if filename.trim().is_empty() {
            "attachment.bin".to_string()
        } else {
            filename.trim().to_string()
        };
        if let Ok(mut g) = self.attachments.lock() {
            g.push(Attachment {
                filename: name,
                data: data.to_vec(),
            });
            true
        } else {
            false
        }
    }

    pub fn clear_attachments(&self) {
        if let Ok(mut g) = self.attachments.lock() {
            g.clear();
        }
    }

    pub async fn connect_impl(
        &self,
        host: String,
        port: i32,
        user: String,
        pass: String,
    ) -> Result<(), (i32, String)> {
        let host = host.trim().to_string();
        if host.is_empty() {
            return Err((400, "SMTP 服务器地址不能为空".to_string()));
        }
        let port = port.clamp(1, 65535) as u16;
        let dur = Duration::from_millis(self.timeout_ms.load(Ordering::Acquire).max(500) as u64);
        let tls_mode = self.tls_mode.load(Ordering::Acquire);
        let insecure = self.insecure_tls.load(Ordering::Acquire);

        // 先断开旧连接
        self.disconnect_impl().await;

        let tcp = timeout(dur, TcpStream::connect((host.as_str(), port)))
            .await
            .map_err(|_| (408, format!("连接 SMTP 服务器 {host}:{port} 超时")))?
            .map_err(|e| (503, format!("连接 SMTP 服务器 {host}:{port} 失败: {e}")))?;

        let use_implicit_tls = tls_mode == TLS_IMPLICIT || (tls_mode == TLS_AUTO && port == 465);
        let mut stream = if use_implicit_tls {
            AsyncSmtpStream::Plain(BufReader::new(tcp))
                .upgrade_tls(&host, insecure, dur)
                .await
                .map_err(|e| (502, e))?
        } else {
            AsyncSmtpStream::Plain(BufReader::new(tcp))
        };

        let (c0, m0) = stream.read_reply(dur).await.map_err(|e| (502, e))?;
        if c0 != 220 {
            return Err((c0 as i32, format!("SMTP 服务器拒绝连接: {m0}")));
        }

        let (ehlo_code, mut ehlo_resp) = match stream.cmd("EHLO localhost", dur).await {
            Ok(r) if r.0 == 250 => r,
            _ => stream
                .cmd("HELO localhost", dur)
                .await
                .map_err(|e| (502, e))?,
        };
        if ehlo_code != 250 {
            return Err((ehlo_code as i32, format!("SMTP EHLO/HELO 失败: {ehlo_resp}")));
        }

        let server_has_starttls = ehlo_resp.to_ascii_uppercase().contains("STARTTLS");
        if matches!(stream, AsyncSmtpStream::Plain(_))
            && (tls_mode == TLS_STARTTLS || (tls_mode == TLS_AUTO && server_has_starttls))
        {
            if !server_has_starttls && tls_mode == TLS_STARTTLS {
                return Err((500, "SMTP 服务器不支持 STARTTLS".to_string()));
            }
            let (sc, sm) = stream.cmd("STARTTLS", dur).await.map_err(|e| (502, e))?;
            if sc != 220 {
                return Err((sc as i32, format!("SMTP STARTTLS 失败: {sm}")));
            }
            stream = stream
                .upgrade_tls(&host, insecure, dur)
                .await
                .map_err(|e| (502, e))?;
            let (ec2, er2) = stream.cmd("EHLO localhost", dur).await.map_err(|e| (502, e))?;
            if ec2 != 250 {
                return Err((ec2 as i32, format!("TLS 升级后 EHLO 失败: {er2}")));
            }
            ehlo_resp = er2;
        }

        let user = user.trim();
        if !user.is_empty() {
            let upper = ehlo_resp.to_ascii_uppercase();
            let b64 = base64::engine::general_purpose::STANDARD;
            let auth_res = if upper.contains("PLAIN") && !upper.contains("LOGIN") {
                let mut raw = Vec::with_capacity(user.len() + pass.len() + 2);
                raw.push(0);
                raw.extend_from_slice(user.as_bytes());
                raw.push(0);
                raw.extend_from_slice(pass.as_bytes());
                stream
                    .cmd(&format!("AUTH PLAIN {}", b64.encode(raw)), dur)
                    .await
            } else {
                match stream.cmd("AUTH LOGIN", dur).await {
                    Ok((334, _)) => {
                        match stream.cmd(&b64.encode(user.as_bytes()), dur).await {
                            Ok((334, _)) => stream.cmd(&b64.encode(pass.as_bytes()), dur).await,
                            other => other,
                        }
                    }
                    _ => {
                        let mut raw = Vec::with_capacity(user.len() + pass.len() + 2);
                        raw.push(0);
                        raw.extend_from_slice(user.as_bytes());
                        raw.push(0);
                        raw.extend_from_slice(pass.as_bytes());
                        stream
                            .cmd(&format!("AUTH PLAIN {}", b64.encode(raw)), dur)
                            .await
                    }
                }
            };
            match auth_res {
                Ok((235, _)) => {}
                Ok((c, m)) => return Err((401, format!("SMTP 登录认证失败 ({c}): {m}"))),
                Err(e) => return Err((401, format!("SMTP 登录认证异常: {e}"))),
            }
        }

        let mut g = self.conn.lock().await;
        *g = Some(stream);
        self.connected.store(true, Ordering::Release);
        self.set_last_error("");
        Ok(())
    }

    pub async fn disconnect_impl(&self) {
        let mut g = self.conn.lock().await;
        if let Some(mut s) = g.take() {
            let _ = s.cmd("QUIT", Duration::from_secs(2)).await;
        }
        self.connected.store(false, Ordering::Release);
    }

    pub fn disconnect_sync(&self) {
        let _ = tokio_rt().block_on(self.disconnect_impl());
    }

    pub async fn send_impl(
        &self,
        subject: String,
        body: String,
        to: String,
        from: String,
        cc: String,
        bcc: String,
        reply_to: String,
        is_html: bool,
    ) -> Result<(), (i32, String)> {
        let Some(from_p) = parse_single_email(&from) else {
            return Err((400, "发信人邮件地址无效".to_string()));
        };
        let to_list = parse_email_list(&to);
        let cc_list = parse_email_list(&cc);
        let bcc_list = parse_email_list(&bcc);
        if to_list.is_empty() && cc_list.is_empty() && bcc_list.is_empty() {
            return Err((400, "收信人邮件地址为空或格式无效".to_string()));
        }
        let reply_p = parse_single_email(&reply_to).unwrap_or_else(|| from_p.clone());

        let attachments = self
            .attachments
            .lock()
            .map(|g| g.clone())
            .unwrap_or_default();
        let dur = Duration::from_millis(self.timeout_ms.load(Ordering::Acquire).max(500) as u64);

        let mut g = self.conn.lock().await;
        let Some(conn) = g.as_mut() else {
            return Err((503, "邮件客户端尚未连接发信服务器".to_string()));
        };

        match conn.cmd(&format!("MAIL FROM:<{}>", from_p.addr), dur).await {
            Ok((250, _)) => {}
            Ok((c, m)) => {
                let _ = conn.cmd("RSET", dur).await;
                return Err((c as i32, format!("MAIL FROM 失败 ({c}): {m}")));
            }
            Err(e) => {
                self.connected.store(false, Ordering::Release);
                *g = None;
                return Err((502, e));
            }
        }

        for rcpt in to_list.iter().chain(cc_list.iter()).chain(bcc_list.iter()) {
            match conn.cmd(&format!("RCPT TO:<{}>", rcpt.addr), dur).await {
                Ok((250 | 251, _)) => {}
                Ok((c, m)) => {
                    let _ = conn.cmd("RSET", dur).await;
                    return Err((c as i32, format!("RCPT TO <{}> 失败 ({c}): {m}", rcpt.addr)));
                }
                Err(e) => {
                    self.connected.store(false, Ordering::Release);
                    *g = None;
                    return Err((502, e));
                }
            }
        }

        match conn.cmd("DATA", dur).await {
            Ok((354, _)) => {}
            Ok((c, m)) => {
                let _ = conn.cmd("RSET", dur).await;
                return Err((c as i32, format!("DATA 失败 ({c}): {m}")));
            }
            Err(e) => {
                self.connected.store(false, Ordering::Release);
                *g = None;
                return Err((502, e));
            }
        }

        let mime = build_mime_message(
            &from_p,
            &to_list,
            &cc_list,
            &reply_p,
            &subject,
            &body,
            is_html,
            &attachments,
        );
        let payload = dot_stuff(&mime);
        if let Err(e) = timeout(dur, conn.write_all_flush(&payload))
            .await
            .map_err(|_| "写入邮件正文超时".to_string())
            .and_then(|r| r)
        {
            self.connected.store(false, Ordering::Release);
            *g = None;
            return Err((502, e));
        }

        match conn.read_reply(dur).await {
            Ok((250, _)) => {
                self.set_last_error("");
                Ok(())
            }
            Ok((c, m)) => Err((c as i32, format!("邮件投递失败 ({c}): {m}"))),
            Err(e) => {
                self.connected.store(false, Ordering::Release);
                *g = None;
                Err((502, e))
            }
        }
    }

    pub fn connect_async(
        self: &Arc<Self>,
        host: String,
        port: i32,
        user: String,
        pass: String,
    ) -> i64 {
        let Some(avt) = (unsafe { edk::host::async_vtable().as_ref() }) else {
            return 0;
        };
        let tid = unsafe { (avt.create_task)() };
        if tid <= 0 {
            return 0;
        }
        let me = Arc::clone(self);
        tokio_rt().spawn(async move {
            match me.connect_impl(host, port, user, pass).await {
                Ok(()) => unsafe { complete_async_ok_void(avt, tid) },
                Err((code, msg)) => {
                    me.set_last_error(&msg);
                    unsafe { complete_async_error(avt, tid, code, &msg, "邮件客户端.连接") };
                }
            }
        });
        tid
    }

    pub fn send_async(
        self: &Arc<Self>,
        subject: String,
        body: String,
        to: String,
        from: String,
        cc: String,
        bcc: String,
        reply_to: String,
        is_html: bool,
    ) -> i64 {
        let Some(avt) = (unsafe { edk::host::async_vtable().as_ref() }) else {
            return 0;
        };
        let tid = unsafe { (avt.create_task)() };
        if tid <= 0 {
            return 0;
        }
        let me = Arc::clone(self);
        tokio_rt().spawn(async move {
            match me
                .send_impl(subject, body, to, from, cc, bcc, reply_to, is_html)
                .await
            {
                Ok(()) => unsafe { complete_async_ok_void(avt, tid) },
                Err((code, msg)) => {
                    me.set_last_error(&msg);
                    unsafe { complete_async_error(avt, tid, code, &msg, "邮件客户端.发送") };
                }
            }
        });
        tid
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
    let norm = s
        .replace('〈', "<")
        .replace('〉', ">")
        .replace('＜', "<")
        .replace('＞', ">");
    if let (Some(l), Some(r)) = (norm.find('<'), norm.rfind('>')) {
        if r > l + 1 {
            let display = norm[..l].trim().trim_matches('"').to_string();
            let addr = norm[l + 1..r].trim().to_string();
            if addr.contains('@') {
                return Some(ParsedEmail { display, addr });
            }
        }
    }
    if norm.contains('@') {
        Some(ParsedEmail {
            display: String::new(),
            addr: norm,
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

fn build_mime_message(
    from: &ParsedEmail,
    to: &[ParsedEmail],
    cc: &[ParsedEmail],
    reply_to: &ParsedEmail,
    subject: &str,
    body: &str,
    is_html: bool,
    attachments: &[Attachment],
) -> String {
    let date_hdr = Utc::now().to_rfc2822();
    let msg_id = format!("<{}@easy.local>", uuid::Uuid::new_v4());
    let body_ct = if is_html {
        "text/html; charset=\"utf-8\""
    } else {
        "text/plain; charset=\"utf-8\""
    };

    let mut mime = String::new();
    mime.push_str(&format!("Date: {date_hdr}\r\n"));
    mime.push_str(&format!("Message-ID: {msg_id}\r\n"));
    mime.push_str(&format!("From: {}\r\n", format_mailbox(from)));
    if !to.is_empty() {
        let s = to.iter().map(format_mailbox).collect::<Vec<_>>().join(", ");
        mime.push_str(&format!("To: {s}\r\n"));
    }
    if !cc.is_empty() {
        let s = cc.iter().map(format_mailbox).collect::<Vec<_>>().join(", ");
        mime.push_str(&format!("Cc: {s}\r\n"));
    }
    mime.push_str(&format!("Reply-To: {}\r\n", format_mailbox(reply_to)));
    mime.push_str(&format!("Subject: {}\r\n", encode_rfc2047(subject)));
    mime.push_str("MIME-Version: 1.0\r\n");

    if attachments.is_empty() {
        mime.push_str(&format!("Content-Type: {body_ct}\r\n"));
        mime.push_str("Content-Transfer-Encoding: base64\r\n\r\n");
        mime.push_str(&wrap_base64_76(body.as_bytes()));
    } else {
        let boundary = format!("----EasyMail_{}", uuid::Uuid::new_v4().simple());
        mime.push_str(&format!(
            "Content-Type: multipart/mixed; boundary=\"{boundary}\"\r\n\r\n"
        ));
        mime.push_str(&format!("--{boundary}\r\n"));
        mime.push_str(&format!("Content-Type: {body_ct}\r\n"));
        mime.push_str("Content-Transfer-Encoding: base64\r\n\r\n");
        mime.push_str(&wrap_base64_76(body.as_bytes()));
        for att in attachments {
            let enc_name = encode_rfc2047(&att.filename);
            mime.push_str(&format!("--{boundary}\r\n"));
            mime.push_str(&format!(
                "Content-Type: application/octet-stream; name=\"{enc_name}\"\r\n"
            ));
            mime.push_str(&format!(
                "Content-Disposition: attachment; filename=\"{enc_name}\"\r\n"
            ));
            mime.push_str("Content-Transfer-Encoding: base64\r\n\r\n");
            mime.push_str(&wrap_base64_76(&att.data));
        }
        mime.push_str(&format!("--{boundary}--\r\n"));
    }
    mime
}

fn dot_stuff(msg: &str) -> Vec<u8> {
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
