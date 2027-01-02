//! Optional window provider. Neither a toolkit nor a platform handle enters this ABI.
//! Registration, callbacks, and teardown all run on the registering thread.
//! The provider owns its code until unregister returns success.

use super::{report_error, report_warning, CStr, LibInfo};
use crate::runtime::ffi_guard::guard_or;
use edk::abi::{notify_result, NotifyLib, NotifyParam, NotifyRet, NotifySys};
use std::sync::atomic::{AtomicBool, AtomicU32, Ordering};
use std::sync::{Mutex, OnceLock, RwLock};
use std::thread::{self, ThreadId};

use crate::window_service_abi::*;

const QUERY_PRINTER_SERVICE: i32 = 0x4552_5402;

#[derive(Copy, Clone)]
struct WindowServiceSlot {
    table: WindowService,
    boxed: usize,
    bridged: bool,
    owner: ThreadId,
}

static SERVICE: RwLock<Option<WindowServiceSlot>> = RwLock::new(None);
static ACTIVE: AtomicU32 = AtomicU32::new(0);
static REGISTERED: AtomicBool = AtomicBool::new(false);
static WARNED_NOTIFIES: OnceLock<Mutex<Vec<i32>>> = OnceLock::new();

struct ActiveCallGuard;
impl Drop for ActiveCallGuard {
    fn drop(&mut self) {
        ACTIVE.fetch_sub(1, Ordering::AcqRel);
    }
}

/// # Safety
/// The pointer must refer to a readable service header and a v1 table when size
/// and version match. All non-null callbacks must remain valid until teardown.
#[no_mangle]
pub unsafe extern "C" fn ert_register_window_service(table: *const WindowService) -> i32 {
    guard_or(0, || {
        if table.is_null() || (*table).size < core::mem::size_of::<WindowService>() as u32
            || (*table).version != VERSION || (*table).notify.is_none()
            || REGISTERED.compare_exchange(false, true, Ordering::AcqRel, Ordering::Acquire).is_err()
        {
            return 0;
        }
        struct RegRollback(bool);
        impl Drop for RegRollback {
            fn drop(&mut self) {
                if self.0 {
                    REGISTERED.store(false, Ordering::Release);
                }
            }
        }
        let mut rollback = RegRollback(true);
        let copy = *table;
        let boxed = Box::into_raw(Box::new(copy));
        let bridged = super::service_registry::register_bridge(
            edk::abi::SERVICE_NAME_WINDOW,
            copy.version,
            edk::abi::SERVICE_FLAG_THREAD_CONFINED,
            boxed.cast(),
        );
        let mut guard = SERVICE.write().unwrap_or_else(|e| e.into_inner());
        *guard = Some(WindowServiceSlot {
            table: copy,
            boxed: boxed as usize,
            bridged,
            owner: thread::current().id(),
        });
        rollback.0 = false;
        1
    })
}

#[no_mangle]
pub extern "C" fn ert_unregister_window_service() -> i32 {
    guard_or(0, || {
        let mut guard = SERVICE.write().unwrap_or_else(|e| e.into_inner());
        let Some(slot) = *guard else { return 0 };
        if slot.owner != thread::current().id() {
            return 0;
        }
        if ACTIVE.load(Ordering::Acquire) != 0 {
            return 0;
        }
        if slot.bridged
            && !super::service_registry::unregister_bridge_if_present(edk::abi::SERVICE_NAME_WINDOW)
        {
            return 0;
        }
        *guard = None;
        drop(guard);
        struct ReleaseFlag;
        impl Drop for ReleaseFlag {
            fn drop(&mut self) {
                REGISTERED.store(false, Ordering::Release);
            }
        }
        let _release = ReleaseFlag;
        if let Some(shutdown) = slot.table.shutdown {
            shutdown();
        }
        if slot.boxed != 0 {
            unsafe {
                drop(Box::from_raw(slot.boxed as *mut WindowService));
            }
        }
        1
    })
}

