//! ERT Named Service Registry (`NotifySys::NAS_REGISTER_SERVICE = 1056`,
//! `NAS_UNREGISTER_SERVICE = 1057`, `NAS_QUERY_SERVICE = 1058`, and C exports
//! `ert_register_service` / `ert_unregister_service` / `ert_query_service`).
//! Features:

use core::ffi::{c_char, c_void, CStr};
use core::mem::size_of;
use core::ptr;
use std::sync::atomic::{AtomicUsize, Ordering};
use std::sync::{Arc, Mutex, OnceLock};
use std::thread::{self, ThreadId};

use edk::abi::{
    PfnServiceShutdown, ServiceDesc, ServiceQuery, ASYNC_ABI_VERSION, JSON_ABI_VERSION,
    SERVICE_FLAG_NONE, SERVICE_FLAG_THREAD_CONFINED, SERVICE_NAME_ASYNC, SERVICE_NAME_JSON,
};

use crate::runtime::{async_rt, json};

const KNOWN_SERVICE_FLAGS: u32 = SERVICE_FLAG_THREAD_CONFINED;

struct ServiceEntry {
    name: String,
    version: u32,
    flags: u32,
    vtable: usize,
    shutdown: Option<PfnServiceShutdown>,
    user_data: usize,
    owner_thread: ThreadId,
    builtin: bool,
    active_calls: Arc<AtomicUsize>,
    #[allow(dead_code)]
    reg_order: u64,
}

#[derive(Default)]
struct RegistryState {
    entries: Vec<ServiceEntry>,
    next_order: u64,
}

fn registry() -> &'static Mutex<RegistryState> {
    static REGISTRY: OnceLock<Mutex<RegistryState>> = OnceLock::new();
    REGISTRY.get_or_init(|| Mutex::new(RegistryState::default()))
}

fn ensure_builtins_locked(state: &mut RegistryState) {
    let owner = thread::current().id();
    let builtins: [(&str, u32, *const c_void); 2] = [
        (
            SERVICE_NAME_JSON,
            JSON_ABI_VERSION,
            (json::vtable() as *const edk::abi::JsonVTable).cast::<c_void>(),
        ),
        (
            SERVICE_NAME_ASYNC,
            ASYNC_ABI_VERSION,
            (async_rt::vtable() as *const edk::abi::AsyncVTable).cast::<c_void>(),
        ),
    ];
    for (name, version, vtable) in builtins {
        if state.entries.iter().any(|e| e.name == name) {
            continue;
        }
        let order = state.next_order;
        state.next_order = state.next_order.wrapping_add(1);
        state.entries.push(ServiceEntry {
            name: name.to_owned(),
            version,
            flags: SERVICE_FLAG_NONE,
            vtable: vtable as usize,
            shutdown: None,
            user_data: 0,
            owner_thread: owner,
            builtin: true,
            active_calls: Arc::new(AtomicUsize::new(0)),
            reg_order: order,
        });
    }
}

/// Ensures built-in ERT services (`"ert.json"`, `"ert.async"`) are present in the registry.
pub fn ensure_builtins() {
    let mut g = registry().lock().unwrap_or_else(|e| e.into_inner());
    ensure_builtins_locked(&mut g);
}

unsafe fn parse_c_name<'a>(ptr: *const c_char) -> Option<&'a str> {
    if ptr.is_null() {
        return None;
    }
    let s = CStr::from_ptr(ptr).to_str().ok()?;
    if s.is_empty() {
        None
    } else {
        Some(s)
    }
}

/// RAII active-call guard returned by [`acquire_service`].
///
/// While at least one guard is alive for a service entry, `unregister_service`
/// and `shutdown_all` refuse to tear down that entry.
pub struct ActiveServiceGuard {
    vtable: usize,
    version: u32,
    flags: u32,
    active_calls: Arc<AtomicUsize>,
}

impl ActiveServiceGuard {
    #[inline]
    pub fn vtable_ptr(&self) -> *const c_void {
        self.vtable as *const c_void
    }

