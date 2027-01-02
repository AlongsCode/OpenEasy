//! `HttpClientInner` 的异步请求、强类型响应对象及文件上传/下载实现。

use std::sync::Arc;

use crate::runtime::{tokio_rt, BodyKind};

use super::response::{HttpClientResponseInner, HTTP_CLIENT_RESP_TYPE};
use super::transport::{
    complete_arc_compound_task, execute_download_file, execute_reqwest, execute_reqwest_classified,
    execute_upload_file,
};
use super::HttpClientInner;

impl HttpClientInner {
    pub fn request_async(
        self: &Arc<Self>,
        method: &str,
        url: &str,
        body: &str,
        content_type: &str,
        extra_headers: &str,
    ) -> i64 {
        let kind = if body.is_empty() { BodyKind::Empty } else { BodyKind::Text };
        self.request_payload_async(method, url, body.as_bytes().to_vec(), kind, content_type, extra_headers)
    }

    pub fn request_payload_async(
        self: &Arc<Self>,
        method: &str,
        url: &str,
        body: Vec<u8>,
        body_kind: BodyKind,
        content_type: &str,
        extra_headers: &str,
    ) -> i64 {
        self.spawn_async_request(
            method.to_string(),
            url.to_string(),
            body,
            body_kind,
            content_type.to_string(),
            extra_headers.to_string(),
            false,
        )
    }

    pub fn request_bin_async(
        self: &Arc<Self>,
        method: &str,
        url: &str,
        body: Vec<u8>,
        content_type: &str,
        extra_headers: &str,
    ) -> i64 {
        let kind = if body.is_empty() { BodyKind::Empty } else { BodyKind::Binary };
        self.request_payload_bin_async(method, url, body, kind, content_type, extra_headers)
    }

    pub fn request_payload_bin_async(
        self: &Arc<Self>,
        method: &str,
        url: &str,
        body: Vec<u8>,
        body_kind: BodyKind,
        content_type: &str,
        extra_headers: &str,
    ) -> i64 {
        self.spawn_async_request(
            method.to_string(),
            url.to_string(),
            body,
            body_kind,
            content_type.to_string(),
            extra_headers.to_string(),
            true,
        )
    }

    /// 同步发送 HTTP/HTTPS 请求并直接返回独立的 `HTTP客户端响应` 对象（零状态串值，支持文本/字节集/JSON/响应头；
    /// 传输层失败时 `是否成功() = 假`、`取状态码() = 0`、`取错误()` 包含详细原因）。
    pub fn request_response_sync(
        self: &Arc<Self>,
        method: &str,
        url: &str,
        body: Vec<u8>,
        content_type: &str,
        extra_headers: &str,
    ) -> Arc<HttpClientResponseInner> {
        let kind = if body.is_empty() { BodyKind::Empty } else { BodyKind::Binary };
        self.request_response_sync_kind(method, url, body, kind, content_type, extra_headers)
    }

    pub fn request_response_sync_kind(
        self: &Arc<Self>,
        method: &str,
        url: &str,
        body: Vec<u8>,
        body_kind: BodyKind,
        content_type: &str,
        extra_headers: &str,
    ) -> Arc<HttpClientResponseInner> {
        let (cli, defaults, timeout) = match self.get_or_build_client() {
            Ok(v) => v,
            Err(e) => {
                return Arc::new(HttpClientResponseInner::from_err(url.to_string(), e));
            }
        };
        let url_owned = url.to_string();
        let res = tokio_rt().block_on(execute_reqwest_classified(
            cli,
            method.to_string(),
            url_owned.clone(),
            body,
            body_kind,
            content_type.to_string(),
            extra_headers.to_string(),
            defaults,
            timeout,
        ));
        match res {
            Ok((meta, bytes)) => Arc::new(HttpClientResponseInner::from_ok(meta, bytes)),
            Err((_code, msg)) => Arc::new(HttpClientResponseInner::from_err(url_owned, msg)),
        }
    }