pub(crate) fn attach(libraries: &[usize]) -> bool {
    let mut provider = None;
    for &address in libraries {
        let Some(lib) = (unsafe { (address as *const LibInfo).as_ref() }) else { continue };
        if lib.guid.is_null() || !unsafe { CStr::from_ptr(lib.guid) }.to_bytes().eq_ignore_ascii_case(WIN32_GUID) {
            continue;
        }
        let Some(notify) = lib.notify else { return false };
        if provider.replace(notify).is_some() {
            return false;
        }
    }
    let Some(notify) = provider else { return true };
    if REGISTERED.load(Ordering::Acquire) {
        return false;
    }
    unsafe {
        let address = notify(NotifyLib(QUERY_WINDOW_SERVICE), libraries.as_ptr() as usize, libraries.len());
        if address == 0 || address == notify_result::ERR {
            return false;
        }
        let table = address as *const WindowService;
        if ert_register_window_service(table) != 0 {
            return true;
        }
        if (*table).size >= core::mem::size_of::<WindowService>() as u32 && (*table).version == VERSION {
            if let Some(shutdown) = (*table).shutdown {
                shutdown();
            }
        }
        false
    }
}

pub(crate) fn stop() {
    ert_unregister_window_service();
}

fn with_service<T>(call: impl FnOnce(WindowService) -> Option<T>) -> Option<T> {
    let table = {
        let guard = SERVICE.read().unwrap_or_else(|e| e.into_inner());
        let slot = (*guard)?;
        ACTIVE.fetch_add(1, Ordering::AcqRel);
        slot.table
    };
    let _active = ActiveCallGuard;
    call(table)
}

fn unavailable(op: &str) {
    report_error(
        &format!("当前线程未加载所需的窗口服务，无法执行窗口操作（{op}）"),
        0,
        0,
        0,
    );
}

#[derive(Copy, Clone, Debug, Eq, PartialEq)]
enum MissingPolicy {
    /// Safe capability probes, idle pumps, and teardown cleanups that should return 0 silently.
    SilentZero,
    /// Unimplemented window/image/menu/edit-time/unknown notifications: warn once per code and return 0.
    WarnOnce,
    /// Mandatory window notifications that cannot proceed without a window service.
    Fatal,
}

fn known_window_notify_name(msg: NotifySys) -> Option<&'static str> {
    Some(match msg {
        NotifySys::NAS_GET_APP_ICON => "NAS_GET_APP_ICON",
        NotifySys::NAS_GET_FORM_OBJECT_MAP => "NAS_GET_FORM_OBJECT_MAP",
        NotifySys::NAS_GET_HBITMAP => "NAS_GET_HBITMAP",
        NotifySys::NAS_CREATE_CWND_OBJECT_FROM_HWND => "NAS_CREATE_CWND_OBJECT_FROM_HWND",
        NotifySys::NAS_DELETE_CWND_OBJECT => "NAS_DELETE_CWND_OBJECT",
        NotifySys::NAS_DETACH_CWND_OBJECT => "NAS_DETACH_CWND_OBJECT",
        NotifySys::NAS_GET_HWND_OF_CWND_OBJECT => "NAS_GET_HWND_OF_CWND_OBJECT",
        NotifySys::NAS_ATTACH_CWND_OBJECT => "NAS_ATTACH_CWND_OBJECT",
        NotifySys::NAS_REGISTER_IDLE_CALLBACK => "NAS_REGISTER_IDLE_CALLBACK",
        NotifySys::NAS_UNREGISTER_IDLE_CALLBACK => "NAS_UNREGISTER_IDLE_CALLBACK",
        NotifySys::NAS_IS_EWIN => "NAS_IS_EWIN",
        NotifySys::NAS_GET_PIC_DATA_TYPE => "NAS_GET_PIC_DATA_TYPE",
        NotifySys::NAS_DECODE_IMAGE_RGBA => "NAS_DECODE_IMAGE_RGBA",
        NotifySys::NAS_FREE_DECODED_IMAGE => "NAS_FREE_DECODED_IMAGE",
        NotifySys::NAS_GET_GUI_VTABLE => "NAS_GET_GUI_VTABLE",
        NotifySys::NRS_UNIT_DESTROIED => "NRS_UNIT_DESTROIED",
        NotifySys::NRS_LOAD_WINFORM => "NRS_LOAD_WINFORM",
        NotifySys::NRS_GET_UNIT_PTR => "NRS_GET_UNIT_PTR",
        NotifySys::NRS_GET_AND_CHECK_UNIT_PTR => "NRS_GET_AND_CHECK_UNIT_PTR",
        NotifySys::NRS_EVENT_NOTIFY => "NRS_EVENT_NOTIFY",
        NotifySys::NRS_DO_EVENTS_DISABLE_EVENT => "NRS_DO_EVENTS_DISABLE_EVENT",
        NotifySys::NRS_DO_EVENTS_ENABLE_EVENT => "NRS_DO_EVENTS_ENABLE_EVENT",
        NotifySys::NRS_GET_EVENT_SOURCE_ID => "NRS_GET_EVENT_SOURCE_ID",
        NotifySys::NRS_DO_EVENTS => "NRS_DO_EVENTS",
        NotifySys::NRS_REGISTER_BACKPIC_CACHE => "NRS_REGISTER_BACKPIC_CACHE",
        NotifySys::NRS_FREE_BACKPIC_CACHE => "NRS_FREE_BACKPIC_CACHE",
        NotifySys::NRS_IS_BACKPIC_CACHE => "NRS_IS_BACKPIC_CACHE",
        NotifySys::NRS_GET_UNIT_DATA_TYPE => "NRS_GET_UNIT_DATA_TYPE",
        NotifySys::NRS_EVENT_NOTIFY2 => "NRS_EVENT_NOTIFY2",
        NotifySys::NRS_GET_WINFORM_COUNT => "NRS_GET_WINFORM_COUNT",
        NotifySys::NRS_GET_WINFORM_HWND => "NRS_GET_WINFORM_HWND",
        NotifySys::NRS_GET_BITMAP_DATA => "NRS_GET_BITMAP_DATA",
        NotifySys::NRS_SET_MENU_CHANGED => "NRS_SET_MENU_CHANGED",
        NotifySys::NRS_GET_MENU_ITEM_INFO => "NRS_GET_MENU_ITEM_INFO",
        NotifySys::NRS_CHK_TAB_VISIBLE => "NRS_CHK_TAB_VISIBLE",
        NotifySys::NRS_REFRESH_MENU => "NRS_REFRESH_MENU",
        _ => return None,
    })
}

