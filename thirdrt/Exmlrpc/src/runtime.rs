//! 全局 Tokio 运行时、EDK ABI 参数读写助手与回调消息上下文。

use core::cell::RefCell;
use core::ffi::{c_char, c_void, CStr};
use core::ptr;
use core::slice;
use std::collections::HashMap;
use std::sync::atomic::{AtomicI32, Ordering};
use std::sync::{Arc, OnceLock, RwLock};

use edk::abi::*;

// ============================================================================
// 全局懒加载 Tokio 多线程运行时
// ============================================================================

static TOKIO_RT: OnceLock<tokio::runtime::Runtime> = OnceLock::new();

pub fn tokio_handle() -> &'static tokio::runtime::Handle {
    TOKIO_RT
        .get_or_init(|| {
            tokio::runtime::Builder::new_multi_thread()
                .enable_all()
                .thread_name("exmlrpc-tokio")
                .build()
                .expect("failed to initialize exmlrpc tokio runtime")
        })
        .handle()
}

// ============================================================================
// 对象隐藏字段（SDT_INT_PTR / 平台整数型）槽位提取
// ============================================================================

#[inline]
pub unsafe fn extract_obj_slot(arg: &MDataInf) -> *mut *mut c_void {
    let slot = copy_slot(arg);
    let box_ptr = if (slot.dt_data_type & DT_IS_VAR) != 0 && !slot.value.pp_compound_data.is_null() {
        *slot.value.pp_compound_data
    } else {
        slot.value.compound_data
    };
    box_ptr as *mut *mut c_void
}

#[inline]
pub fn copy_slot(arg: &MDataInf) -> MDataInf {
    unsafe { ptr::read_unaligned(arg as *const MDataInf) }
}

// ============================================================================
// 参数读取 & 返回值/参考变量写回助手（支持 32/64 位与 UTF-8/GBK 字节透传）
// ============================================================================

#[inline]
pub fn write_null(ret: *mut MDataInf) {
    if !ret.is_null() {
        unsafe {
            *ret = MDataInf::zeroed();
        }
    }
}

#[inline]
pub fn write_bool(ret: *mut MDataInf, v: bool) {
    if !ret.is_null() {
        let mut out = MDataInf::zeroed();
        out.dt_data_type = SDT_BOOL;
        out.value.bool_val = if v { 1 } else { 0 };
        unsafe {
            *ret = out;
        }
    }
}

#[inline]
pub fn write_i32(ret: *mut MDataInf, v: i32) {
    if !ret.is_null() {
        let mut out = MDataInf::zeroed();
        out.dt_data_type = SDT_INT;
        out.value.int_val = v;
        unsafe {
            *ret = out;
        }
    }
}

#[inline]
pub fn write_i64(ret: *mut MDataInf, v: i64) {
    if !ret.is_null() {
        let mut out = MDataInf::zeroed();
        out.dt_data_type = SDT_INT64;
        out.value.int64_val = v;
        unsafe {
            *ret = out;
        }
    }
}

#[inline]
pub fn write_intptr(ret: *mut MDataInf, v: isize) {
    if !ret.is_null() {
        let mut out = MDataInf::zeroed();
        out.dt_data_type = SDT_INT_PTR;
        out.value.intptr_val = v;
        unsafe {
            *ret = out;
        }
    }
}

#[inline]
pub fn write_text_str(ret: *mut MDataInf, s: &str) {
    if !ret.is_null() {
        let mut out = MDataInf::zeroed();
        out.dt_data_type = SDT_TEXT;
        out.value.text_ptr = clone_raw_text_bytes(s.as_bytes());
        unsafe {
            *ret = out;
        }
    }
}

#[inline]
pub fn write_bin_bytes(ret: *mut MDataInf, data: &[u8]) {
    if !ret.is_null() {
        let mut out = MDataInf::zeroed();
        out.dt_data_type = SDT_BIN;
        out.value.bin_ptr = edk::host::clone_bin(data);
        unsafe {
            *ret = out;
        }
    }
}

