//! HTTPS 证书加载/自签、Multipart 解析、静态文件 Range/ETag 托管与异步路由/中间件任务完成桥接。

use core::ffi::c_void;
use std::borrow::Cow;
use std::collections::HashMap;
use std::fs::File;
use std::io::{BufReader, Read, Seek, SeekFrom};
use std::path::{Component, Path, PathBuf};
use std::sync::atomic::Ordering;
use std::sync::Arc;
use std::time::UNIX_EPOCH;

use bytes::Bytes;
use edk::abi::{MDataInf, SDT_BOOL, SDT_NULL};
use futures_util::stream;
use http_body_util::{BodyExt, Full};
use hyper::body::Incoming;
use hyper::Response;
use tokio::sync::oneshot;
use tokio_rustls::TlsAcceptor;

use super::pipeline::{apply_cors_headers, build_hyper_response};
use super::{CorsConfig, HttpServerInner, RespBody};
use crate::runtime::{HttpRequestInner, HttpResponseInner, UploadedFile};

pub(super) fn append_session_cookie_if_needed(
    req: &HttpRequestInner,
    hdrs: &mut Vec<(Cow<'static, str>, Cow<'static, str>)>,
) {
    if req.session_store.is_none() {
        return;
    }
    if req.session_destroyed.load(Ordering::Acquire) {
        hdrs.push((
            Cow::Borrowed("Set-Cookie"),
            Cow::Owned(format!(
                "{}=; Path=/; Max-Age=0; HttpOnly",
                req.session_cookie_name
            )),
        ));
    } else if req.session_created.load(Ordering::Acquire) {
        let sid = req.session_id.read().unwrap_or_else(|e| e.into_inner()).clone();
        if !sid.is_empty() {
            hdrs.push((
                Cow::Borrowed("Set-Cookie"),
                Cow::Owned(format!(
                    "{}={}; Path=/; Max-Age={}; HttpOnly; SameSite=Lax",
                    req.session_cookie_name, sid, req.session_ttl_secs
                )),
            ));
        }
    }
}

pub(super) async fn collect_body_limited(
    mut incoming: Incoming,
    limit: usize,
) -> Result<Vec<u8>, ()> {
    let mut out = Vec::new();
    while let Some(frame_res) = incoming.frame().await {
        let frame = frame_res.map_err(|_| ())?;
        if let Ok(data) = frame.into_data() {
            if out.len().saturating_add(data.len()) > limit {
                return Err(());
            }
            out.extend_from_slice(&data);
        }
    }
    Ok(out)
}

pub fn generate_self_signed_cert(
    hosts_csv: &str,
    cert_out_path: &str,
    key_out_path: &str,
) -> Result<(String, String), String> {
    let sans: Vec<String> = if hosts_csv.trim().is_empty() {
        vec!["localhost".to_string(), "127.0.0.1".to_string()]
    } else {
        hosts_csv
            .split(|c| c == ',' || c == ';' || c == ' ')
            .map(|s| s.trim().to_string())
            .filter(|s| !s.is_empty())
            .collect()
    };
    let ck = rcgen::generate_simple_self_signed(sans).map_err(|e| e.to_string())?;
    let cert_pem = ck.cert.pem();
    let key_pem = ck.key_pair.serialize_pem();
    if !cert_out_path.is_empty() {
        std::fs::write(cert_out_path, &cert_pem).map_err(|e| e.to_string())?;
    }
    if !key_out_path.is_empty() {
        std::fs::write(key_out_path, &key_pem).map_err(|e| e.to_string())?;
    }
    Ok((cert_pem, key_pem))
}

