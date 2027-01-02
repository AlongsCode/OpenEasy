//! HTTP/1.1 + HTTP/2 连接受理与请求处理管线（CORS、限流、OpenAPI、路由与中间件调度、Gzip、SSE）。

use core::convert::Infallible;
use std::borrow::Cow;
use std::collections::HashMap;
use std::io::Write;
use std::net::SocketAddr;
use std::path::Path;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, OnceLock, RwLock};

use bytes::Bytes;
use flate2::write::GzEncoder;
use flate2::Compression;
use futures_util::stream;
use http::header::{CACHE_CONTROL, CONTENT_LENGTH, CONTENT_TYPE};
use http::{HeaderName, HeaderValue, Method, StatusCode, Version};
use http_body_util::{BodyExt, Full, StreamBody};
use hyper::body::{Frame, Incoming};
use hyper::service::service_fn;
use hyper::{Request, Response};
use hyper_util::rt::{TokioExecutor, TokioIo};
use hyper_util::server::conn::auto::Builder as AutoConnBuilder;
use tokio::sync::oneshot;
use tokio_rustls::TlsAcceptor;

use super::static_and_tasks::{
    append_session_cookie_if_needed, await_krnln_middleware_task,
    await_krnln_task_and_write_resp, build_file_http_response, collect_body_limited,
    consume_completed_krnln_task, parse_multipart, resolve_static_file,
};
use super::{
    normalize_exact_path, CorsConfig, HttpServerInner, MiddlewareDef, MiddlewareHandler, RespBody,
    RouteHandler,
};
use crate::openapi::render_openapi_docs_html;
use crate::runtime::{
    insert_http_ctx, match_route_pattern, parse_query_string, remove_http_ctx, HttpRequestInner,
    HttpResponseInner, SseStreamInit,
};

pub(super) async fn serve_connection(
    server: Arc<HttpServerInner>,
    stream: tokio::net::TcpStream,
    peer: SocketAddr,
    tls: Option<TlsAcceptor>,
) {
    let svc = service_fn(move |req: Request<Incoming>| {
        let srv = Arc::clone(&server);
        async move { Ok::<_, Infallible>(handle_hyper_request(srv, req, peer).await) }
    });

    if let Some(acceptor) = tls {
        let Ok(tls_stream) = acceptor.accept(stream).await else {
            return;
        };
        let io = TokioIo::new(tls_stream);
        let _ = AutoConnBuilder::new(TokioExecutor::new())
            .serve_connection(io, svc)
            .await;
    } else {
        let io = TokioIo::new(stream);
        let _ = AutoConnBuilder::new(TokioExecutor::new())
            .serve_connection(io, svc)
            .await;
    }
}

fn route_specificity_score(method: &str, pattern: &str) -> (u8, u8, usize, usize) {
    let exact_method = if method != "ANY" && method != "*" { 1u8 } else { 0u8 };
    let mut has_wildcard = false;
    let mut static_segs = 0usize;
    let mut total_segs = 0usize;
    for seg in pattern.split('/').filter(|s| !s.is_empty()) {
        if seg == "*" || seg == "**" || seg.starts_with('*') {
            has_wildcard = true;
            break;
        }
        total_segs += 1;
        let is_param = (seg.starts_with(':') && seg.len() > 1)
            || (seg.starts_with('{') && seg.ends_with('}') && seg.len() > 2);
        if !is_param {
            static_segs += 1;
        }
    }
    let no_wildcard = if has_wildcard { 0u8 } else { 1u8 };
    (exact_method, no_wildcard, static_segs, total_segs)
}

fn version_label(v: Version) -> &'static str {
    match v {
        Version::HTTP_09 => "HTTP/0.9",
        Version::HTTP_10 => "HTTP/1.0",
        Version::HTTP_11 => "HTTP/1.1",
        Version::HTTP_2 => "HTTP/2.0",
        Version::HTTP_3 => "HTTP/3.0",
        _ => "HTTP/1.1",
    }
}

