//! HTTP 请求头组装、正文推断、错误分类及底层 reqwest 传输执行。

use core::ffi::c_void;
use core::mem::size_of;
use core::ptr;
use std::collections::HashMap;
use std::path::Path;
use std::sync::Arc;
use std::time::Duration;

use edk::abi::{AsyncVTable, DataType, MDataInf};
use futures_util::StreamExt;
use reqwest::header::{HeaderMap, HeaderName, HeaderValue};
use reqwest::{Client, Method, Version};
use tokio::io::AsyncWriteExt;

use crate::runtime::{encode_json_to_form_urlencoded, parse_header_pairs, BodyKind};

use super::response::ResponseMeta;

pub(super) fn extract_meta(resp: &reqwest::Response) -> ResponseMeta {
    let mut hdrs = HashMap::new();
    for (k, v) in resp.headers() {
        if let Ok(s) = v.to_str() {
            let lk = k.as_str().to_ascii_lowercase();
            hdrs.entry(lk)
                .and_modify(|e: &mut String| {
                    e.push_str(", ");
                    e.push_str(s);
                })
                .or_insert_with(|| s.to_string());
        }
    }
    let protocol = match resp.version() {
        Version::HTTP_10 => "HTTP/1.0",
        Version::HTTP_11 => "HTTP/1.1",
        Version::HTTP_2 => "HTTP/2.0",
        Version::HTTP_3 => "HTTP/3.0",
        _ => "HTTP/1.1",
    }
    .to_string();
    ResponseMeta {
        status: resp.status().as_u16(),
        headers: hdrs,
        final_url: resp.url().to_string(),
        protocol,
    }
}

pub(super) unsafe fn complete_arc_compound_task<T>(
    avt: &AsyncVTable,
    tid: i64,
    type_id: DataType,
    val: Arc<T>,
) {
    let box_ptr = edk::host::alloc(size_of::<*mut c_void>()) as *mut *mut c_void;
    let mut out = MDataInf::zeroed();
    out.dt_data_type = type_id;
    if !box_ptr.is_null() {
        ptr::write_unaligned(box_ptr, Arc::into_raw(val) as *mut c_void);
        out.value.compound_data = box_ptr as *mut c_void;
    }
    (avt.complete_mdata)(tid, &out);
}

fn build_header_map(
    defaults: &HashMap<String, String>,
    content_type: &str,
    extra_headers: &str,
) -> HeaderMap {
    if defaults.is_empty() && content_type.is_empty() && extra_headers.is_empty() {
        return HeaderMap::new();
    }
    let mut map = HeaderMap::with_capacity(defaults.len() + 4);
    for (k, v) in defaults {
        if let (Ok(hn), Ok(hv)) = (
            HeaderName::from_bytes(k.as_bytes()),
            HeaderValue::from_str(v),
        ) {
            map.insert(hn, hv);
        }
    }
    if !content_type.is_empty() {
        if let Ok(hv) = HeaderValue::from_str(content_type) {
            map.insert(reqwest::header::CONTENT_TYPE, hv);
        }
    }
    for (k, v) in parse_header_pairs(extra_headers) {
        if let (Ok(hn), Ok(hv)) = (
            HeaderName::from_bytes(k.as_bytes()),
            HeaderValue::from_str(&v),
        ) {
            map.insert(hn, hv);
        }
    }
    map
}

fn is_form_urlencoded_ct(ct: &str) -> bool {
    let main = ct.split(';').next().unwrap_or("").trim();
    main.eq_ignore_ascii_case("application/x-www-form-urlencoded")
}

fn prepare_headers_and_body(
    defaults: &HashMap<String, String>,
    content_type: &str,
    extra_headers: &str,
    mut body: Vec<u8>,
    body_kind: BodyKind,
) -> (HeaderMap, Vec<u8>) {
    let mut hdrs = build_header_map(defaults, content_type, extra_headers);
    if !body.is_empty() {
        if !hdrs.contains_key(reqwest::header::CONTENT_TYPE) {
            let inferred = match body_kind {
                BodyKind::Json => Some("application/json; charset=utf-8"),
                BodyKind::Text => Some("text/plain; charset=utf-8"),
                BodyKind::Binary => Some("application/octet-stream"),
                BodyKind::Empty => None,
            };
            if let Some(ct) = inferred {
                hdrs.insert(reqwest::header::CONTENT_TYPE, HeaderValue::from_static(ct));
            }
        } else if matches!(body_kind, BodyKind::Json | BodyKind::Text) {
            let wants_form = hdrs
                .get(reqwest::header::CONTENT_TYPE)
                .and_then(|v| v.to_str().ok())
                .map(is_form_urlencoded_ct)
                .unwrap_or(false);
            if wants_form {
                if let Some(encoded) = encode_json_to_form_urlencoded(&body) {
                    body = encoded;
                }
            }
        }
    }
    (hdrs, body)
}