pub fn arg_i64(args: &[MDataInf], idx: usize, default: i64) -> i64 {
    let Some(a) = args.get(idx) else {
        return default;
    };
    let slot = copy_slot(a);
    let is_var = (slot.dt_data_type & DT_IS_VAR) != 0;
    let base = slot.dt_data_type & !DT_IS_VAR;
    if base == SDT_NULL {
        return default;
    }
    unsafe {
        match base {
            SDT_INT64 => {
                if is_var {
                    if slot.value.p_int64.is_null() { default } else { *slot.value.p_int64 }
                } else {
                    slot.value.int64_val
                }
            }
            SDT_UINT64 => {
                if is_var {
                    if slot.value.p_uint64.is_null() { default } else { *slot.value.p_uint64 as i64 }
                } else {
                    slot.value.uint64_val as i64
                }
            }
            _ => arg_i32(args, idx, default as i32) as i64,
        }
    }
}

pub fn arg_ptr_usize(args: &[MDataInf], idx: usize) -> usize {
    let Some(a) = args.get(idx) else {
        return 0;
    };
    let slot = copy_slot(a);
    let is_var = (slot.dt_data_type & DT_IS_VAR) != 0;
    let base = slot.dt_data_type & !DT_IS_VAR;
    unsafe {
        match base {
            SDT_UINT64 | SDT_INT64 => {
                if is_var {
                    if slot.value.p_uint64.is_null() { 0 } else { *slot.value.p_uint64 as usize }
                } else {
                    slot.value.uint64_val as usize
                }
            }
            SDT_UINT32 | SDT_INT => {
                if is_var {
                    if slot.value.p_uint.is_null() { 0 } else { *slot.value.p_uint as usize }
                } else {
                    slot.value.uint_val as usize
                }
            }
            _ => arg_sub_ptr(args, idx),
        }
    }
}

/// 读取 `JSON` / `SDT_TEXT` / 空参 为 `serde_json::Value`（用于 `请求客户端.调用` 参数）。
pub fn arg_json_value(args: &[MDataInf], idx: usize) -> serde_json::Value {
    let Some(a) = args.get(idx) else {
        return serde_json::Value::Object(Default::default());
    };
    let slot = copy_slot(a);
    let base = slot.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    match base {
        SDT_NULL => serde_json::Value::Object(Default::default()),
        JSON_DATA_TYPE => crate::rpc_dispatch::mdata_to_json_value(a as *const MDataInf),
        SDT_TEXT => {
            let s = arg_text_lossy(args, idx);
            let t = s.trim();
            if t.is_empty() {
                serde_json::Value::Object(Default::default())
            } else {
                serde_json::from_str::<serde_json::Value>(t)
                    .unwrap_or_else(|_| serde_json::Value::String(s))
            }
        }
        _ => crate::rpc_dispatch::mdata_to_json_value(a as *const MDataInf),
    }
}

