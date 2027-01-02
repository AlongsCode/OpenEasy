//! `HttpResponseInner` 响应状态与 SSE 流通道、自动路由/中间件全局注册表及活跃请求上下文分片表。

use core::ffi::{c_char, c_void, CStr};
use core::ptr;
use core::slice;
use std::borrow::Cow;
use std::collections::HashMap;
use std::sync::atomic::{AtomicBool, AtomicI64, Ordering};
use std::sync::{Arc, Mutex, OnceLock, RwLock};

use bytes::Bytes;
use edk::abi::{
    DataType, JsonBox, MDataInf, DT_IS_ARY, DT_IS_VAR, JSON_DATA_TYPE, SDT_BIN, SDT_BOOL, SDT_BYTE,
    SDT_DATE_TIME, SDT_DOUBLE, SDT_FLOAT, SDT_INT, SDT_INT64, SDT_NULL, SDT_SHORT, SDT_TEXT,
    SDT_UINT16, SDT_UINT32, SDT_UINT64,
};
use tokio::sync::{mpsc, oneshot};

use super::HttpRequestInner;

#[derive(Debug, Clone)]
pub struct FileResponseSpec {
    pub path: String,
    pub download_name: String,
}

#[derive(Debug)]
pub struct HttpResponseState {
    pub status: u16,
    pub headers: Vec<(Cow<'static, str>, Cow<'static, str>)>,
    pub body: Vec<u8>,
    pub written: bool,
    pub aborted: bool,
    pub file_response: Option<FileResponseSpec>,
    pub code_key: Cow<'static, str>,
    pub msg_key: Cow<'static, str>,
    pub data_key: Cow<'static, str>,
}

impl Default for HttpResponseState {
    fn default() -> Self {
        Self {
            status: 200,
            headers: Vec::new(),
            body: Vec::new(),
            written: false,
            aborted: false,
            file_response: None,
            code_key: Cow::Borrowed("code"),
            msg_key: Cow::Borrowed("msg"),
            data_key: Cow::Borrowed("data"),
        }
    }
}

pub struct SseStreamInit {
    pub status: u16,
    pub headers: Vec<(Cow<'static, str>, Cow<'static, str>)>,
    pub rx: mpsc::UnboundedReceiver<Bytes>,
}

#[derive(Default)]
struct SseInner {
    init_tx: Option<oneshot::Sender<SseStreamInit>>,
    pending_init: Option<SseStreamInit>,
    tx: Option<mpsc::UnboundedSender<Bytes>>,
}

pub struct HttpResponseInner {
    pub state: Mutex<HttpResponseState>,
    sse: Mutex<SseInner>,
    pub sse_started: AtomicBool,
}

#[inline]
fn static_content_type_cow(ct: &str) -> Cow<'static, str> {
    match ct {
        "" => Cow::Borrowed("text/plain; charset=utf-8"),
        "text/plain" => Cow::Borrowed("text/plain"),
        "text/plain; charset=utf-8" => Cow::Borrowed("text/plain; charset=utf-8"),
        "application/json" => Cow::Borrowed("application/json"),
        "application/json; charset=utf-8" => Cow::Borrowed("application/json; charset=utf-8"),
        "text/html" => Cow::Borrowed("text/html"),
        "text/html; charset=utf-8" => Cow::Borrowed("text/html; charset=utf-8"),
        "application/octet-stream" => Cow::Borrowed("application/octet-stream"),
        other => Cow::Owned(other.to_string()),
    }
}

impl HttpResponseInner {
    pub fn new(code_key: &str, msg_key: &str, data_key: &str) -> Self {
        Self {
            state: Mutex::new(HttpResponseState {
                code_key: Cow::Owned(code_key.to_string()),
                msg_key: Cow::Owned(msg_key.to_string()),
                data_key: Cow::Owned(data_key.to_string()),
                ..HttpResponseState::default()
            }),
            sse: Mutex::new(SseInner::default()),
            sse_started: AtomicBool::new(false),
        }
    }

    pub fn new_default_keys() -> Self {
        Self {
            state: Mutex::new(HttpResponseState::default()),
            sse: Mutex::new(SseInner::default()),
            sse_started: AtomicBool::new(false),
        }
    }

    pub fn attach_sse_notifier(&self, tx: oneshot::Sender<SseStreamInit>) {
        let mut sse = self.sse.lock().unwrap_or_else(|e| e.into_inner());
        if let Some(pending) = sse.pending_init.take() {
            let _ = tx.send(pending);
            return;
        }
        sse.init_tx = Some(tx);
    }

