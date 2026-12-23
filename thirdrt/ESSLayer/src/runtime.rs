//! 全局 Tokio 异步运行时（Windows IOCP / Linux epoll）、EDK ABI 参数读写助手与回调消息上下文。

use core::cell::RefCell;
use core::ffi::{c_char, c_void, CStr};
use core::ptr;
use core::slice;
use std::collections::HashMap;
use std::sync::{Arc, OnceLock, RwLock};

use edk::abi::*;

// ============================================================================
// 全局懒加载 Tokio 多线程异步运行时
// ============================================================================

static TOKIO_RT: OnceLock<tokio::runtime::Runtime> = OnceLock::new();

pub fn tokio_handle() -> &'static tokio::runtime::Handle {
    TOKIO_RT
        .get_or_init(|| {
            tokio::runtime::Builder::new_multi_thread()
                .enable_all()
                .thread_name("esslayer-tokio")
                .build()
                .expect("failed to initialize ESSLayer tokio runtime")
        })
        .handle()
}

// ============================================================================
// 对象隐藏句柄槽位提取（`SDT_INT` 32 位不透明 ID，Win32 / Win64 / Linux 全平台安全）
// ============================================================================

#[inline]
pub fn copy_slot(arg: &MDataInf) -> MDataInf {
    unsafe { ptr::read_unaligned(arg as *const MDataInf) }
}

/// 从 `args[0]`（对象 `this`）提取隐藏 `SDT_INT` 成员（`S_SOCKET` / `C_SOCKET`）指针。
#[inline]
pub unsafe fn extract_handle_slot(args: &[MDataInf]) -> *mut i32 {
    let Some(arg) = args.first() else {
        return ptr::null_mut();
    };
    let slot = copy_slot(arg);
    let ptr_void = if (slot.dt_data_type & DT_IS_VAR) != 0 && !slot.value.pp_compound_data.is_null()
    {
        *slot.value.pp_compound_data
    } else {
        slot.value.compound_data
    };
    ptr_void as *mut i32
}

// ============================================================================
// 参数读取 & 返回值/参考变量写回助手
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
pub fn write_text(ret: *mut MDataInf, s: &str) {
    if !ret.is_null() {
        let mut out = MDataInf::zeroed();
        out.dt_data_type = SDT_TEXT;
        out.value.text_ptr = if s.is_empty() {
            ptr::null_mut()
        } else {
            clone_raw_text_bytes(s.as_bytes())
        };
        unsafe {
            *ret = out;
        }
    }
}