    #[inline]
    pub fn version(&self) -> u32 {
        self.version
    }

    #[inline]
    pub fn flags(&self) -> u32 {
        self.flags
    }
}

impl Drop for ActiveServiceGuard {
    fn drop(&mut self) {
        self.active_calls.fetch_sub(1, Ordering::AcqRel);
    }
}

/// Registers a service from a raw C-ABI [`ServiceDesc`].
///
/// Returns `1` on success, `0` on validation failure or duplicate name.
///
/// # Safety
/// If `desc` is non-null, it must point to a readable `ServiceDesc` header with valid
/// NUL-terminated UTF-8 `name` and stable `vtable` / `shutdown` pointers until teardown.
pub unsafe fn register_service_raw(desc: *const ServiceDesc) -> i32 {
    if desc.is_null() {
        return 0;
    }
    let d = *desc;
    if (d.struct_size as usize) < size_of::<ServiceDesc>()
        || d.version == 0
        || d.reserved != 0
        || (d.flags & !KNOWN_SERVICE_FLAGS) != 0
        || d.vtable.is_null()
    {
        return 0;
    }
    let Some(name) = parse_c_name(d.name) else {
        return 0;
    };

    let mut g = registry().lock().unwrap_or_else(|e| e.into_inner());
    ensure_builtins_locked(&mut g);
    if g.entries.iter().any(|e| e.name == name) {
        return 0;
    }
    let order = g.next_order;
    g.next_order = g.next_order.wrapping_add(1);
    g.entries.push(ServiceEntry {
        name: name.to_owned(),
        version: d.version,
        flags: d.flags,
        vtable: d.vtable as usize,
        shutdown: d.shutdown,
        user_data: d.user_data as usize,
        owner_thread: thread::current().id(),
        builtin: false,
        active_calls: Arc::new(AtomicUsize::new(0)),
        reg_order: order,
    });
    1
}

/// Internal bridge helper used by `window_service` to expose `"ert.window"` in the registry.
#[cfg(feature = "ert")]
pub(crate) fn register_bridge(name: &str, version: u32, flags: u32, vtable: *const c_void) -> bool {
    if name.is_empty() || version == 0 || (flags & !KNOWN_SERVICE_FLAGS) != 0 || vtable.is_null() {
        return false;
    }
    let mut g = registry().lock().unwrap_or_else(|e| e.into_inner());
    ensure_builtins_locked(&mut g);
    if g.entries.iter().any(|e| e.name == name) {
        return false;
    }
    let order = g.next_order;
    g.next_order = g.next_order.wrapping_add(1);
    g.entries.push(ServiceEntry {
        name: name.to_owned(),
        version,
        flags,
        vtable: vtable as usize,
        shutdown: None,
        user_data: 0,
        owner_thread: thread::current().id(),
        builtin: false,
        active_calls: Arc::new(AtomicUsize::new(0)),
        reg_order: order,
    });
    true
}

/// Internal bridge helper used by `window_service` during `ert_unregister_window_service`.
///
/// Returns `true` if the bridged entry was removed or already absent.
/// Returns `false` if the entry is still present and busy (`active_calls > 0`) or owned by another thread.
#[cfg(feature = "ert")]
pub(crate) fn unregister_bridge_if_present(name: &str) -> bool {
    let mut g = registry().lock().unwrap_or_else(|e| e.into_inner());
    let Some(pos) = g.entries.iter().position(|e| e.name == name) else {
        return true;
    };
    let entry = &g.entries[pos];
    if entry.builtin {
        return false;
    }
    if (entry.flags & SERVICE_FLAG_THREAD_CONFINED) != 0
        && entry.owner_thread != thread::current().id()
    {
        return false;
    }
    if entry.active_calls.load(Ordering::Acquire) != 0 {
        return false;
    }
    g.entries.remove(pos);
    true
}