fn classify_reqwest_error(e: reqwest::Error) -> (i32, String) {
    if e.is_timeout() {
        (408, format!("请求超时: {e}"))
    } else if e.is_builder() {
        (400, format!("无效请求或URL: {e}"))
    } else if e.is_redirect() {
        (310, format!("重定向次数过多: {e}"))
    } else if e.is_connect() {
        (503, format!("网络连接失败: {e}"))
    } else if e.is_body() || e.is_decode() {
        (502, format!("读取响应体失败: {e}"))
    } else {
        (503, format!("HTTP请求失败: {e}"))
    }
}

#[allow(clippy::too_many_arguments)]
pub(super) async fn execute_reqwest_classified(
    cli: Client,
    method: String,
    url: String,
    body: Vec<u8>,
    body_kind: BodyKind,
    content_type: String,
    extra_headers: String,
    defaults: Arc<HashMap<String, String>>,
    timeout: Duration,
) -> Result<(ResponseMeta, Vec<u8>), (i32, String)> {
    let m = Method::from_bytes(method.trim().to_ascii_uppercase().as_bytes())
        .unwrap_or(Method::GET);
    let (hdrs, body) = prepare_headers_and_body(&defaults, &content_type, &extra_headers, body, body_kind);
    let mut req = cli.request(m, &url).headers(hdrs).timeout(timeout);
    if !body.is_empty() {
        req = req.body(body);
    }
    let resp = req.send().await.map_err(classify_reqwest_error)?;
    let meta = extract_meta(&resp);
    let bytes = resp.bytes().await.map_err(classify_reqwest_error)?.to_vec();
    Ok((meta, bytes))
}

#[allow(clippy::too_many_arguments)]
pub(super) async fn execute_reqwest(
    cli: Client,
    method: String,
    url: String,
    body: Vec<u8>,
    body_kind: BodyKind,
    content_type: String,
    extra_headers: String,
    defaults: Arc<HashMap<String, String>>,
    timeout: Duration,
) -> Result<(ResponseMeta, Vec<u8>), String> {
    execute_reqwest_classified(
        cli,
        method,
        url,
        body,
        body_kind,
        content_type,
        extra_headers,
        defaults,
        timeout,
    )
    .await
    .map_err(|(_code, msg)| msg)
}

#[allow(clippy::too_many_arguments)]
pub(super) async fn execute_upload_file(
    cli: Client,
    url: String,
    field_name: String,
    file_path: String,
    extra_form_json: String,
    extra_headers: String,
    defaults: Arc<HashMap<String, String>>,
    timeout: Duration,
) -> Result<(ResponseMeta, String), String> {
    let data = tokio::fs::read(&file_path)
        .await
        .map_err(|e| format!("读取上传文件失败: {e}"))?;
    let fname = Path::new(&file_path)
        .file_name()
        .map(|s| s.to_string_lossy().into_owned())
        .unwrap_or_else(|| "file.bin".to_string());
    let mime = mime_guess::from_path(&file_path)
        .first_or_octet_stream()
        .essence_str()
        .to_string();

    let field = if field_name.is_empty() {
        "file".to_string()
    } else {
        field_name
    };
    let part = reqwest::multipart::Part::bytes(data)
        .file_name(fname)
        .mime_str(&mime)
        .map_err(|e| e.to_string())?;
    let mut form = reqwest::multipart::Form::new().part(field, part);

    if !extra_form_json.trim().is_empty() {
        if let Ok(serde_json::Value::Object(map)) = serde_json::from_str(&extra_form_json) {
            for (k, v) in map {
                let s = match v {
                    serde_json::Value::String(s) => s,
                    other => other.to_string(),
                };
                form = form.text(k, s);
            }
        }
    }

    let hdrs = build_header_map(&defaults, "", &extra_headers);
    let resp = cli
        .post(&url)
        .headers(hdrs)
        .multipart(form)
        .timeout(timeout)
        .send()
        .await
        .map_err(|e| e.to_string())?;
    let meta = extract_meta(&resp);
    let text = resp.text().await.map_err(|e| e.to_string())?;
    Ok((meta, text))
}

pub(super) async fn execute_download_file(
    cli: Client,
    url: String,
    save_path: String,
    extra_headers: String,
    defaults: Arc<HashMap<String, String>>,
    timeout: Duration,
) -> Result<ResponseMeta, String> {
    let hdrs = build_header_map(&defaults, "", &extra_headers);
    let resp = cli
        .get(&url)
        .headers(hdrs)
        .timeout(timeout)
        .send()
        .await
        .map_err(|e| e.to_string())?;
    let meta = extract_meta(&resp);
    if !(200..300).contains(&meta.status) {
        return Ok(meta);
    }
    if let Some(parent) = Path::new(&save_path).parent() {
        if !parent.as_os_str().is_empty() {
            let _ = tokio::fs::create_dir_all(parent).await;
        }
    }
    let mut file = tokio::fs::File::create(&save_path)
        .await
        .map_err(|e| format!("创建目标文件失败: {e}"))?;
    let mut stream = resp.bytes_stream();
    while let Some(chunk) = stream.next().await {
        let data = chunk.map_err(|e| e.to_string())?;
        file.write_all(&data).await.map_err(|e| e.to_string())?;
    }
    file.flush().await.map_err(|e| e.to_string())?;
    Ok(meta)
}
