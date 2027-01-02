//! 消息队列支持库数据类型定义、单例 Tokio/Rustls 运行时与 EDK `MDataInf` / `Arc` 槽位编组助手。
//!
//! 数据类型布局：
//! - 类型 0 (`local_type(0) = 1`): `消息队列客户端` (`MqClient`)，单隐藏 `SDT_INT_PTR` 成员持有 `Arc<MqClientInner>`
//! - 类型 1 (`local_type(1) = 2`): `队列消息` (`QueueMessage`)，单隐藏 `SDT_INT_PTR` 成员持有 `Arc<QueueMessageInner>`

use core::ffi::{c_char, c_void, CStr};
use core::mem::size_of;
use core::ptr;
use core::slice;
use std::fs::File;
use std::io::BufReader as StdBufReader;
use std::sync::{Arc, OnceLock};

use edk::abi::*;

use crate::protocol::{EmqError, NatsConfig};

// ============================================================================
// 1. EDK DataType Metadata Table (Type 0 = 消息队列客户端, Type 1 = 队列消息)
// ============================================================================

pub const TYPE_MQ_CLIENT: DataType = local_type(0);
pub const TYPE_QUEUE_MSG: DataType = local_type(1);

static MQ_CLIENT_CMDS: [i32; 30] = [
    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25,
    26, 27, 28, 29,
];

static QUEUE_MSG_CMDS: [i32; 16] = [
    30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45,
];

static HANDLE_ELEMENT: [LibDataTypeElement; 1] = [edk::edk_struct_field!(
    "内部句柄指针",
    "InternalPtr",
    SDT_INT_PTR,
    "内部异步消息队列 Arc 智能指针（32/64位自动对齐）",
    ElementState(ElementState::HAS_DEFAULT_VALUE.raw() | ElementState::HIDDEN.raw()),
    0
)];

const OS_BOTH: DataTypeState =
    DataTypeState(DataTypeState::OS_WIN.raw() | DataTypeState::OS_LINUX.raw());

pub static TYPES: [LibDataTypeInfo; 2] = [
    LibDataTypeInfo {
        name: edk::cstr!("消息队列客户端"),
        eg_name: edk::cstr!("MqClient"),
        explain: edk::cstr!(
            "跨平台高性能纯 Rust NATS Core + JetStream 异步消息队列客户端：支持 TLS/mTLS、自动断线重连与订阅恢复、Core Pub/Sub 与队列组、请求-回复、JetStream 持久化流与显式 ACK/NAK/TERM 消费者，以及 @消费队列/@消费组/@消费流 启动期免注册自动消费。"
        ),
        cmd_count: MQ_CLIENT_CMDS.len() as i32,
        cmds_index: MQ_CLIENT_CMDS.as_ptr(),
        state: OS_BOTH,
        unit_bmp_id: 0,
        event_count: 0,
        event_begin: core::ptr::null(),
        property_count: 0,
        property_begin: core::ptr::null(),
        get_interface: None,
        element_count: 1,
        element_begin: HANDLE_ELEMENT.as_ptr(),
    },
    LibDataTypeInfo {
        name: edk::cstr!("队列消息"),
        eg_name: edk::cstr!("QueueMessage"),
        explain: edk::cstr!(
            "消息队列投递或拉取到的单条消息对象：支持读取主题/载荷文本/字节集/JSON/消息头JSON/流序号，以及 JetStream 显式确认 (+ACK)、延迟拒绝重投 (-NAK)、终止死信 (+TERM)、处理续期 (+WPI) 与核心请求回复。"
        ),
        cmd_count: QUEUE_MSG_CMDS.len() as i32,
        cmds_index: QUEUE_MSG_CMDS.as_ptr(),
        state: OS_BOTH,
        unit_bmp_id: 0,
        event_count: 0,
        event_begin: core::ptr::null(),
        property_count: 0,
        property_begin: core::ptr::null(),
        get_interface: None,
        element_count: 1,
        element_begin: HANDLE_ELEMENT.as_ptr(),
    },
];

// ============================================================================
// 2. Singleton Tokio Runtime & Rustls Ring TLS Configuration
// ============================================================================

#[inline]
pub fn tokio_rt() -> &'static tokio::runtime::Runtime {
    edk::tokio_rt::init_idempotent("emq-tokio", edk::tokio_rt::RuntimeProfile::ClientPool)
}