pub(super) fn apply_cors_headers(
    headers: &mut Vec<(Cow<'static, str>, Cow<'static, str>)>,
    cors: &CorsConfig,
    req_origin: &str,
) {
    if !cors.enabled {
        return;
    }
    let origin_val = if cors.allow_origin == "*" && cors.allow_credentials && !req_origin.is_empty() {
        req_origin.to_string()
    } else {
        cors.allow_origin.clone()
    };
    let set_if_missing = |hdrs: &mut Vec<(Cow<'static, str>, Cow<'static, str>)>,
                          k: &'static str,
                          v: Cow<'static, str>| {
        if !hdrs.iter().any(|(ek, _)| ek.eq_ignore_ascii_case(k)) {
            hdrs.push((Cow::Borrowed(k), v));
        }
    };
    set_if_missing(headers, "Access-Control-Allow-Origin", Cow::Owned(origin_val));
    set_if_missing(
        headers,
        "Access-Control-Allow-Methods",
        Cow::Owned(cors.allow_methods.clone()),
    );
    set_if_missing(
        headers,
        "Access-Control-Allow-Headers",
        Cow::Owned(cors.allow_headers.clone()),
    );
    if cors.allow_credentials {
        set_if_missing(
            headers,
            "Access-Control-Allow-Credentials",
            Cow::Borrowed("true"),
        );
    }
}

#[inline]
fn fast_header_name(k: &str) -> Option<HeaderName> {
    if k == "Content-Type" || k.eq_ignore_ascii_case("content-type") {
        return Some(CONTENT_TYPE);
    }
    if k == "Cache-Control" || k.eq_ignore_ascii_case("cache-control") {
        return Some(CACHE_CONTROL);
    }
    if k == "Content-Length" || k.eq_ignore_ascii_case("content-length") {
        return Some(CONTENT_LENGTH);
    }
    HeaderName::from_bytes(k.as_bytes()).ok()
}

#[inline]
fn fast_header_value(v: &str) -> Option<HeaderValue> {
    match v {
        "application/json; charset=utf-8" => Some(HeaderValue::from_static("application/json; charset=utf-8")),
        "text/plain" => Some(HeaderValue::from_static("text/plain")),
        "text/plain; charset=utf-8" => Some(HeaderValue::from_static("text/plain; charset=utf-8")),
        "text/html; charset=utf-8" => Some(HeaderValue::from_static("text/html; charset=utf-8")),
        "no-cache" => Some(HeaderValue::from_static("no-cache")),
        "bytes" => Some(HeaderValue::from_static("bytes")),
        "gzip" => Some(HeaderValue::from_static("gzip")),
        "Accept-Encoding" => Some(HeaderValue::from_static("Accept-Encoding")),
        other => HeaderValue::from_str(other).ok(),
    }
}

pub(super) fn build_hyper_response(
    status: u16,
    headers: Vec<(Cow<'static, str>, Cow<'static, str>)>,
    body: RespBody,
) -> Response<RespBody> {
    let mut resp = Response::new(body);
    *resp.status_mut() = StatusCode::from_u16(status).unwrap_or(StatusCode::OK);
    let hmap = resp.headers_mut();
    for (k, v) in headers {
        if let (Some(hn), Some(hv)) = (fast_header_name(k.as_ref()), fast_header_value(v.as_ref()))
        {
            hmap.append(hn, hv);
        }
    }
    resp
}