pub(super) fn load_tls_acceptor(cert_path: &str, key_path: &str) -> Result<TlsAcceptor, String> {
    let cert_file = File::open(cert_path).map_err(|e| e.to_string())?;
    let mut cert_reader = BufReader::new(cert_file);
    let certs: Vec<_> = rustls_pemfile::certs(&mut cert_reader)
        .collect::<Result<_, _>>()
        .map_err(|e| e.to_string())?;
    if certs.is_empty() {
        return Err("empty certificate PEM".to_string());
    }

    let key_file = File::open(key_path).map_err(|e| e.to_string())?;
    let mut key_reader = BufReader::new(key_file);
    let key = rustls_pemfile::private_key(&mut key_reader)
        .map_err(|e| e.to_string())?
        .ok_or_else(|| "no private key found in PEM".to_string())?;

    let mut cfg = rustls::ServerConfig::builder()
        .with_no_client_auth()
        .with_single_cert(certs, key)
        .map_err(|e| e.to_string())?;
    cfg.alpn_protocols = vec![b"h2".to_vec(), b"http/1.1".to_vec()];
    Ok(TlsAcceptor::from(Arc::new(cfg)))
}


pub(super) async fn parse_multipart(
    body: &[u8],
    boundary: String,
    form_params: &mut HashMap<String, String>,
    files: &mut Vec<UploadedFile>,
) {
    let owned = Bytes::copy_from_slice(body);
    let body_stream = stream::once(async move { Ok::<Bytes, std::io::Error>(owned) });
    let mut mp = multer::Multipart::new(body_stream, boundary);
    while let Ok(Some(field)) = mp.next_field().await {
        let name = field.name().unwrap_or("").to_string();
        let file_name = field.file_name().map(|s| s.to_string());
        let content_type = field
            .content_type()
            .map(|m| m.to_string())
            .unwrap_or_else(|| "application/octet-stream".to_string());
        if let Some(fname) = file_name {
            if let Ok(bytes) = field.bytes().await {
                files.push(UploadedFile {
                    field_name: name,
                    file_name: fname,
                    content_type,
                    data: bytes.to_vec(),
                });
            }
        } else if let Ok(txt) = field.text().await {
            if !name.is_empty() {
                form_params.insert(name, txt);
            }
        }
    }
}

pub(super) fn resolve_static_file(server: &HttpServerInner, req_path: &str) -> Option<PathBuf> {
    let mounts = server.static_mounts.read().unwrap_or_else(|e| e.into_inner());
    if mounts.is_empty() {
        return None;
    }
    let decoded = crate::runtime::percent_decode(req_path);
    for m in mounts.iter() {
        let rel = if m.prefix == "/" {
            decoded.trim_start_matches('/')
        } else if let Some(rest) = decoded.strip_prefix(&m.prefix) {
            if rest.is_empty() {
                ""
            } else if let Some(r) = rest.strip_prefix('/') {
                r
            } else {
                continue;
            }
        } else {
            continue;
        };

        // Strict path traversal guard
        let mut safe_rel = PathBuf::new();
        let mut bad = false;
        for comp in Path::new(rel).components() {
            match comp {
                Component::Normal(p) => safe_rel.push(p),
                Component::CurDir => {}
                Component::ParentDir | Component::RootDir | Component::Prefix(_) => {
                    bad = true;
                    break;
                }
            }
        }
        if bad {
            continue;
        }
        let mut candidate = m.root_dir.join(&safe_rel);
        if candidate.is_dir() {
            candidate = candidate.join(&m.index_file);
        }
        if candidate.is_file() {
            if let Ok(canon_file) = std::fs::canonicalize(&candidate) {
                if canon_file.starts_with(&m.canon_root) {
                    return Some(canon_file);
                }
            }
        }
    }
    None
}