#[inline]
pub fn tokio_handle() -> &'static tokio::runtime::Handle {
    tokio_rt().handle()
}

#[inline]
pub fn block_on<F: core::future::Future>(fut: F) -> F::Output {
    let _ = tokio_rt();
    edk::tokio_rt::block_on(fut)
}

#[inline]
pub fn ensure_rustls_provider() {
    edk::tokio_rt::ensure_rustls_ring_provider();
}

#[derive(Debug)]
struct InsecureCertVerifier;

impl rustls::client::danger::ServerCertVerifier for InsecureCertVerifier {
    fn verify_server_cert(
        &self,
        _end_entity: &rustls::pki_types::CertificateDer<'_>,
        _intermediates: &[rustls::pki_types::CertificateDer<'_>],
        _server_name: &rustls::pki_types::ServerName<'_>,
        _ocsp_response: &[u8],
        _now: rustls::pki_types::UnixTime,
    ) -> Result<rustls::client::danger::ServerCertVerified, rustls::Error> {
        Ok(rustls::client::danger::ServerCertVerified::assertion())
    }

    fn verify_tls12_signature(
        &self,
        _message: &[u8],
        _cert: &rustls::pki_types::CertificateDer<'_>,
        _dss: &rustls::DigitallySignedStruct,
    ) -> Result<rustls::client::danger::HandshakeSignatureValid, rustls::Error> {
        Ok(rustls::client::danger::HandshakeSignatureValid::assertion())
    }

    fn verify_tls13_signature(
        &self,
        _message: &[u8],
        _cert: &rustls::pki_types::CertificateDer<'_>,
        _dss: &rustls::DigitallySignedStruct,
    ) -> Result<rustls::client::danger::HandshakeSignatureValid, rustls::Error> {
        Ok(rustls::client::danger::HandshakeSignatureValid::assertion())
    }

    fn supported_verify_schemes(&self) -> Vec<rustls::SignatureScheme> {
        #[allow(deprecated)]
        rustls::crypto::ring::default_provider()
            .signature_verification_algorithms
            .supported_schemes()
    }
}

#[allow(deprecated)]
pub fn build_tls_client_config(cfg: &NatsConfig) -> Result<Arc<rustls::ClientConfig>, EmqError> {
    ensure_rustls_provider();

    let has_custom_pem =
        cfg.ca_pem_path.is_some() || cfg.client_cert_path.is_some() || cfg.client_key_path.is_some();

    if !has_custom_pem {
        if cfg.tls_insecure {
            static INSECURE: OnceLock<Arc<rustls::ClientConfig>> = OnceLock::new();
            return Ok(Arc::clone(INSECURE.get_or_init(|| {
                Arc::new(
                    rustls::ClientConfig::builder()
                        .dangerous()
                        .with_custom_certificate_verifier(Arc::new(InsecureCertVerifier))
                        .with_no_client_auth(),
                )
            })));
        }
        static SECURE: OnceLock<Arc<rustls::ClientConfig>> = OnceLock::new();
        return Ok(Arc::clone(SECURE.get_or_init(|| {
            let mut roots = rustls::RootCertStore::empty();
            roots.extend(webpki_roots::TLS_SERVER_ROOTS.iter().cloned());
            Arc::new(
                rustls::ClientConfig::builder()
                    .with_root_certificates(roots)
                    .with_no_client_auth(),
            )
        })));
    }

    // Custom CA PEM and/or mTLS client certificate + key loaded via rustls-pemfile
    let mut roots = rustls::RootCertStore::empty();
    roots.extend(webpki_roots::TLS_SERVER_ROOTS.iter().cloned());
    if let Some(ref ca_path) = cfg.ca_pem_path {
        let f = File::open(ca_path)
            .map_err(|e| EmqError::io(format!("打开自定义 CA 证书文件失败 ({ca_path}): {e}")))?;
        let mut rd = StdBufReader::new(f);
        let mut added = 0usize;
        for cert_res in rustls_pemfile::certs(&mut rd) {
            let cert = cert_res
                .map_err(|e| EmqError::invalid(format!("解析 CA PEM 证书失败 ({ca_path}): {e}")))?;
            roots
                .add(cert)
                .map_err(|e| EmqError::invalid(format!("载入 CA 证书到信任库失败: {e}")))?;
            added += 1;
        }
        if added == 0 {
            return Err(EmqError::invalid(format!(
                "CA PEM 文件中未包含有效证书: {ca_path}"
            )));
        }
    }

    let load_client_auth = || -> Result<
        Option<(
            Vec<rustls::pki_types::CertificateDer<'static>>,
            rustls::pki_types::PrivateKeyDer<'static>,
        )>,
        EmqError,
    > {
        match (&cfg.client_cert_path, &cfg.client_key_path) {
            (Some(cert_path), Some(key_path)) => {
                let cf = File::open(cert_path).map_err(|e| {
                    EmqError::io(format!("打开 mTLS 客户端证书失败 ({cert_path}): {e}"))
                })?;
                let mut crd = StdBufReader::new(cf);
                let certs: Vec<_> = rustls_pemfile::certs(&mut crd)
                    .collect::<Result<Vec<_>, _>>()
                    .map_err(|e| {
                        EmqError::invalid(format!("解析 mTLS 客户端证书失败 ({cert_path}): {e}"))
                    })?;
                if certs.is_empty() {
                    return Err(EmqError::invalid(format!(
                        "mTLS 客户端证书文件为空: {cert_path}"
                    )));
                }
                let kf = File::open(key_path).map_err(|e| {
                    EmqError::io(format!("打开 mTLS 客户端私钥失败 ({key_path}): {e}"))
                })?;
                let mut krd = StdBufReader::new(kf);
                let key = rustls_pemfile::private_key(&mut krd)
                    .map_err(|e| {
                        EmqError::invalid(format!("解析 mTLS 客户端私钥失败 ({key_path}): {e}"))
                    })?
                    .ok_or_else(|| {
                        EmqError::invalid(format!("mTLS 私钥文件中未找到有效私钥: {key_path}"))
                    })?;
                Ok(Some((certs, key)))
            }
            (None, None) => Ok(None),
            _ => Err(EmqError::invalid(
                "mTLS 客户端认证需要同时指定 cert 与 key 参数",
            )),
        }
    };

    let client_auth = load_client_auth()?;
    let config = if cfg.tls_insecure {
        let b = rustls::ClientConfig::builder()
            .dangerous()
            .with_custom_certificate_verifier(Arc::new(InsecureCertVerifier));
        match client_auth {
            Some((certs, key)) => b
                .with_client_auth_cert(certs, key)
                .map_err(|e| EmqError::invalid(format!("配置 mTLS 客户端身份失败: {e}")))?,
            None => b.with_no_client_auth(),
        }
    } else {
        let b = rustls::ClientConfig::builder().with_root_certificates(roots);
        match client_auth {
            Some((certs, key)) => b
                .with_client_auth_cert(certs, key)
                .map_err(|e| EmqError::invalid(format!("配置 mTLS 客户端身份失败: {e}")))?,
            None => b.with_no_client_auth(),
        }
    };
    Ok(Arc::new(config))
}

// ============================================================================
// 3. AsyncTask Completion Helpers (Bool / Text / JSON / Compound / Error)
// ============================================================================

pub fn complete_async_bool(task: edk::host::AsyncTask, value: bool) {
    task.complete_bool(value);
}

pub fn complete_async_text(task: edk::host::AsyncTask, value: String) {
    let tid = task.id();
    if let Some(avt) = unsafe { edk::host::async_vtable().as_ref() } {
        let bytes = value.as_bytes();
        unsafe {
            (avt.complete_text_utf8)(tid, bytes.as_ptr(), bytes.len());
        }
    }
    let _ = task;
}

pub fn complete_async_json_str(task: edk::host::AsyncTask, json_text: &str) {
    let tid = task.id();
    if let Some(avt) = unsafe { edk::host::async_vtable().as_ref() } {
        unsafe {
            if let Some(jvt) = edk::host::json_vtable().as_ref() {
                let mut h: *mut JsonHandle = ptr::null_mut();
                if !json_text.is_empty() {
                    let _ = (jvt.parse)(
                        &mut h as *mut *mut JsonHandle,
                        json_text.as_ptr() as *const c_char,
                        json_text.len(),
                        None,
                        ptr::null_mut(),
                    );
                }
                if h.is_null() {
                    h = (jvt.create_null)();
                }
                let jb = JsonBox { handle: h };
                let mut out = MDataInf::zeroed();
                out.dt_data_type = JSON_DATA_TYPE;
                out.value.compound_data = &jb as *const JsonBox as *mut c_void;
                (avt.complete_mdata)(tid, &out);
                if !h.is_null() {
                    (jvt.release)(h);
                }
            } else {
                let b = json_text.as_bytes();
                (avt.complete_text_utf8)(tid, b.as_ptr(), b.len());
            }
        }
    }
    let _ = task;
}

pub fn complete_async_compound<T>(task: edk::host::AsyncTask, type_id: DataType, val: Arc<T>) {
    if task.is_done() {
        return;
    }
    let tid = task.id();
    if let Some(avt) = unsafe { edk::host::async_vtable().as_ref() } {
        let box_ptr = edk::host::alloc(size_of::<*mut c_void>()) as *mut *mut c_void;
        let mut out = MDataInf::zeroed();
        out.dt_data_type = type_id;
        if !box_ptr.is_null() {
            unsafe {
                ptr::write_unaligned(box_ptr, Arc::into_raw(val) as *mut c_void);
            }
            out.value.compound_data = box_ptr as *mut c_void;
        }
        unsafe {
            (avt.complete_mdata)(tid, &out);
        }
    }
    let _ = task;
}

pub fn fail_async_task(task: edk::host::AsyncTask, err: &EmqError) {
    let code = if err.code == 0 { -1 } else { err.code };
    task.fail(code, &err.message);
}

// ============================================================================
// 4. Object Slot Helpers (SDT_INT_PTR holding Arc<T>)
// ============================================================================

#[inline]
pub fn slot_from_arg(args: &[MDataInf], idx: usize) -> Option<MDataInf> {
    args.get(idx)
        .map(|a| unsafe { ptr::read_unaligned(a as *const MDataInf) })
}

pub unsafe fn get_self_slot_ptr(self_arg: &MDataInf) -> *mut *mut c_void {
    let slot = ptr::read_unaligned(self_arg as *const MDataInf);
    let base = slot.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    if base == SDT_NULL {
        return ptr::null_mut();
    }
    let p_obj = if (slot.dt_data_type & DT_IS_VAR) != 0 {
        let pp = slot.value.pp_compound_data;
        if pp.is_null() {
            return ptr::null_mut();
        }
        ptr::read_unaligned(pp)
    } else {
        slot.value.compound_data
    };
    if p_obj.is_null() {
        return ptr::null_mut();
    }
    p_obj as *mut *mut c_void
}

pub unsafe fn set_arc_slot<T>(self_arg: &MDataInf, val: Arc<T>) {
    let slot = get_self_slot_ptr(self_arg);
    if slot.is_null() {
        return;
    }
    let old = ptr::read_unaligned(slot);
    ptr::write_unaligned(slot, Arc::into_raw(val) as *mut c_void);
    if !old.is_null() {
        drop(Arc::from_raw(old as *const T));
    }
}

pub unsafe fn drop_arc_slot<T>(self_arg: &MDataInf) {
    let slot = get_self_slot_ptr(self_arg);
    if slot.is_null() {
        return;
    }
    let old = ptr::read_unaligned(slot);
    ptr::write_unaligned(slot, ptr::null_mut());
    if !old.is_null() {
        drop(Arc::from_raw(old as *const T));
    }
}

pub unsafe fn clone_arc_slot<T>(self_arg: &MDataInf) -> Option<Arc<T>> {
    let slot = get_self_slot_ptr(self_arg);
    if slot.is_null() {
        return None;
    }
    let raw = ptr::read_unaligned(slot);
    if raw.is_null() {
        return None;
    }
    Arc::increment_strong_count(raw as *const T);
    Some(Arc::from_raw(raw as *const T))
}

/// `OBJECT_COPY` 在按位 memcpy 之后调用，`*dst` 为未持有的浅拷贝，不得先 drop。
pub unsafe fn copy_arc_slot<T>(dst_arg: &MDataInf, src_arg: &MDataInf) {
    let dst = get_self_slot_ptr(dst_arg);
    if dst.is_null() {
        return;
    }
    ptr::write_unaligned(dst, ptr::null_mut());
    if let Some(arc) = clone_arc_slot::<T>(src_arg) {
        ptr::write_unaligned(dst, Arc::into_raw(arc) as *mut c_void);
    }
}

pub fn ensure_arc_slot<T>(self_arg: &MDataInf, init: impl FnOnce() -> T) -> Arc<T> {
    if let Some(a) = unsafe { clone_arc_slot::<T>(self_arg) } {
        return a;
    }
    let fresh = Arc::new(init());
    unsafe { set_arc_slot(self_arg, Arc::clone(&fresh)) };
    fresh
}

pub fn write_arc_compound_ret<T>(ret: *mut MDataInf, type_id: DataType, val: Arc<T>) {
    if ret.is_null() {
        return;
    }
    let box_ptr = edk::host::alloc(size_of::<*mut c_void>()) as *mut *mut c_void;
    let mut out = MDataInf::zeroed();
    out.dt_data_type = type_id;
    if !box_ptr.is_null() {
        unsafe {
            ptr::write_unaligned(box_ptr, Arc::into_raw(val) as *mut c_void);
        }
        out.value.compound_data = box_ptr as *mut c_void;
    }
    unsafe { ptr::write_unaligned(ret, out) };
}

// ============================================================================
// 5. Safe MDataInf Readers & Writers
// ============================================================================

pub fn read_text(args: &[MDataInf], idx: usize) -> String {
    let Some(a) = slot_from_arg(args, idx) else {
        return String::new();
    };
    let is_var = (a.dt_data_type & DT_IS_VAR) != 0;
    let base = a.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    if base != SDT_TEXT {
        return String::new();
    }
    unsafe {
        let p = if is_var {
            if a.value.pp_text.is_null() {
                ptr::null()
            } else {
                ptr::read_unaligned(a.value.pp_text) as *const c_char
            }
        } else {
            a.value.text_ptr as *const c_char
        };
        if p.is_null() {
            String::new()
        } else {
            CStr::from_ptr(p).to_string_lossy().into_owned()
        }
    }
}

pub fn read_text_opt(args: &[MDataInf], idx: usize) -> Option<String> {
    let a = slot_from_arg(args, idx)?;
    let base = a.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    if base == SDT_NULL {
        return None;
    }
    Some(read_text(args, idx))
}

unsafe extern "C" fn json_sink_collect(data: *const c_char, size: usize, ctx: *mut c_void) {
    let _ = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        if data.is_null() || size == 0 || ctx.is_null() {
            return;
        }
        let (out, bytes) = unsafe {
            (
                &mut *(ctx as *mut String),
                slice::from_raw_parts(data as *const u8, size),
            )
        };
        out.push_str(&String::from_utf8_lossy(bytes));
    }));
}

