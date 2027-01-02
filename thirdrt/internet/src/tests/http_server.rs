//! HTTP/1.1 + HTTP/2 + HTTPS 服务端综合功能（中间件、CORS、Gzip、Session、Multipart、静态文件、SSE、限流）与 OpenAPI 3.0.3 集成测试。

use std::sync::{Arc, Mutex};

use crate::{http_client, http_server, runtime};

use super::harness::{mock_complete_text, mock_create_task, mock_notify_sys, wait_mock_task_text};

/// 串行化访问进程级全局自动路由表的测试，避免并行测试调用 `clear_auto_routes_for_test` 互相清空。
static AUTO_ROUTES_TEST_LOCK: Mutex<()> = Mutex::new(());

#[test]
fn http_v2_full_stack_https_h2_cors_gzip_session_multipart_static_sse_middleware() {
    let _auto_routes_guard = AUTO_ROUTES_TEST_LOCK
        .lock()
        .unwrap_or_else(|e| e.into_inner());
    edk::host::set_notify_sys(Some(mock_notify_sys));
    runtime::clear_auto_routes_for_test();

    // 1. Register auto-middleware blocking /api/secret without X-Auth: pass
    extern "C" fn auth_mw_thunk(ctx_id: i64) -> i64 {
        if let Some((req, resp)) = runtime::get_http_ctx(ctx_id) {
            if req.get_header("X-Auth") != "pass" {
                resp.state.lock().unwrap().status = 401;
                resp.write_json("{\"code\":401,\"msg\":\"unauthorized\"}");
                resp.mark_aborted();
            }
        }
        0
    }
    runtime::register_auto_middleware("/api/secret", auth_mw_thunk, false, "api");

    // 2. Async route handler
    extern "C" fn async_user_thunk(ctx_id: i64) -> i64 {
        let (req, _resp) = runtime::get_http_ctx(ctx_id).unwrap();
        let id = req.path_params.get("id").cloned().unwrap_or_default();
        let detail = req.query_params.get("detail").cloned().unwrap_or_default();
        let token = req.get_header("X-Token");
        let tid = unsafe { mock_create_task() };
        runtime::tokio_rt().spawn(async move {
            tokio::time::sleep(std::time::Duration::from_millis(10)).await;
            let payload =
                format!("{{\"id\":\"{id}\",\"detail\":\"{detail}\",\"token\":\"{token}\"}}");
            unsafe { mock_complete_text(tid, payload.as_ptr(), payload.len()) };
        });
        tid
    }
    runtime::register_auto_route("GET", "/api/user/:id", async_user_thunk, true, "api");
    runtime::register_auto_route("POST", "/api/user/:id", async_user_thunk, true, "api");

    extern "C" fn secret_ok_thunk(ctx_id: i64) -> i64 {
        if let Some((req, resp)) = runtime::get_http_ctx(ctx_id) {
            resp.write_json(&format!("{{\"proto\":\"{}\",\"ok\":true}}", req.version));
        }
        0
    }
    runtime::register_auto_route("GET", "/api/secret/data", secret_ok_thunk, false, "api");

    // 3. Session route
    extern "C" fn sess_set_thunk(ctx_id: i64) -> i64 {
        if let Some((req, resp)) = runtime::get_http_ctx(ctx_id) {
            let u = req.query_params.get("u").cloned().unwrap_or_default();
            req.set_session("user", &u);
            resp.write_text("saved", "");
        }
        0
    }
    extern "C" fn sess_get_thunk(ctx_id: i64) -> i64 {
        if let Some((req, resp)) = runtime::get_http_ctx(ctx_id) {
            let u = req.get_session("user").unwrap_or_default();
            resp.write_text(&u, "");
        }
        0
    }
    runtime::register_auto_route("GET", "/sess/set", sess_set_thunk, false, "api");
    runtime::register_auto_route("GET", "/sess/get", sess_get_thunk, false, "api");

    // 4. Multipart upload route
    extern "C" fn upload_thunk(ctx_id: i64) -> i64 {
        if let Some((req, resp)) = runtime::get_http_ctx(ctx_id) {
            let note = req.form_params.get("note").cloned().unwrap_or_default();
            let f = &req.files[0];
            let content = String::from_utf8_lossy(&f.data);
            resp.write_text(&format!("{}|{}|{}", f.file_name, note, content), "");
        }
        0
    }
    runtime::register_auto_route("POST", "/upload", upload_thunk, false, "api");

    // 5. Large Gzip route
    extern "C" fn big_thunk(ctx_id: i64) -> i64 {
        if let Some((_, resp)) = runtime::get_http_ctx(ctx_id) {
            let big = "OpenEasyCore-enet-v2-".repeat(200);
            resp.write_text(&big, "text/plain; charset=utf-8");
        }
        0
    }
    runtime::register_auto_route("GET", "/big", big_thunk, false, "api");

    // 6. Live SSE route
    extern "C" fn sse_thunk(ctx_id: i64) -> i64 {
        if let Some((_, resp)) = runtime::get_http_ctx(ctx_id) {
            resp.start_sse();
            resp.send_sse_event("chunk-1", "token", "1");
            std::thread::sleep(std::time::Duration::from_millis(10));
            resp.send_sse_event("chunk-2", "token", "2");
            resp.end_sse();
        }
        0
    }
    runtime::register_auto_route("GET", "/sse", sse_thunk, false, "api");

    // Prepare temp directory for static files, cert PEM, and upload test
    let tmp_dir = std::env::temp_dir().join(format!("enet_v2_test_{}", std::process::id()));
    let _ = std::fs::create_dir_all(&tmp_dir);
    let static_file = tmp_dir.join("hello.txt");
    std::fs::write(&static_file, "0123456789ABCDEF").unwrap();
    let cert_path = tmp_dir.join("cert.pem");
    let key_path = tmp_dir.join("key.pem");
    http_server::generate_self_signed_cert(
        "localhost,127.0.0.1",
        cert_path.to_str().unwrap(),
        key_path.to_str().unwrap(),
    )
    .expect("gen self-signed cert");

    // Start HTTPS (TLS 1.3 + HTTP/2 ALPN!) server with CORS + Session + Gzip + StaticDir!
    let srv = Arc::new(http_server::HttpServerInner::new());
    srv.enable_cors("*", "", "", false);
    srv.enable_session("ESID", 3600);
    srv.enable_gzip(true, 128);
    assert!(srv.mount_static_dir("/static", tmp_dir.to_str().unwrap(), "index.html"));
    assert!(srv.start_https(
        0,
        cert_path.to_str().unwrap(),
        key_path.to_str().unwrap(),
        "127.0.0.1",
        true
    ));
    let port = srv.port();
    let base = format!("https://127.0.0.1:{port}");

    let cli = Arc::new(http_client::HttpClientInner::new());
    cli.set_insecure_tls(true);

    // A. Async route over HTTPS + HTTP/2!
    let body = cli.request_sync(
        "GET",
        &format!("{base}/api/user/42?detail=true"),
        "",
        "",
        "X-Token: t99",
    );
    assert_eq!(cli.last_status(), 200);
    assert_eq!(cli.last_protocol(), "HTTP/2.0");
    assert_eq!(cli.last_header("access-control-allow-origin"), "*");
    assert_eq!(body, "{\"id\":\"42\",\"detail\":\"true\",\"token\":\"t99\"}");

    // B. Async non-blocking client call
    let tid = cli.request_async(
        "POST",
        &format!("{base}/api/user/7?detail=1"),
        "",
        "",
        "X-Token: a7",
    );
    assert_eq!(
        wait_mock_task_text(tid),
        "{\"id\":\"7\",\"detail\":\"1\",\"token\":\"a7\"}"
    );

    // C. Auto-Middleware blocking & passing
    let denied = cli.request_sync("GET", &format!("{base}/api/secret/data"), "", "", "");
    assert_eq!(cli.last_status(), 401);
    assert!(denied.contains("unauthorized"));
    let allowed = cli.request_sync(
        "GET",
        &format!("{base}/api/secret/data"),
        "",
        "",
        "X-Auth: pass",
    );
    assert_eq!(cli.last_status(), 200);
    assert!(allowed.contains("\"proto\":\"HTTP/2.0\""));

    // D. Server Session + Client CookieJar roundtrip
    assert_eq!(
        cli.request_sync("GET", &format!("{base}/sess/set?u=alice"), "", "", ""),
        "saved"
    );
    assert_eq!(
        cli.request_sync("GET", &format!("{base}/sess/get"), "", "", ""),
        "alice"
    );

    // E. Multipart file upload + server multer parse
    let up_resp = cli.upload_file_sync(
        &format!("{base}/upload"),
        "file",
        static_file.to_str().unwrap(),
        "{\"note\":\"demo\"}",
        "",
    );
    assert_eq!(cli.last_status(), 200);
    assert_eq!(up_resp, "hello.txt|demo|0123456789ABCDEF");

    // F. Static directory + ETag 304 + Range 206 + streaming download
    let full = cli.request_sync("GET", &format!("{base}/static/hello.txt"), "", "", "");
    assert_eq!(cli.last_status(), 200);
    assert_eq!(full, "0123456789ABCDEF");
    let etag = cli.last_header("etag");
    assert!(!etag.is_empty());
    let _ = cli.request_sync(
        "GET",
        &format!("{base}/static/hello.txt"),
        "",
        "",
        &format!("If-None-Match: {etag}"),
    );
    assert_eq!(cli.last_status(), 304);
    let partial = cli.request_sync(
        "GET",
        &format!("{base}/static/hello.txt"),
        "",
        "",
        "Range: bytes=4-9",
    );
    assert_eq!(cli.last_status(), 206);
    assert_eq!(partial, "456789");

    let dl_path = tmp_dir.join("downloaded.txt");
    assert!(cli.download_file_sync(
        &format!("{base}/static/hello.txt"),
        dl_path.to_str().unwrap(),
        ""
    ));
    assert_eq!(
        std::fs::read_to_string(&dl_path).unwrap(),
        "0123456789ABCDEF"
    );

    // G. Gzip transparent compression + reqwest auto-decompression
    let big = cli.request_sync("GET", &format!("{base}/big"), "", "", "");
    assert_eq!(big, "OpenEasyCore-enet-v2-".repeat(200));

    // H. Live SSE streaming
    let sse = cli.request_sync("GET", &format!("{base}/sse"), "", "", "");
    assert_eq!(cli.last_status(), 200);
    assert!(sse.contains("id: 1\nevent: token\ndata: chunk-1\n\n"));
    assert!(sse.contains("id: 2\nevent: token\ndata: chunk-2\n\n"));

    // I. Per-IP Rate Limiter -> 429
    srv.enable_rate_limit(1.0, 1.0);
    let _ = cli.request_sync("GET", &format!("{base}/big"), "", "", "");
    let _ = cli.request_sync("GET", &format!("{base}/big"), "", "", "");
    assert_eq!(cli.last_status(), 429);

    srv.graceful_stop(1000);
    let _ = std::fs::remove_dir_all(&tmp_dir);
}