    #[inline]
    pub fn take_pending_sse(&self) -> Option<SseStreamInit> {
        if !self.sse_started.load(Ordering::Acquire) {
            return None;
        }
        self.sse.lock().unwrap_or_else(|e| e.into_inner()).pending_init.take()
    }

    pub fn start_sse(&self) -> bool {
        if self.sse_started.swap(true, Ordering::AcqRel) {
            return true;
        }
        self.set_header_cow(Cow::Borrowed("Content-Type"), Cow::Borrowed("text/event-stream; charset=utf-8"));
        self.set_header_cow(Cow::Borrowed("Cache-Control"), Cow::Borrowed("no-cache"));
        self.set_header_cow(Cow::Borrowed("X-Accel-Buffering"), Cow::Borrowed("no"));
        let (status, headers) = {
            let mut st = self.state.lock().unwrap_or_else(|e| e.into_inner());
            st.written = true;
            (st.status, st.headers.clone())
        };
        let (tx, rx) = mpsc::unbounded_channel::<Bytes>();
        let mut sse = self.sse.lock().unwrap_or_else(|e| e.into_inner());
        sse.tx = Some(tx);
        let init = SseStreamInit { status, headers, rx };
        if let Some(init_tx) = sse.init_tx.take() {
            let _ = init_tx.send(init);
        } else {
            sse.pending_init = Some(init);
        }
        true
    }

    pub fn send_sse_event(&self, data: &str, event: &str, id: &str) -> bool {
        if !self.sse_started.load(Ordering::Acquire) {
            self.start_sse();
        }
        let mut frame = String::new();
        if !id.is_empty() {
            frame.push_str("id: ");
            frame.push_str(&id.replace(['\r', '\n'], ""));
            frame.push('\n');
        }
        if !event.is_empty() {
            frame.push_str("event: ");
            frame.push_str(&event.replace(['\r', '\n'], ""));
            frame.push('\n');
        }
        for line in data.split('\n') {
            let clean = line.strip_suffix('\r').unwrap_or(line);
            frame.push_str("data: ");
            frame.push_str(clean);
            frame.push('\n');
        }
        frame.push('\n');
        let g = self.sse.lock().unwrap_or_else(|e| e.into_inner());
        if let Some(tx) = g.tx.as_ref() {
            tx.send(Bytes::from(frame)).is_ok()
        } else {
            false
        }
    }

    #[inline]
    pub fn end_sse(&self) -> bool {
        if !self.sse_started.load(Ordering::Acquire) {
            return false;
        }
        self.sse.lock().unwrap_or_else(|e| e.into_inner()).tx.take().is_some()
    }

    pub fn set_status(&self, code: u16) {
        let mut st = self.state.lock().unwrap_or_else(|e| e.into_inner());
        st.status = code;
    }

    pub fn set_header_cow(&self, name: Cow<'static, str>, value: Cow<'static, str>) {
        let mut st = self.state.lock().unwrap_or_else(|e| e.into_inner());
        if !name.eq_ignore_ascii_case("set-cookie") {
            if let Some(existing) = st
                .headers
                .iter_mut()
                .find(|(k, _)| k.eq_ignore_ascii_case(name.as_ref()))
            {
                existing.1 = value;
                return;
            }
        }
        st.headers.push((name, value));
    }

    pub fn set_header(&self, name: &str, value: &str) {
        let k = if name.eq_ignore_ascii_case("content-type") {
            Cow::Borrowed("Content-Type")
        } else if name.eq_ignore_ascii_case("set-cookie") {
            Cow::Borrowed("Set-Cookie")
        } else if name.eq_ignore_ascii_case("location") {
            Cow::Borrowed("Location")
        } else if name.eq_ignore_ascii_case("cache-control") {
            Cow::Borrowed("Cache-Control")
        } else {
            Cow::Owned(name.to_string())
        };
        self.set_header_cow(k, Cow::Owned(value.to_string()));
    }

    pub fn clear(&self) {
        let mut st = self.state.lock().unwrap_or_else(|e| e.into_inner());
        st.status = 200;
        st.headers.clear();
        st.body.clear();
        st.written = false;
        st.file_response = None;
    }

    pub fn write_body_cow(&self, bytes: Vec<u8>, content_type: Option<Cow<'static, str>>, force_ct: bool) {
        let mut st = self.state.lock().unwrap_or_else(|e| e.into_inner());
        if let Some(ct) = content_type {
            if let Some(existing) = st
                .headers
                .iter_mut()
                .find(|(k, _)| k.eq_ignore_ascii_case("content-type"))
            {
                if force_ct {
                    existing.1 = ct;
                }
            } else {
                st.headers.push((Cow::Borrowed("Content-Type"), ct));
            }
        }
        st.file_response = None;
        st.body = bytes;
        st.written = true;
    }