/// Unregisters a named service by Rust string slice.
///
/// Returns `true` if unregistered and torn down; `false` if not found, built-in,
/// owned by a different thread (for thread-confined services), or currently active.
pub fn unregister_service(name: &str) -> bool {
    if name.is_empty() {
        return false;
    }
    let removed = {
        let mut g = registry().lock().unwrap_or_else(|e| e.into_inner());
        ensure_builtins_locked(&mut g);
        let Some(pos) = g.entries.iter().position(|e| e.name == name) else {
            return false;
        };
        let entry = &g.entries[pos];
        if entry.builtin {
            return false;
        }
        if (entry.flags & SERVICE_FLAG_THREAD_CONFINED) != 0
            && entry.owner_thread != thread::current().id()
        {
            return false;
        }
        if entry.active_calls.load(Ordering::Acquire) != 0 {
            return false;
        }
        g.entries.remove(pos)
    };
    if let Some(sd) = removed.shutdown {
        unsafe {
            sd(removed.vtable as *mut c_void, removed.user_data as *mut c_void);
        }
    }
    true
}

/// Unregisters a named service from a raw C string pointer. Returns `1` on success, `0` otherwise.
///
/// # Safety
/// If `name_utf8` is non-null, it must point to a valid NUL-terminated UTF-8 string.
pub unsafe fn unregister_service_raw(name_utf8: *const c_char) -> i32 {
    let Some(name) = parse_c_name(name_utf8) else {
        return 0;
    };
    i32::from(unregister_service(name))
}

/// Queries a registered service via a raw C-ABI [`ServiceQuery`] packet.
///
/// On hit, fills `out_version`, `out_flags`, `out_vtable` and returns `out_vtable`.
/// On miss or version/thread mismatch, clears outputs and returns null.
///
/// # Safety
/// If `query` is non-null, it must point to a writable `ServiceQuery` whose `name`
/// (if non-null) is a valid NUL-terminated UTF-8 string.
pub unsafe fn query_service_raw(query: *mut ServiceQuery) -> *const c_void {
    if query.is_null() {
        return ptr::null();
    }
    if ((*query).struct_size as usize) < size_of::<ServiceQuery>() {
        return ptr::null();
    }
    let q = &mut *query;
    q.out_version = 0;
    q.out_flags = 0;
    q.out_vtable = ptr::null();

    let Some(name) = parse_c_name(q.name) else {
        return ptr::null();
    };
    let current = thread::current().id();
    let mut g = registry().lock().unwrap_or_else(|e| e.into_inner());
    ensure_builtins_locked(&mut g);
    let Some(entry) = g.entries.iter().find(|e| e.name == name) else {
        return ptr::null();
    };
    if entry.version < q.min_version {
        return ptr::null();
    }
    if (entry.flags & SERVICE_FLAG_THREAD_CONFINED) != 0 && entry.owner_thread != current {
        return ptr::null();
    }
    let vt = entry.vtable as *const c_void;
    q.out_version = entry.version;
    q.out_flags = entry.flags;
    q.out_vtable = vt;
    vt
}

/// Acquires a service and holds a per-entry active-call-count guard for its lifetime.
pub fn acquire_service(name: &str, min_version: u32) -> Option<ActiveServiceGuard> {
    if name.is_empty() {
        return None;
    }
    let current = thread::current().id();
    let mut g = registry().lock().unwrap_or_else(|e| e.into_inner());
    ensure_builtins_locked(&mut g);
    let entry = g.entries.iter().find(|e| e.name == name)?;
    if entry.version < min_version {
        return None;
    }
    if (entry.flags & SERVICE_FLAG_THREAD_CONFINED) != 0 && entry.owner_thread != current {
        return None;
    }
    entry.active_calls.fetch_add(1, Ordering::AcqRel);
    Some(ActiveServiceGuard {
        vtable: entry.vtable,
        version: entry.version,
        flags: entry.flags,
        active_calls: Arc::clone(&entry.active_calls),
    })
}