    /// 并发安全的非阻塞异步 HTTP/HTTPS 请求（`@异步 + @可错误`）：
    /// - 收到服务器 HTTP 响应（含 2xx / 4xx / 5xx）时正常返回独立 `HTTP客户端响应` 对象，不改写共享 `last_*` 状态；
    /// - 发生超时（408）、连接/DNS/TLS 失败（503）、无效 URL（400）等传输层异常时自动触发 `.出错`，绝不静默吞错。
    pub fn request_response_async(
        self: &Arc<Self>,
        method: &str,
        url: &str,
        body: Vec<u8>,
        content_type: &str,
        extra_headers: &str,
    ) -> i64 {
        let kind = if body.is_empty() { BodyKind::Empty } else { BodyKind::Binary };
        self.request_response_async_kind(method, url, body, kind, content_type, extra_headers)
    }

    pub fn request_response_async_kind(
        self: &Arc<Self>,
        method: &str,
        url: &str,
        body: Vec<u8>,
        body_kind: BodyKind,
        content_type: &str,
        extra_headers: &str,
    ) -> i64 {
        let avt = unsafe { edk::host::async_vtable().as_ref() };
        let Some(avt) = avt else {
            return 0;
        };
        let task_id = unsafe { (avt.create_task)() };
        if task_id <= 0 {
            return 0;
        }
        let client_inner = Arc::clone(self);
        let method = method.to_string();
        let url_orig = url.to_string();
        let content_type = content_type.to_string();
        let extra_headers = extra_headers.to_string();
        tokio_rt().spawn(async move {
            let result = match client_inner.get_or_build_client() {
                Ok((cli, defaults, timeout)) => {
                    execute_reqwest_classified(
                        cli,
                        method,
                        url_orig,
                        body,
                        body_kind,
                        content_type,
                        extra_headers,
                        defaults,
                        timeout,
                    )
                    .await
                }
                Err(e) => Err((400, format!("初始化 HTTP 客户端失败: {e}"))),
            };
            if let Some(avt2) = unsafe { edk::host::async_vtable().as_ref() } {
                match result {
                    Ok((meta, bytes)) => {
                        let resp_arc = Arc::new(HttpClientResponseInner::from_ok(meta, bytes));
                        unsafe {
                            complete_arc_compound_task(
                                avt2,
                                task_id,
                                HTTP_CLIENT_RESP_TYPE,
                                resp_arc,
                            );
                        }
                    }
                    Err((code, msg)) => {
                        let src = "HTTP客户端.异步请求响应";
                        unsafe {
                            (avt2.complete_error)(
                                task_id,
                                code,
                                msg.as_ptr(),
                                msg.len(),
                                src.as_ptr(),
                                src.len(),
                            );
                        }
                    }
                }
            }
        });
        task_id
    }