async fn handle_hyper_request(
    server: Arc<HttpServerInner>,
    hyper_req: Request<Incoming>,
    peer: SocketAddr,
) -> Response<RespBody> {
    let (parts, incoming) = hyper_req.into_parts();
    let version = version_label(parts.version);
    let is_get = parts.method == Method::GET;
    let is_head = parts.method == Method::HEAD;
    let is_get_or_head = is_get || is_head;

    let cors_enabled = server.cors_enabled.load(Ordering::Acquire);
    let cors_cfg = if cors_enabled {
        server.cors.read().unwrap_or_else(|e| e.into_inner()).clone()
    } else {
        CorsConfig::default()
    };
    let req_origin = if cors_enabled {
        parts
            .headers
            .get(http::header::ORIGIN)
            .and_then(|v| v.to_str().ok())
            .unwrap_or("")
            .to_string()
    } else {
        String::new()
    };

    // CORS preflight OPTIONS fast-path
    if cors_cfg.enabled
        && parts.method == Method::OPTIONS
        && parts.headers.contains_key("access-control-request-method")
    {
        let mut hdrs = Vec::with_capacity(5);
        apply_cors_headers(&mut hdrs, &cors_cfg, &req_origin);
        hdrs.push((
            Cow::Borrowed("Access-Control-Max-Age"),
            Cow::Borrowed("86400"),
        ));
        return build_hyper_response(204, hdrs, Full::new(Bytes::new()).boxed());
    }

    // Rate limit fast-path (skip IP allocation & lock when disabled)
    if server.rate_limit_enabled.load(Ordering::Acquire) {
        let client_ip = parts
            .headers
            .get("x-forwarded-for")
            .and_then(|v| v.to_str().ok())
            .and_then(|s| s.split(',').next())
            .map(|s| s.trim().to_string())
            .filter(|s| !s.is_empty())
            .or_else(|| {
                parts
                    .headers
                    .get("x-real-ip")
                    .and_then(|v| v.to_str().ok())
                    .map(|s| s.trim().to_string())
                    .filter(|s| !s.is_empty())
            })
            .unwrap_or_else(|| peer.ip().to_string());

        let (allowed, retry_after) = server.check_rate_limit_async(&client_ip).await;
        if !allowed {
            let mut hdrs = vec![
                (
                    Cow::Borrowed("Content-Type"),
                    Cow::Borrowed("text/plain; charset=utf-8"),
                ),
                (
                    Cow::Borrowed("Retry-After"),
                    Cow::Owned(retry_after.max(1).to_string()),
                ),
            ];
            apply_cors_headers(&mut hdrs, &cors_cfg, &req_origin);
            return build_hyper_response(
                429,
                hdrs,
                Full::new(Bytes::from_static(b"429 Too Many Requests")).boxed(),
            );
        }
    }

    let path_str = parts.uri.path();

    // OpenAPI 3.0.3 Spec (/openapi.json) & Interactive Docs Viewer (<doc_path>)
    // Zero-allocation check on non-matching paths!
    if is_get_or_head && server.openapi_enabled.load(Ordering::Acquire) {
        let oa_match = {
            let guard = server.openapi_docs.read().unwrap_or_else(|e| e.into_inner());
            match guard.as_ref() {
                Some(oa) if path_str == oa.spec_path => 1u8,
                Some(oa) if path_str == oa.doc_path || path_str == oa.doc_path_trailing => 2u8,
                _ => 0u8,
            }
        };
        if oa_match == 1 {
            let ver = server.routes_version.load(Ordering::Acquire);
            let cached = server
                .openapi_spec_cache
                .read()
                .unwrap_or_else(|e| e.into_inner())
                .as_ref()
                .and_then(|(v, b)| if *v == ver { Some(b.clone()) } else { None });
            let body_bytes = match cached {
                Some(b) => b,
                None => {
                    let oa = server
                        .openapi_docs
                        .read()
                        .unwrap_or_else(|e| e.into_inner())
                        .clone();
                    if let Some(oa) = oa {
                        let spec_json = server.generate_openapi_json(
                            &oa.title,
                            &oa.version,
                            &oa.description,
                            "",
                        );
                        let b = Bytes::from(spec_json.into_bytes());
                        *server
                            .openapi_spec_cache
                            .write()
                            .unwrap_or_else(|e| e.into_inner()) = Some((ver, b.clone()));
                        b
                    } else {
                        Bytes::from_static(b"{}")
                    }
                }
            };
            let mut hdrs = vec![
                (
                    Cow::Borrowed("Content-Type"),
                    Cow::Borrowed("application/json; charset=utf-8"),
                ),
                (Cow::Borrowed("Cache-Control"), Cow::Borrowed("no-cache")),
            ];
            apply_cors_headers(&mut hdrs, &cors_cfg, &req_origin);
            if is_head {
                hdrs.push((
                    Cow::Borrowed("Content-Length"),
                    Cow::Owned(body_bytes.len().to_string()),
                ));
                return build_hyper_response(200, hdrs, Full::new(Bytes::new()).boxed());
            }
            return build_hyper_response(200, hdrs, Full::new(body_bytes).boxed());
        } else if oa_match == 2 {
            let oa = server
                .openapi_docs
                .read()
                .unwrap_or_else(|e| e.into_inner())
                .clone();
            if let Some(oa) = oa {
                let html = render_openapi_docs_html(&oa.title, &oa.spec_path);
                let body_bytes = html.into_bytes();
                let mut hdrs = vec![
                    (
                        Cow::Borrowed("Content-Type"),
                        Cow::Borrowed("text/html; charset=utf-8"),
                    ),
                    (Cow::Borrowed("Cache-Control"), Cow::Borrowed("no-cache")),
                ];
                apply_cors_headers(&mut hdrs, &cors_cfg, &req_origin);
                if is_head {
                    hdrs.push((
                        Cow::Borrowed("Content-Length"),
                        Cow::Owned(body_bytes.len().to_string()),
                    ));
                    return build_hyper_response(200, hdrs, Full::new(Bytes::new()).boxed());
                }
                return build_hyper_response(200, hdrs, Full::new(Bytes::from(body_bytes)).boxed());
            }
        }
    }

    // Route matching BEFORE constructing HttpRequestInner:
    // 1. O(1) exact static route lookup (zero-alloc & zero match_route_pattern calls)
    let norm_path = normalize_exact_path(path_str);
    let mut matched: Option<(RouteHandler, HashMap<String, String>)> = {
        let exact = server.exact_routes.read().unwrap_or_else(|e| e.into_inner());
        exact.get(norm_path).and_then(|list| {
            list.iter()
                .find(|(m, _)| *m == parts.method)
                .map(|(_, h)| (*h, HashMap::new()))
        })
    };

    // 2. Fallback to dynamic / wildcard / ANY route scan only when needed (also handle non-normalized `//` paths)
    if matched.is_none()
        && (server.has_dynamic_routes.load(Ordering::Acquire) || path_str.contains("//"))
    {
        let method_str = parts.method.as_str();
        let routes = server.routes.read().unwrap_or_else(|e| e.into_inner());
        let mut best: Option<((u8, u8, usize, usize), RouteHandler, HashMap<String, String>)> =
            None;
        for r in routes.iter() {
            if r.method != "ANY" && r.method != "*" && r.method != method_str {
                continue;
            }
            if let Some(params) = match_route_pattern(&r.pattern, path_str) {
                let score = route_specificity_score(&r.method, &r.pattern);
                if best.as_ref().map(|(s, _, _)| score > *s).unwrap_or(true) {
                    best = Some((score, r.handler, params));
                }
            }
        }
        matched = best.map(|(_, h, p)| (h, p));
    }

    // Fallback to static directory mounts on GET / HEAD if no dynamic route matched
    if matched.is_none() && is_get_or_head && server.has_static_mounts.load(Ordering::Acquire) {
        if let Some(file_path) = resolve_static_file(&server, path_str) {
            let if_none_match = parts
                .headers
                .get(http::header::IF_NONE_MATCH)
                .and_then(|v| v.to_str().ok())
                .unwrap_or("");
            let range_hdr = parts
                .headers
                .get(http::header::RANGE)
                .and_then(|v| v.to_str().ok())
                .unwrap_or("");
            return build_file_http_response(
                &file_path,
                "",
                if_none_match,
                range_hdr,
                is_head,
                &cors_cfg,
                &req_origin,
                Vec::new(),
            );
        }
    }

    let Some((route_handler, path_params)) = matched else {
        let mut hdrs = vec![(
            Cow::Borrowed("Content-Type"),
            Cow::Borrowed("text/plain; charset=utf-8"),
        )];
        apply_cors_headers(&mut hdrs, &cors_cfg, &req_origin);
        return build_hyper_response(
            404,
            hdrs,
            Full::new(Bytes::from_static(b"404 Not Found")).boxed(),
        );
    };

    // Read body up to max_body_bytes (skip async body drain on bodyless GET/HEAD)
    let has_body_hdr = parts.headers.contains_key(CONTENT_LENGTH)
        || parts.headers.contains_key(http::header::TRANSFER_ENCODING);
    let body_bytes = if is_get_or_head && !has_body_hdr {
        Vec::new()
    } else {
        let max_body = server.max_body_bytes.load(Ordering::Acquire);
        match collect_body_limited(incoming, max_body).await {
            Ok(b) => b,
            Err(_) => {
                let mut hdrs = vec![(
                    Cow::Borrowed("Content-Type"),
                    Cow::Borrowed("text/plain; charset=utf-8"),
                )];
                apply_cors_headers(&mut hdrs, &cors_cfg, &req_origin);
                return build_hyper_response(
                    413,
                    hdrs,
                    Full::new(Bytes::from_static(b"413 Payload Too Large")).boxed(),
                );
            }
        }
    };

    let query_params = match parts.uri.query() {
        Some(q) if !q.is_empty() => parse_query_string(q),
        _ => HashMap::new(),
    };

    let mut form_params = HashMap::new();
    let mut files = Vec::new();
    if !body_bytes.is_empty() {
        if let Some(ct) = parts
            .headers
            .get(CONTENT_TYPE)
            .and_then(|v| v.to_str().ok())
            .map(|s| s.to_string())
        {
            let ct_low = ct.to_ascii_lowercase();
            if ct_low.contains("application/x-www-form-urlencoded") {
                form_params = parse_query_string(&String::from_utf8_lossy(&body_bytes));
            } else if ct_low.contains("multipart/form-data") {
                if let Ok(boundary) = multer::parse_boundary(&ct) {
                    parse_multipart(&body_bytes, boundary, &mut form_params, &mut files).await;
                }
            }
        }
    }

    let (session_store_opt, session_cookie_name, session_ttl_secs) =
        if server.session_enabled.load(Ordering::Acquire) {
            let sess_cfg = server
                .session_cfg
                .read()
                .unwrap_or_else(|e| e.into_inner())
                .clone();
            if sess_cfg.enabled {
                (
                    Some(Arc::clone(&server.session_store)),
                    Cow::Owned(sess_cfg.cookie_name),
                    sess_cfg.ttl_secs,
                )
            } else {
                (None, Cow::Borrowed("ESESSIONID"), 0)
            }
        } else {
            (None, Cow::Borrowed("ESESSIONID"), 0)
        };

    let req = Arc::new(HttpRequestInner {
        method: parts.method,
        uri: parts.uri,
        version,
        path_params,
        query_params,
        form_params,
        files,
        headers: parts.headers,
        cookies_cache: OnceLock::new(),
        body: body_bytes,
        peer_addr: Some(peer),
        attrs: RwLock::new(HashMap::new()),
        session_store: session_store_opt,
        session_cookie_name,
        session_ttl_secs,
        session_id: RwLock::new(String::new()),
        session_created: AtomicBool::new(false),
        session_destroyed: AtomicBool::new(false),
    });

    let resp = if server.custom_feedback_keys.load(Ordering::Acquire) {
        let code_k = server.code_key.read().unwrap_or_else(|e| e.into_inner()).clone();
        let msg_k = server.msg_key.read().unwrap_or_else(|e| e.into_inner()).clone();
        let data_k = server.data_key.read().unwrap_or_else(|e| e.into_inner()).clone();
        Arc::new(HttpResponseInner::new(&code_k, &msg_k, &data_k))
    } else {
        Arc::new(HttpResponseInner::new_default_keys())
    };

    let mws: Vec<MiddlewareDef> = if server.has_middlewares.load(Ordering::Acquire) {
        let req_path = req.path();
        let g = server.middlewares.read().unwrap_or_else(|e| e.into_inner());
        g.iter()
            .filter(|m| m.prefix.is_empty() || req_path.starts_with(&m.prefix))
            .cloned()
            .collect()
    } else {
        Vec::new()
    };

    let sse_started: Option<SseStreamInit> = if mws.is_empty() {
        // Fast-paths without middleware: avoid redundant outer tokio::spawn and SSE oneshot allocation!
        match route_handler {
            RouteHandler::Auto { thunk, is_async: true } => {
                let ctx_id = insert_http_ctx(Arc::clone(&req), Arc::clone(&resp));
                let task_id = match std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| thunk(ctx_id))) {
                    Ok(tid) => tid,
                    Err(_) => {
                        resp.set_status(500);
                        0
                    }
                };
                if let Some(sse) = resp.take_pending_sse() {
                    if task_id > 0 {
                        let resp_bg = Arc::clone(&resp);
                        tokio::spawn(async move {
                            await_krnln_task_and_write_resp(task_id, &resp_bg).await;
                            remove_http_ctx(ctx_id);
                            resp_bg.end_sse();
                        });
                    } else {
                        remove_http_ctx(ctx_id);
                        resp.end_sse();
                    }
                    Some(sse)
                } else if task_id <= 0 {
                    remove_http_ctx(ctx_id);
                    None
                } else if let Some(avt) = unsafe { edk::host::async_vtable().as_ref() } {
                    if unsafe { (avt.is_done)(task_id) != 0 } {
                        unsafe {
                            consume_completed_krnln_task(avt, task_id, &resp);
                            (avt.release_task)(task_id);
                        }
                        remove_http_ctx(ctx_id);
                        resp.take_pending_sse()
                    } else {
                        // Suspended async handler: support live mid-flight SSE upgrade via select!
                        let (sse_init_tx, sse_init_rx) = oneshot::channel::<SseStreamInit>();
                        resp.attach_sse_notifier(sse_init_tx);
                        let resp_exec = Arc::clone(&resp);
                        let handler_join = tokio::spawn(async move {
                            await_krnln_task_and_write_resp(task_id, &resp_exec).await;
                            remove_http_ctx(ctx_id);
                            resp_exec.end_sse();
                        });
                        tokio::pin!(handler_join);
                        tokio::pin!(sse_init_rx);
                        tokio::select! {
                            biased;
                            res = &mut sse_init_rx => res.ok(),
                            _ = &mut handler_join => None,
                        }
                    }
                } else {
                    remove_http_ctx(ctx_id);
                    None
                }
            }
            RouteHandler::Auto { thunk, is_async: false } => {
                // Single spawn_blocking (eliminates redundant outer tokio::spawn!)
                let (sse_init_tx, sse_init_rx) = oneshot::channel::<SseStreamInit>();
                resp.attach_sse_notifier(sse_init_tx);
                let ctx_id = insert_http_ctx(Arc::clone(&req), Arc::clone(&resp));
                let resp_exec = Arc::clone(&resp);
                let blocking_join = tokio::task::spawn_blocking(move || {
                    if std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| thunk(ctx_id))).is_err() {
                        resp_exec.set_status(500);
                    }
                    remove_http_ctx(ctx_id);
                    resp_exec.end_sse();
                });
                tokio::pin!(blocking_join);
                tokio::pin!(sse_init_rx);
                tokio::select! {
                    biased;
                    res = &mut sse_init_rx => res.ok(),
                    _ = &mut blocking_join => None,
                }
            }
            RouteHandler::Manual(func) => {
                let (sse_init_tx, sse_init_rx) = oneshot::channel::<SseStreamInit>();
                resp.attach_sse_notifier(sse_init_tx);
                let rc = Arc::clone(&req);
                let rsc = Arc::clone(&resp);
                let blocking_join = tokio::task::spawn_blocking(move || {
                    let req_ptr = Arc::as_ptr(&rc) as isize;
                    let resp_ptr = Arc::as_ptr(&rsc) as isize;
                    if std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| func(req_ptr, resp_ptr))).is_err() {
                        rsc.set_status(500);
                    }
                    rsc.end_sse();
                });
                tokio::pin!(blocking_join);
                tokio::pin!(sse_init_rx);
                tokio::select! {
                    biased;
                    res = &mut sse_init_rx => res.ok(),
                    _ = &mut blocking_join => None,
                }
            }
        }
    } else {
        // Middleware chain + route handler path
        let (sse_init_tx, sse_init_rx) = oneshot::channel::<SseStreamInit>();
        resp.attach_sse_notifier(sse_init_tx);
        let req_exec = Arc::clone(&req);
        let resp_exec = Arc::clone(&resp);
        let handler_join = tokio::spawn(async move {
            // 1. Run middlewares in registration order (Manual + Auto sync/@异步)
            for mw in mws {
                match mw.handler {
                    MiddlewareHandler::Manual(func) => {
                        let rc = Arc::clone(&req_exec);
                        let rsc = Arc::clone(&resp_exec);
                        let _ = tokio::task::spawn_blocking(move || {
                            let req_ptr = Arc::as_ptr(&rc) as isize;
                            let resp_ptr = Arc::as_ptr(&rsc) as isize;
                            func(req_ptr, resp_ptr);
                        })
                        .await;
                    }
                    MiddlewareHandler::Auto { thunk, is_async } => {
                        let ctx_id = insert_http_ctx(Arc::clone(&req_exec), Arc::clone(&resp_exec));
                        if !is_async {
                            let _ = tokio::task::spawn_blocking(move || {
                                let _ = thunk(ctx_id);
                            })
                            .await;
                        } else {
                            let task_id = match std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| thunk(ctx_id))) {
                                Ok(tid) => tid,
                                Err(_) => {
                                    resp_exec.set_status(500);
                                    resp_exec.mark_aborted();
                                    0
                                }
                            };
                            if task_id > 0 {
                                await_krnln_middleware_task(task_id, &resp_exec).await;
                            }
                        }
                        remove_http_ctx(ctx_id);
                    }
                }
                let stop = {
                    let st = resp_exec.state.lock().unwrap_or_else(|e| e.into_inner());
                    st.written || st.aborted
                };
                if stop {
                    break;
                }
            }

            // 2. Run matched route handler if middleware didn't short-circuit
            let stop = {
                let st = resp_exec.state.lock().unwrap_or_else(|e| e.into_inner());
                st.written || st.aborted
            };
            if !stop {
                match route_handler {
                    RouteHandler::Manual(func) => {
                        let rc = Arc::clone(&req_exec);
                        let rsc = Arc::clone(&resp_exec);
                        let _ = tokio::task::spawn_blocking(move || {
                            let req_ptr = Arc::as_ptr(&rc) as isize;
                            let resp_ptr = Arc::as_ptr(&rsc) as isize;
                            func(req_ptr, resp_ptr);
                        })
                        .await;
                    }
                    RouteHandler::Auto { thunk, is_async } => {
                        let ctx_id = insert_http_ctx(Arc::clone(&req_exec), Arc::clone(&resp_exec));
                        if !is_async {
                            let _ = tokio::task::spawn_blocking(move || {
                                let _ = thunk(ctx_id);
                            })
                            .await;
                        } else {
                            let task_id = match std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| thunk(ctx_id))) {
                                Ok(tid) => tid,
                                Err(_) => {
                                    resp_exec.set_status(500);
                                    0
                                }
                            };
                            if task_id > 0 {
                                await_krnln_task_and_write_resp(task_id, &resp_exec).await;
                            }
                        }
                        remove_http_ctx(ctx_id);
                    }
                }
            }
            // Automatically close SSE channel when handler returns
            resp_exec.end_sse();
        });

        tokio::pin!(handler_join);
        tokio::pin!(sse_init_rx);
        tokio::select! {
            biased;
            res = &mut sse_init_rx => res.ok(),
            _ = &mut handler_join => None,
        }
    };

    if let Some(sse) = sse_started {
        let mut hdrs = sse.headers;
        append_session_cookie_if_needed(&req, &mut hdrs);
        apply_cors_headers(&mut hdrs, &cors_cfg, &req_origin);
        let chunk_stream = stream::unfold(sse.rx, |mut rx| async move {
            rx.recv()
                .await
                .map(|bytes| (Ok::<Frame<Bytes>, Infallible>(Frame::data(bytes)), rx))
        });
        let body = StreamBody::new(chunk_stream).boxed();
        return build_hyper_response(sse.status, hdrs, body);
    }

    // Normal buffered or file response
    let (status, mut hdrs, mut body, file_spec) = {
        let mut st = resp.state.lock().unwrap_or_else(|e| e.into_inner());
        (
            st.status,
            core::mem::take(&mut st.headers),
            core::mem::take(&mut st.body),
            st.file_response.take(),
        )
    };

    append_session_cookie_if_needed(&req, &mut hdrs);

    if let Some(spec) = file_spec {
        let if_none_match = req.header_str("if-none-match").unwrap_or("");
        let range_hdr = req.header_str("range").unwrap_or("");
        return build_file_http_response(
            Path::new(&spec.path),
            &spec.download_name,
            if_none_match,
            range_hdr,
            is_head,
            &cors_cfg,
            &req_origin,
            hdrs,
        );
    }

    apply_cors_headers(&mut hdrs, &cors_cfg, &req_origin);

    // Optional Gzip compression (skip RwLock when disabled)
    if server.gzip_enabled.load(Ordering::Acquire) {
        let gzip_cfg = server.gzip.read().unwrap_or_else(|e| e.into_inner()).clone();
        let accept_encoding = req.header_str("accept-encoding").unwrap_or("");
        if gzip_cfg.enabled
            && body.len() >= gzip_cfg.min_bytes
            && accept_encoding.to_ascii_lowercase().contains("gzip")
            && !hdrs
                .iter()
                .any(|(k, _)| k.eq_ignore_ascii_case("content-encoding"))
        {
            let ct = hdrs
                .iter()
                .find(|(k, _)| k.eq_ignore_ascii_case("content-type"))
                .map(|(_, v)| v.to_ascii_lowercase())
                .unwrap_or_default();
            let compressible = ct.is_empty()
                || ct.starts_with("text/")
                || ct.contains("json")
                || ct.contains("javascript")
                || ct.contains("xml")
                || ct.contains("svg");
            if compressible {
                let mut enc = GzEncoder::new(Vec::new(), Compression::fast());
                if enc.write_all(&body).is_ok() {
                    if let Ok(compressed) = enc.finish() {
                        if compressed.len() < body.len() {
                            body = compressed;
                            hdrs.push((Cow::Borrowed("Content-Encoding"), Cow::Borrowed("gzip")));
                            hdrs.push((Cow::Borrowed("Vary"), Cow::Borrowed("Accept-Encoding")));
                        }
                    }
                }
            }
        }
    }

    if is_head {
        hdrs.push((
            Cow::Borrowed("Content-Length"),
            Cow::Owned(body.len().to_string()),
        ));
        return build_hyper_response(status, hdrs, Full::new(Bytes::new()).boxed());
    }

    build_hyper_response(status, hdrs, Full::new(Bytes::from(body)).boxed())
}