pub fn read_json_or_text_opt(args: &[MDataInf], idx: usize) -> Option<String> {
    let a = slot_from_arg(args, idx)?;
    let is_var = (a.dt_data_type & DT_IS_VAR) != 0;
    let base = a.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    if base == SDT_NULL {
        return None;
    }
    if base == SDT_TEXT {
        return Some(read_text(args, idx));
    }
    if base == JSON_DATA_TYPE {
        if let Some(jvt) = unsafe { edk::host::json_vtable().as_ref() } {
            let h = unsafe {
                let box_p = if is_var && !a.value.pp_compound_data.is_null() {
                    ptr::read_unaligned(a.value.pp_compound_data)
                } else {
                    a.value.compound_data
                };
                if box_p.is_null() {
                    ptr::null_mut()
                } else {
                    ptr::read_unaligned(box_p as *const JsonBox).handle
                }
            };
            if !h.is_null() {
                let mut s = String::new();
                unsafe {
                    (jvt.stringify)(
                        h,
                        -1,
                        Some(json_sink_collect),
                        &mut s as *mut String as *mut c_void,
                    );
                }
                return Some(s);
            }
        }
    }
    None
}

pub fn read_bin(args: &[MDataInf], idx: usize) -> Vec<u8> {
    let Some(a) = slot_from_arg(args, idx) else {
        return Vec::new();
    };
    let is_var = (a.dt_data_type & DT_IS_VAR) != 0;
    let base = a.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    if base != SDT_BIN {
        return Vec::new();
    }
    unsafe {
        let p = if is_var {
            if a.value.pp_bin.is_null() {
                ptr::null()
            } else {
                ptr::read_unaligned(a.value.pp_bin) as *const u8
            }
        } else {
            a.value.bin_ptr as *const u8
        };
        if p.is_null() {
            return Vec::new();
        }
        let len = ptr::read_unaligned(p.add(4) as *const i32);
        if len <= 0 {
            Vec::new()
        } else {
            slice::from_raw_parts(p.add(8), len as usize).to_vec()
        }
    }
}