fn clone_raw_text_bytes(bytes: &[u8]) -> *mut c_char {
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

pub fn arg_i32(args: &[MDataInf], idx: usize, default_val: i32) -> i32 {
    arg_opt_i32(args, idx).unwrap_or(default_val)
}

/// 读取可选整数参数；若参数省略（`DT_EMPTY` 或越界）返回 `None`。
pub fn arg_opt_i32(args: &[MDataInf], idx: usize) -> Option<i32> {
    let a = args.get(idx)?;
    let slot = copy_slot(a);
    if slot.dt_data_type == SDT_NULL {
        return None;
    }
    let is_var = (slot.dt_data_type & DT_IS_VAR) != 0;
    let base = slot.dt_data_type & !DT_IS_VAR;
    unsafe {
        match base {
            SDT_INT | SDT_BOOL => Some(if is_var {
                if slot.value.p_int.is_null() {
                    return None;
                }
                *slot.value.p_int
            } else {
                slot.value.int_val
            }),
            SDT_SHORT => Some(if is_var {
                if slot.value.p_short.is_null() {
                    return None;
                }
                *slot.value.p_short as i32
            } else {
                slot.value.short_val as i32
            }),
            SDT_BYTE => Some(if is_var {
                if slot.value.p_byte.is_null() {
                    return None;
                }
                *slot.value.p_byte as i32
            } else {
                slot.value.byte_val as i32
            }),
            SDT_INT64 => Some(if is_var {
                if slot.value.p_int64.is_null() {
                    return None;
                }
                *slot.value.p_int64 as i32
            } else {
                slot.value.int64_val as i32
            }),
            SDT_INT_PTR => Some(if is_var {
                if slot.value.p_intptr.is_null() {
                    return None;
                }
                *slot.value.p_intptr as i32
            } else {
                slot.value.intptr_val as i32
            }),
            _ => None,
        }
    }
}

/// 读取子程序指针实参（`SDT_SUB_PTR`，兼容 `SDT_INT` / `SDT_INT_PTR` / `SDT_PTR`）。
pub fn arg_sub_ptr(args: &[MDataInf], idx: usize) -> usize {
    let Some(a) = args.get(idx) else {
        return 0;
    };
    let slot = copy_slot(a);
    let is_var = (slot.dt_data_type & DT_IS_VAR) != 0;
    let base = slot.dt_data_type & !DT_IS_VAR;
    unsafe {
        match base {
            SDT_SUB_PTR => {
                if is_var {
                    if slot.value.p_sub_code_adr.is_null() {
                        0
                    } else {
                        *slot.value.p_sub_code_adr
                    }
                } else {
                    slot.value.sub_code_adr
                }
            }
            SDT_INT_PTR => {
                if is_var {
                    if slot.value.p_intptr.is_null() {
                        0
                    } else {
                        *slot.value.p_intptr as usize
                    }
                } else {
                    slot.value.intptr_val as usize
                }
            }
            SDT_PTR => {
                if is_var {
                    if slot.value.p_uintptr.is_null() {
                        0
                    } else {
                        *slot.value.p_uintptr
                    }
                } else {
                    slot.value.uintptr_val
                }
            }
            SDT_INT => {
                if is_var {
                    if slot.value.p_int.is_null() {
                        0
                    } else {
                        *slot.value.p_int as u32 as usize
                    }
                } else {
                    slot.value.int_val as u32 as usize
                }
            }
            _ => 0,
        }
    }
}

/// 读取 `SDT_TEXT` 实参为 UTF-8 字符串（空指针返回空串）。
pub fn arg_text_lossy(args: &[MDataInf], idx: usize) -> String {
    let Some(a) = args.get(idx) else {
        return String::new();
    };
    let slot = copy_slot(a);
    let is_var = (slot.dt_data_type & DT_IS_VAR) != 0;
    let base = slot.dt_data_type & !DT_IS_VAR;
    if base != SDT_TEXT {
        return String::new();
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
            String::new()
        } else {
            String::from_utf8_lossy(CStr::from_ptr(p).to_bytes()).into_owned()
        }
    }
}