/// 使用 krnln `JsonVTable` 解析 JSON 文本并经 `AsyncVTable::complete_mdata` 完成异步任务（零泄漏）。
pub unsafe fn complete_task_json_value(avt: &AsyncVTable, tid: i64, val: &serde_json::Value) {
    let json_text = serde_json::to_string(val).unwrap_or_else(|_| "null".to_string());
    if let Some(jvt) = edk::host::json_vtable().as_ref() {
        let mut h: *mut JsonHandle = ptr::null_mut();
        let bytes = json_text.as_bytes();
        let _ = (jvt.parse)(
            &mut h as *mut *mut JsonHandle,
            bytes.as_ptr() as *const c_char,
            bytes.len(),
            None,
            ptr::null_mut(),
        );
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

pub fn arg_i32(args: &[MDataInf], idx: usize, default: i32) -> i32 {
    let Some(a) = args.get(idx) else {
        return default;
    };
    let slot = copy_slot(a);
    let is_var = (slot.dt_data_type & DT_IS_VAR) != 0;
    let base = slot.dt_data_type & !DT_IS_VAR;
    if base == SDT_NULL {
        return default;
    }
    unsafe {
        match base {
            SDT_INT => {
                if is_var {
                    if slot.value.p_int.is_null() { default } else { *slot.value.p_int }
                } else {
                    slot.value.int_val
                }
            }
            SDT_INT_PTR => {
                if is_var {
                    if slot.value.p_intptr.is_null() { default } else { *slot.value.p_intptr as i32 }
                } else {
                    slot.value.intptr_val as i32
                }
            }
            SDT_INT64 => {
                if is_var {
                    if slot.value.p_int64.is_null() { default } else { *slot.value.p_int64 as i32 }
                } else {
                    slot.value.int64_val as i32
                }
            }
            SDT_SHORT => {
                if is_var {
                    if slot.value.p_short.is_null() { default } else { *slot.value.p_short as i32 }
                } else {
                    slot.value.short_val as i32
                }
            }
            SDT_BYTE => {
                if is_var {
                    if slot.value.p_byte.is_null() { default } else { *slot.value.p_byte as i32 }
                } else {
                    slot.value.byte_val as i32
                }
            }
            SDT_UINT32 => {
                if is_var {
                    if slot.value.p_uint.is_null() { default } else { *slot.value.p_uint as i32 }
                } else {
                    slot.value.uint_val as i32
                }
            }
            SDT_PTR => {
                if is_var {
                    if slot.value.p_uintptr.is_null() { default } else { *slot.value.p_uintptr as i32 }
                } else {
                    slot.value.uintptr_val as i32
                }
            }
            SDT_BOOL => {
                if is_var {
                    if slot.value.p_bool.is_null() { default } else { *slot.value.p_bool }
                } else {
                    slot.value.bool_val
                }
            }
            _ => default,
        }
    }
}

pub fn arg_bool(args: &[MDataInf], idx: usize, default: bool) -> bool {
    let Some(a) = args.get(idx) else {
        return default;
    };
    let slot = copy_slot(a);
    let is_var = (slot.dt_data_type & DT_IS_VAR) != 0;
    let base = slot.dt_data_type & !DT_IS_VAR;
    if base == SDT_NULL {
        return default;
    }
    unsafe {
        match base {
            SDT_BOOL => {
                if is_var {
                    !slot.value.p_bool.is_null() && *slot.value.p_bool != 0
                } else {
                    slot.value.bool_val != 0
                }
            }
            SDT_INT => {
                if is_var {
                    !slot.value.p_int.is_null() && *slot.value.p_int != 0
                } else {
                    slot.value.int_val != 0
                }
            }
            _ => default,
        }
    }
}

pub fn arg_sub_ptr(args: &[MDataInf], idx: usize) -> usize {
    let Some(a) = args.get(idx) else {
        return 0;
    };
    let slot = copy_slot(a);
    let is_var = (slot.dt_data_type & DT_IS_VAR) != 0;
    let base = slot.dt_data_type & !DT_IS_VAR;
    if base == SDT_NULL {
        return 0;
    }
    unsafe {
        match base {
            SDT_SUB_PTR => {
                if is_var {
                    if slot.value.p_sub_code_adr.is_null() {
                        0
                    } else {
                        *slot.value.p_sub_code_adr as usize
                    }
                } else {
                    slot.value.sub_code_adr as usize
                }
            }
            SDT_INT_PTR => {
                if is_var {
                    if slot.value.p_intptr.is_null() { 0 } else { *slot.value.p_intptr as usize }
                } else {
                    slot.value.intptr_val as usize
                }
            }
            SDT_PTR => {
                if is_var {
                    if slot.value.p_uintptr.is_null() { 0 } else { *slot.value.p_uintptr }
                } else {
                    slot.value.uintptr_val
                }
            }
            SDT_INT => {
                if is_var {
                    if slot.value.p_int.is_null() { 0 } else { *slot.value.p_int as u32 as usize }
                } else {
                    slot.value.int_val as u32 as usize
                }
            }
            _ => 0,
        }
    }
}

/// 读取 `SDT_TEXT` 实参的原始 C 字符串字节（透传 UTF-8 / GBK，不含末尾 NUL）。
pub fn arg_text_bytes(args: &[MDataInf], idx: usize) -> Vec<u8> {
    let Some(a) = args.get(idx) else {
        return Vec::new();
    };
    let slot = copy_slot(a);
    let is_var = (slot.dt_data_type & DT_IS_VAR) != 0;
    let base = slot.dt_data_type & !DT_IS_VAR;
    if base != SDT_TEXT {
        return Vec::new();
    }
    unsafe {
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
            Vec::new()
        } else {
            CStr::from_ptr(p).to_bytes().to_vec()
        }
    }
}

pub fn arg_text_lossy(args: &[MDataInf], idx: usize) -> String {
    String::from_utf8_lossy(&arg_text_bytes(args, idx)).into_owned()
}

/// 读取 `SDT_BIN` 实参的原始字节负载（跳过 `[dims:i32, len:i32]` 8 字节头）。
pub fn arg_bin_bytes(args: &[MDataInf], idx: usize) -> Vec<u8> {
    let Some(a) = args.get(idx) else {
        return Vec::new();
    };
    let slot = copy_slot(a);
    let is_var = (slot.dt_data_type & DT_IS_VAR) != 0;
    let base = slot.dt_data_type & !DT_IS_VAR;
    if base != SDT_BIN {
        return Vec::new();
    }
    unsafe {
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
            return Vec::new();
        }
        let len = i32::from_ne_bytes(ptr::read_unaligned(p.add(4) as *const [u8; 4]));
        if len <= 0 {
            return Vec::new();
        }
        slice::from_raw_parts(p.add(8), len as usize).to_vec()
    }
}

