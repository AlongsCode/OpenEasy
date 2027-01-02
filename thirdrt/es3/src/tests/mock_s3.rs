//! 内存态 S3 HTTP 测试服务端（含真实 AWS SigV4 请求头与预签名 URL 验签）。

use std::collections::{BTreeMap, HashMap, HashSet};
use std::net::SocketAddr;
use std::sync::atomic::{AtomicU32, Ordering};
use std::sync::{Arc, Mutex};

use bytes::Bytes;
use chrono::{TimeZone, Utc};
use http::{Method, Request, Response, StatusCode};
use http_body_util::{BodyExt, Full};
use hyper::body::Incoming;
use hyper::server::conn::http1;
use hyper::service::service_fn;
use hyper_util::rt::TokioIo;
use tokio::net::TcpListener;

use crate::{client, sigv4, xml};

// ========================================================================
// Mock S3 HTTP Server (Hyper 1.x + Real SigV4 Signature Verifier)
// ========================================================================

#[derive(Clone)]
pub(super) struct StoredObj {
    data: Vec<u8>,
    content_type: String,
    etag: String,
    last_modified: String,
}

pub(super) struct MultipartState {
    bucket: String,
    key: String,
    content_type: String,
    parts: BTreeMap<u32, (String, Vec<u8>)>,
}

#[derive(Default)]
pub(super) struct MockS3Store {
    pub(super) buckets: HashSet<String>,
    pub(super) bucket_regions: HashMap<String, String>,
    objects: HashMap<String, BTreeMap<String, StoredObj>>,
    pub(super) uploads: HashMap<String, MultipartState>,
    pub(super) aborted_uploads: Vec<String>,
    next_upload_seq: u64,
}

pub(super) struct MockS3Server {
    addr: SocketAddr,
    pub(super) store: Arc<Mutex<MockS3Store>>,
    pub(super) fail_part_number: Arc<AtomicU32>,
}

impl MockS3Server {
    pub(super) const ACCESS_KEY: &'static str = "TESTAKIA123456";
    pub(super) const SECRET_KEY: &'static str = "testSecretKey/987654321+ABC";

    pub(super) fn start() -> Self {
        let store = Arc::new(Mutex::new(MockS3Store::default()));
        let fail_part_number = Arc::new(AtomicU32::new(0));
        let store_srv = Arc::clone(&store);
        let fail_srv = Arc::clone(&fail_part_number);

        let addr = client::block_on(async move {
            let listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
            let local_addr = listener.local_addr().unwrap();
            tokio::spawn(async move {
                loop {
                    let Ok((stream, _)) = listener.accept().await else {
                        break;
                    };
                    let io = TokioIo::new(stream);
                    let st = Arc::clone(&store_srv);
                    let fp = Arc::clone(&fail_srv);
                    tokio::spawn(async move {
                        let svc = service_fn(move |req| {
                            handle_mock_s3_req(req, Arc::clone(&st), Arc::clone(&fp))
                        });
                        let _ = http1::Builder::new().serve_connection(io, svc).await;
                    });
                }
            });
            local_addr
        });

        Self {
            addr,
            store,
            fail_part_number,
        }
    }

    pub(super) fn endpoint(&self) -> String {
        format!("http://{}", self.addr)
    }
}

fn parse_raw_query(query: &str) -> Vec<(String, String)> {
    if query.is_empty() {
        return Vec::new();
    }
    query
        .split('&')
        .filter(|s| !s.is_empty())
        .map(|pair| {
            if let Some((k, v)) = pair.split_once('=') {
                (
                    urlencoding::decode(k).unwrap_or_default().into_owned(),
                    urlencoding::decode(v).unwrap_or_default().into_owned(),
                )
            } else {
                (
                    urlencoding::decode(pair).unwrap_or_default().into_owned(),
                    String::new(),
                )
            }
        })
        .collect()
}

