//! 纯 Rust AWS Signature Version 4 (S3) 签名引擎。
//!
//! 完整支持：
//! - RFC 3986 规范 URI / 查询串编码（兼容中文对象键、空格与特殊字符）；
//! - Path-Style（MinIO/本地）与 Virtual-Hosted-Style（AWS S3 / 阿里云 OSS / 腾讯云 COS / 华为云 OBS / R2）双寻址；
//! - 标准请求头签名（`Authorization: AWS4-HMAC-SHA256 ...`，`host;x-amz-content-sha256;x-amz-date`）；
//! - 查询串预签名 URL（`X-Amz-Algorithm` / `X-Amz-Credential` / `X-Amz-Date` / `X-Amz-Expires` / `X-Amz-SignedHeaders` / `X-Amz-Signature`，`UNSIGNED-PAYLOAD`）。

use chrono::{DateTime, Utc};
use hmac::{Hmac, Mac};
use sha2::{Digest, Sha256};
use url::Url;

type HmacSha256 = Hmac<Sha256>;

/// 空请求体的 SHA-256 十六进制摘要。
pub const EMPTY_PAYLOAD_SHA256: &str =
    "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855";

/// 预签名 URL 与流式请求使用的未签名载荷标记。
pub const UNSIGNED_PAYLOAD: &str = "UNSIGNED-PAYLOAD";

/// 解析后的 S3 Endpoint 描述。
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct ParsedEndpoint {
    pub scheme: String,
    pub host: String,
    pub port: Option<u16>,
    pub base_path: String,
}

impl ParsedEndpoint {
    /// 解析 Endpoint 字符串（若省略协议头则默认补全 `https://`）。
    pub fn parse(raw: &str) -> Result<Self, String> {
        let trimmed = raw.trim().trim_end_matches('/');
        if trimmed.is_empty() {
            return Err("Endpoint 不能为空".to_string());
        }
        let with_scheme = if trimmed.contains("://") {
            trimmed.to_string()
        } else {
            format!("https://{trimmed}")
        };
        let url = Url::parse(&with_scheme)
            .map_err(|e| format!("Endpoint URL 格式无效 ({trimmed}): {e}"))?;
        let scheme = url.scheme().to_ascii_lowercase();
        if scheme != "http" && scheme != "https" {
            return Err(format!("Endpoint 仅支持 http 或 https 协议，收到: {scheme}"));
        }
        let host = url
            .host_str()
            .ok_or_else(|| format!("Endpoint 缺少主机名: {trimmed}"))?
            .to_string();
        // 仅保留非默认端口，与 HTTP Host 请求头规范一致
        let port = match (scheme.as_str(), url.port()) {
            ("http", Some(80)) | ("https", Some(443)) => None,
            (_, p) => p,
        };
        let base_path = url.path().trim_end_matches('/').to_string();
        Ok(Self {
            scheme,
            host,
            port,
            base_path,
        })
    }

    /// 计算用于 HTTP `Host` 请求头与 SigV4 签名的目标主机名（含非默认端口）。
    pub fn host_header(&self, bucket: Option<&str>, path_style: bool) -> String {
        let eff_host = match (path_style, bucket.map(str::trim).filter(|b| !b.is_empty())) {
            (false, Some(b)) => format!("{b}.{}", self.host),
            _ => self.host.clone(),
        };
        match self.port {
            Some(p) => format!("{eff_host}:{p}"),
            None => eff_host,
        }
    }

    /// 计算 RFC 3986 规范 URI 路径。
    pub fn canonical_uri(
        &self,
        bucket: Option<&str>,
        key: Option<&str>,
        path_style: bool,
    ) -> String {
        let mut out = String::new();
        if !self.base_path.is_empty() && self.base_path != "/" {
            out.push_str(&uri_encode_path(&self.base_path));
        }

        if path_style {
            if let Some(b) = bucket.map(str::trim).filter(|s| !s.is_empty()) {
                out.push('/');
                out.push_str(&uri_encode(b, true));
            }
        }

        if let Some(k) = key {
            let trimmed = k.strip_prefix('/').unwrap_or(k);
            if !trimmed.is_empty() {
                out.push('/');
                out.push_str(&encode_key_segments(trimmed));
            } else if k.starts_with('/') && out.is_empty() {
                out.push('/');
            }
        }

        if out.is_empty() {
            "/".to_string()
        } else {
            out
        }
    }
}