    pub fn write_body(&self, bytes: Vec<u8>, content_type: &str) {
        let ct = if content_type.is_empty() {
            None
        } else {
            Some(static_content_type_cow(content_type))
        };
        self.write_body_cow(bytes, ct, false);
    }

    pub fn write_text_bytes(&self, text_bytes: &[u8], ct_bytes: &[u8]) {
        let ct = match core::str::from_utf8(ct_bytes) {
            Ok(s) => static_content_type_cow(s),
            Err(_) => Cow::Owned(String::from_utf8_lossy(ct_bytes).into_owned()),
        };
        self.write_body_cow(text_bytes.to_vec(), Some(ct), false);
    }

    pub fn write_text(&self, text: &str, content_type: &str) {
        self.write_body_cow(text.as_bytes().to_vec(), Some(static_content_type_cow(content_type)), false);
    }

    pub fn write_html_bytes(&self, html_bytes: &[u8]) {
        self.write_body_cow(
            html_bytes.to_vec(),
            Some(Cow::Borrowed("text/html; charset=utf-8")),
            true,
        );
    }

    pub fn write_json_bytes(&self, bytes: Vec<u8>) {
        self.write_body_cow(
            bytes,
            Some(Cow::Borrowed("application/json; charset=utf-8")),
            true,
        );
    }

    pub fn write_json(&self, json_text: &str) {
        self.write_json_bytes(json_text.as_bytes().to_vec());
    }

    pub fn write_file(&self, path: &str, download_name: &str) -> bool {
        if !std::path::Path::new(path).is_file() {
            return false;
        }
        let mut st = self.state.lock().unwrap_or_else(|e| e.into_inner());
        st.file_response = Some(FileResponseSpec {
            path: path.to_string(),
            download_name: download_name.to_string(),
        });
        st.written = true;
        true
    }

    pub fn mark_aborted(&self) {
        let mut st = self.state.lock().unwrap_or_else(|e| e.into_inner());
        st.aborted = true;
        if !st.written {
            st.status = 403;
            st.headers.push((
                Cow::Borrowed("Content-Type"),
                Cow::Borrowed("text/plain; charset=utf-8"),
            ));
            st.body = b"403 Forbidden".to_vec();
            st.written = true;
        }
    }