#[allow(clippy::too_many_arguments)]
pub(super) fn build_file_http_response(
    file_path: &Path,
    download_name: &str,
    if_none_match: &str,
    range_hdr: &str,
    head_only: bool,
    cors_cfg: &CorsConfig,
    req_origin: &str,
    mut extra_hdrs: Vec<(Cow<'static, str>, Cow<'static, str>)>,
) -> Response<RespBody> {
    let Ok(meta) = std::fs::metadata(file_path) else {
        let mut hdrs = vec![(
            Cow::Borrowed("Content-Type"),
            Cow::Borrowed("text/plain; charset=utf-8"),
        )];
        apply_cors_headers(&mut hdrs, cors_cfg, req_origin);
        return build_hyper_response(
            404,
            hdrs,
            Full::new(Bytes::from_static(b"404 Not Found")).boxed(),
        );
    };
    let total_len = meta.len();
    let mtime_secs = meta
        .modified()
        .ok()
        .and_then(|t| t.duration_since(UNIX_EPOCH).ok())
        .map(|d| d.as_secs())
        .unwrap_or(0);
    let etag = format!("\"{:x}-{:x}\"", total_len, mtime_secs);

    let mime = mime_guess::from_path(file_path)
        .first_or_octet_stream()
        .essence_str()
        .to_string();
    let ct: Cow<'static, str> = if mime == "text/html" {
        Cow::Borrowed("text/html; charset=utf-8")
    } else if mime == "text/plain" {
        Cow::Borrowed("text/plain; charset=utf-8")
    } else if mime == "application/json" {
        Cow::Borrowed("application/json; charset=utf-8")
    } else if mime.starts_with("text/") || mime == "application/javascript" {
        Cow::Owned(format!("{mime}; charset=utf-8"))
    } else {
        Cow::Owned(mime)
    };

    if !extra_hdrs
        .iter()
        .any(|(k, _)| k.eq_ignore_ascii_case("content-type"))
    {
        extra_hdrs.push((Cow::Borrowed("Content-Type"), ct));
    }
    extra_hdrs.push((Cow::Borrowed("ETag"), Cow::Owned(etag.clone())));
    extra_hdrs.push((Cow::Borrowed("Accept-Ranges"), Cow::Borrowed("bytes")));
    if !download_name.is_empty() {
        let safe_name = download_name.replace(['"', '\r', '\n'], "_");
        extra_hdrs.push((
            Cow::Borrowed("Content-Disposition"),
            Cow::Owned(format!("attachment; filename=\"{safe_name}\"")),
        ));
    }
    apply_cors_headers(&mut extra_hdrs, cors_cfg, req_origin);

    // ETag / 304 Not Modified
    if !if_none_match.is_empty() && if_none_match.trim() == etag {
        return build_hyper_response(304, extra_hdrs, Full::new(Bytes::new()).boxed());
    }

    // Parse optional Range header: `bytes=start-end`
    if let Some((start, end)) = parse_byte_range(range_hdr, total_len) {
        let slice_len = (end - start + 1) as usize;
        extra_hdrs.push((
            Cow::Borrowed("Content-Range"),
            Cow::Owned(format!("bytes {start}-{end}/{total_len}")),
        ));
        extra_hdrs.push((
            Cow::Borrowed("Content-Length"),
            Cow::Owned(slice_len.to_string()),
        ));
        if head_only {
            return build_hyper_response(206, extra_hdrs, Full::new(Bytes::new()).boxed());
        }
        let mut buf = vec![0u8; slice_len];
        if let Ok(mut f) = File::open(file_path) {
            if f.seek(SeekFrom::Start(start)).is_ok() && f.read_exact(&mut buf).is_ok() {
                return build_hyper_response(206, extra_hdrs, Full::new(Bytes::from(buf)).boxed());
            }
        }
        return build_hyper_response(
            500,
            extra_hdrs,
            Full::new(Bytes::from_static(b"500 Read Error")).boxed(),
        );
    }

    extra_hdrs.push((
        Cow::Borrowed("Content-Length"),
        Cow::Owned(total_len.to_string()),
    ));
    if head_only {
        return build_hyper_response(200, extra_hdrs, Full::new(Bytes::new()).boxed());
    }
    match std::fs::read(file_path) {
        Ok(data) => build_hyper_response(200, extra_hdrs, Full::new(Bytes::from(data)).boxed()),
        Err(_) => build_hyper_response(
            500,
            extra_hdrs,
            Full::new(Bytes::from_static(b"500 Read Error")).boxed(),
        ),
    }
}