/// 请求头签名结果。
#[derive(Clone, Debug)]
pub struct SignedRequest {
    pub url: String,
    pub host: String,
    pub amz_date: String,
    pub payload_hash: String,
    pub signed_headers: String,
    pub authorization: String,
    pub signature: String,
    pub canonical_request: String,
    pub string_to_sign: String,
}

/// 查询串预签名 URL 结果。
#[derive(Clone, Debug)]
pub struct SignedPresign {
    pub url: String,
    pub signature: String,
    pub canonical_request: String,
    pub string_to_sign: String,
}

/// RFC 3986 百分号编码（大写十六进制）。
///
/// - 保留字符：`A-Z`, `a-z`, `0-9`, `-`, `_`, `.`, `~`
/// - 当 `encode_slash == false` 时，`/` 不编码（用于 CanonicalURI）。
pub fn uri_encode(input: &str, encode_slash: bool) -> String {
    const HEX: &[u8; 16] = b"0123456789ABCDEF";
    let mut out = String::with_capacity(input.len() + 16);
    for &b in input.as_bytes() {
        let unreserved = b.is_ascii_alphanumeric()
            || matches!(b, b'-' | b'_' | b'.' | b'~')
            || (!encode_slash && b == b'/');
        if unreserved {
            out.push(b as char);
        } else {
            out.push('%');
            out.push(HEX[(b >> 4) as usize] as char);
            out.push(HEX[(b & 0x0F) as usize] as char);
        }
    }
    out
}

/// 对路径字符串做 RFC 3986 编码（保证以 `/` 开头，保留 `/` 分隔符）。
pub fn uri_encode_path(path: &str) -> String {
    if path.is_empty() {
        return "/".to_string();
    }
    let encoded = uri_encode(path, false);
    if encoded.starts_with('/') {
        encoded
    } else {
        format!("/{encoded}")
    }
}

fn encode_key_segments(key: &str) -> String {
    key.split('/')
        .map(|seg| uri_encode(seg, true))
        .collect::<Vec<_>>()
        .join("/")
}

/// 构造按 `(编码后键, 编码后值)` 字典序排列的规范查询串。
/// 空值参数（如 `uploads`）也会规范化为 `uploads=`。
pub fn canonical_query_string(params: &[(&str, &str)]) -> String {
    if params.is_empty() {
        return String::new();
    }
    let mut encoded: Vec<(String, String)> = params
        .iter()
        .map(|(k, v)| (uri_encode(k, true), uri_encode(v, true)))
        .collect();
    encoded.sort();
    encoded
        .into_iter()
        .map(|(k, v)| format!("{k}={v}"))
        .collect::<Vec<_>>()
        .join("&")
}

/// 计算字节切片的小写十六进制 SHA-256 摘要。
pub fn sha256_hex(data: &[u8]) -> String {
    if data.is_empty() {
        return EMPTY_PAYLOAD_SHA256.to_string();
    }
    let mut hasher = Sha256::new();
    hasher.update(data);
    hex::encode(hasher.finalize())
}

fn hmac_sha256(key: &[u8], data: &[u8]) -> [u8; 32] {
    let mut mac = HmacSha256::new_from_slice(key).expect("HMAC-SHA256 accepts any key length");
    mac.update(data);
    let out = mac.finalize().into_bytes();
    let mut arr = [0u8; 32];
    arr.copy_from_slice(&out);
    arr
}

