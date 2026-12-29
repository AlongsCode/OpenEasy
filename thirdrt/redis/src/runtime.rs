//! 单例 Tokio 运行时、Rustls TLS 配置、EDK `MDataInf` 参数读写与 `Arc` 对象槽助手。

use core::ffi::{c_char, c_void, CStr};
use core::ptr;
use core::slice;
use std::sync::{Arc, OnceLock};

use edk::abi::{
    MDataInf, DT_IS_ARY, DT_IS_VAR, SDT_BIN, SDT_BOOL, SDT_BYTE, SDT_DATE_TIME, SDT_DOUBLE,
    SDT_FLOAT, SDT_INT, SDT_INT64, SDT_INT_PTR, SDT_NULL, SDT_PTR, SDT_SHORT, SDT_SUB_PTR,
    SDT_TEXT, SDT_UINT16, SDT_UINT32, SDT_UINT64,
};

// ============================================================================
// 1. Singleton Tokio Runtime & Rustls Ring Provider
// ============================================================================

#[inline]
pub fn tokio_rt() -> &'static tokio::runtime::Runtime {
    edk::tokio_rt::init_idempotent("redis-tokio", edk::tokio_rt::RuntimeProfile::ClientPool)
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
pub fn build_tls_client_config(insecure: bool) -> Arc<rustls::ClientConfig> {
    ensure_rustls_provider();
    if insecure {
        static INSECURE: OnceLock<Arc<rustls::ClientConfig>> = OnceLock::new();
        return Arc::clone(INSECURE.get_or_init(|| {
            Arc::new(
                rustls::ClientConfig::builder()
                    .dangerous()
                    .with_custom_certificate_verifier(Arc::new(InsecureCertVerifier))
                    .with_no_client_auth(),
            )
        }));
    }
    static SECURE: OnceLock<Arc<rustls::ClientConfig>> = OnceLock::new();
    Arc::clone(SECURE.get_or_init(|| {
        let mut roots = rustls::RootCertStore::empty();
        roots.extend(webpki_roots::TLS_SERVER_ROOTS.iter().cloned());
        Arc::new(
            rustls::ClientConfig::builder()
                .with_root_certificates(roots)
                .with_no_client_auth(),
        )
    }))
}

/// 完成返回 `SDT_TEXT` 的 `@异步` 任务。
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

// ============================================================================
// 2. Object Slot Helpers (SDT_INT_PTR holding Arc<T>)
// ============================================================================

#[inline]
pub fn slot_from_arg(args: &[MDataInf], idx: usize) -> Option<MDataInf> {
    args.get(idx).map(|a| unsafe { ptr::read_unaligned(a as *const MDataInf) })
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
        *pp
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
    let old = *slot;
    *slot = Arc::into_raw(val) as *mut c_void;
    if !old.is_null() {
        drop(Arc::from_raw(old as *const T));
    }
}

pub unsafe fn drop_arc_slot<T>(self_arg: &MDataInf) {
    let slot = get_self_slot_ptr(self_arg);
    if slot.is_null() {
        return;
    }
    let old = *slot;
    *slot = ptr::null_mut();
    if !old.is_null() {
        drop(Arc::from_raw(old as *const T));
    }
}

