//! NATS URL 解析与客户端连接配置。

use std::time::Duration;

use super::EmqError;

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct ServerEndpoint {
    pub host: String,
    pub port: u16,
    pub tls: bool,
    pub token: Option<String>,
    pub user: Option<String>,
    pub pass: Option<String>,
}

#[derive(Clone, Debug)]
pub struct NatsConfig {
    pub servers: Vec<ServerEndpoint>,
    pub timeout_ms: u64,
    pub client_name: String,
    pub tls_insecure: bool,
    pub tls_first: bool,
    pub ca_pem_path: Option<String>,
    pub client_cert_path: Option<String>,
    pub client_key_path: Option<String>,
    pub auto_reconnect: bool,
    pub max_reconnects: Option<usize>,
}

impl NatsConfig {
    pub fn timeout(&self) -> Duration {
        Duration::from_millis(self.timeout_ms.clamp(100, 300_000))
    }

    pub fn primary(&self) -> &ServerEndpoint {
        &self.servers[0]
    }
}

fn percent_decode(raw: &str) -> String {
    let bytes = raw.as_bytes();
    let mut out = Vec::with_capacity(bytes.len());
    let mut i = 0usize;
    while i < bytes.len() {
        if bytes[i] == b'%' && i + 2 < bytes.len() {
            if let (Some(hi), Some(lo)) = (hex_val(bytes[i + 1]), hex_val(bytes[i + 2])) {
                out.push((hi << 4) | lo);
                i += 3;
                continue;
            }
        }
        out.push(bytes[i]);
        i += 1;
    }
    String::from_utf8_lossy(&out).into_owned()
}

#[inline]
fn hex_val(b: u8) -> Option<u8> {
    match b {
        b'0'..=b'9' => Some(b - b'0'),
        b'a'..=b'f' => Some(b - b'a' + 10),
        b'A'..=b'F' => Some(b - b'A' + 10),
        _ => None,
    }
}

fn parse_single_endpoint(
    raw: &str,
) -> Result<(ServerEndpoint, Vec<(String, String)>), EmqError> {
    let s = raw.trim();
    if s.is_empty() {
        return Err(EmqError::invalid("NATS 连接地址不能为空"));
    }

    let (tls, after_scheme) = if let Some(rest) = s.strip_prefix("nats+tls://") {
        (true, rest)
    } else if let Some(rest) = s.strip_prefix("tls://") {
        (true, rest)
    } else if let Some(rest) = s.strip_prefix("nats://") {
        (false, rest)
    } else if s.contains("://") {
        let scheme = s.split("://").next().unwrap_or("");
        return Err(EmqError::invalid(format!(
            "不支持的 NATS 协议头「{scheme}://」，仅支持 nats://、tls:// 或 nats+tls://"
        )));
    } else {
        (false, s)
    };

    let (authority_and_path, query_str) = match after_scheme.split_once('?') {
        Some((a, q)) => (a, Some(q)),
        None => (after_scheme, None),
    };

    // Strip any trailing path slash
    let authority = authority_and_path.split('/').next().unwrap_or("");
    if authority.is_empty() {
        return Err(EmqError::invalid(format!("无效的 NATS 地址: {raw}")));
    }

    let (userinfo, hostport) = match authority.rsplit_once('@') {
        Some((u, hp)) => (Some(u), hp),
        None => (None, authority),
    };

    let mut token: Option<String> = None;
    let mut user: Option<String> = None;
    let mut pass: Option<String> = None;
    if let Some(ui) = userinfo {
        if let Some((u, p)) = ui.split_once(':') {
            let u_dec = percent_decode(u);
            let p_dec = percent_decode(p);
            if u_dec.is_empty() {
                if !p_dec.is_empty() {
                    token = Some(p_dec);
                }
            } else {
                user = Some(u_dec);
                pass = Some(p_dec);
            }
        } else if !ui.is_empty() {
            token = Some(percent_decode(ui));
        }
    }

    let (host, port) = if let Some(rest) = hostport.strip_prefix('[') {
        let end = rest
            .find(']')
            .ok_or_else(|| EmqError::invalid(format!("IPv6 地址缺少闭合括号: {raw}")))?;
        let h = rest[..end].to_string();
        let after = &rest[end + 1..];
        let p = if after.is_empty() {
            4222
        } else if let Some(ps) = after.strip_prefix(':') {
            ps.parse::<u16>()
                .map_err(|_| EmqError::invalid(format!("无效的端口号: {ps}")))?
        } else {
            return Err(EmqError::invalid(format!("无效的主机端口格式: {raw}")));
        };
        (h, p)
    } else if let Some((h, ps)) = hostport.rsplit_once(':') {
        let p = ps
            .parse::<u16>()
            .map_err(|_| EmqError::invalid(format!("无效的端口号: {ps}")))?;
        (h.to_string(), p)
    } else {
        (hostport.to_string(), 4222)
    };

    if host.is_empty() {
        return Err(EmqError::invalid(format!("NATS 主机名不能为空: {raw}")));
    }

    let mut qparams = Vec::new();
    if let Some(q) = query_str {
        for pair in q.split('&') {
            if pair.is_empty() {
                continue;
            }
            let (k, v) = pair.split_once('=').unwrap_or((pair, ""));
            qparams.push((percent_decode(k), percent_decode(v)));
        }
    }

    Ok((
        ServerEndpoint {
            host,
            port,
            tls,
            token,
            user,
            pass,
        },
        qparams,
    ))
}

