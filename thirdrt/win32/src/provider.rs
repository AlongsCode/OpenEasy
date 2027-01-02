//! Win32 FNE owns form state. The ERT host owns library lifetime and program memory.
use super::*;
use crate::window_service_abi::{WindowService, QUERY_WINDOW_SERVICE, VERSION, WIN32_GUID};
use std::sync::atomic::AtomicU32;

#[path = "unit_tree.rs"]
mod unit_tree;

const NO_SLOT: u32 = u32::MAX;
static SLOT: AtomicU32 = AtomicU32::new(NO_SLOT);
static STARTED: AtomicBool = AtomicBool::new(false);

#[inline]
fn active_slot() -> Option<u32> {
    let s = SLOT.load(Ordering::Acquire);
    (s != NO_SLOT).then_some(s)
}

pub(crate) fn relocate_type(original: DataType) -> DataType {
    match active_slot() {
        Some(slot) => (((slot + 1) << 16) | (original as u32 & 0xffff)) as DataType,
        None => original,
    }
}

fn start(ptr: usize, count: usize) -> bool {
    if ptr == 0 || count == 0 || count > u16::MAX as usize || edk::host::get_notify_sys().is_none() {
        return false;
    }
    // The host guarantees the descriptors outlive this session. Copy the pointer array.
    let libraries = unsafe { core::slice::from_raw_parts(ptr as *const usize, count) };
    let Some(slot) = libraries.iter().position(|&addr| {
        let Some(lib) = (unsafe { (addr as *const LibInfo).as_ref() }) else { return false };
        !lib.guid.is_null() && unsafe { CStr::from_ptr(lib.guid) }.to_bytes().eq_ignore_ascii_case(WIN32_GUID)
    }) else { return false };
    if STARTED.swap(true, Ordering::AcqRel) {
        return false;
    }
    SLOT.store(slot as u32, Ordering::Release);
    CLEANUP_STARTED.store(false, Ordering::Release);
    let ole = win_sys::dynamic_ole_init();
    {
        let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
        g.libraries = libraries.to_vec();
        g.ole_inited = ole;
        g.initialized = true;
    }
    ui_common::ensure_common_controls();
    if ui_common::ensure_hide_owner_window().is_null() {
        shutdown();
        return false;
    }
    true
}

#[repr(C)]
struct PrinterService {
    size: u32,
    version: u32,
    load: edk::abi::PfnExecuteCmd,
    unload: edk::abi::PfnExecuteCmd,
    draw: edk::abi::PfnExecuteCmd,
    start: edk::abi::PfnExecuteCmd,
    finish: edk::abi::PfnExecuteCmd,
    next: edk::abi::PfnExecuteCmd,
}

const QUERY_PRINTER_SERVICE: i32 = 0x45525402;

static PRINTER: PrinterService = PrinterService {
    size: size_of::<PrinterService>() as u32,
    version: 1,
    load: crate::commands::fn_load_pic::CMD.func,
    unload: crate::commands::fn_unload_pic::CMD.func,
    draw: crate::commands::class_printer_fn_prt_draw_pic::CMD.func,
    start: crate::commands::class_printer_fn_print_start::CMD.func,
    finish: crate::commands::class_printer_fn_print_end::CMD.func,
    next: crate::commands::class_printer_fn_new_page::CMD.func,
};

#[inline]
fn catch_service_panic<R, F: FnOnce() -> R>(default: R, f: F) -> R {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(f)).unwrap_or(default)
}

unsafe extern "C" fn notify(msg: i32, p1: NotifyParam, p2: NotifyParam) -> NotifyRet {
    catch_service_panic(0, || {
        if active_slot().is_none() { return 0; }
        if msg == QUERY_PRINTER_SERVICE { return notify_ptr(&PRINTER); }
        match msg {
            unit_tree::INSTANTIATE => unit_tree::create(p1 as u32, p2 as u32) as NotifyRet,
            unit_tree::FIND => unit_tree::find(p1 as *const edk::abi::UnitRef, p2 as u32) as NotifyRet,
            _ => process_notify_sys(NotifySys(msg), p1, p2),
        }
    })
}

unsafe extern "C" fn load_archive(bytes: *const u8, len: usize, code: usize) -> i32 {
    catch_service_panic(0, || {
        if active_slot().is_none() || bytes.is_null() || len == 0 || len > isize::MAX as usize { return 0; }
        let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
        g.code_base = code;
        g.forms.load_archive(core::slice::from_raw_parts(bytes, len), code).is_ok().into()
    })
}

extern "C" fn open(form: u32) {
    catch_service_panic((), || {
        if active_slot().is_some() { load_begin_win(form); }
    });
}

extern "C" fn run(modal: i32) {
    catch_service_panic((), || {
        if active_slot().is_some() { message_loop(modal != 0); }
    });
}

extern "C" fn read(form: u32, unit: u32, prop: i32, arg: i32) -> i64 {
    catch_service_panic(0, || {
        if active_slot().is_none() { return 0; }
        read_property(form, unit, prop, arg)
    })
}

extern "C" fn write(form: u32, unit: u32, prop: i32, arg: i32, bits: u64) {
    catch_service_panic((), || {
        if active_slot().is_some() { write_property(form, unit, prop, arg, bits); }
    });
}

extern "C" fn shutdown() {
    catch_service_panic((), || {
        if SLOT.swap(NO_SLOT, Ordering::AcqRel) != NO_SLOT {
            shutdown_user_program();
            STARTED.store(false, Ordering::Release);
        }
    });
}

static SERVICE: WindowService = WindowService {
    size: size_of::<WindowService>() as u32,
    version: VERSION,
    notify: Some(notify),
    load_archive: Some(load_archive),
    load_begin_win: Some(open),
    message_loop: Some(run),
    read_property: Some(read),
    write_property: Some(write),
    shutdown: Some(shutdown),
};

pub(crate) fn on_notify(msg: NotifyLib, p1: NotifyParam, p2: NotifyParam) -> NotifyRet {
    match msg {
        NotifyLib(QUERY_WINDOW_SERVICE) => {
            if start(p1, p2) { notify_ptr(&SERVICE) } else { 0 }
        }
        NotifyLib::FREE_LIB_DATA => {
            shutdown();
            notify_result::OK
        }
        NotifyLib::NAS_GET_GUI_VTABLE => crate::runtime::gui::query(),
        _ => ui_host::try_dispatch_notify_lib(msg, p1, p2)
            .or_else(|| image::try_dispatch_notify_image(msg, p1, p2))
            .unwrap_or(notify_result::ERR),
    }
}

#[cfg(test)]
mod provider_ffi_tests {
    use super::*;

    #[test]
    fn service_ffi_guard_isolates_panic() {
        assert_eq!(catch_service_panic(0, || 123), 123);
        assert_eq!(
            catch_service_panic(-1, || -> i32 {
                panic!("simulated win32 provider callback panic");
            }),
            -1
        );
    }

    #[test]
    fn inactive_service_callbacks_return_safe_defaults() {
        assert_eq!(unsafe { load_archive(core::ptr::null(), 0, 0) }, 0);
        assert_eq!(unsafe { notify(0, 0, 0) }, 0);
        assert_eq!(read(0, 0, 0, 0), 0);
    }
}