#[test]
fn openapi_spec_generation_and_interactive_docs_mounting() {
    let _auto_routes_guard = AUTO_ROUTES_TEST_LOCK
        .lock()
        .unwrap_or_else(|e| e.into_inner());
    edk::host::set_notify_sys(Some(mock_notify_sys));
    runtime::clear_auto_routes_for_test();

    extern "system" fn manual_user_handler(req_ptr: isize, resp_ptr: isize) {
        let req = unsafe { &*(req_ptr as *const runtime::HttpRequestInner) };
        let resp = unsafe { &*(resp_ptr as *const runtime::HttpResponseInner) };
        let id = req.path_params.get("id").cloned().unwrap_or_default();
        resp.write_json(&format!(
            "{{\"code\":0,\"msg\":\"ok\",\"data\":{{\"id\":\"{id}\"}}}}"
        ));
    }

    extern "C" fn auto_secret_mw(ctx_id: i64) -> i64 {
        if let Some((req, resp)) = runtime::get_http_ctx(ctx_id) {
            if !req.get_header("Authorization").starts_with("Bearer ") {
                resp.set_status(401);
                resp.write_json("{\"code\":401,\"msg\":\"unauthorized\"}");
                resp.mark_aborted();
            }
        }
        0
    }

    extern "C" fn auto_secret_handler(ctx_id: i64) -> i64 {
        if let Some((_, resp)) = runtime::get_http_ctx(ctx_id) {
            resp.write_json("{\"code\":0,\"msg\":\"ok\",\"data\":{\"secret\":true}}");
        }
        0
    }

    runtime::register_auto_middleware("/api/secret", auto_secret_mw, false, "account");
    runtime::register_auto_route("GET", "/api/secret/profile", auto_secret_handler, false, "account");
    runtime::register_auto_route(
        "PUT",
        "/api/secret/profile/:field",
        auto_secret_handler,
        false,
        "account",
    );

    let srv = Arc::new(http_server::HttpServerInner::new());
    srv.add_manual_route("GET", "/api/users/:id", manual_user_handler, "users");
    srv.add_manual_route("POST", "/api/users", manual_user_handler, "users");
    srv.add_manual_route(
        "DELETE",
        "/api/orders/{orderId}/items/:itemId",
        manual_user_handler,
        "orders",
    );
    srv.mount_auto_routes();

    // 1. Validate direct OpenAPI 3.0.3 JSON generation
    let spec_text = srv.generate_openapi_json(
        "电商核心服务",
        "2.1.0",
        "生产环境 REST 接口",
        "https://api.example.com",
    );
    let spec: serde_json::Value =
        serde_json::from_str(&spec_text).expect("generated OpenAPI JSON must be valid");
    assert_eq!(spec["openapi"], "3.0.3");
    assert_eq!(spec["info"]["title"], "电商核心服务");
    assert_eq!(spec["info"]["version"], "2.1.0");
    assert_eq!(spec["info"]["description"], "生产环境 REST 接口");
    assert_eq!(spec["servers"][0]["url"], "https://api.example.com");
    assert_eq!(spec["components"]["securitySchemes"]["BearerAuth"]["type"], "http");
    assert_eq!(spec["components"]["securitySchemes"]["BearerAuth"]["scheme"], "bearer");

    // `:id` converted to `{id}` with path parameter metadata
    let get_user = &spec["paths"]["/api/users/{id}"]["get"];
    assert!(get_user.is_object());
    assert_eq!(get_user["tags"][0], "users");
    assert_eq!(get_user["parameters"][0]["name"], "id");
    assert_eq!(get_user["parameters"][0]["in"], "path");
    assert_eq!(get_user["parameters"][0]["required"], true);
    assert!(get_user["responses"]["200"].is_object());
    assert!(get_user["responses"]["401"].is_null());

    // POST route gets requestBody
    let post_user = &spec["paths"]["/api/users"]["post"];
    assert!(post_user["requestBody"]["content"]["application/json"].is_object());

    // Multi-parameter mixed `{orderId}` + `:itemId` extraction
    let del_item = &spec["paths"]["/api/orders/{orderId}/items/{itemId}"]["delete"];
    assert_eq!(del_item["parameters"].as_array().unwrap().len(), 2);
    assert_eq!(del_item["parameters"][0]["name"], "orderId");
    assert_eq!(del_item["parameters"][1]["name"], "itemId");

    // Auth-middleware-protected routes get 401 response + BearerAuth security
    let secret_get = &spec["paths"]["/api/secret/profile"]["get"];
    assert!(secret_get["responses"]["401"].is_object());
    assert!(secret_get["security"][0]["BearerAuth"].is_array());
    let secret_put = &spec["paths"]["/api/secret/profile/{field}"]["put"];
    assert_eq!(secret_put["parameters"][0]["name"], "field");
    assert!(secret_put["requestBody"].is_object());
    assert!(secret_put["responses"]["401"].is_object());

    // 2. Mount OpenAPI interactive docs and verify real HTTP GET /openapi.json & /docs
    assert!(srv.mount_openapi_docs("/docs", "电商核心服务", "2.1.0", "在线离线交互文档"));
    assert!(srv.start(0, "127.0.0.1", false));
    let port = srv.port();
    let base = format!("http://127.0.0.1:{port}");

    let cli = Arc::new(http_client::HttpClientInner::new());
    let json_body = cli.request_sync("GET", &format!("{base}/openapi.json"), "", "", "");
    assert_eq!(cli.last_status(), 200);
    assert!(cli
        .last_header("content-type")
        .to_ascii_lowercase()
        .contains("application/json"));
    let live_spec: serde_json::Value =
        serde_json::from_str(&json_body).expect("/openapi.json must be valid JSON");
    assert_eq!(live_spec["openapi"], "3.0.3");
    assert!(live_spec["paths"]["/api/users/{id}"]["get"].is_object());
    assert!(live_spec["paths"]["/api/secret/profile"]["get"]["responses"]["401"].is_object());

    let html_body = cli.request_sync("GET", &format!("{base}/docs"), "", "", "");
    assert_eq!(cli.last_status(), 200);
    assert!(cli
        .last_header("content-type")
        .to_ascii_lowercase()
        .contains("text/html"));
    assert!(html_body.contains("<!DOCTYPE html>"));
    assert!(html_body.contains("/openapi.json"));
    assert!(html_body.contains("Try it out"));
    assert!(html_body.contains("电商核心服务"));
    // Verify zero external CDN dependencies for intranet/offline environments
    assert!(!html_body.contains("unpkg.com"));
    assert!(!html_body.contains("jsdelivr.net"));
    assert!(!html_body.contains("cdnjs.cloudflare.com"));

    // Verify regular routes continue working normally
    let user_resp = cli.request_sync("GET", &format!("{base}/api/users/99"), "", "", "");
    assert_eq!(cli.last_status(), 200);
    assert!(user_resp.contains("\"id\":\"99\""));

    srv.graceful_stop(1000);
}