pub fn parse_nats_url(raw: &str, timeout_override_ms: Option<u64>) -> Result<NatsConfig, EmqError> {
    let trimmed = raw.trim();
    if trimmed.is_empty() {
        return Err(EmqError::invalid("NATS 连接地址不能为空"));
    }

    let mut servers = Vec::new();
    let mut timeout_ms = 5_000u64;
    let mut client_name = "emq-rust".to_string();
    let mut tls_insecure = false;
    let mut tls_first = false;
    let mut ca_pem_path: Option<String> = None;
    let mut client_cert_path: Option<String> = None;
    let mut client_key_path: Option<String> = None;
    let mut auto_reconnect = true;
    let mut max_reconnects: Option<usize> = None;
    let mut q_token: Option<String> = None;
    let mut q_user: Option<String> = None;
    let mut q_pass: Option<String> = None;

    for part in trimmed.split(',') {
        let p = part.trim();
        if p.is_empty() {
            continue;
        }
        let (ep, qparams) = parse_single_endpoint(p)?;
        for (k, v) in qparams {
            match k.to_ascii_lowercase().as_str() {
                "timeout" | "timeout_ms" => {
                    if let Ok(ms) = v.parse::<u64>() {
                        if ms > 0 {
                            timeout_ms = ms;
                        }
                    }
                }
                "name" | "client_name" => {
                    if !v.is_empty() {
                        client_name = v;
                    }
                }
                "insecure" | "tls_insecure" => {
                    tls_insecure = v == "1" || v.eq_ignore_ascii_case("true") || v == "真";
                }
                "tls_first" => {
                    tls_first = v == "1" || v.eq_ignore_ascii_case("true") || v == "真";
                }
                "ca" | "ca_cert" => {
                    if !v.is_empty() {
                        ca_pem_path = Some(v);
                    }
                }
                "cert" | "client_cert" => {
                    if !v.is_empty() {
                        client_cert_path = Some(v);
                    }
                }
                "key" | "client_key" => {
                    if !v.is_empty() {
                        client_key_path = Some(v);
                    }
                }
                "reconnect" | "auto_reconnect" => {
                    auto_reconnect = !(v == "0" || v.eq_ignore_ascii_case("false") || v == "假");
                }
                "max_reconnects" => {
                    if let Ok(n) = v.parse::<usize>() {
                        max_reconnects = Some(n);
                    }
                }
                "token" | "auth_token" => {
                    if !v.is_empty() {
                        q_token = Some(v);
                    }
                }
                "user" | "username" => {
                    if !v.is_empty() {
                        q_user = Some(v);
                    }
                }
                "pass" | "password" => {
                    if !v.is_empty() {
                        q_pass = Some(v);
                    }
                }
                _ => {}
            }
        }
        servers.push(ep);
    }

    if servers.is_empty() {
        return Err(EmqError::invalid("未提供有效的 NATS 服务器地址"));
    }

    // Apply query-level auth defaults to endpoints that don't specify inline credentials
    for ep in &mut servers {
        if ep.token.is_none() && ep.user.is_none() {
            if let Some(ref t) = q_token {
                ep.token = Some(t.clone());
            } else if let Some(ref u) = q_user {
                ep.user = Some(u.clone());
                ep.pass = q_pass.clone();
            }
        }
    }

    if let Some(ms) = timeout_override_ms {
        if ms > 0 {
            timeout_ms = ms;
        }
    }

    Ok(NatsConfig {
        servers,
        timeout_ms,
        client_name,
        tls_insecure,
        tls_first,
        ca_pem_path,
        client_cert_path,
        client_key_path,
        auto_reconnect,
        max_reconnects,
    })
}