    pub fn write_return_mdata_if_unwritten(&self, val: *const MDataInf) {
        if val.is_null() {
            return;
        }
        {
            let st = self.state.lock().unwrap_or_else(|e| e.into_inner());
            if st.written {
                return;
            }
        }
        let slot = unsafe { *val };
        let is_var = (slot.dt_data_type & DT_IS_VAR) != 0;
        let base: DataType = slot.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
        match base {
            SDT_NULL => {}
            SDT_TEXT => {
                let s = unsafe {
                    let p = if is_var {
                        if slot.value.pp_text.is_null() {
                            ptr::null()
                        } else {
                            *slot.value.pp_text as *const c_char
                        }
                    } else {
                        slot.value.text_ptr as *const c_char
                    };
                    if p.is_null() {
                        String::new()
                    } else {
                        CStr::from_ptr(p).to_string_lossy().into_owned()
                    }
                };
                let trimmed = s.trim_start();
                if trimmed.starts_with('{') || trimmed.starts_with('[') {
                    self.write_json(&s);
                } else {
                    self.write_text(&s, "text/plain; charset=utf-8");
                }
            }
            SDT_BIN => {
                let bytes = unsafe {
                    let p = if is_var {
                        if slot.value.pp_bin.is_null() {
                            ptr::null()
                        } else {
                            *slot.value.pp_bin as *const u8
                        }
                    } else {
                        slot.value.bin_ptr as *const u8
                    };
                    if p.is_null() {
                        Vec::new()
                    } else {
                        let len = *(p.add(4) as *const i32);
                        if len <= 0 {
                            Vec::new()
                        } else {
                            slice::from_raw_parts(p.add(8), len as usize).to_vec()
                        }
                    }
                };
                self.write_body(bytes, "application/octet-stream");
            }
            SDT_INT => {
                let v = unsafe {
                    if is_var && !slot.value.p_int.is_null() {
                        *slot.value.p_int
                    } else {
                        slot.value.int_val
                    }
                };
                self.write_text(&v.to_string(), "text/plain; charset=utf-8");
            }
            SDT_INT64 => {
                let v = unsafe {
                    if is_var && !slot.value.p_int64.is_null() {
                        *slot.value.p_int64
                    } else {
                        slot.value.int64_val
                    }
                };
                self.write_text(&v.to_string(), "text/plain; charset=utf-8");
            }
            SDT_UINT32 => {
                let v = unsafe {
                    if is_var && !slot.value.p_uint.is_null() {
                        *slot.value.p_uint
                    } else {
                        slot.value.uint_val
                    }
                };
                self.write_text(&v.to_string(), "text/plain; charset=utf-8");
            }
            SDT_UINT64 => {
                let v = unsafe {
                    if is_var && !slot.value.p_uint64.is_null() {
                        *slot.value.p_uint64
                    } else {
                        slot.value.uint64_val
                    }
                };
                self.write_text(&v.to_string(), "text/plain; charset=utf-8");
            }
            SDT_BOOL => {
                let v = unsafe {
                    if is_var && !slot.value.p_bool.is_null() {
                        *slot.value.p_bool != 0
                    } else {
                        slot.value.bool_val != 0
                    }
                };
                self.write_text(if v { "true" } else { "false" }, "text/plain; charset=utf-8");
            }
            SDT_FLOAT => {
                let v = unsafe {
                    if is_var && !slot.value.p_float.is_null() {
                        *slot.value.p_float
                    } else {
                        slot.value.float_val
                    }
                };
                self.write_text(&v.to_string(), "text/plain; charset=utf-8");
            }
            SDT_DOUBLE | SDT_DATE_TIME => {
                let v = unsafe {
                    if is_var && !slot.value.p_double.is_null() {
                        *slot.value.p_double
                    } else {
                        slot.value.double_val
                    }
                };
                self.write_text(&v.to_string(), "text/plain; charset=utf-8");
            }
            SDT_SHORT => {
                let v = unsafe {
                    if is_var && !slot.value.p_short.is_null() {
                        *slot.value.p_short
                    } else {
                        slot.value.short_val
                    }
                };
                self.write_text(&v.to_string(), "text/plain; charset=utf-8");
            }
            SDT_UINT16 => {
                let v = unsafe {
                    if is_var && !slot.value.p_uint16.is_null() {
                        *slot.value.p_uint16
                    } else {
                        slot.value.uint16_val
                    }
                };
                self.write_text(&v.to_string(), "text/plain; charset=utf-8");
            }
            SDT_BYTE => {
                let v = unsafe {
                    if is_var && !slot.value.p_byte.is_null() {
                        *slot.value.p_byte
                    } else {
                        slot.value.byte_val
                    }
                };
                self.write_text(&v.to_string(), "text/plain; charset=utf-8");
            }
            JSON_DATA_TYPE => {
                if let Some(jvt) = unsafe { edk::host::json_vtable().as_ref() } {
                    let h = unsafe {
                        if is_var
                            && !slot.value.pp_compound_data.is_null()
                            && !(*slot.value.pp_compound_data).is_null()
                        {
                            (*((*slot.value.pp_compound_data) as *const JsonBox)).handle
                        } else if !slot.value.compound_data.is_null() {
                            (*(slot.value.compound_data as *const JsonBox)).handle
                        } else {
                            ptr::null_mut()
                        }
                    };
                    if !h.is_null() {
                        let mut buf = Vec::<u8>::new();
                        unsafe extern "C" fn sink(
                            data: *const c_char,
                            len: usize,
                            user: *mut c_void,
                        ) {
                            let _ = std::panic::catch_unwind(std::panic::AssertUnwindSafe(
                                || unsafe {
                                    if !data.is_null() && !user.is_null() && len > 0 {
                                        let out = &mut *(user as *mut Vec<u8>);
                                        out.extend_from_slice(slice::from_raw_parts(
                                            data as *const u8,
                                            len,
                                        ));
                                    }
                                },
                            ));
                        }
                        unsafe {
                            (jvt.stringify)(
                                h,
                                0,
                                Some(sink),
                                &mut buf as *mut Vec<u8> as *mut c_void,
                            );
                        }
                        self.write_json_bytes(buf);
                    }
                }
            }
            _ => {}
        }
    }
}

/// 编译器自动路由 / 自动中间件 Thunk 签名：`extern "C" fn(ctx_id: i64) -> i64`
pub type PfnAutoRouteThunk = extern "C" fn(ctx_id: i64) -> i64;

/// 传统手动路由处理子程序签名（由 `HTTP服务器.注册路由` 注册）
pub type PfnManualRouteHandler = extern "system" fn(req_handle: isize, resp_handle: isize);

#[derive(Clone)]
pub struct AutoRouteEntry {
    pub method: String,
    pub pattern: String,
    pub thunk: PfnAutoRouteThunk,
    pub is_async: bool,
    pub tags: String,
}