fn xml_error_resp(status: StatusCode, code: &str, msg: &str) -> Response<Full<Bytes>> {
    let body = format!(
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?><Error><Code>{}</Code><Message>{}</Message></Error>",
        xml::xml_escape(code),
        xml::xml_escape(msg)
    );
    Response::builder()
        .status(status)
        .header("content-type", "application/xml")
        .body(Full::new(Bytes::from(body)))
        .unwrap()
}

fn verify_sigv4_request(
    method: &str,
    raw_path: &str,
    query_pairs: &[(String, String)],
    headers: &http::HeaderMap,
    body: &[u8],
) -> Result<(), String> {
    let host = headers
        .get("host")
        .and_then(|v| v.to_str().ok())
        .ok_or_else(|| "missing Host header".to_string())?;

    // Branch 1: Query-String Presigned URL
    if let Some((_, algo)) = query_pairs.iter().find(|(k, _)| k == "X-Amz-Algorithm") {
        if algo != "AWS4-HMAC-SHA256" {
            return Err(format!("unsupported algorithm: {algo}"));
        }
        let cred = query_pairs
            .iter()
            .find(|(k, _)| k == "X-Amz-Credential")
            .map(|(_, v)| v.as_str())
            .ok_or("missing X-Amz-Credential")?;
        let amz_date = query_pairs
            .iter()
            .find(|(k, _)| k == "X-Amz-Date")
            .map(|(_, v)| v.as_str())
            .ok_or("missing X-Amz-Date")?;
        let expires: u32 = query_pairs
            .iter()
            .find(|(k, _)| k == "X-Amz-Expires")
            .and_then(|(_, v)| v.parse().ok())
            .ok_or("missing X-Amz-Expires")?;
        let signed_hdrs = query_pairs
            .iter()
            .find(|(k, _)| k == "X-Amz-SignedHeaders")
            .map(|(_, v)| v.as_str())
            .ok_or("missing X-Amz-SignedHeaders")?;
        let got_sig = query_pairs
            .iter()
            .find(|(k, _)| k == "X-Amz-Signature")
            .map(|(_, v)| v.as_str())
            .ok_or("missing X-Amz-Signature")?;

        let parts: Vec<&str> = cred.split('/').collect();
        if parts.len() != 5 || parts[0] != MockS3Server::ACCESS_KEY {
            return Err(format!("invalid credential: {cred}"));
        }
        let region = parts[2];
        let dt = chrono::NaiveDateTime::parse_from_str(amz_date, "%Y%m%dT%H%M%SZ")
            .map_err(|e| format!("bad X-Amz-Date: {e}"))?;
        let now = Utc.from_utc_datetime(&dt);

        let extra_query: Vec<(&str, &str)> = query_pairs
            .iter()
            .filter(|(k, _)| !k.starts_with("X-Amz-"))
            .map(|(k, v)| (k.as_str(), v.as_str()))
            .collect();

        let mut extra_signed: Vec<(&str, &str)> = Vec::new();
        for hname in signed_hdrs.split(';') {
            if hname == "host" {
                continue;
            }
            let val = headers
                .get(hname)
                .and_then(|v| v.to_str().ok())
                .ok_or_else(|| format!("missing signed header {hname}"))?;
            extra_signed.push((hname, val));
        }

        let expected = sigv4::presign_url(
            method,
            "http",
            host,
            raw_path,
            &extra_query,
            &extra_signed,
            expires,
            MockS3Server::ACCESS_KEY,
            MockS3Server::SECRET_KEY,
            region,
            now,
        );
        if expected.signature != got_sig {
            return Err(format!(
                "presign signature mismatch: expected {}, got {}",
                expected.signature, got_sig
            ));
        }
        return Ok(());
    }

    // Branch 2: Authorization Header SigV4
    let auth = headers
        .get("authorization")
        .and_then(|v| v.to_str().ok())
        .ok_or("missing Authorization header")?;
    let rest = auth
        .strip_prefix("AWS4-HMAC-SHA256 ")
        .ok_or("bad Authorization prefix")?;
    let mut cred = "";
    let mut signed_hdrs = "";
    let mut got_sig = "";
    for part in rest.split(',') {
        let p = part.trim();
        if let Some(v) = p.strip_prefix("Credential=") {
            cred = v;
        } else if let Some(v) = p.strip_prefix("SignedHeaders=") {
            signed_hdrs = v;
        } else if let Some(v) = p.strip_prefix("Signature=") {
            got_sig = v;
        }
    }
    let cparts: Vec<&str> = cred.split('/').collect();
    if cparts.len() != 5 || cparts[0] != MockS3Server::ACCESS_KEY {
        return Err(format!("invalid credential: {cred}"));
    }
    let region = cparts[2];
    let amz_date = headers
        .get("x-amz-date")
        .and_then(|v| v.to_str().ok())
        .ok_or("missing x-amz-date")?;
    let payload_hash = headers
        .get("x-amz-content-sha256")
        .and_then(|v| v.to_str().ok())
        .ok_or("missing x-amz-content-sha256")?;
    let actual_hash = sigv4::sha256_hex(body);
    if payload_hash != sigv4::UNSIGNED_PAYLOAD && payload_hash != actual_hash {
        return Err(format!(
            "payload sha256 mismatch: header {payload_hash} != actual {actual_hash}"
        ));
    }

    let dt = chrono::NaiveDateTime::parse_from_str(amz_date, "%Y%m%dT%H%M%SZ")
        .map_err(|e| format!("bad x-amz-date: {e}"))?;
    let now = Utc.from_utc_datetime(&dt);

    let q_refs: Vec<(&str, &str)> = query_pairs
        .iter()
        .map(|(k, v)| (k.as_str(), v.as_str()))
        .collect();
    let mut extra_signed: Vec<(&str, &str)> = Vec::new();
    for hname in signed_hdrs.split(';') {
        if matches!(hname, "host" | "x-amz-content-sha256" | "x-amz-date") {
            continue;
        }
        let val = headers
            .get(hname)
            .and_then(|v| v.to_str().ok())
            .ok_or_else(|| format!("missing signed header {hname}"))?;
        extra_signed.push((hname, val));
    }

    let expected = sigv4::sign_request_headers(
        method,
        "http",
        host,
        raw_path,
        &q_refs,
        &extra_signed,
        payload_hash,
        MockS3Server::ACCESS_KEY,
        MockS3Server::SECRET_KEY,
        region,
        now,
    );
    if expected.signature != got_sig {
        return Err(format!(
            "header signature mismatch: expected {}, got {}",
            expected.signature, got_sig
        ));
    }
    Ok(())
}