/// Invokes `f(vtable, version)` while holding an [`ActiveServiceGuard`] on `name`.
pub fn with_service<R>(
    name: &str,
    min_version: u32,
    f: impl FnOnce(*const c_void, u32) -> R,
) -> Option<R> {
    let guard = acquire_service(name, min_version)?;
    Some(f(guard.vtable_ptr(), guard.version()))
}

/// Tears down all eligible non-builtin services in reverse registration order.
///
/// Lock is released before invoking each service's `shutdown` callback so callbacks
/// may safely query older services or unregister sibling services without deadlocking.
/// Entries with in-flight active calls or confined to another thread are left untouched.
pub fn shutdown_all() {
    let current = thread::current().id();
    loop {
        let next = {
            let mut g = registry().lock().unwrap_or_else(|e| e.into_inner());
            let pos = g.entries.iter().rposition(|e| {
                !e.builtin
                    && ((e.flags & SERVICE_FLAG_THREAD_CONFINED) == 0 || e.owner_thread == current)
                    && e.active_calls.load(Ordering::Acquire) == 0
            });
            pos.map(|idx| g.entries.remove(idx))
        };
        let Some(entry) = next else {
            break;
        };
        if let Some(sd) = entry.shutdown {
            unsafe {
                sd(entry.vtable as *mut c_void, entry.user_data as *mut c_void);
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[cfg(not(feature = "win32-provider"))]
    use edk::abi::{Lang, LibInfo, LibState, NotifyLib, NotifyParam, NotifyRet};
    use edk::abi::{NotifySys, SERVICE_NAME_ASYNC_CSTR, SERVICE_NAME_JSON_CSTR};
    use std::ffi::CString;

    #[test]
    fn builtins_preregistered_and_protected() {
        let _guard = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());

        // Built-ins are queryable even before explicit init_user_program()
        let mut q_json = ServiceQuery::new(SERVICE_NAME_JSON_CSTR.as_ptr().cast(), 1);
        let p_json = unsafe { query_service_raw(&mut q_json) };
        assert_eq!(p_json, (json::vtable() as *const edk::abi::JsonVTable).cast::<c_void>());
        assert_eq!(q_json.out_vtable, p_json);
        assert_eq!(q_json.out_version, JSON_ABI_VERSION);
        assert_eq!(q_json.out_flags, SERVICE_FLAG_NONE);

        let mut q_async = ServiceQuery::new(SERVICE_NAME_ASYNC_CSTR.as_ptr().cast(), 1);
        let p_async = unsafe {
            crate::runtime::core_app::process_notify_sys(
                NotifySys::NAS_QUERY_SERVICE,
                (&mut q_async as *mut ServiceQuery) as usize,
                0,
            ) as *const c_void
        };
        assert_eq!(
            p_async,
            (async_rt::vtable() as *const edk::abi::AsyncVTable).cast::<c_void>()
        );
        assert_eq!(q_async.out_version, ASYNC_ABI_VERSION);

        // Duplicate registration and unregistering of built-ins are rejected
        let dummy: u32 = 1;
        let dup_json = ServiceDesc::new(
            SERVICE_NAME_JSON_CSTR.as_ptr().cast(),
            1,
            SERVICE_FLAG_NONE,
            (&dummy as *const u32).cast(),
            None,
            ptr::null_mut(),
        );
        assert_eq!(unsafe { register_service_raw(&dup_json) }, 0);
        assert_eq!(
            unsafe { unregister_service_raw(SERVICE_NAME_JSON_CSTR.as_ptr().cast()) },
            0
        );
    }

    #[test]
    fn process_wide_thread_confined_active_guard_and_reverse_shutdown() {
        let _guard = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
        shutdown_all();

        static SHUTDOWN_LOG: OnceLock<Mutex<Vec<u32>>> = OnceLock::new();
        static QUERY_A_DURING_C_OK: AtomicUsize = AtomicUsize::new(0);
        let log = SHUTDOWN_LOG.get_or_init(|| Mutex::new(Vec::new()));
        log.lock().unwrap().clear();
        QUERY_A_DURING_C_OK.store(0, Ordering::SeqCst);

        unsafe extern "C" fn on_shutdown(_vt: *mut c_void, user: *mut c_void) {
            let tag = user as usize as u32;
            if tag == 3 {
                // While C shuts down, A (registered earlier) must still be live & queryable!
                let name_a = CString::new("test.svc.a").unwrap();
                let mut qa = ServiceQuery::new(name_a.as_ptr(), 1);
                if !query_service_raw(&mut qa).is_null() {
                    QUERY_A_DURING_C_OK.store(1, Ordering::SeqCst);
                }
            }
            SHUTDOWN_LOG.get().unwrap().lock().unwrap().push(tag);
        }

        let v_a: u64 = 0xAAA1;
        let v_b: u64 = 0xBBB2;
        let v_c: u64 = 0xCCC3;
        let v_tc: u64 = 0xDDD4;
        let name_a = CString::new("test.svc.a").unwrap();
        let name_b = CString::new("test.svc.b").unwrap();
        let name_c = CString::new("test.svc.c").unwrap();
        let name_tc = CString::new("test.svc.confined").unwrap();

        // Validation rejects malformed descriptors
        let bad_size = ServiceDesc {
            struct_size: 4,
            ..ServiceDesc::new(name_a.as_ptr(), 1, 0, (&v_a as *const u64).cast(), None, ptr::null_mut())
        };
        assert_eq!(unsafe { register_service_raw(&bad_size) }, 0);
        let bad_ver = ServiceDesc::new(name_a.as_ptr(), 0, 0, (&v_a as *const u64).cast(), None, ptr::null_mut());
        assert_eq!(unsafe { register_service_raw(&bad_ver) }, 0);
        let bad_flags = ServiceDesc::new(name_a.as_ptr(), 1, 1 << 7, (&v_a as *const u64).cast(), None, ptr::null_mut());
        assert_eq!(unsafe { register_service_raw(&bad_flags) }, 0);
        let bad_res = ServiceDesc {
            reserved: 1,
            ..ServiceDesc::new(name_a.as_ptr(), 1, 0, (&v_a as *const u64).cast(), None, ptr::null_mut())
        };
        assert_eq!(unsafe { register_service_raw(&bad_res) }, 0);

        // Register A (v2), B (v1), C (v1), and thread-confined D (v1)
        let desc_a = ServiceDesc::new(
            name_a.as_ptr(),
            2,
            SERVICE_FLAG_NONE,
            (&v_a as *const u64).cast(),
            Some(on_shutdown),
            1usize as *mut c_void,
        );
        let desc_b = ServiceDesc::new(
            name_b.as_ptr(),
            1,
            SERVICE_FLAG_NONE,
            (&v_b as *const u64).cast(),
            Some(on_shutdown),
            2usize as *mut c_void,
        );
        let desc_c = ServiceDesc::new(
            name_c.as_ptr(),
            1,
            SERVICE_FLAG_NONE,
            (&v_c as *const u64).cast(),
            Some(on_shutdown),
            3usize as *mut c_void,
        );
        let desc_tc = ServiceDesc::new(
            name_tc.as_ptr(),
            1,
            SERVICE_FLAG_THREAD_CONFINED,
            (&v_tc as *const u64).cast(),
            Some(on_shutdown),
            4usize as *mut c_void,
        );

        assert_eq!(unsafe { register_service_raw(&desc_a) }, 1);
        assert_eq!(unsafe { register_service_raw(&desc_a) }, 0); // duplicate rejected
        assert_eq!(unsafe { register_service_raw(&desc_b) }, 1);
        assert_eq!(unsafe { register_service_raw(&desc_c) }, 1);
        assert_eq!(unsafe { register_service_raw(&desc_tc) }, 1);

        // Version negotiation on A (registered v2)
        let mut q = ServiceQuery::new(name_a.as_ptr(), 3);
        assert!(unsafe { query_service_raw(&mut q) }.is_null());
        q = ServiceQuery::new(name_a.as_ptr(), 2);
        assert_eq!(unsafe { query_service_raw(&mut q) }, (&v_a as *const u64).cast());
        assert_eq!(q.out_version, 2);

        // Thread confinement check from another thread
        let va_addr = (&v_a as *const u64) as usize;
        thread::spawn(move || {
            let na = CString::new("test.svc.a").unwrap();
            let ntc = CString::new("test.svc.confined").unwrap();
            let mut qa = ServiceQuery::new(na.as_ptr(), 1);
            assert_eq!(unsafe { query_service_raw(&mut qa) } as usize, va_addr);
            let mut qtc = ServiceQuery::new(ntc.as_ptr(), 1);
            assert!(unsafe { query_service_raw(&mut qtc) }.is_null());
            assert_eq!(unsafe { unregister_service_raw(ntc.as_ptr()) }, 0);
        })
        .join()
        .unwrap();

        // Owner thread sees confined service & active-call guard blocks unregister
        let active_result = with_service("test.svc.confined", 1, |vt, ver| {
            assert_eq!(vt, (&v_tc as *const u64).cast());
            assert_eq!(ver, 1);
            // Unregister must fail while call is active!
            assert!(!unregister_service("test.svc.confined"));
            77
        });
        assert_eq!(active_result, Some(77));

        // After active guard drops, explicit unregister succeeds and fires shutdown(4)
        assert!(unregister_service("test.svc.confined"));
        assert!(!unregister_service("test.svc.confined"));
        assert_eq!(*log.lock().unwrap(), vec![4]);
        log.lock().unwrap().clear();

        // Hold an active guard on B during shutdown_all: C and A shut down in order [3, 1], B stays alive!
        {
            let _busy_b = acquire_service("test.svc.b", 1).expect("acquire B");
            shutdown_all();
            assert_eq!(*log.lock().unwrap(), vec![3, 1]);
            assert_eq!(QUERY_A_DURING_C_OK.load(Ordering::SeqCst), 1);
            // B is still registered because it was busy
            let mut qb = ServiceQuery::new(name_b.as_ptr(), 1);
            assert_eq!(unsafe { query_service_raw(&mut qb) }, (&v_b as *const u64).cast());
        }
        // Now B's guard dropped -> shutdown_all tears down B cleanly
        shutdown_all();
        assert_eq!(*log.lock().unwrap(), vec![3, 1, 2]);
        let mut qb = ServiceQuery::new(name_b.as_ptr(), 1);
        assert!(unsafe { query_service_raw(&mut qb) }.is_null());
    }

    #[cfg(feature = "ert")]
    #[test]
    fn window_service_bridges_into_ert_window_service() {
        use crate::runtime::core_app::window_service::{
            ert_register_window_service, ert_unregister_window_service,
        };
        use crate::window_service_abi::{WindowService, VERSION};
        use edk::abi::SERVICE_NAME_WINDOW_CSTR;

        let _guard = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
        unsafe extern "C" fn dummy_notify(_: i32, _: usize, _: usize) -> usize {
            123
        }

        let mut ws = WindowService {
            size: size_of::<WindowService>() as u32,
            version: VERSION,
            notify: Some(dummy_notify),
            load_archive: None,
            load_begin_win: None,
            message_loop: None,
            read_property: None,
            write_property: None,
            shutdown: None,
        };
        assert_eq!(unsafe { ert_register_window_service(&ws) }, 1);
        // Mutating caller's stack copy must not corrupt the bridged stable table
        ws.notify = None;
        assert!(ws.notify.is_none());

        let mut q = ServiceQuery::new(SERVICE_NAME_WINDOW_CSTR.as_ptr().cast(), 1);
        let ptr = unsafe { query_service_raw(&mut q) };
        assert!(!ptr.is_null());
        assert_eq!(q.out_version, VERSION);
        assert_eq!(q.out_flags, SERVICE_FLAG_THREAD_CONFINED);
        let bridged = unsafe { &*(ptr as *const WindowService) };
        assert!(bridged.notify.is_some());

        // Not visible on another thread (thread-confined)
        thread::spawn(|| {
            let mut q2 = ServiceQuery::new(SERVICE_NAME_WINDOW_CSTR.as_ptr().cast(), 1);
            assert!(unsafe { query_service_raw(&mut q2) }.is_null());
        })
        .join()
        .unwrap();

        // Active guard on ert.window blocks ert_unregister_window_service
        {
            let _active = acquire_service(edk::abi::SERVICE_NAME_WINDOW, 1).expect("ert.window");
            assert_eq!(ert_unregister_window_service(), 0);
        }
        assert_eq!(ert_unregister_window_service(), 1);
        let mut q_after = ServiceQuery::new(SERVICE_NAME_WINDOW_CSTR.as_ptr().cast(), 1);
        assert!(unsafe { query_service_raw(&mut q_after) }.is_null());
    }

    #[cfg(not(feature = "win32-provider"))]
    #[test]
    fn lifecycle_broadcasts_register_services_after_sys_notify_and_tears_down() {
        let _guard = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
        crate::runtime::core_app::shutdown_user_program();
        shutdown_all();

        static CALL_ORDER: OnceLock<Mutex<Vec<i32>>> = OnceLock::new();
        static PROVIDER_NOTIFY_SYS: OnceLock<Mutex<Option<edk::abi::PfnNotifySys>>> = OnceLock::new();
        static PROVIDER_SHUTDOWN_COUNT: AtomicUsize = AtomicUsize::new(0);
        static PROVIDER_VT: u64 = 0x5052_4F56_0001;

        CALL_ORDER.get_or_init(|| Mutex::new(Vec::new())).lock().unwrap().clear();
        *PROVIDER_NOTIFY_SYS.get_or_init(|| Mutex::new(None)).lock().unwrap() = None;
        PROVIDER_SHUTDOWN_COUNT.store(0, Ordering::SeqCst);

        unsafe extern "C" fn provider_shutdown(_vt: *mut c_void, _ud: *mut c_void) {
            PROVIDER_SHUTDOWN_COUNT.fetch_add(1, Ordering::SeqCst);
        }

        unsafe extern "system" fn mock_lib_notify(
            msg: NotifyLib,
            p1: NotifyParam,
            p2: NotifyParam,
        ) -> NotifyRet {
            CALL_ORDER.get().unwrap().lock().unwrap().push(msg.raw());
            if msg == NotifyLib::SYS_NOTIFY_FUNCTION && p1 != 0 {
                let f: edk::abi::PfnNotifySys = core::mem::transmute(p1);
                *PROVIDER_NOTIFY_SYS.get().unwrap().lock().unwrap() = Some(f);
                return 0;
            }
            if msg == NotifyLib::REGISTER_SERVICES {
                assert!(p1 != 0 && p2 >= 2);
                let notify_sys = PROVIDER_NOTIFY_SYS.get().unwrap().lock().unwrap().unwrap();
                let desc = ServiceDesc::new(
                    b"mock.lifecycle.svc\0".as_ptr().cast(),
                    1,
                    SERVICE_FLAG_NONE,
                    (&PROVIDER_VT as *const u64).cast(),
                    Some(provider_shutdown),
                    ptr::null_mut(),
                );
                let ok = notify_sys(
                    NotifySys::NAS_REGISTER_SERVICE,
                    (&desc as *const ServiceDesc) as usize,
                    0,
                );
                assert_eq!(ok, 1);
                return 1;
            }
            0
        }

        let mock_lib = LibInfo {
            lib_format_ver: edk::abi::LIB_FORMAT_VER,
            guid: b"99999999999999999999999999999999\0".as_ptr().cast(),
            major_version: 1,
            minor_version: 0,
            build_number: 0,
            rq_sys_major_ver: 6,
            rq_sys_minor_ver: 0,
            rq_sys_krnl_lib_major_ver: 1,
            rq_sys_krnl_lib_minor_ver: 0,
            name: b"MockServiceLib\0".as_ptr().cast(),
            language: Lang::UTF8,
            explain: ptr::null(),
            state: LibState::OS_WIN,
            author: ptr::null(),
            zip_code: ptr::null(),
            address: ptr::null(),
            photo: ptr::null(),
            fax: ptr::null(),
            email: ptr::null(),
            home_page: ptr::null(),
            other: ptr::null(),
            data_type_count: 0,
            data_type: ptr::null(),
            category_count: 0,
            category: ptr::null(),
            cmd_count: 0,
            begin_cmd_info: ptr::null(),
            cmds_func: ptr::null(),
            run_addin_fn: None,
            addin_fn_info: ptr::null(),
            notify: Some(mock_lib_notify),
            super_template: None,
            super_template_info: ptr::null(),
            lib_const_count: 0,
            lib_const: ptr::null(),
            depend_files: ptr::null(),
        };

        let lib_ptrs: [*mut c_void; 2] = [
            crate::edk_lib_info() as *mut c_void,
            (&mock_lib as *const LibInfo) as *mut c_void,
        ];
        let cfg = crate::runtime::core_app::EasyDynamicAppConfig {
            struct_size: size_of::<crate::runtime::core_app::EasyDynamicAppConfig>() as u32,
            run_mode: 3,
            is_dll: 1,
            initial_id: 1,
            forms_size: 0,
            library_count: 2,
            dll_command_count: 0,
            flags: crate::runtime::core_app::EASY_DYNAMIC_FLAG_CONSOLE
                | crate::runtime::core_app::EASY_DYNAMIC_FLAG_DLL,
            code_base: ptr::null(),
            forms_data: ptr::null(),
            libraries: lib_ptrs.as_ptr(),
            dll_files: ptr::null(),
            dll_commands: ptr::null(),
            app_dir: ptr::null(),
        };
        assert_eq!(crate::runtime::core_app::configure_dynamic_app(&cfg), 1);
        crate::runtime::core_app::init_user_program();

        // Verify SYS_NOTIFY_FUNCTION (1) preceded REGISTER_SERVICES (1056)
        assert_eq!(
            *CALL_ORDER.get().unwrap().lock().unwrap(),
            vec![NotifyLib::SYS_NOTIFY_FUNCTION.raw(), NotifyLib::REGISTER_SERVICES.raw()]
        );

        // Registered service is queryable via NotifySys::NAS_QUERY_SERVICE (1058)
        let mut q = ServiceQuery::new(b"mock.lifecycle.svc\0".as_ptr().cast(), 1);
        let got = unsafe {
            crate::runtime::core_app::process_notify_sys(
                NotifySys::NAS_QUERY_SERVICE,
                (&mut q as *mut ServiceQuery) as usize,
                0,
            ) as *const c_void
        };
        assert_eq!(got, (&PROVIDER_VT as *const u64).cast());

        // Shutdown tears down the service BEFORE sending FREE_LIB_DATA
        crate::runtime::core_app::shutdown_user_program();
        assert_eq!(PROVIDER_SHUTDOWN_COUNT.load(Ordering::SeqCst), 1);
        let mut q2 = ServiceQuery::new(b"mock.lifecycle.svc\0".as_ptr().cast(), 1);
        assert!(unsafe { query_service_raw(&mut q2) }.is_null());
        assert_eq!(
            *CALL_ORDER.get().unwrap().lock().unwrap(),
            vec![
                NotifyLib::SYS_NOTIFY_FUNCTION.raw(),
                NotifyLib::REGISTER_SERVICES.raw(),
                NotifyLib::FREE_LIB_DATA.raw(),
            ]
        );
    }
}