fn parse_byte_range(hdr: &str, total: u64) -> Option<(u64, u64)> {
    if total == 0 {
        return None;
    }
    let rest = hdr.trim().strip_prefix("bytes=")?;
    let first = rest.split(',').next()?.trim();
    let (s_part, e_part) = first.split_once('-')?;
    if s_part.is_empty() {
        let suffix: u64 = e_part.parse().ok()?;
        if suffix == 0 {
            return None;
        }
        let start = total.saturating_sub(suffix);
        return Some((start, total - 1));
    }
    let start: u64 = s_part.parse().ok()?;
    if start >= total {
        return None;
    }
    let end = if e_part.is_empty() {
        total - 1
    } else {
        e_part.parse::<u64>().ok()?.min(total - 1)
    };
    if end < start {
        return None;
    }
    Some((start, end))
}

pub(super) unsafe fn consume_completed_krnln_task(
    avt: &edk::abi::AsyncVTable,
    tid: i64,
    resp: &HttpResponseInner,
) {
    let mut handled_err = false;
    if (avt.struct_size as usize) >= core::mem::size_of::<edk::abi::AsyncVTable>() {
        let mut err = edk::abi::ErrorInfoData::zeroed();
        if (avt.take_error)(tid, &mut err) != 0 {
            let ecode = { err.code };
            let emsg = if err.msg.is_null() {
                String::new()
            } else {
                let s = core::ffi::CStr::from_ptr(err.msg)
                    .to_string_lossy()
                    .into_owned();
                edk::host::free(err.msg as *mut c_void);
                s
            };
            if !err.source.is_null() {
                edk::host::free(err.source as *mut c_void);
            }
            if !err.trace.is_null() {
                edk::host::free(err.trace as *mut c_void);
            }
            let status = if (400..=599).contains(&ecode) {
                ecode as u16
            } else {
                500u16
            };
            let body = serde_json::json!({
                "code": ecode,
                "error": emsg,
            })
            .to_string();
            resp.set_status(status);
            resp.write_json(&body);
            handled_err = true;
        }
    }
    if !handled_err {
        let mut val = MDataInf::zeroed();
        if (avt.take_result)(tid, &mut val) != 0 && val.dt_data_type != SDT_NULL {
            resp.write_return_mdata_if_unwritten(&val);
            let base = val.dt_data_type & !(edk::abi::DT_IS_VAR | edk::abi::DT_IS_ARY);
            if base == edk::abi::SDT_TEXT && !val.value.text_ptr.is_null() {
                edk::host::free(val.value.text_ptr as *mut c_void);
            } else if base == edk::abi::SDT_BIN && !val.value.bin_ptr.is_null() {
                edk::host::free(val.value.bin_ptr as *mut c_void);
            } else if base == edk::abi::JSON_DATA_TYPE && !val.value.compound_data.is_null() {
                if let Some(jvt) = edk::host::json_vtable().as_ref() {
                    let box_ptr = val.value.compound_data as *mut edk::abi::JsonBox;
                    if !(*box_ptr).handle.is_null() {
                        (jvt.release)((*box_ptr).handle);
                    }
                }
                edk::host::free(val.value.compound_data);
            }
        }
    }
}

/// Zero-OS-thread-blocking bridge from `ert` async route task -> Tokio `oneshot`.
pub(super) async fn await_krnln_task_and_write_resp(task_id: i64, resp: &Arc<HttpResponseInner>) {
    let avt = unsafe { edk::host::async_vtable().as_ref() };
    let Some(avt) = avt else {
        return;
    };

    if unsafe { (avt.is_done)(task_id) != 0 } {
        unsafe {
            consume_completed_krnln_task(avt, task_id, resp);
            (avt.release_task)(task_id);
        }
        return;
    }

    let (tx, rx) = oneshot::channel::<()>();
    let raw = Box::into_raw(Box::new(tx)) as *mut c_void;

    unsafe extern "C" fn on_task_done(_tid: i64, user: *mut c_void) {
        let _ = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| unsafe {
            if !user.is_null() {
                let tx = Box::from_raw(user as *mut oneshot::Sender<()>);
                let _ = tx.send(());
            }
        }));
    }

    let already_done = unsafe { (avt.on_complete)(task_id, on_task_done, raw) };
    if already_done != 0 {
        unsafe { drop(Box::from_raw(raw as *mut oneshot::Sender<()>)) };
    } else {
        let _ = rx.await;
    }
    unsafe {
        consume_completed_krnln_task(avt, task_id, resp);
        (avt.release_task)(task_id);
    }
}