/// 派生 AWS SigV4 签名密钥：`AWS4 + secret -> date -> region -> service -> aws4_request`。
pub fn derive_signing_key(
    secret_key: &str,
    date_stamp: &str,
    region: &str,
    service: &str,
) -> [u8; 32] {
    let mut k_secret = Vec::with_capacity(4 + secret_key.len());
    k_secret.extend_from_slice(b"AWS4");
    k_secret.extend_from_slice(secret_key.as_bytes());
    let k_date = hmac_sha256(&k_secret, date_stamp.as_bytes());
    let k_region = hmac_sha256(&k_date, region.as_bytes());
    let k_service = hmac_sha256(&k_region, service.as_bytes());
    hmac_sha256(&k_service, b"aws4_request")
}

/// 规范化 HTTP 请求头值（去首尾空白，连续空格/制表符合并为单个空格）。
fn normalize_header_value(val: &str) -> String {
    let trimmed = val.trim();
    let mut out = String::with_capacity(trimmed.len());
    let mut prev_ws = false;
    for ch in trimmed.chars() {
        if ch == ' ' || ch == '\t' {
            if !prev_ws {
                out.push(' ');
                prev_ws = true;
            }
        } else {
            out.push(ch);
            prev_ws = false;
        }
    }
    out
}

/// 规范化并合并排序请求头，返回 `(canonical_headers, signed_headers)`。
fn build_canonical_headers(raw: &[(&str, &str)]) -> (String, String) {
    let mut pairs: Vec<(String, String)> = raw
        .iter()
        .map(|(k, v)| (k.trim().to_ascii_lowercase(), normalize_header_value(v)))
        .collect();
    pairs.sort_by(|a, b| a.0.cmp(&b.0));

    // 同名请求头按 SigV4 规则以逗号合并
    let mut merged: Vec<(String, String)> = Vec::with_capacity(pairs.len());
    for (k, v) in pairs {
        if let Some(last) = merged.last_mut() {
            if last.0 == k {
                last.1.push(',');
                last.1.push_str(&v);
                continue;
            }
        }
        merged.push((k, v));
    }

    let mut canonical = String::new();
    let mut signed = String::new();
    for (idx, (k, v)) in merged.iter().enumerate() {
        canonical.push_str(k);
        canonical.push(':');
        canonical.push_str(v);
        canonical.push('\n');
        if idx > 0 {
            signed.push(';');
        }
        signed.push_str(k);
    }
    (canonical, signed)
}

/// 为 S3 HTTP 请求生成 AWS SigV4 请求头签名。
///
/// 默认签名的核心头为 `host;x-amz-content-sha256;x-amz-date`（若有 `extra_signed_headers` 也会自动并入并按字母序签名）。
#[allow(clippy::too_many_arguments)]
pub fn sign_request_headers(
    method: &str,
    scheme: &str,
    host: &str,
    canonical_uri: &str,
    query: &[(&str, &str)],
    extra_signed_headers: &[(&str, &str)],
    payload_hash: &str,
    access_key: &str,
    secret_key: &str,
    region: &str,
    now: DateTime<Utc>,
) -> SignedRequest {
    let amz_date = now.format("%Y%m%dT%H%M%SZ").to_string();
    let date_stamp = now.format("%Y%m%d").to_string();
    let canonical_query = canonical_query_string(query);

    let mut headers: Vec<(&str, &str)> = Vec::with_capacity(3 + extra_signed_headers.len());
    headers.push(("host", host));
    headers.push(("x-amz-content-sha256", payload_hash));
    headers.push(("x-amz-date", &amz_date));
    for &(k, v) in extra_signed_headers {
        let kl = k.trim();
        if !kl.eq_ignore_ascii_case("host")
            && !kl.eq_ignore_ascii_case("x-amz-content-sha256")
            && !kl.eq_ignore_ascii_case("x-amz-date")
        {
            headers.push((kl, v));
        }
    }

    let (canonical_headers, signed_headers) = build_canonical_headers(&headers);
    let canonical_request = format!(
        "{method}\n{canonical_uri}\n{canonical_query}\n{canonical_headers}\n{signed_headers}\n{payload_hash}"
    );
    let credential_scope = format!("{date_stamp}/{region}/s3/aws4_request");
    let hashed_canonical = sha256_hex(canonical_request.as_bytes());
    let string_to_sign =
        format!("AWS4-HMAC-SHA256\n{amz_date}\n{credential_scope}\n{hashed_canonical}");

    let signing_key = derive_signing_key(secret_key, &date_stamp, region, "s3");
    let signature = hex::encode(hmac_sha256(&signing_key, string_to_sign.as_bytes()));
    let authorization = format!(
        "AWS4-HMAC-SHA256 Credential={access_key}/{credential_scope}, SignedHeaders={signed_headers}, Signature={signature}"
    );

    let url = if canonical_query.is_empty() {
        format!("{scheme}://{host}{canonical_uri}")
    } else {
        format!("{scheme}://{host}{canonical_uri}?{canonical_query}")
    };

    SignedRequest {
        url,
        host: host.to_string(),
        amz_date,
        payload_hash: payload_hash.to_string(),
        signed_headers,
        authorization,
        signature,
        canonical_request,
        string_to_sign,
    }
}