#[derive(Clone)]
pub struct AutoMiddlewareEntry {
    pub prefix: String,
    pub thunk: PfnAutoRouteThunk,
    pub is_async: bool,
    pub tags: String,
}

fn auto_routes() -> &'static RwLock<Vec<AutoRouteEntry>> {
    static ROUTES: OnceLock<RwLock<Vec<AutoRouteEntry>>> = OnceLock::new();
    ROUTES.get_or_init(|| RwLock::new(Vec::new()))
}

fn auto_middlewares() -> &'static RwLock<Vec<AutoMiddlewareEntry>> {
    static MWS: OnceLock<RwLock<Vec<AutoMiddlewareEntry>>> = OnceLock::new();
    MWS.get_or_init(|| RwLock::new(Vec::new()))
}

pub fn register_auto_route(
    method: &str,
    pattern: &str,
    thunk: PfnAutoRouteThunk,
    is_async: bool,
    tags: &str,
) -> usize {
    let mut g = auto_routes().write().unwrap_or_else(|e| e.into_inner());
    g.push(AutoRouteEntry {
        method: method.to_ascii_uppercase(),
        pattern: pattern.to_string(),
        thunk,
        is_async,
        tags: tags.to_string(),
    });
    g.len()
}

pub fn snapshot_auto_routes() -> Vec<AutoRouteEntry> {
    auto_routes()
        .read()
        .unwrap_or_else(|e| e.into_inner())
        .clone()
}

pub fn register_auto_middleware(
    prefix: &str,
    thunk: PfnAutoRouteThunk,
    is_async: bool,
    tags: &str,
) -> usize {
    let mut g = auto_middlewares().write().unwrap_or_else(|e| e.into_inner());
    g.push(AutoMiddlewareEntry {
        prefix: prefix.to_string(),
        thunk,
        is_async,
        tags: tags.to_string(),
    });
    g.len()
}

pub fn snapshot_auto_middlewares() -> Vec<AutoMiddlewareEntry> {
    auto_middlewares()
        .read()
        .unwrap_or_else(|e| e.into_inner())
        .clone()
}

#[cfg(test)]
pub fn clear_auto_routes_for_test() {
    auto_routes()
        .write()
        .unwrap_or_else(|e| e.into_inner())
        .clear();
    auto_middlewares()
        .write()
        .unwrap_or_else(|e| e.into_inner())
        .clear();
}

// ---- Active Request Context Table (64-shard lock to eliminate cross-core contention) ----

pub struct ActiveHttpContext {
    pub req: Arc<HttpRequestInner>,
    pub resp: Arc<HttpResponseInner>,
}

const CTX_SHARDS: usize = 64;
static NEXT_CTX_ID: AtomicI64 = AtomicI64::new(1);

fn ctx_shards() -> &'static [Mutex<HashMap<i64, ActiveHttpContext>>; CTX_SHARDS] {
    static TABLE: OnceLock<[Mutex<HashMap<i64, ActiveHttpContext>>; CTX_SHARDS]> = OnceLock::new();
    TABLE.get_or_init(|| core::array::from_fn(|_| Mutex::new(HashMap::new())))
}

#[inline]
fn ctx_shard(id: i64) -> &'static Mutex<HashMap<i64, ActiveHttpContext>> {
    &ctx_shards()[(id as usize) & (CTX_SHARDS - 1)]
}

pub fn insert_http_ctx(req: Arc<HttpRequestInner>, resp: Arc<HttpResponseInner>) -> i64 {
    let id = NEXT_CTX_ID.fetch_add(1, Ordering::Relaxed);
    ctx_shard(id)
        .lock()
        .unwrap_or_else(|e| e.into_inner())
        .insert(id, ActiveHttpContext { req, resp });
    id
}

pub fn get_http_ctx(ctx_id: i64) -> Option<(Arc<HttpRequestInner>, Arc<HttpResponseInner>)> {
    let g = ctx_shard(ctx_id).lock().unwrap_or_else(|e| e.into_inner());
    g.get(&ctx_id)
        .map(|c| (Arc::clone(&c.req), Arc::clone(&c.resp)))
}

pub fn remove_http_ctx(ctx_id: i64) {
    ctx_shard(ctx_id)
        .lock()
        .unwrap_or_else(|e| e.into_inner())
        .remove(&ctx_id);
}

// ============================================================================
// 6. Library Shutdown Flag
// ============================================================================

static SHUTDOWN_FLAG: AtomicBool = AtomicBool::new(false);

pub fn mark_shutdown() {
    SHUTDOWN_FLAG.store(true, Ordering::Release);
}