/// 将 `SDT_ALL` 实参按原版 `ESSLayer.obj` 规则序列化为原始字节负载。
/// 空文本/空字节集/不支持类型返回 `None`（与原版返回假一致）。
pub fn arg_send_payload(args: &[MDataInf], idx: usize) -> Option<Vec<u8>> {
    let a = args.get(idx)?;
    let slot = copy_slot(a);
    if slot.dt_data_type == SDT_NULL {
        return None;
    }
    let is_var = (slot.dt_data_type & DT_IS_VAR) != 0;
    let base = slot.dt_data_type & !DT_IS_VAR;
    unsafe {
        match base {
            SDT_BIN => {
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
                    return None;
                }
                let len = i32::from_ne_bytes(ptr::read_unaligned(p.add(4) as *const [u8; 4]));
                if len <= 0 {
                    return None;
                }
                Some(slice::from_raw_parts(p.add(8), len as usize).to_vec())
            }
            SDT_TEXT => {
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
                    return None;
                }
                let bytes = CStr::from_ptr(p).to_bytes();
                if bytes.is_empty() {
                    return None;
                }
                Some(bytes.to_vec())
            }
            SDT_BYTE => {
                let v = if is_var {
                    if slot.value.p_byte.is_null() {
                        return None;
                    }
                    *slot.value.p_byte
                } else {
                    slot.value.byte_val
                };
                Some(vec![v])
            }
            SDT_SHORT => {
                let v = if is_var {
                    if slot.value.p_short.is_null() {
                        return None;
                    }
                    *slot.value.p_short
                } else {
                    slot.value.short_val
                };
                Some(v.to_le_bytes().to_vec())
            }
            SDT_INT | SDT_BOOL => {
                let v = if is_var {
                    if slot.value.p_int.is_null() {
                        return None;
                    }
                    *slot.value.p_int
                } else {
                    slot.value.int_val
                };
                Some(v.to_le_bytes().to_vec())
            }
            SDT_FLOAT => {
                let v = if is_var {
                    if slot.value.p_float.is_null() {
                        return None;
                    }
                    *slot.value.p_float
                } else {
                    slot.value.float_val
                };
                Some(v.to_bits().to_le_bytes().to_vec())
            }
            SDT_INT64 => {
                let v = if is_var {
                    if slot.value.p_int64.is_null() {
                        return None;
                    }
                    *slot.value.p_int64
                } else {
                    slot.value.int64_val
                };
                Some(v.to_le_bytes().to_vec())
            }
            SDT_DOUBLE | SDT_DATE_TIME => {
                let v = if is_var {
                    if slot.value.p_double.is_null() {
                        return None;
                    }
                    *slot.value.p_double
                } else {
                    slot.value.double_val
                };
                Some(v.to_bits().to_le_bytes().to_vec())
            }
            _ => None,
        }
    }
}

/// 写回参考传递的 `SDT_BIN` 变量（`AS_RECEIVE_VAR`，兼容含或不含 `DT_IS_VAR` 标志）。
pub fn write_byref_bin(args: &[MDataInf], idx: usize, data: &[u8]) -> bool {
    let Some(a) = args.get(idx) else {
        return false;
    };
    let slot = copy_slot(a);
    let base = slot.dt_data_type & !DT_IS_VAR;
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
        if data.is_empty() {
            *pp = ptr::null_mut();
            true
        } else {
            let new_ptr = edk::host::clone_bin(data);
            *pp = new_ptr;
            !new_ptr.is_null()
        }
    }
}

// ============================================================================
// 回调消息投递上下文（TLS 快路径 + 活跃表，支持无死锁、可重入、跨平台）
// ============================================================================

#[derive(Debug, Clone)]
pub struct ServerEvent {
    pub msg_code: i32, // 1=连接 2=断开 3=数据到达
    pub client_handle: i32,
    pub peer_addr: String,
    pub payload: Vec<u8>,
}

#[derive(Debug, Clone)]
pub struct ClientEvent {
    pub msg_code: i32, // 1=断开 2=数据到达
    pub payload: Vec<u8>,
}

static ACTIVE_SERVER_EVENTS: OnceLock<RwLock<HashMap<i32, Arc<ServerEvent>>>> = OnceLock::new();
static ACTIVE_CLIENT_EVENTS: OnceLock<RwLock<HashMap<i32, Arc<ClientEvent>>>> = OnceLock::new();

fn active_server_events() -> &'static RwLock<HashMap<i32, Arc<ServerEvent>>> {
    ACTIVE_SERVER_EVENTS.get_or_init(|| RwLock::new(HashMap::new()))
}

fn active_client_events() -> &'static RwLock<HashMap<i32, Arc<ClientEvent>>> {
    ACTIVE_CLIENT_EVENTS.get_or_init(|| RwLock::new(HashMap::new()))
}

thread_local! {
    static TLS_SERVER_EVENT: RefCell<Option<(i32, Arc<ServerEvent>)>> = const { RefCell::new(None) };
    static TLS_CLIENT_EVENT: RefCell<Option<(i32, Arc<ClientEvent>)>> = const { RefCell::new(None) };
}