/// 判断 `SDT_ALL` 目的端参数是文本型（请求代码）还是整数型（客户句柄）。
pub enum SendTarget {
    RequestCode(String),
    ClientHandle(i32),
}

pub fn arg_send_target(args: &[MDataInf], idx: usize) -> Option<SendTarget> {
    let a = args.get(idx)?;
    let slot = copy_slot(a);
    let base = slot.dt_data_type & !DT_IS_VAR;
    match base {
        SDT_TEXT => {
            let code = arg_text_lossy(args, idx);
            if code.is_empty() {
                None
            } else {
                Some(SendTarget::RequestCode(code))
            }
        }
        SDT_INT | SDT_INT_PTR | SDT_INT64 | SDT_UINT32 | SDT_PTR | SDT_SHORT | SDT_BYTE => {
            let h = arg_i32(args, idx, 0);
            if h > 0 {
                Some(SendTarget::ClientHandle(h))
            } else {
                None
            }
        }
        _ => None,
    }
}

fn clone_raw_text_bytes(bytes: &[u8]) -> *mut c_char {
    // 截断或清洗内嵌 NUL 确保 C 字符串合法；直接复用 host allocator
    let clean_len = bytes.iter().position(|&b| b == 0).unwrap_or(bytes.len());
    let p = edk::host::alloc(clean_len + 1) as *mut u8;
    if p.is_null() {
        return ptr::null_mut();
    }
    unsafe {
        if clean_len > 0 {
            ptr::copy_nonoverlapping(bytes.as_ptr(), p, clean_len);
        }
        *p.add(clean_len) = 0;
    }
    p as *mut c_char
}

pub fn write_byref_text_bytes(args: &[MDataInf], idx: usize, bytes: &[u8]) -> bool {
    let Some(a) = args.get(idx) else {
        return false;
    };
    let slot = copy_slot(a);
    // 易语言 / easycl 对声明为 AS_RECEIVE_VAR 的定型参数，slot.value 直接传变量地址 (pp_text)，
    // dt_data_type 可能是 SDT_TEXT（无 DT_IS_VAR 位）或 DT_IS_VAR | SDT_TEXT，两者均须兼容。
    let base = slot.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    if base != SDT_TEXT {
        return false;
    }
    unsafe {
        let pp = slot.value.pp_text;
        if pp.is_null() {
            return false;
        }
        let old = *pp;
        if !old.is_null() {
            edk::host::free(old as *mut c_void);
        }
        *pp = clone_raw_text_bytes(bytes);
        true
    }
}