pub fn read_i32(args: &[MDataInf], idx: usize, default: i32) -> i32 {
    let Some(a) = slot_from_arg(args, idx) else {
        return default;
    };
    let is_var = (a.dt_data_type & DT_IS_VAR) != 0;
    let base = a.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    unsafe {
        match base {
            SDT_NULL => default,
            SDT_INT | SDT_BOOL => {
                if is_var && !a.value.p_int.is_null() {
                    ptr::read_unaligned(a.value.p_int)
                } else {
                    a.value.int_val
                }
            }
            SDT_INT64 => {
                if is_var && !a.value.p_int64.is_null() {
                    ptr::read_unaligned(a.value.p_int64) as i32
                } else {
                    a.value.int64_val as i32
                }
            }
            SDT_SHORT => {
                if is_var && !a.value.p_short.is_null() {
                    ptr::read_unaligned(a.value.p_short) as i32
                } else {
                    a.value.short_val as i32
                }
            }
            SDT_UINT16 => {
                if is_var && !a.value.p_uint16.is_null() {
                    ptr::read_unaligned(a.value.p_uint16) as i32
                } else {
                    a.value.uint16_val as i32
                }
            }
            SDT_BYTE => {
                if is_var && !a.value.p_byte.is_null() {
                    ptr::read_unaligned(a.value.p_byte) as i32
                } else {
                    a.value.byte_val as i32
                }
            }
            SDT_UINT32 => {
                if is_var && !a.value.p_uint.is_null() {
                    ptr::read_unaligned(a.value.p_uint) as i32
                } else {
                    a.value.uint_val as i32
                }
            }
            SDT_INT_PTR | SDT_PTR | SDT_SUB_PTR => {
                if is_var && !a.value.p_intptr.is_null() {
                    ptr::read_unaligned(a.value.p_intptr) as i32
                } else {
                    a.value.intptr_val as i32
                }
            }
            _ => default,
        }
    }
}