fn known_ide_notify_name(msg: NotifySys) -> Option<&'static str> {
    Some(match msg {
        NotifySys::NES_GET_MAIN_HWND => "NES_GET_MAIN_HWND",
        NotifySys::NES_RUN_FUNC => "NES_RUN_FUNC",
        NotifySys::NES_PICK_IMAGE_INDEX_DLG => "NES_PICK_IMAGE_INDEX_DLG",
        _ => return None,
    })
}

pub(crate) fn format_missing_notify(msg: NotifySys) -> String {
    let code = msg.raw();
    if let Some(name) = known_window_notify_name(msg) {
        format!("未找到该通知实现功能：{name} ({code})，当前程序未加载 Win32 窗口支持库")
    } else if let Some(name) = known_ide_notify_name(msg) {
        format!("未找到该通知实现功能：{name} ({code})，该通知仅在编辑环境可用")
    } else if (1..1000).contains(&code) {
        format!("未找到该通知实现功能：NES ({code})，该通知仅在编辑环境可用")
    } else {
        format!("未找到该通知实现功能：未知通知 ({code})")
    }
}

fn missing_policy(msg: NotifySys) -> MissingPolicy {
    match msg {
        NotifySys::NRS_LOAD_WINFORM
        | NotifySys::NRS_GET_AND_CHECK_UNIT_PTR
        | NotifySys::NAS_CREATE_CWND_OBJECT_FROM_HWND
        | NotifySys::NAS_ATTACH_CWND_OBJECT => MissingPolicy::Fatal,

        NotifySys::NRS_DO_EVENTS
        | NotifySys::NRS_DO_EVENTS_DISABLE_EVENT
        | NotifySys::NRS_DO_EVENTS_ENABLE_EVENT
        | NotifySys::NRS_GET_WINFORM_COUNT
        | NotifySys::NRS_GET_WINFORM_HWND
        | NotifySys::NRS_GET_UNIT_PTR
        | NotifySys::NRS_GET_UNIT_DATA_TYPE
        | NotifySys::NRS_GET_EVENT_SOURCE_ID
        | NotifySys::NRS_UNIT_DESTROIED
        | NotifySys::NRS_IS_BACKPIC_CACHE
        | NotifySys::NRS_FREE_BACKPIC_CACHE
        | NotifySys::NAS_IS_EWIN
        | NotifySys::NAS_GET_GUI_VTABLE
        | NotifySys::NAS_UNREGISTER_IDLE_CALLBACK
        | NotifySys::NAS_DELETE_CWND_OBJECT
        | NotifySys::NAS_DETACH_CWND_OBJECT
        | NotifySys::NAS_GET_HWND_OF_CWND_OBJECT
        | NotifySys::NAS_FREE_DECODED_IMAGE
        | NotifySys(QUERY_PRINTER_SERVICE) => MissingPolicy::SilentZero,

        _ => MissingPolicy::WarnOnce,
    }
}

