//! Platform-width pointer handles (`SDT_PTR` / `平台正整数型`, x86=4B / x64=8B).

use std::collections::HashSet;
use std::sync::{Arc, Mutex, OnceLock};

use edk::UIntPtr;

use crate::proto::{MysqlConn, MysqlResult};

struct LiveHandles {
    conns: HashSet<usize>,
    results: HashSet<usize>,
    debug_sqls: Vec<String>,
}

impl LiveHandles {
    fn new() -> Self {
        Self {
            conns: HashSet::new(),
            results: HashSet::new(),
            debug_sqls: Vec::new(),
        }
    }
}

fn live_store() -> &'static Mutex<LiveHandles> {
    static STORE: OnceLock<Mutex<LiveHandles>> = OnceLock::new();
    STORE.get_or_init(|| Mutex::new(LiveHandles::new()))
}

pub(super) fn alloc_conn_ptr(conn: MysqlConn) -> UIntPtr {
    let raw = Arc::into_raw(Arc::new(Mutex::new(conn))) as usize;
    let mut guard = live_store().lock().unwrap_or_else(|e| e.into_inner());
    guard.conns.insert(raw);
    UIntPtr(raw)
}

pub(super) fn get_conn(handle: UIntPtr) -> Option<Arc<Mutex<MysqlConn>>> {
    let addr = handle.0;
    if addr == 0 {
        return None;
    }
    let guard = live_store().lock().unwrap_or_else(|e| e.into_inner());
    if !guard.conns.contains(&addr) {
        return None;
    }
    // SAFETY: `addr` is registered in `live_store().conns` and owned by a live `Arc::into_raw`.
    // Incrementing the strong count while holding `guard` prevents concurrent `close()` from
    // dropping the allocation before our clone is created.
    unsafe {
        let ptr = addr as *const Mutex<MysqlConn>;
        Arc::increment_strong_count(ptr);
        Some(Arc::from_raw(ptr))
    }
}

pub(super) fn free_conn_ptr(handle: UIntPtr) {
    let addr = handle.0;
    if addr == 0 {
        return;
    }
    let removed = {
        let mut guard = live_store().lock().unwrap_or_else(|e| e.into_inner());
        guard.conns.remove(&addr)
    };
    if removed {
        // SAFETY: `addr` was removed from `live_store().conns` exactly once; reclaim the
        // original `Arc::into_raw` ownership.
        unsafe {
            drop(Arc::from_raw(addr as *const Mutex<MysqlConn>));
        }
    }
}

pub(super) fn alloc_result_ptr(rs: MysqlResult) -> UIntPtr {
    let raw = Arc::into_raw(Arc::new(Mutex::new(rs))) as usize;
    let mut guard = live_store().lock().unwrap_or_else(|e| e.into_inner());
    guard.results.insert(raw);
    UIntPtr(raw)
}

pub(super) fn get_result(handle: UIntPtr) -> Option<Arc<Mutex<MysqlResult>>> {
    let addr = handle.0;
    if addr == 0 {
        return None;
    }
    let guard = live_store().lock().unwrap_or_else(|e| e.into_inner());
    if !guard.results.contains(&addr) {
        return None;
    }
    // SAFETY: `addr` is registered in `live_store().results` and owned by a live `Arc::into_raw`.
    unsafe {
        let ptr = addr as *const Mutex<MysqlResult>;
        Arc::increment_strong_count(ptr);
        Some(Arc::from_raw(ptr))
    }
}

pub(super) fn free_result_ptr(handle: UIntPtr) {
    let addr = handle.0;
    if addr == 0 {
        return;
    }
    let removed = {
        let mut guard = live_store().lock().unwrap_or_else(|e| e.into_inner());
        guard.results.remove(&addr)
    };
    if removed {
        // SAFETY: `addr` was removed from `live_store().results` exactly once.
        unsafe {
            drop(Arc::from_raw(addr as *const Mutex<MysqlResult>));
        }
    }
}

pub(super) fn record_debug_sql(sql: &str) {
    let mut guard = live_store().lock().unwrap_or_else(|e| e.into_inner());
    if guard.debug_sqls.len() >= 256 {
        guard.debug_sqls.remove(0);
    }
    guard.debug_sqls.push(sql.to_string());
}

pub fn get_debug_sql(index: i32) -> Option<String> {
    if index < 0 {
        return None;
    }
    let guard = live_store().lock().unwrap_or_else(|e| e.into_inner());
    guard.debug_sqls.get(index as usize).cloned()
}