async fn handle_mock_s3_req(
    req: Request<Incoming>,
    store: Arc<Mutex<MockS3Store>>,
    fail_part_number: Arc<AtomicU32>,
) -> Result<Response<Full<Bytes>>, hyper::Error> {
    let method = req.method().clone();
    let uri = req.uri().clone();
    let raw_path = uri.path().to_string();
    let raw_query = uri.query().unwrap_or("").to_string();
    let headers = req.headers().clone();
    let body_bytes = req.into_body().collect().await?.to_bytes().to_vec();

    let query_pairs = parse_raw_query(&raw_query);
    if let Err(err) = verify_sigv4_request(
        method.as_str(),
        &raw_path,
        &query_pairs,
        &headers,
        &body_bytes,
    ) {
        return Ok(xml_error_resp(
            StatusCode::FORBIDDEN,
            "SignatureDoesNotMatch",
            &err,
        ));
    }

    // Parse path-style: /{bucket} or /{bucket}/{key...}
    let trimmed = raw_path.strip_prefix('/').unwrap_or(&raw_path);
    let (bucket_enc, key_enc_opt) = match trimmed.split_once('/') {
        Some((b, k)) if !k.is_empty() => (b, Some(k)),
        Some((b, _)) => (b, None),
        None => (trimmed, None),
    };
    let bucket = urlencoding::decode(bucket_enc)
        .unwrap_or_default()
        .into_owned();
    let key_opt = key_enc_opt.map(|k| {
        k.split('/')
            .map(|seg| urlencoding::decode(seg).unwrap_or_default().into_owned())
            .collect::<Vec<_>>()
            .join("/")
    });

    let query_val = |name: &str| -> Option<String> {
        query_pairs
            .iter()
            .find(|(k, _)| k == name)
            .map(|(_, v)| v.clone())
    };
    let has_query = |name: &str| -> bool { query_pairs.iter().any(|(k, _)| k == name) };

    let mut st = store.lock().unwrap();

    // Bucket-level operations
    if key_opt.is_none() {
        if method == Method::PUT {
            let body_text = String::from_utf8_lossy(&body_bytes);
            let loc = xml::find_tag_text(&body_text, "LocationConstraint")
                .unwrap_or_else(|| "us-east-1".to_string());
            st.buckets.insert(bucket.clone());
            st.bucket_regions.insert(bucket.clone(), loc);
            st.objects.entry(bucket).or_default();
            return Ok(Response::builder()
                .status(StatusCode::OK)
                .body(Full::new(Bytes::new()))
                .unwrap());
        }
        if method == Method::GET && query_val("list-type").as_deref() == Some("2") {
            if !st.buckets.contains(&bucket) {
                return Ok(xml_error_resp(
                    StatusCode::NOT_FOUND,
                    "NoSuchBucket",
                    "The specified bucket does not exist",
                ));
            }
            let prefix = query_val("prefix").unwrap_or_default();
            let max_keys: usize = query_val("max-keys")
                .and_then(|s| s.parse().ok())
                .unwrap_or(1000);
            let start_idx: usize = query_val("continuation-token")
                .and_then(|s| s.strip_prefix("tok:").and_then(|n| n.parse().ok()))
                .unwrap_or(0);

            let matching: Vec<(&String, &StoredObj)> = st
                .objects
                .get(&bucket)
                .into_iter()
                .flat_map(|m| m.iter())
                .filter(|(k, _)| k.starts_with(&prefix))
                .collect();

            let end_idx = (start_idx + max_keys).min(matching.len());
            let is_truncated = end_idx < matching.len();
            let page = if start_idx < matching.len() {
                &matching[start_idx..end_idx]
            } else {
                &[]
            };

            let mut xml_out = String::from(
                "<?xml version=\"1.0\" encoding=\"UTF-8\"?><ListBucketResult xmlns=\"http://s3.amazonaws.com/doc/2006-03-01/\">",
            );
            xml_out.push_str(&format!("<Name>{}</Name>", xml::xml_escape(&bucket)));
            xml_out.push_str(&format!("<Prefix>{}</Prefix>", xml::xml_escape(&prefix)));
            xml_out.push_str(&format!("<KeyCount>{}</KeyCount>", page.len()));
            xml_out.push_str(&format!("<MaxKeys>{max_keys}</MaxKeys>"));
            xml_out.push_str(&format!("<IsTruncated>{is_truncated}</IsTruncated>"));
            if is_truncated {
                xml_out.push_str(&format!(
                    "<NextContinuationToken>tok:{end_idx}</NextContinuationToken>"
                ));
            }
            for (k, obj) in page {
                xml_out.push_str("<Contents>");
                xml_out.push_str(&format!("<Key>{}</Key>", xml::xml_escape(k)));
                xml_out.push_str(&format!(
                    "<LastModified>{}</LastModified>",
                    xml::xml_escape(&obj.last_modified)
                ));
                xml_out.push_str(&format!(
                    "<ETag>&quot;{}&quot;</ETag>",
                    xml::xml_escape(&obj.etag)
                ));
                xml_out.push_str(&format!("<Size>{}</Size>", obj.data.len()));
                xml_out.push_str("</Contents>");
            }
            xml_out.push_str("</ListBucketResult>");
            return Ok(Response::builder()
                .status(StatusCode::OK)
                .header("content-type", "application/xml")
                .body(Full::new(Bytes::from(xml_out)))
                .unwrap());
        }
        return Ok(xml_error_resp(
            StatusCode::BAD_REQUEST,
            "InvalidRequest",
            "unsupported bucket request",
        ));
    }

    let key = key_opt.unwrap();
    if !st.buckets.contains(&bucket) {
        return Ok(xml_error_resp(
            StatusCode::NOT_FOUND,
            "NoSuchBucket",
            "The specified bucket does not exist",
        ));
    }

    // Multipart Upload Initiate: POST /{bucket}/{key}?uploads
    if method == Method::POST && has_query("uploads") {
        st.next_upload_seq += 1;
        let upload_id = format!("upload-{}", st.next_upload_seq);
        let ct = headers
            .get("content-type")
            .and_then(|v| v.to_str().ok())
            .unwrap_or("application/octet-stream")
            .to_string();
        st.uploads.insert(
            upload_id.clone(),
            MultipartState {
                bucket: bucket.clone(),
                key: key.clone(),
                content_type: ct,
                parts: BTreeMap::new(),
            },
        );
        let body = format!(
            "<?xml version=\"1.0\" encoding=\"UTF-8\"?><InitiateMultipartUploadResult><Bucket>{}</Bucket><Key>{}</Key><UploadId>{}</UploadId></InitiateMultipartUploadResult>",
            xml::xml_escape(&bucket),
            xml::xml_escape(&key),
            xml::xml_escape(&upload_id)
        );
        return Ok(Response::builder()
            .status(StatusCode::OK)
            .header("content-type", "application/xml")
            .body(Full::new(Bytes::from(body)))
            .unwrap());
    }

    // Multipart Upload Part: PUT /{bucket}/{key}?partNumber=N&uploadId=ID
    if method == Method::PUT && has_query("uploadId") && has_query("partNumber") {
        let upload_id = query_val("uploadId").unwrap_or_default();
        let part_num: u32 = query_val("partNumber")
            .and_then(|s| s.parse().ok())
            .unwrap_or(0);
        if fail_part_number.load(Ordering::SeqCst) == part_num && part_num > 0 {
            return Ok(xml_error_resp(
                StatusCode::INTERNAL_SERVER_ERROR,
                "InternalError",
                &format!("injected failure on part {part_num}"),
            ));
        }
        let Some(up) = st.uploads.get_mut(&upload_id) else {
            return Ok(xml_error_resp(
                StatusCode::NOT_FOUND,
                "NoSuchUpload",
                "uploadId not found",
            ));
        };
        let etag = sigv4::sha256_hex(&body_bytes)[..32].to_string();
        up.parts.insert(part_num, (etag.clone(), body_bytes));
        return Ok(Response::builder()
            .status(StatusCode::OK)
            .header("etag", format!("\"{etag}\""))
            .body(Full::new(Bytes::new()))
            .unwrap());
    }

    // Multipart Complete: POST /{bucket}/{key}?uploadId=ID
    if method == Method::POST && has_query("uploadId") {
        let upload_id = query_val("uploadId").unwrap_or_default();
        let Some(up) = st.uploads.remove(&upload_id) else {
            return Ok(xml_error_resp(
                StatusCode::NOT_FOUND,
                "NoSuchUpload",
                "uploadId not found",
            ));
        };
        let req_xml = String::from_utf8_lossy(&body_bytes);
        let part_blocks = xml::find_all_tag_blocks(&req_xml, "Part");
        let mut combined = Vec::new();
        for pb in &part_blocks {
            let pn: u32 = xml::find_tag_text(pb, "PartNumber")
                .and_then(|s| s.trim().parse().ok())
                .unwrap_or(0);
            let req_etag = xml::find_tag_text(pb, "ETag")
                .map(|s| xml::strip_etag_quotes(&s))
                .unwrap_or_default();
            let Some((stored_etag, part_data)) = up.parts.get(&pn) else {
                return Ok(xml_error_resp(
                    StatusCode::BAD_REQUEST,
                    "InvalidPart",
                    &format!("missing part {pn}"),
                ));
            };
            if stored_etag != &req_etag {
                return Ok(xml_error_resp(
                    StatusCode::BAD_REQUEST,
                    "InvalidPart",
                    "ETag mismatch",
                ));
            }
            combined.extend_from_slice(part_data);
        }
        let final_etag = format!("{}-{}", &sigv4::sha256_hex(&combined)[..16], part_blocks.len());
        st.objects.entry(up.bucket.clone()).or_default().insert(
            up.key.clone(),
            StoredObj {
                data: combined,
                content_type: up.content_type,
                etag: final_etag.clone(),
                last_modified: "Wed, 30 Dec 2026 05:00:00 GMT".to_string(),
            },
        );
        let body = format!(
            "<CompleteMultipartUploadResult><Bucket>{}</Bucket><Key>{}</Key><ETag>&quot;{}&quot;</ETag></CompleteMultipartUploadResult>",
            xml::xml_escape(&up.bucket),
            xml::xml_escape(&up.key),
            xml::xml_escape(&final_etag)
        );
        return Ok(Response::builder()
            .status(StatusCode::OK)
            .header("content-type", "application/xml")
            .body(Full::new(Bytes::from(body)))
            .unwrap());
    }

    // Multipart Abort: DELETE /{bucket}/{key}?uploadId=ID
    if method == Method::DELETE && has_query("uploadId") {
        let upload_id = query_val("uploadId").unwrap_or_default();
        st.uploads.remove(&upload_id);
        st.aborted_uploads.push(upload_id);
        return Ok(Response::builder()
            .status(StatusCode::NO_CONTENT)
            .body(Full::new(Bytes::new()))
            .unwrap());
    }

    // Standard Object Operations: PUT / HEAD / GET / DELETE
    match method {
        Method::PUT => {
            let ct = headers
                .get("content-type")
                .and_then(|v| v.to_str().ok())
                .unwrap_or("application/octet-stream")
                .to_string();
            let etag = sigv4::sha256_hex(&body_bytes)[..32].to_string();
            st.objects.entry(bucket).or_default().insert(
                key,
                StoredObj {
                    data: body_bytes,
                    content_type: ct,
                    etag: etag.clone(),
                    last_modified: "Wed, 30 Dec 2026 05:00:00 GMT".to_string(),
                },
            );
            Ok(Response::builder()
                .status(StatusCode::OK)
                .header("etag", format!("\"{etag}\""))
                .body(Full::new(Bytes::new()))
                .unwrap())
        }
        Method::HEAD => {
            if let Some(obj) = st.objects.get(&bucket).and_then(|m| m.get(&key)) {
                Ok(Response::builder()
                    .status(StatusCode::OK)
                    .header("content-length", obj.data.len().to_string())
                    .header("content-type", obj.content_type.as_str())
                    .header("etag", format!("\"{}\"", obj.etag))
                    .header("last-modified", obj.last_modified.as_str())
                    .body(Full::new(Bytes::new()))
                    .unwrap())
            } else {
                Ok(Response::builder()
                    .status(StatusCode::NOT_FOUND)
                    .body(Full::new(Bytes::new()))
                    .unwrap())
            }
        }
        Method::GET => {
            if let Some(obj) = st.objects.get(&bucket).and_then(|m| m.get(&key)) {
                Ok(Response::builder()
                    .status(StatusCode::OK)
                    .header("content-type", obj.content_type.as_str())
                    .header("etag", format!("\"{}\"", obj.etag))
                    .header("last-modified", obj.last_modified.as_str())
                    .body(Full::new(Bytes::from(obj.data.clone())))
                    .unwrap())
            } else {
                Ok(xml_error_resp(
                    StatusCode::NOT_FOUND,
                    "NoSuchKey",
                    "The specified key does not exist.",
                ))
            }
        }
        Method::DELETE => {
            if let Some(m) = st.objects.get_mut(&bucket) {
                m.remove(&key);
            }
            Ok(Response::builder()
                .status(StatusCode::NO_CONTENT)
                .body(Full::new(Bytes::new()))
                .unwrap())
        }
        _ => Ok(xml_error_resp(
            StatusCode::METHOD_NOT_ALLOWED,
            "MethodNotAllowed",
            "method not allowed",
        )),
    }
}
