//! Passive FTP. Always connect the data socket to the authenticated control peer.
use std::{
    io::{self, BufRead, BufReader, Read, Write},
    net::{TcpStream, ToSocketAddrs},
    time::Duration,
};
type Result<T> = io::Result<T>;
fn err() -> io::Error {
    io::Error::other("FTP response")
}
pub struct Ftp {
    control: BufReader<TcpStream>,
    timeout: Duration,
}
fn connect(address: impl ToSocketAddrs, timeout: Duration) -> Result<TcpStream> {
    let socket = address
        .to_socket_addrs()?
        .find_map(|a| TcpStream::connect_timeout(&a, timeout).ok())
        .ok_or_else(err)?;
    socket.set_read_timeout(Some(timeout))?;
    socket.set_write_timeout(Some(timeout))?;
    Ok(socket)
}
impl Ftp {
    pub fn login(
        host: &str,
        port: u16,
        user: &str,
        password: &str,
        timeout: Duration,
    ) -> Result<Self> {
        let mut ftp = Self {
            control: BufReader::new(connect((host, port), timeout)?),
            timeout,
        };
        ftp.expect(&[220])?;
        let (code, _) = ftp.command(&format!(
            "USER {}",
            if user.is_empty() { "anonymous" } else { user }
        ))?;
        match code {
            230 => (),
            331 => {
                ftp.ok(&format!("PASS {password}"), &[230])?;
            }
            _ => return Err(err()),
        }
        ftp.ok("TYPE I", &[200])?;
        Ok(ftp)
    }
    pub fn response(&mut self) -> Result<(i32, String)> {
        let mut all = vec![];
        let mut end = vec![];
        loop {
            let start = all.len();
            if self
                .control
                .by_ref()
                .take(51201 - start as u64)
                .read_until(b'\n', &mut all)?
                == 0
                || all.len() > 51200
            {
                return Err(err());
            }
            let line = &all[start..];
            if start == 0 {
                if line.len() < 4 {
                    return Err(err());
                }
                end.extend_from_slice(&line[..3]);
                end.push(b' ');
            }
            if line.starts_with(&end) {
                let code = std::str::from_utf8(&end[..3])
                    .ok()
                    .and_then(|s| s.parse().ok())
                    .ok_or_else(err)?;
                return Ok((code, String::from_utf8_lossy(&all).trim_end().to_string()));
            }
        }
    }
    fn expect(&mut self, allowed: &[i32]) -> Result<String> {
        let (c, s) = self.response()?;
        if allowed.contains(&c) {
            Ok(s)
        } else {
            Err(err())
        }
    }
    pub fn command(&mut self, cmd: &str) -> Result<(i32, String)> {
        if cmd.is_empty() || cmd.contains(['\r', '\n', '\0']) {
            return Err(err());
        }
        self.control
            .get_mut()
            .write_all(format!("{cmd}\r\n").as_bytes())?;
        self.response()
    }
    pub fn ok(&mut self, cmd: &str, codes: &[i32]) -> Result<String> {
        let (c, s) = self.command(cmd)?;
        if codes.contains(&c) {
            Ok(s)
        } else {
            Err(err())
        }
    }
    pub fn rename(&mut self, from: &str, to: &str) -> Result<()> {
        self.ok(&format!("RNFR {from}"), &[350])?;
        self.ok(&format!("RNTO {to}"), &[250])?;
        Ok(())
    }
    pub fn size(&mut self, file: &str) -> Option<u64> {
        self.ok(&format!("SIZE {file}"), &[213])
            .ok()?
            .get(4..)?
            .trim()
            .parse()
            .ok()
    }
    pub fn data(&mut self, cmd: &str, offset: u64) -> Result<TcpStream> {
        let peer = self.control.get_ref().peer_addr()?.ip();
        let port = if let Ok(text) = self.ok("EPSV", &[229]) {
            text.split('|')
                .nth(3)
                .and_then(|s| s.parse::<u16>().ok())
                .ok_or_else(err)?
        } else {
            let s = self.ok("PASV", &[227])?;
            let p = s
                .split_once('(')
                .ok_or_else(err)?
                .1
                .split(')')
                .next()
                .unwrap_or("")
                .split(',')
                .filter_map(|x| x.trim().parse::<u8>().ok())
                .collect::<Vec<_>>();
            if p.len() != 6 {
                return Err(err());
            }
            u16::from_be_bytes([p[4], p[5]])
        };
        let stream = connect((peer, port), self.timeout)?;
        if offset > 0 {
            self.ok(&format!("REST {offset}"), &[350])?;
        }
        self.ok(cmd, &[125, 150])?;
        Ok(stream)
    }
    pub fn finish(&mut self) -> Result<()> {
        self.expect(&[226, 250]).map(|_| ())
    }
    pub fn list(&mut self, path: &str) -> Result<Vec<Entry>> {
        let mut text = String::new();
        let cmd = if path.is_empty() {
            "LIST".into()
        } else {
            format!("LIST {path}")
        };
        self.data(&cmd, 0)?
            .take(16 * 1024 * 1024)
            .read_to_string(&mut text)?;
        self.finish()?;
        Ok(text.lines().filter_map(parse).collect())
    }
}
pub struct Entry {
    pub name: String,
    pub attr: i32,
    pub size: i64,
    pub date: f64,
}
fn parse(line: &str) -> Option<Entry> {
    let unix = matches!(line.as_bytes().first(), Some(b'd' | b'-' | b'l'));
    let mut rest = line.trim();
    let mut tokens = vec![];
    for _ in 0..if unix { 8 } else { 3 } {
        let (v, next) = rest.split_once(char::is_whitespace)?;
        tokens.push(v);
        rest = next.trim_start();
    }
    if rest.is_empty() || matches!(rest, "." | "..") {
        return None;
    }
    let directory = if unix {
        tokens[0].starts_with('d')
    } else {
        tokens[2].eq_ignore_ascii_case("<DIR>")
    };
    let size = if directory {
        0
    } else {
        tokens[if unix { 4 } else { 2 }].parse().ok()?
    };
    let date = if unix {
        let m = "JanFebMarAprMayJunJulAugSepOctNovDec".find(tokens[5])? as i64 / 3 + 1;
        let d = tokens[6].parse().ok()?;
        if let Some((h, min)) = tokens[7].split_once(':') {
            let today = std::time::SystemTime::now()
                .duration_since(std::time::UNIX_EPOCH)
                .ok()?
                .as_secs() as i64
                / 86400
                + 25569;
            let mut year = 1970 + (today - 25569) * 400 / 146097;
            while days(year + 1, 1, 1) <= today {
                year += 1
            }
            if days(year, m, d) > today + 1 {
                year -= 1
            }
            days(year, m, d) as f64
                + (h.parse::<f64>().ok()? * 60. + min.parse::<f64>().ok()?) / 1440.
        } else {
            days(tokens[7].parse().ok()?, m, d) as f64
        }
    } else {
        let mut md = tokens[0].split('-').filter_map(|s| s.parse::<i64>().ok());
        let (m, d, y) = (md.next()?, md.next()?, md.next()?);
        let (h, min) = tokens[1].split_once(':')?;
        let hour = h.parse::<u32>().ok()? % 12 + if min.ends_with("PM") { 12 } else { 0 };
        days(
            if y < 70 {
                y + 2000
            } else if y < 100 {
                y + 1900
            } else {
                y
            },
            m,
            d,
        ) as f64
            + (f64::from(hour) * 60. + min.get(..2)?.parse::<f64>().ok()?) / 1440.
    };
    Some(Entry {
        name: rest.to_string(),
        attr: if directory { 16 } else { 32 },
        size,
        date,
    })
}
fn days(y: i64, m: i64, d: i64) -> i64 {
    if !(1..=9999).contains(&y) || !(1..=12).contains(&m) || !(1..=31).contains(&d) {
        return 0;
    }
    let a = (14 - m) / 12;
    let y = y + 4800 - a;
    d + (153 * (m + 12 * a - 3) + 2) / 5 + 365 * y + y / 4 - y / 100 + y / 400 - 32045 - 2415019
}
#[test]
fn listings() {
    let entry = parse("-rw-r--r-- 1 test group 42 Jan 01 1970 file name").unwrap();
    assert_eq!(
        (entry.size, entry.date, entry.name.as_str()),
        (42, 25569., "file name")
    );
    assert_eq!(parse("01-05-24  02:16PM <DIR>  x").unwrap().attr, 16);
}