fn mark_warned_once(code: i32) -> bool {
    let seen = WARNED_NOTIFIES.get_or_init(|| Mutex::new(Vec::new()));
    let mut g = seen.lock().unwrap_or_else(|e| e.into_inner());
    if g.contains(&code) {
        return false;
    }
    g.push(code);
    true
}

pub(crate) fn load_archive(bytes: &[u8], code: usize) -> bool {
    with_service(|s| Some(unsafe { s.load_archive?(bytes.as_ptr(), bytes.len(), code) != 0 }))
        .unwrap_or(false)
}

pub fn load_begin_win(form_id: u32) {
    with_service(|s| Some(s.load_begin_win?(form_id)))
        .unwrap_or_else(|| unavailable("载入启动窗口"))
}

pub fn message_loop(modal: bool) {
    if with_service(|s| Some(s.message_loop?(modal.into()))).is_none() && modal {
        unavailable("运行窗口消息循环");
    }
}

pub fn read_property(form: u32, unit: u32, prop: i32, arg: i32) -> i64 {
    with_service(|s| Some(s.read_property?(form, unit, prop, arg))).unwrap_or_else(|| {
        unavailable("读取窗口组件属性");
        0
    })
}

pub fn write_property(form: u32, unit: u32, prop: i32, arg: i32, bits: u64) {
    with_service(|s| Some(s.write_property?(form, unit, prop, arg, bits)))
        .unwrap_or_else(|| unavailable("修改窗口组件属性"))
}

fn notify(msg: i32, p1: usize, p2: usize) -> Option<usize> {
    with_service(|s| Some(unsafe { s.notify?(msg, p1, p2) }))
}

pub(crate) fn notify_sys(msg: NotifySys, p1: NotifyParam, p2: NotifyParam) -> NotifyRet {
    if let Some(ret) = notify(msg.raw(), p1, p2) {
        return ret;
    }
    match missing_policy(msg) {
        MissingPolicy::SilentZero => 0,
        MissingPolicy::WarnOnce => {
            if mark_warned_once(msg.raw()) {
                let detail = format_missing_notify(msg);
                report_warning("未找到该通知实现功能", &detail);
            }
            0
        }
        MissingPolicy::Fatal => {
            let detail = format_missing_notify(msg);
            report_error(&detail, msg.raw(), 0, 0);
            0
        }
    }
}