unsafe fn consume_completed_krnln_middleware(
    avt: &edk::abi::AsyncVTable,
    tid: i64,
    resp: &HttpResponseInner,
) {
    let mut handled_err = false;
    if (avt.struct_size as usize) >= core::mem::size_of::<edk::abi::AsyncVTable>() {
        let mut err = edk::abi::ErrorInfoData::zeroed();
        if (avt.take_error)(tid, &mut err) != 0 {
            let ecode = { err.code };
            let emsg = if err.msg.is_null() {
                String::new()
            } else {
                let s = core::ffi::CStr::from_ptr(err.msg)
                    .to_string_lossy()
                    .into_owned();
                edk::host::free(err.msg as *mut c_void);
                s
            };
            if !err.source.is_null() {
                edk::host::free(err.source as *mut c_void);
            }
            if !err.trace.is_null() {
                edk::host::free(err.trace as *mut c_void);
            }
            let status = if (400..=599).contains(&ecode) {
                ecode as u16
            } else {
                500u16
            };
            let body = serde_json::json!({
                "code": ecode,
                "error": emsg,
            })
            .to_string();
            resp.set_status(status);
            resp.write_json(&body);
            resp.mark_aborted();
            handled_err = true;
        }
    }
    if !handled_err {
        let mut val = MDataInf::zeroed();
        if (avt.take_result)(tid, &mut val) != 0 && val.dt_data_type != SDT_NULL {
            let base = val.dt_data_type & !(edk::abi::DT_IS_VAR | edk::abi::DT_IS_ARY);
            if base == SDT_BOOL && val.value.bool_val == 0 {
                resp.mark_aborted();
            } else if base == edk::abi::SDT_TEXT && !val.value.text_ptr.is_null() {
                edk::host::free(val.value.text_ptr as *mut c_void);
            } else if base == edk::abi::SDT_BIN && !val.value.bin_ptr.is_null() {
                edk::host::free(val.value.bin_ptr as *mut c_void);
            }
        }
    }
}

/// Zero-OS-thread-blocking bridge for `@异步 = 真` `@中间件` handlers.
/// If the async middleware resolves to `SDT_BOOL == false`, marks `resp` aborted.
pub(super) async fn await_krnln_middleware_task(task_id: i64, resp: &Arc<HttpResponseInner>) {
    let avt = unsafe { edk::host::async_vtable().as_ref() };
    let Some(avt) = avt else {
        return;
    };

    if unsafe { (avt.is_done)(task_id) != 0 } {
        unsafe {
            consume_completed_krnln_middleware(avt, task_id, resp);
            (avt.release_task)(task_id);
        }
        return;
    }

    let (tx, rx) = oneshot::channel::<()>();
    let raw = Box::into_raw(Box::new(tx)) as *mut c_void;

    unsafe extern "C" fn on_mw_done(_tid: i64, user: *mut c_void) {
        let _ = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| unsafe {
            if !user.is_null() {
                let tx = Box::from_raw(user as *mut oneshot::Sender<()>);
                let _ = tx.send(());
            }
        }));
    }

    let already_done = unsafe { (avt.on_complete)(task_id, on_mw_done, raw) };
    if already_done != 0 {
        unsafe { drop(Box::from_raw(raw as *mut oneshot::Sender<()>)) };
    } else {
        let _ = rx.await;
    }
    unsafe {
        consume_completed_krnln_middleware(avt, task_id, resp);
        (avt.release_task)(task_id);
    }
}