    #[allow(clippy::too_many_arguments)]
    fn spawn_async_request(
        self: &Arc<Self>,
        method: String,
        url: String,
        body: Vec<u8>,
        body_kind: BodyKind,
        content_type: String,
        extra_headers: String,
        as_bin: bool,
    ) -> i64 {
        let avt = unsafe { edk::host::async_vtable().as_ref() };
        let Some(avt) = avt else {
            return 0;
        };
        let task_id = unsafe { (avt.create_task)() };
        if task_id <= 0 {
            return 0;
        }
        let client_inner = Arc::clone(self);
        tokio_rt().spawn(async move {
            let result = match client_inner.get_or_build_client() {
                Ok((cli, defaults, timeout)) => {
                    execute_reqwest(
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
                }
                Err(e) => Err(e),
            };
            let bytes = match result {
                Ok((meta, b)) => {
                    client_inner.record_response(meta);
                    b
                }
                Err(e) => {
                    client_inner.record_error(e);
                    Vec::new()
                }
            };
            if let Some(avt2) = unsafe { edk::host::async_vtable().as_ref() } {
                unsafe {
                    if as_bin {
                        (avt2.complete_bin)(task_id, bytes.as_ptr(), bytes.len());
                    } else {
                        let s = String::from_utf8_lossy(&bytes);
                        (avt2.complete_text_utf8)(task_id, s.as_ptr(), s.len());
                    }
                }
            }
        });
        task_id
    }

    pub fn upload_file_sync(
        self: &Arc<Self>,
        url: &str,
        field_name: &str,
        file_path: &str,
        extra_form_json: &str,
        extra_headers: &str,
    ) -> String {
        let (cli, defaults, timeout) = match self.get_or_build_client() {
            Ok(v) => v,
            Err(e) => {
                self.record_error(e);
                return String::new();
            }
        };
        let res = tokio_rt().block_on(execute_upload_file(
            cli,
            url.to_string(),
            field_name.to_string(),
            file_path.to_string(),
            extra_form_json.to_string(),
            extra_headers.to_string(),
            defaults,
            timeout,
        ));
        match res {
            Ok((meta, text)) => {
                self.record_response(meta);
                text
            }
            Err(e) => {
                self.record_error(e);
                String::new()
            }
        }
    }

    pub fn upload_file_async(
        self: &Arc<Self>,
        url: &str,
        field_name: &str,
        file_path: &str,
        extra_form_json: &str,
        extra_headers: &str,
    ) -> i64 {
        let avt = unsafe { edk::host::async_vtable().as_ref() };
        let Some(avt) = avt else {
            return 0;
        };
        let task_id = unsafe { (avt.create_task)() };
        if task_id <= 0 {
            return 0;
        }
        let client_inner = Arc::clone(self);
        let url = url.to_string();
        let field_name = field_name.to_string();
        let file_path = file_path.to_string();
        let extra_form_json = extra_form_json.to_string();
        let extra_headers = extra_headers.to_string();
        tokio_rt().spawn(async move {
            let res = match client_inner.get_or_build_client() {
                Ok((cli, defaults, timeout)) => {
                    execute_upload_file(
                        cli,
                        url,
                        field_name,
                        file_path,
                        extra_form_json,
                        extra_headers,
                        defaults,
                        timeout,
                    )
                    .await
                }
                Err(e) => Err(e),
            };
            let text = match res {
                Ok((meta, t)) => {
                    client_inner.record_response(meta);
                    t
                }
                Err(e) => {
                    client_inner.record_error(e);
                    String::new()
                }
            };
            if let Some(avt2) = unsafe { edk::host::async_vtable().as_ref() } {
                unsafe {
                    (avt2.complete_text_utf8)(task_id, text.as_ptr(), text.len());
                }
            }
        });
        task_id
    }

    pub fn download_file_sync(
        self: &Arc<Self>,
        url: &str,
        save_path: &str,
        extra_headers: &str,
    ) -> bool {
        let (cli, defaults, timeout) = match self.get_or_build_client() {
            Ok(v) => v,
            Err(e) => {
                self.record_error(e);
                return false;
            }
        };
        let res = tokio_rt().block_on(execute_download_file(
            cli,
            url.to_string(),
            save_path.to_string(),
            extra_headers.to_string(),
            defaults,
            timeout,
        ));
        match res {
            Ok(meta) => {
                let ok = (200..300).contains(&meta.status);
                self.record_response(meta);
                ok
            }
            Err(e) => {
                self.record_error(e);
                false
            }
        }
    }

    pub fn download_file_async(
        self: &Arc<Self>,
        url: &str,
        save_path: &str,
        extra_headers: &str,
    ) -> i64 {
        let avt = unsafe { edk::host::async_vtable().as_ref() };
        let Some(avt) = avt else {
            return 0;
        };
        let task_id = unsafe { (avt.create_task)() };
        if task_id <= 0 {
            return 0;
        }
        let client_inner = Arc::clone(self);
        let url = url.to_string();
        let save_path = save_path.to_string();
        let extra_headers = extra_headers.to_string();
        tokio_rt().spawn(async move {
            let res = match client_inner.get_or_build_client() {
                Ok((cli, defaults, timeout)) => {
                    execute_download_file(cli, url, save_path, extra_headers, defaults, timeout).await
                }
                Err(e) => Err(e),
            };
            let ok_i64 = match res {
                Ok(meta) => {
                    let ok = (200..300).contains(&meta.status);
                    client_inner.record_response(meta);
                    if ok { 1 } else { 0 }
                }
                Err(e) => {
                    client_inner.record_error(e);
                    0
                }
            };
            if let Some(avt2) = unsafe { edk::host::async_vtable().as_ref() } {
                unsafe {
                    (avt2.complete_i64)(task_id, ok_i64);
                }
            }
        });
        task_id
    }
}