/// 生成 AWS SigV4 查询串预签名 URL（支持 GET 下载与 PUT 上传，载荷哈希使用 `UNSIGNED-PAYLOAD`）。
#[allow(clippy::too_many_arguments)]
pub fn presign_url(
    method: &str,
    scheme: &str,
    host: &str,
    canonical_uri: &str,
    extra_query: &[(&str, &str)],
    extra_signed_headers: &[(&str, &str)],
    expires_secs: u32,
    access_key: &str,
    secret_key: &str,
    region: &str,
    now: DateTime<Utc>,
) -> SignedPresign {
    let amz_date = now.format("%Y%m%dT%H%M%SZ").to_string();
    let date_stamp = now.format("%Y%m%d").to_string();
    let expires = expires_secs.clamp(1, 604_800).to_string();
    let credential_scope = format!("{date_stamp}/{region}/s3/aws4_request");
    let credential = format!("{access_key}/{credential_scope}");

    let mut headers: Vec<(&str, &str)> = Vec::with_capacity(1 + extra_signed_headers.len());
    headers.push(("host", host));
    for &(k, v) in extra_signed_headers {
        let kl = k.trim();
        if !kl.eq_ignore_ascii_case("host") {
            headers.push((kl, v));
        }
    }
    let (canonical_headers, signed_headers) = build_canonical_headers(&headers);

    let mut query: Vec<(&str, &str)> = Vec::with_capacity(5 + extra_query.len());
    query.extend_from_slice(extra_query);
    query.push(("X-Amz-Algorithm", "AWS4-HMAC-SHA256"));
    query.push(("X-Amz-Credential", &credential));
    query.push(("X-Amz-Date", &amz_date));
    query.push(("X-Amz-Expires", &expires));
    query.push(("X-Amz-SignedHeaders", &signed_headers));

    let canonical_query = canonical_query_string(&query);
    let canonical_request = format!(
        "{method}\n{canonical_uri}\n{canonical_query}\n{canonical_headers}\n{signed_headers}\n{UNSIGNED_PAYLOAD}"
    );
    let hashed_canonical = sha256_hex(canonical_request.as_bytes());
    let string_to_sign =
        format!("AWS4-HMAC-SHA256\n{amz_date}\n{credential_scope}\n{hashed_canonical}");

    let signing_key = derive_signing_key(secret_key, &date_stamp, region, "s3");
    let signature = hex::encode(hmac_sha256(&signing_key, string_to_sign.as_bytes()));

    let url = format!(
        "{scheme}://{host}{canonical_uri}?{canonical_query}&X-Amz-Signature={signature}"
    );

    SignedPresign {
        url,
        signature,
        canonical_request,
        string_to_sign,
    }
}