pub fn write_byref_text_str(args: &[MDataInf], idx: usize, s: &str) -> bool {
    write_byref_text_bytes(args, idx, s.as_bytes())
}

pub fn write_byref_bin(args: &[MDataInf], idx: usize, data: &[u8]) -> bool {
    let Some(a) = args.get(idx) else {
        return false;
    };
    let slot = copy_slot(a);
    let base = slot.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    if base != SDT_BIN {
        return false;
    }
    unsafe {
        let pp = slot.value.pp_bin;
        if pp.is_null() {
            return false;
        }
        let old = *pp;
        if !old.is_null() {
            edk::host::free(old as *mut c_void);
        }
        *pp = edk::host::clone_bin(data);
        true
    }
}

pub fn write_byref_i32(args: &[MDataInf], idx: usize, val: i32) -> bool {
    let Some(a) = args.get(idx) else {
        return false;
    };
    let slot = copy_slot(a);
    let base = slot.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    unsafe {
        match base {
            SDT_INT => {
                if slot.value.p_int.is_null() {
                    return false;
                }
                *slot.value.p_int = val;
                true
            }
            SDT_INT_PTR => {
                if slot.value.p_intptr.is_null() {
                    return false;
                }
                *slot.value.p_intptr = val as isize;
                true
            }
            SDT_INT64 => {
                if slot.value.p_int64.is_null() {
                    return false;
                }
                *slot.value.p_int64 = val as i64;
                true
            }
            _ => false,
        }
    }
}

pub fn write_byref_i32_array(args: &[MDataInf], idx: usize, items: &[i32]) -> bool {
    let Some(a) = args.get(idx) else {
        return false;
    };
    let slot = copy_slot(a);
    let base = slot.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    if base != SDT_INT {
        return false;
    }
    unsafe {
        let pp = slot.value.pp_ary_data;
        if pp.is_null() {
            return false;
        }
        let old = *pp;
        if !old.is_null() {
            edk::host::free(old);
        }
        *pp = edk::host::clone_array(items);
        !(*pp).is_null()
    }
}

// ============================================================================
// 回调消息投递令牌（线程局部快路径 + 并发安全活跃表，32/64 位零截断零 UAF）
// ============================================================================

#[derive(Debug, Clone)]
pub struct ServerDelivery {
    pub msg_kind: i32,      // 0=连接 1=断开 2=数据到达
    pub client_handle: i32,
    pub req_code: String,   // "<client_handle>:<msg_id>"
    pub payload: Vec<u8>,
}

#[derive(Debug, Clone)]
pub struct ClientDelivery {
    pub msg_kind: i32,      // 0=断开 1=收到数据
    pub payload: Vec<u8>,
}

static NEXT_DELIVERY_TOKEN: AtomicI32 = AtomicI32::new(1);

fn alloc_delivery_token() -> i32 {
    loop {
        let cur = NEXT_DELIVERY_TOKEN.fetch_add(1, Ordering::Relaxed);
        if cur > 0 {
            return cur;
        }
        let _ = NEXT_DELIVERY_TOKEN.compare_exchange(
            cur.wrapping_add(1),
            1,
            Ordering::Relaxed,
            Ordering::Relaxed,
        );
    }
}

static ACTIVE_SERVER_DELIVERIES: OnceLock<RwLock<HashMap<i32, Arc<ServerDelivery>>>> = OnceLock::new();
static ACTIVE_CLIENT_DELIVERIES: OnceLock<RwLock<HashMap<i32, Arc<ClientDelivery>>>> = OnceLock::new();

fn server_delivery_map() -> &'static RwLock<HashMap<i32, Arc<ServerDelivery>>> {
    ACTIVE_SERVER_DELIVERIES.get_or_init(|| RwLock::new(HashMap::new()))
}