pub fn read_i64(args: &[MDataInf], idx: usize, default: i64) -> i64 {
    let Some(a) = slot_from_arg(args, idx) else {
        return default;
    };
    let is_var = (a.dt_data_type & DT_IS_VAR) != 0;
    let base = a.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    unsafe {
        match base {
            SDT_NULL => default,
            SDT_INT64 => {
                if is_var && !a.value.p_int64.is_null() {
                    ptr::read_unaligned(a.value.p_int64)
                } else {
                    a.value.int64_val
                }
            }
            SDT_UINT64 => {
                if is_var && !a.value.p_uint64.is_null() {
                    ptr::read_unaligned(a.value.p_uint64) as i64
                } else {
                    a.value.uint64_val as i64
                }
            }
            SDT_INT | SDT_BOOL => {
                if is_var && !a.value.p_int.is_null() {
                    ptr::read_unaligned(a.value.p_int) as i64
                } else {
                    a.value.int_val as i64
                }
            }
            SDT_UINT32 => {
                if is_var && !a.value.p_uint.is_null() {
                    ptr::read_unaligned(a.value.p_uint) as i64
                } else {
                    a.value.uint_val as i64
                }
            }
            SDT_SHORT => {
                if is_var && !a.value.p_short.is_null() {
                    ptr::read_unaligned(a.value.p_short) as i64
                } else {
                    a.value.short_val as i64
                }
            }
            SDT_BYTE => {
                if is_var && !a.value.p_byte.is_null() {
                    ptr::read_unaligned(a.value.p_byte) as i64
                } else {
                    a.value.byte_val as i64
                }
            }
            SDT_INT_PTR | SDT_PTR | SDT_SUB_PTR => {
                if is_var && !a.value.p_intptr.is_null() {
                    ptr::read_unaligned(a.value.p_intptr) as i64
                } else {
                    a.value.intptr_val as i64
                }
            }
            _ => default,
        }
    }
}

