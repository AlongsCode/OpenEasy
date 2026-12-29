//! Redis URL 解析器：支持 `redis://`、`rediss://`（TLS）、`host:port` 简写、IPv6、ACL 用户名/密码、库号与查询参数。

use std::time::Duration;

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct RedisConfig {
    pub host: String,
    pub port: u16,
    pub username: Option<String>,
    pub password: Option<String>,
    pub db: i32,
    pub tls: bool,
    pub tls_insecure: bool,
    pub pool_size: usize,
    pub timeout_ms: u64,
}

impl RedisConfig {
    pub fn timeout(&self) -> Duration {
        Duration::from_millis(self.timeout_ms.max(50))
    }

    pub fn addr(&self) -> String {
        if self.host.contains(':') && !self.host.starts_with('[') {
            format!("[{}]:{}", self.host, self.port)
        } else {
            format!("{}:{}", self.host, self.port)
        }
    }
}

fn percent_decode(s: &str) -> String {
    let bytes = s.as_bytes();
    let mut out = Vec::with_capacity(bytes.len());
    let mut i = 0usize;
    while i < bytes.len() {
        if bytes[i] == b'%' && i + 2 < bytes.len() {
            if let (Some(h), Some(l)) = (hex_val(bytes[i + 1]), hex_val(bytes[i + 2])) {
                out.push((h << 4) | l);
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

fn parse_bool_flag(v: &str) -> bool {
    let s = v.trim();
    s == "1" || s.eq_ignore_ascii_case("true") || s.eq_ignore_ascii_case("yes") || s == "真"
}

fn parse_host_port(authority: &str) -> Result<(String, u16), String> {
    if authority.is_empty() {
        return Err("Redis 主机地址不能为空".to_string());
    }
    if let Some(rest) = authority.strip_prefix('[') {
        let Some(end) = rest.find(']') else {
            return Err(format!("无效的 IPv6 地址: {authority}"));
        };
        let host = &rest[..end];
        let after = &rest[end + 1..];
        let port = if after.is_empty() {
            6379
        } else if let Some(p) = after.strip_prefix(':') {
            p.parse::<u16>()
                .map_err(|_| format!("无效的 Redis 端口: {p}"))?
        } else {
            return Err(format!("无效的 Redis 地址: {authority}"));
        };
        if host.is_empty() {
            return Err("Redis IPv6 主机不能为空".to_string());
        }
        return Ok((host.to_string(), port));
    }

    if let Some((host, p)) = authority.rsplit_once(':') {
        if host.is_empty() {
            return Err(format!("Redis 主机名为空: {authority}"));
        }
        let port = p
            .parse::<u16>()
            .map_err(|_| format!("无效的 Redis 端口: {p}"))?;
        Ok((host.to_string(), port))
    } else {
        Ok((authority.to_string(), 6379))
    }
}

/// 解析 Redis 连接 URL。
///
/// 支持格式：
/// - `redis://[:pass@]host[:port][/db][?timeout=5000&pool=8]`
/// - `redis://user:pass@host[:port][/db]`
/// - `rediss://[user:pass@]host[:port][/db][?insecure=1]`
/// - `host:port` 或 `host` 简写
pub fn parse_redis_url(
    raw: &str,
    pool_size_override: Option<i32>,
    timeout_ms_override: Option<i32>,
) -> Result<RedisConfig, String> {
    let trimmed = raw.trim();
    if trimmed.is_empty() {
        return Err("Redis 地址 URL 不能为空".to_string());
    }

    let (tls, rest) = if let Some(r) = trimmed.strip_prefix("rediss://") {
        (true, r)
    } else if let Some(r) = trimmed.strip_prefix("redis://") {
        (false, r)
    } else if trimmed.contains("://") {
        return Err(format!("不支持的 Redis 协议前缀: {trimmed}"));
    } else {
        (false, trimmed)
    };

    let (before_query, query_opt) = match rest.split_once('?') {
        Some((b, q)) => (b, Some(q)),
        None => (rest, None),
    };

    let (authority_full, path_opt) = match before_query.split_once('/') {
        Some((a, p)) => (a, Some(p)),
        None => (before_query, None),
    };

    // 使用 rsplit_once('@') 兼容密码中未转义的 '@'
    let (userinfo_opt, hostport) = match authority_full.rsplit_once('@') {
        Some((u, h)) => (Some(u), h),
        None => (None, authority_full),
    };

    let mut username: Option<String> = None;
    let mut password: Option<String> = None;
    if let Some(ui) = userinfo_opt {
        if let Some((u, p)) = ui.split_once(':') {
            let ud = percent_decode(u);
            let pd = percent_decode(p);
            if !ud.is_empty() {
                username = Some(ud);
            }
            if !pd.is_empty() {
                password = Some(pd);
            }
        } else {
            let pd = percent_decode(ui);
            if !pd.is_empty() {
                password = Some(pd);
            }
        }
    }

    let (host, port) = parse_host_port(hostport)?;

    let mut db: i32 = 0;
    if let Some(path) = path_opt {
        let seg = path.trim().trim_matches('/');
        if !seg.is_empty() {
            db = seg
                .parse::<i32>()
                .map_err(|_| format!("无效的 Redis 库号: {seg}"))?;
            if db < 0 {
                return Err(format!("Redis 库号不能为负数: {db}"));
            }
        }
    }

    let mut tls_insecure = false;
    let mut pool_size: usize = 8;
    let mut timeout_ms: u64 = 5_000;

    if let Some(q) = query_opt {
        for pair in q.split('&') {
            if pair.is_empty() {
                continue;
            }
            let (k, v) = pair.split_once('=').unwrap_or((pair, "1"));
            let kl = k.trim().to_ascii_lowercase();
            let vd = percent_decode(v.trim());
            match kl.as_str() {
                "db" => {
                    if let Ok(n) = vd.parse::<i32>() {
                        if n >= 0 {
                            db = n;
                        }
                    }
                }
                "pool" | "pool_size" | "max_connections" => {
                    if let Ok(n) = vd.parse::<usize>() {
                        pool_size = n.clamp(1, 256);
                    }
                }
                "timeout" | "timeout_ms" => {
                    if let Ok(n) = vd.parse::<u64>() {
                        timeout_ms = n.clamp(100, 600_000);
                    }
                }
                "insecure" | "tls_insecure" | "skip_verify" => {
                    tls_insecure = parse_bool_flag(&vd);
                }
                "password" | "pass" => {
                    if !vd.is_empty() {
                        password = Some(vd);
                    }
                }
                "username" | "user" => {
                    if !vd.is_empty() {
                        username = Some(vd);
                    }
                }
                _ => {}
            }
        }
    }

    if let Some(ps) = pool_size_override {
        if ps > 0 {
            pool_size = (ps as usize).clamp(1, 256);
        }
    }
    if let Some(to) = timeout_ms_override {
        if to > 0 {
            timeout_ms = (to as u64).clamp(100, 600_000);
        }
    }

    Ok(RedisConfig {
        host,
        port,
        username,
        password,
        db,
        tls,
        tls_insecure,
        pool_size,
        timeout_ms,
    })
}
