//! FTP/FTPS 控制通道、数据通道与 HTTP 代理隧道传输层。

use std::net::{IpAddr, Ipv4Addr, SocketAddr};
use std::time::Duration;

use base64::Engine as _;
use rustls::pki_types::ServerName;
use tokio::io::{AsyncBufReadExt, AsyncReadExt, AsyncWriteExt, BufReader};
use tokio::net::{TcpListener, TcpStream};
use tokio::time::timeout;
use tokio_rustls::client::TlsStream;
use tokio_rustls::TlsConnector;

use crate::runtime::build_tls_client_config;

#[derive(Clone, Default)]
pub(super) struct ProxyCfg {
    pub(super) server: String,
    pub(super) user: String,
    pub(super) pass: String,
}

pub(super) enum CtrlStream {
    Plain(BufReader<TcpStream>),
    Tls(BufReader<TlsStream<TcpStream>>),
}

pub(super) enum DataStream {
    Plain(TcpStream),
    Tls(TlsStream<TcpStream>),
}

impl DataStream {
    pub(super) async fn read_all(mut self, dur: Duration) -> Result<Vec<u8>, String> {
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

    pub(super) async fn write_all_and_shutdown(
        mut self,
        data: &[u8],
        dur: Duration,
    ) -> Result<(), String> {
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

    pub(super) async fn read_reply(&mut self, dur: Duration) -> Result<(u16, String), String> {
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

    pub(super) async fn cmd(&mut self, line: &str, dur: Duration) -> Result<(u16, String), String> {
        let mut wire = Vec::with_capacity(line.len() + 2);
        wire.extend_from_slice(line.as_bytes());
        wire.extend_from_slice(b"\r\n");
        timeout(dur, self.write_all_flush(&wire))
            .await
            .map_err(|_| "FTP 发送指令超时".to_string())??;
        self.read_reply(dur).await
    }

    pub(super) async fn upgrade_tls(
        self,
        host: &str,
        insecure: bool,
        dur: Duration,
    ) -> Result<Self, String> {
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

pub(super) struct AsyncFtpSession {
    pub(super) ctrl: CtrlStream,
    pub(super) host: String,
    pub(super) peer_ip: IpAddr,
    pub(super) passive: bool,
    pub(super) use_tls_data: bool,
    pub(super) insecure_tls: bool,
    pub(super) proxy: ProxyCfg,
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

    pub(super) async fn open_data_and_cmd(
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

    pub(super) async fn finish_data(&mut self, dur: Duration) -> Result<(), (i32, String)> {
        let (c2, m2) = self.ctrl.read_reply(dur).await.map_err(|e| (502, e))?;
        if c2 != 226 && c2 != 250 {
            return Err((c2 as i32, format!("FTP 传输未正常完成 ({c2}): {m2}")));
        }
        Ok(())
    }
}

pub(super) async fn connect_via_http_proxy(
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