#[inline]
pub fn write_bool(ret: *mut MDataInf, v: bool) {
    if ret.is_null() {
        return;
    }
    let mut out = MDataInf::zeroed();
    out.dt_data_type = SDT_BOOL;
    out.value.bool_val = if v { 1 } else { 0 };
    unsafe { ptr::write_unaligned(ret, out) };
}

#[inline]
pub fn write_i32(ret: *mut MDataInf, v: i32) {
    if ret.is_null() {
        return;
    }
    let mut out = MDataInf::zeroed();
    out.dt_data_type = SDT_INT;
    out.value.int_val = v;
    unsafe { ptr::write_unaligned(ret, out) };
}

#[inline]
pub fn write_i64(ret: *mut MDataInf, v: i64) {
    if ret.is_null() {
        return;
    }
    let mut out = MDataInf::zeroed();
    out.dt_data_type = SDT_INT64;
    out.value.int64_val = v;
    unsafe { ptr::write_unaligned(ret, out) };
}

#[inline]
pub fn write_text(ret: *mut MDataInf, s: &str) {
    if ret.is_null() {
        return;
    }
    let mut out = MDataInf::zeroed();
    out.dt_data_type = SDT_TEXT;
    out.value.text_ptr = edk::host::clone_text(s);
    unsafe { ptr::write_unaligned(ret, out) };
}

