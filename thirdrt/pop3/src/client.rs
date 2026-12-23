//! Synchronous POP3 session. No network calls are allowed while inside a progress callback.
use base64::{engine::general_purpose::STANDARD, Engine};
use std::{
    cell::{Cell, RefCell},
    io::{self, BufRead, BufReader, Read, Write},
    net::{TcpStream, ToSocketAddrs},
    sync::Arc,
    time::Duration,
};
pub type Result<T> = io::Result<T>;
pub fn error(v: impl ToString) -> io::Error {
    io::Error::other(v.to_string())
}
trait Socket: Read + Write {}
impl<T: Read + Write> Socket for T {}
const CAP: usize = 64 * 1024 * 1024;
#[derive(Default)]
pub struct Proxy {
    pub kind: i32,
    pub addr: String,
    pub port: i32,
    pub user: String,
    pub pass: String,
}
thread_local! {
 static PROXY:RefCell<Proxy>=RefCell::new(Proxy::default());
 static CURRENT:RefCell<Option<Session>>=const{RefCell::new(None)};
 static LAST:RefCell<String>=const{RefCell::new(String::new())};
 pub static CALLBACK:Cell<usize>=const{Cell::new(0)};
}
pub fn last() -> String {
    LAST.with_borrow(Clone::clone)
}
pub fn run<T>(f: impl FnOnce() -> Result<T>) -> Option<T> {
    let r = f();
    LAST.with_borrow_mut(|v| {
        *v = match &r {
            Ok(_) => String::new(),
            Err(e) => e.to_string(),
        }
    });
    r.ok()
}
pub fn with<T>(f: impl FnOnce(&mut Session) -> Result<T>) -> Result<T> {
    CURRENT.with(|c| {
        let mut s = c
            .try_borrow_mut()
            .map_err(|_| error("回调中不能执行邮件命令"))?;
        let r = f(s.as_mut().ok_or_else(|| error("未连接服务器"))?);
        if s.as_ref().is_some_and(|v| v.dirty) {
            *s = None
        }
        r
    })
}
fn safe(v: &str) -> Result<()> {
    if v.contains(['\r', '\n', '\0']) {
        Err(error("参数不能包含换行或空字符"))
    } else {
        Ok(())
    }
}
fn port(n: i32) -> Result<u16> {
    u16::try_from(n)
        .ok()
        .filter(|v| *v != 0)
        .ok_or_else(|| error("无效端口"))
}
pub fn proxy(p: Proxy) -> Result<()> {
    if p.kind != 0 {
        port(p.port)?;
        safe(&p.addr)?;
        if !matches!(p.kind, 1 | 2) || p.addr.is_empty() {
            return Err(error("代理参数错误"));
        }
    }
    PROXY.set(p);
    Ok(())
}
fn socket(name: &str, port: u16, wait: Duration) -> Result<TcpStream> {
    let mut err = error("无可用地址");
    for addr in (name, port).to_socket_addrs()? {
        match TcpStream::connect_timeout(&addr, wait) {
            Ok(s) => {
                s.set_read_timeout(Some(wait))?;
                s.set_write_timeout(Some(wait))?;
                return Ok(s);
            }
            Err(e) => err = e,
        }
    }
    Err(err)
}
fn tunnel(p: &Proxy, host: &str, dest: u16, timeout: Duration) -> Result<TcpStream> {
    if p.kind == 0 {
        return socket(host, dest, timeout);
    }
    let mut s = socket(&p.addr, port(p.port)?, timeout)?;
    if p.kind == 1 {
        let auth = if p.user.is_empty() {
            String::new()
        } else {
            format!(
                "Proxy-Authorization: Basic {}\r\n",
                STANDARD.encode(format!("{}:{}", p.user, p.pass))
            )
        };
        write!(
            s,
            "CONNECT {host}:{dest} HTTP/1.1\r\nHost: {host}:{dest}\r\n{auth}\r\n"
        )?;
        let mut h = Vec::new();
        while !h.ends_with(b"\r\n\r\n") {
            if h.len() >= 16384 {
                return Err(error("代理响应过长"));
            }
            let mut b = [0];
            s.read_exact(&mut b)?;
            h.push(b[0])
        }
        if h.split(|&v| v == b' ').nth(1) != Some(&b"200"[..]) {
            return Err(error("HTTP代理拒绝连接"));
        }
    } else {
        let field = |v: &str| -> Result<Vec<u8>> {
            let mut a = vec![v.len().try_into().map_err(|_| error("SOCKS字段太长"))?];
            a.extend(v.as_bytes());
            Ok(a)
        };
        s.write_all(if p.user.is_empty() {
            &[5, 1, 0][..]
        } else {
            &[5, 2, 0, 2][..]
        })?;
        let mut ans = [0; 2];
        s.read_exact(&mut ans)?;
        match ans {
            [5, 0] => (),
            [5, 2] if !p.user.is_empty() => {
                s.write_all(&[vec![1], field(&p.user)?, field(&p.pass)?].concat())?;
                s.read_exact(&mut ans)?;
                if ans != [1, 0] {
                    return Err(error("SOCKS认证失败"));
                }
            }
            _ => return Err(error("SOCKS协商失败")),
        }
        s.write_all(&[vec![5, 1, 0, 3], field(host)?, dest.to_be_bytes().to_vec()].concat())?;
        let mut a = [0; 4];
        s.read_exact(&mut a)?;
        if a[..2] != [5, 0] {
            return Err(error("SOCKS连接失败"));
        }
        let len = match a[3] {
            1 => 4,
            4 => 16,
            3 => {
                let mut k = [0];
                s.read_exact(&mut k)?;
                k[0] as usize
            }
            _ => return Err(error("无效SOCKS地址")),
        };
        s.read_exact(&mut vec![0; len + 2])?;
    }
    Ok(s)
}
pub struct Session {
    io: BufReader<Box<dyn Socket>>,
    dirty: bool,
}
impl Session {
    fn line(&mut self) -> Result<Vec<u8>> {
        let mut data = Vec::new();
        self.io
            .by_ref()
            .take(4 * 1024 * 1024)
            .read_until(b'\n', &mut data)?;
        if !data.ends_with(b"\n") {
            return Err(error("连接断开或响应行过长"));
        }
        Ok(data)
    }
    pub fn cmd(&mut self, cmd: &str, multi: bool, kind: i32, id: i32) -> Result<Vec<u8>> {
        self.dirty = true;
        if !cmd.is_empty() {
            let io = self.io.get_mut();
            write!(io, "{cmd}\r\n")?;
            io.flush()?;
        }
        let v = self.line()?;
        if !v.starts_with(b"+OK") {
            self.dirty = false;
            return Err(error(if cmd.starts_with("PASS ") {
                "登录失败".to_owned()
            } else {
                String::from_utf8_lossy(&v).trim().to_owned()
            }));
        }
        if !multi {
            self.dirty = false;
            return Ok(v[3..].to_vec());
        }
        let mut data = Vec::new();
        loop {
            let mut l = self.line()?;
            if l == b".\r\n" || l == b".\n" {
                break;
            }
            if l.starts_with(b"..") {
                l.remove(0);
            }
            if data.len() + l.len() > CAP {
                return Err(error("单封邮件或响应超过64MiB"));
            }
            data.extend(&l);
            if matches!(kind, 3 | 9) {
                let ptr = CALLBACK.get();
                if ptr != 0 {
                    let cb: extern "system" fn(i32, i32, i32) -> i32 =
                        unsafe { std::mem::transmute(ptr) };
                    if cb(kind, id, l.len() as i32) == 0 {
                        return Err(error("已取消接收，连接已关闭"));
                    }
                }
            }
        }
        self.dirty = false;
        Ok(data)
    }
}
pub fn connect(host: &str, n: i32, user: &str, pass: &str, wait: i32, retries: i32) -> Result<()> {
    for s in [host, user, pass] {
        safe(s)?
    }
    if host.is_empty() || host.chars().any(char::is_whitespace) {
        return Err(error("服务器地址无效"));
    }
    let dest = port(n)?;
    let timeout = Duration::from_millis(if wait > 0 { wait as u64 } else { 30000 });
    CURRENT.with(|c| {
        let mut slot = c.try_borrow_mut().map_err(|_| error("回调中不能连接"))?;
        *slot = None;
        for i in 0..=retries.clamp(0, 3) {
            let raw = PROXY.with_borrow(|p| tunnel(p, host, dest, timeout))?;
            let sock: Box<dyn Socket> = if dest == 995 {
                let roots = rustls::RootCertStore::from_iter(
                    webpki_roots::TLS_SERVER_ROOTS.iter().cloned(),
                );
                let config = rustls::ClientConfig::builder()
                    .with_root_certificates(roots)
                    .with_no_client_auth();
                let conn = rustls::ClientConnection::new(
                    Arc::new(config),
                    host.to_owned().try_into().map_err(error)?,
                )
                .map_err(error)?;
                Box::new(rustls::StreamOwned::new(conn, raw))
            } else {
                Box::new(raw)
            };
            let mut session = Session {
                io: BufReader::new(sock),
                dirty: false,
            };
            session.cmd("", false, 10, 0)?;
            let auth = session
                .cmd(&format!("USER {user}"), false, 1, 0)
                .and_then(|_| session.cmd(&format!("PASS {pass}"), false, 2, 0));
            match auth {
                Ok(_) => {
                    *slot = Some(session);
                    return Ok(());
                }
                Err(e) if i >= retries.clamp(0, 3) => return Err(e),
                _ => continue,
            }
        }
        Err(error("收信失败"))
    })
}
pub fn quit() {
    run(|| {
        CURRENT.with(|c| {
            let mut slot = c.try_borrow_mut().map_err(|_| error("回调中不能断开"))?;
            if let Some(mut s) = slot.take() {
                s.cmd("QUIT", false, 10, 0)?;
            }
            Ok(())
        })
    });
}
pub fn status() -> Option<(i32, i32)> {
    run(|| {
        with(|s| {
            let r = s.cmd("STAT", false, 4, 0)?;
            let text = String::from_utf8_lossy(&r);
            let mut it = text
                .split_whitespace()
                .map(|n| n.parse::<i32>().map_err(error));
            Ok((
                it.next().ok_or_else(|| error("STAT"))??,
                it.next().ok_or_else(|| error("STAT"))??,
            ))
        })
    })
}
pub fn delete(id: i32) -> bool {
    run(|| {
        with(|s| {
            if id > 0 {
                s.cmd(&format!("DELE {id}"), false, 6, id)
            } else {
                Err(error("邮件序号无效"))
            }
        })
    })
    .is_some()
}
pub fn reset() -> bool {
    run(|| with(|s| s.cmd("RSET", false, 7, 0))).is_some()
}
