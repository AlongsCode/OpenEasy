//! 原版全局 FTP 客户端实现（槽位 `8..=18`，支持 PORT/PASV、HTTP CONNECT 代理、Unix/DOS 列表通配解析）。

use std::fs::{self, File};
use std::io::{self, BufRead, BufReader, Read, Write};
use std::net::{IpAddr, SocketAddr, TcpListener, TcpStream};
use std::sync::{Mutex, OnceLock};
use std::time::Duration;

use base64::Engine as _;
use chrono::{Datelike, NaiveDate, NaiveDateTime, NaiveTime, Utc};
use edk::abi::*;

use super::{connect_tcp_with_timeout, current_proxy, LegacyProxy};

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
    let Some(epoch) = NaiveDate::from_ymd_opt(1899, 12, 30).and_then(|d| d.and_hms_opt(0, 0, 0))
    else {
        return 0.0;
    };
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