#[inline]
pub fn write_bin(ret: *mut MDataInf, data: &[u8]) {
    if ret.is_null() {
        return;
    }
    let mut out = MDataInf::zeroed();
    out.dt_data_type = SDT_BIN;
    out.value.bin_ptr = edk::host::clone_bin(data);
    unsafe { ptr::write_unaligned(ret, out) };
}

/// 将 JSON 文本写入核心库原生 `JSON` (`0x00010034`) 返回槽。
pub fn write_json_from_str(ret: *mut MDataInf, json_text: &str) {
    if ret.is_null() {
        return;
    }
    unsafe {
        let box_ptr = edk::host::alloc(size_of::<*mut JsonHandle>()) as *mut *mut JsonHandle;
        let mut val = MDataValue::zeroed();
        if !box_ptr.is_null() {
            ptr::write_unaligned(box_ptr, ptr::null_mut());
            if let Some(jvt) = edk::host::json_vtable().as_ref() {
                if !json_text.is_empty() {
                    let ok = (jvt.parse)(
                        box_ptr,
                        json_text.as_ptr() as *const c_char,
                        json_text.len(),
                        None,
                        ptr::null_mut(),
                    );
                    if ok == 0 && ptr::read_unaligned(box_ptr).is_null() {
                        ptr::write_unaligned(box_ptr, (jvt.create_null)());
                    }
                } else {
                    ptr::write_unaligned(box_ptr, (jvt.create_null)());
                }
            }
            val.compound_data = box_ptr as *mut c_void;
        }
        let out = MDataInf {
            value: val,
            dt_data_type: JSON_DATA_TYPE,
        };
        ptr::write_unaligned(ret, out);
    }
}

/// 分配一个独立的核心库 `JSON` 盒子指针（供 `@消费队列` 回调参数使用）。
pub unsafe fn alloc_json_box_from_str(json_text: &str) -> *mut c_void {
    let box_ptr = edk::host::alloc(size_of::<*mut JsonHandle>()) as *mut *mut JsonHandle;
    if box_ptr.is_null() {
        return ptr::null_mut();
    }
    ptr::write_unaligned(box_ptr, ptr::null_mut());
    if let Some(jvt) = edk::host::json_vtable().as_ref() {
        if !json_text.is_empty() {
            let ok = (jvt.parse)(
                box_ptr,
                json_text.as_ptr() as *const c_char,
                json_text.len(),
                None,
                ptr::null_mut(),
            );
            if ok == 0 && ptr::read_unaligned(box_ptr).is_null() {
                ptr::write_unaligned(box_ptr, (jvt.create_null)());
            }
        } else {
            ptr::write_unaligned(box_ptr, (jvt.create_null)());
        }
    }
    box_ptr as *mut c_void
}

pub unsafe fn free_json_box(box_ptr: *mut c_void) {
    if box_ptr.is_null() {
        return;
    }
    let h = ptr::read_unaligned(box_ptr as *const *mut JsonHandle);
    if !h.is_null() {
        if let Some(jvt) = edk::host::json_vtable().as_ref() {
            (jvt.release)(h);
        }
    }
    edk::host::free(box_ptr);
}