pub unsafe fn clone_arc_slot<T>(self_arg: &MDataInf) -> Option<Arc<T>> {
    let slot = get_self_slot_ptr(self_arg);
    if slot.is_null() {
        return None;
    }
    let raw = *slot;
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
    *dst = ptr::null_mut();
    if let Some(arc) = clone_arc_slot::<T>(src_arg) {
        *dst = Arc::into_raw(arc) as *mut c_void;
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

// ============================================================================
// 3. Safe MDataInf Readers & Writers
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
                *a.value.pp_text as *const c_char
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
                *a.value.pp_bin as *const u8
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
                    *a.value.p_int
                } else {
                    a.value.int_val
                }
            }
            SDT_INT64 => {
                if is_var && !a.value.p_int64.is_null() {
                    *a.value.p_int64 as i32
                } else {
                    a.value.int64_val as i32
                }
            }
            SDT_SHORT => {
                if is_var && !a.value.p_short.is_null() {
                    *a.value.p_short as i32
                } else {
                    a.value.short_val as i32
                }
            }
            SDT_UINT16 => {
                if is_var && !a.value.p_uint16.is_null() {
                    *a.value.p_uint16 as i32
                } else {
                    a.value.uint16_val as i32
                }
            }
            SDT_BYTE => {
                if is_var && !a.value.p_byte.is_null() {
                    *a.value.p_byte as i32
                } else {
                    a.value.byte_val as i32
                }
            }
            SDT_UINT32 => {
                if is_var && !a.value.p_uint.is_null() {
                    *a.value.p_uint as i32
                } else {
                    a.value.uint_val as i32
                }
            }
            SDT_INT_PTR | SDT_PTR | SDT_SUB_PTR => {
                if is_var && !a.value.p_intptr.is_null() {
                    *a.value.p_intptr as i32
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
                    *a.value.p_int64
                } else {
                    a.value.int64_val
                }
            }
            SDT_UINT64 => {
                if is_var && !a.value.p_uint64.is_null() {
                    *a.value.p_uint64 as i64
                } else {
                    a.value.uint64_val as i64
                }
            }
            SDT_INT | SDT_BOOL => {
                if is_var && !a.value.p_int.is_null() {
                    *a.value.p_int as i64
                } else {
                    a.value.int_val as i64
                }
            }
            SDT_UINT32 => {
                if is_var && !a.value.p_uint.is_null() {
                    *a.value.p_uint as i64
                } else {
                    a.value.uint_val as i64
                }
            }
            SDT_SHORT => {
                if is_var && !a.value.p_short.is_null() {
                    *a.value.p_short as i64
                } else {
                    a.value.short_val as i64
                }
            }
            SDT_BYTE => {
                if is_var && !a.value.p_byte.is_null() {
                    *a.value.p_byte as i64
                } else {
                    a.value.byte_val as i64
                }
            }
            SDT_INT_PTR | SDT_PTR | SDT_SUB_PTR => {
                if is_var && !a.value.p_intptr.is_null() {
                    *a.value.p_intptr as i64
                } else {
                    a.value.intptr_val as i64
                }
            }
            _ => default,
        }
    }
}

pub fn read_f64(args: &[MDataInf], idx: usize, default: f64) -> f64 {
    let Some(a) = slot_from_arg(args, idx) else {
        return default;
    };
    let is_var = (a.dt_data_type & DT_IS_VAR) != 0;
    let base = a.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    unsafe {
        match base {
            SDT_NULL => default,
            SDT_DOUBLE | SDT_DATE_TIME => {
                if is_var && !a.value.p_double.is_null() {
                    *a.value.p_double
                } else {
                    a.value.double_val
                }
            }
            SDT_FLOAT => {
                (if is_var && !a.value.p_float.is_null() {
                    *a.value.p_float
                } else {
                    a.value.float_val
                }) as f64
            }
            SDT_INT => {
                (if is_var && !a.value.p_int.is_null() {
                    *a.value.p_int
                } else {
                    a.value.int_val
                }) as f64
            }
            SDT_INT64 => {
                (if is_var && !a.value.p_int64.is_null() {
                    *a.value.p_int64
                } else {
                    a.value.int64_val
                }) as f64
            }
            _ => default,
        }
    }
}

pub fn read_bool(args: &[MDataInf], idx: usize, default: bool) -> bool {
    let Some(a) = slot_from_arg(args, idx) else {
        return default;
    };
    let base = a.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    if base == SDT_NULL {
        return default;
    }
    read_i32(args, idx, if default { 1 } else { 0 }) != 0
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
pub fn write_f64(ret: *mut MDataInf, v: f64) {
    if ret.is_null() {
        return;
    }
    let mut out = MDataInf::zeroed();
    out.dt_data_type = SDT_DOUBLE;
    out.value.double_val = v;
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