pub(crate) fn notify_lib(msg: NotifyLib, p1: NotifyParam, p2: NotifyParam) -> NotifyRet {
    match msg {
        NotifyLib::NAS_GET_GUI_VTABLE | NotifyLib::NAS_GET_HBITMAP
        | NotifyLib::NAS_CREATE_CWND_OBJECT_FROM_HWND | NotifyLib::NAS_DELETE_CWND_OBJECT
        | NotifyLib::NAS_DETACH_CWND_OBJECT | NotifyLib::NAS_GET_HWND_OF_CWND_OBJECT
        | NotifyLib::NAS_ATTACH_CWND_OBJECT | NotifyLib::NAS_GET_PIC_DATA_TYPE
        | NotifyLib::NAS_DECODE_IMAGE_RGBA | NotifyLib::NAS_FREE_DECODED_IMAGE => {
            notify_sys(NotifySys(msg.raw()), p1, p2)
        }
        _ => notify_result::ERR,
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::sync::atomic::AtomicU32;

    #[test]
    fn one_owner_per_service_no_unload_during_callback() {
        static SHUTDOWNS: AtomicU32 = AtomicU32::new(0);
        unsafe extern "C" fn nested(_: i32, _: usize, _: usize) -> usize {
            42 + ert_unregister_window_service() as usize
        }
        extern "C" fn shutdown() {
            SHUTDOWNS.fetch_add(1, Ordering::Relaxed);
        }

        let _guard = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
        let mut table = WindowService {
            size: core::mem::size_of::<WindowService>() as u32,
            version: VERSION,
            notify: Some(nested),
            load_archive: None,
            load_begin_win: None,
            message_loop: None,
            read_property: None,
            write_property: None,
            shutdown: Some(shutdown),
        };
        assert_eq!(notify_sys(NotifySys::NRS_GET_WINFORM_COUNT, 0, 0), 0);
        let register = |table: &WindowService| unsafe { ert_register_window_service(table) };
        assert_eq!(register(&WindowService { size: 0, ..table }), 0);
        assert_eq!(register(&WindowService { version: VERSION + 1, ..table }), 0);
        assert_eq!(register(&WindowService { notify: None, ..table }), 0);
        assert_eq!(register(&table), 1);
        assert_eq!(register(&table), 0);
        std::thread::spawn(move || {
            assert_eq!(register(&table), 0);
            // Worker threads spawned by EasyLanguage apps (启动线程) can safely invoke
            // window callbacks/properties while registration and teardown stay owner-confined.
            assert_eq!(notify(0, 0, 0), Some(42));
            assert_eq!(ert_unregister_window_service(), 0);
        }).join().unwrap();
        table.notify = None;
        assert_eq!(notify(0, 0, 0), Some(42));
        assert_eq!(ert_unregister_window_service(), 1);
        assert_eq!(ert_unregister_window_service(), 0);
        assert_eq!(notify(0, 0, 0), None);
        assert_eq!(register(&table), 0);
        assert_eq!(SHUTDOWNS.load(Ordering::Relaxed), 1);
    }

    #[test]
    fn missing_notify_messages_and_dedup() {
        let _guard = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
        assert_eq!(missing_policy(NotifySys::NRS_LOAD_WINFORM), MissingPolicy::Fatal);
        assert_eq!(missing_policy(NotifySys::NRS_DO_EVENTS), MissingPolicy::SilentZero);
        assert_eq!(missing_policy(NotifySys::NAS_GET_GUI_VTABLE), MissingPolicy::SilentZero);
        assert_eq!(missing_policy(NotifySys(QUERY_PRINTER_SERVICE)), MissingPolicy::SilentZero);
        assert_eq!(missing_policy(NotifySys::NAS_GET_HBITMAP), MissingPolicy::WarnOnce);
        assert_eq!(missing_policy(NotifySys::NRS_EVENT_NOTIFY), MissingPolicy::WarnOnce);
        assert_eq!(missing_policy(NotifySys::NES_GET_MAIN_HWND), MissingPolicy::WarnOnce);
        assert_eq!(missing_policy(NotifySys(9999)), MissingPolicy::WarnOnce);

        let win_msg = format_missing_notify(NotifySys::NAS_GET_HBITMAP);
        assert!(win_msg.contains("未找到该通知实现功能"));
        assert!(win_msg.contains("NAS_GET_HBITMAP"));
        assert!(win_msg.contains("1003"));
        assert!(win_msg.contains("Win32 窗口支持库"));

        let ide_msg = format_missing_notify(NotifySys::NES_GET_MAIN_HWND);
        assert!(ide_msg.contains("NES_GET_MAIN_HWND"));
        assert!(ide_msg.contains("编辑环境"));

        let unk_msg = format_missing_notify(NotifySys(9999));
        assert!(unk_msg.contains("未知通知 (9999)"));

        // WarnOnce codes return 0 and only record once.
        assert_eq!(notify_sys(NotifySys::NAS_GET_HBITMAP, 0, 0), 0);
        assert!(!mark_warned_once(NotifySys::NAS_GET_HBITMAP.raw()));
        assert_eq!(notify_sys(NotifySys(9999), 0, 0), 0);
        assert!(!mark_warned_once(9999));
    }
}