pub fn current_server_event(server_id: i32) -> Option<Arc<ServerEvent>> {
    if let Some(hit) = TLS_SERVER_EVENT.with(|c| {
        let b = c.borrow();
        b.as_ref()
            .and_then(|(id, ev)| if *id == server_id { Some(Arc::clone(ev)) } else { None })
    }) {
        return Some(hit);
    }
    active_server_events()
        .read()
        .ok()
        .and_then(|m| m.get(&server_id).cloned())
}

pub fn current_client_event(client_id: i32) -> Option<Arc<ClientEvent>> {
    if let Some(hit) = TLS_CLIENT_EVENT.with(|c| {
        let b = c.borrow();
        b.as_ref()
            .and_then(|(id, ev)| if *id == client_id { Some(Arc::clone(ev)) } else { None })
    }) {
        return Some(hit);
    }
    active_client_events()
        .read()
        .ok()
        .and_then(|m| m.get(&client_id).cloned())
}

type EasyCallback0 = unsafe extern "system" fn();
type EasyCallback1 = unsafe extern "system" fn(i32);

struct ServerEventGuard {
    server_id: i32,
    prev_tls: Option<(i32, Arc<ServerEvent>)>,
    prev_map: Option<Arc<ServerEvent>>,
}

impl Drop for ServerEventGuard {
    fn drop(&mut self) {
        TLS_SERVER_EVENT.with(|c| {
            *c.borrow_mut() = self.prev_tls.take();
        });
        if let Ok(mut m) = active_server_events().write() {
            if let Some(prev) = self.prev_map.take() {
                m.insert(self.server_id, prev);
            } else {
                m.remove(&self.server_id);
            }
        }
    }
}

struct ClientEventGuard {
    client_id: i32,
    prev_tls: Option<(i32, Arc<ClientEvent>)>,
    prev_map: Option<Arc<ClientEvent>>,
}

impl Drop for ClientEventGuard {
    fn drop(&mut self) {
        TLS_CLIENT_EVENT.with(|c| {
            *c.borrow_mut() = self.prev_tls.take();
        });
        if let Ok(mut m) = active_client_events().write() {
            if let Some(prev) = self.prev_map.take() {
                m.insert(self.client_id, prev);
            } else {
                m.remove(&self.client_id);
            }
        }
    }
}

/// 在设置好当前投递上下文后调用服务端 0 参回调函数（`extern "system" fn()`）。
pub fn invoke_server_callback(server_id: i32, cb_addr: usize, event: ServerEvent) {
    if cb_addr == 0 {
        return;
    }
    let arc = Arc::new(event);
    let prev_map = active_server_events()
        .write()
        .ok()
        .and_then(|mut m| m.insert(server_id, Arc::clone(&arc)));
    let prev_tls = TLS_SERVER_EVENT.with(|c| c.borrow_mut().replace((server_id, arc)));
    let _guard = ServerEventGuard {
        server_id,
        prev_tls,
        prev_map,
    };
    let cb: EasyCallback0 = unsafe { core::mem::transmute(cb_addr) };
    let _ = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| unsafe {
        cb();
    }));
}

/// 在设置好当前投递上下文后调用客户端回调函数（0 参或带 `user_param: i32` 1 参）。
pub fn invoke_client_callback(
    client_id: i32,
    cb_addr: usize,
    user_param: Option<i32>,
    event: ClientEvent,
) {
    if cb_addr == 0 {
        return;
    }
    let arc = Arc::new(event);
    let prev_map = active_client_events()
        .write()
        .ok()
        .and_then(|mut m| m.insert(client_id, Arc::clone(&arc)));
    let prev_tls = TLS_CLIENT_EVENT.with(|c| c.borrow_mut().replace((client_id, arc)));
    let _guard = ClientEventGuard {
        client_id,
        prev_tls,
        prev_map,
    };
    let _ = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| unsafe {
        if let Some(param) = user_param {
            let cb: EasyCallback1 = core::mem::transmute(cb_addr);
            cb(param);
        } else {
            let cb: EasyCallback0 = core::mem::transmute(cb_addr);
            cb();
        }
    }));
}