fn client_delivery_map() -> &'static RwLock<HashMap<i32, Arc<ClientDelivery>>> {
    ACTIVE_CLIENT_DELIVERIES.get_or_init(|| RwLock::new(HashMap::new()))
}

thread_local! {
    static TLS_SERVER_DELIVERY: RefCell<Option<(i32, Arc<ServerDelivery>)>> = const { RefCell::new(None) };
    static TLS_CLIENT_DELIVERY: RefCell<Option<(i32, Arc<ClientDelivery>)>> = const { RefCell::new(None) };
}

pub fn lookup_server_delivery(token: i32) -> Option<Arc<ServerDelivery>> {
    if token <= 0 {
        return None;
    }
    if let Some(hit) = TLS_SERVER_DELIVERY.with(|c| {
        let b = c.borrow();
        b.as_ref().and_then(|(t, d)| if *t == token { Some(Arc::clone(d)) } else { None })
    }) {
        return Some(hit);
    }
    server_delivery_map()
        .read()
        .ok()
        .and_then(|m| m.get(&token).cloned())
}

pub fn lookup_client_delivery(token: i32) -> Option<Arc<ClientDelivery>> {
    if token <= 0 {
        return None;
    }
    if let Some(hit) = TLS_CLIENT_DELIVERY.with(|c| {
        let b = c.borrow();
        b.as_ref().and_then(|(t, d)| if *t == token { Some(Arc::clone(d)) } else { None })
    }) {
        return Some(hit);
    }
    client_delivery_map()
        .read()
        .ok()
        .and_then(|m| m.get(&token).cloned())
}

type EasyRpcCallback = unsafe extern "system" fn(isize);

struct ServerDeliveryGuard {
    token: i32,
    prev: Option<(i32, Arc<ServerDelivery>)>,
}

impl Drop for ServerDeliveryGuard {
    fn drop(&mut self) {
        TLS_SERVER_DELIVERY.with(|c| {
            *c.borrow_mut() = self.prev.take();
        });
        if let Ok(mut m) = server_delivery_map().write() {
            m.remove(&self.token);
        }
    }
}

struct ClientDeliveryGuard {
    token: i32,
    prev: Option<(i32, Arc<ClientDelivery>)>,
}

impl Drop for ClientDeliveryGuard {
    fn drop(&mut self) {
        TLS_CLIENT_DELIVERY.with(|c| {
            *c.borrow_mut() = self.prev.take();
        });
        if let Ok(mut m) = client_delivery_map().write() {
            m.remove(&self.token);
        }
    }
}

pub fn invoke_server_callback(cb_addr: usize, delivery: ServerDelivery) {
    if cb_addr == 0 {
        return;
    }
    let token = alloc_delivery_token();
    let arc = Arc::new(delivery);
    if let Ok(mut m) = server_delivery_map().write() {
        m.insert(token, Arc::clone(&arc));
    }
    let prev = TLS_SERVER_DELIVERY.with(|c| c.borrow_mut().replace((token, arc)));
    let _guard = ServerDeliveryGuard { token, prev };
    let cb: EasyRpcCallback = unsafe { core::mem::transmute(cb_addr) };
    let _ = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| unsafe {
        cb(token as isize);
    }));
}

pub fn invoke_client_callback(cb_addr: usize, delivery: ClientDelivery) {
    if cb_addr == 0 {
        return;
    }
    let token = alloc_delivery_token();
    let arc = Arc::new(delivery);
    if let Ok(mut m) = client_delivery_map().write() {
        m.insert(token, Arc::clone(&arc));
    }
    let prev = TLS_CLIENT_DELIVERY.with(|c| c.borrow_mut().replace((token, arc)));
    let _guard = ClientDeliveryGuard { token, prev };
    let cb: EasyRpcCallback = unsafe { core::mem::transmute(cb_addr) };
    let _ = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| unsafe {
        cb(token as isize);
    }));
}
