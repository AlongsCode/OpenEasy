use super::*;
use core::ffi::c_void;
use core::mem::size_of;
use std::sync::atomic::{AtomicI32, AtomicU32, Ordering};
use std::sync::MutexGuard;

#[link(name = "kernel32")]
#[allow(clashing_extern_declarations)]
extern "system" {
    fn GetProcessHeap() -> Handle;
    fn HeapAlloc(h_heap: Handle, dw_flags: u32, dw_bytes: usize) -> *mut c_void;
    fn HeapReAlloc(
        h_heap: Handle,
        dw_flags: u32,
        lp_mem: *mut c_void,
        dw_bytes: usize,
    ) -> *mut c_void;
    fn HeapFree(h_heap: Handle, dw_flags: u32, lp_mem: *mut c_void) -> i32;
}

static EV_COUNTS: [AtomicI32; 8] = [
    AtomicI32::new(0),
    AtomicI32::new(0),
    AtomicI32::new(0),
    AtomicI32::new(0),
    AtomicI32::new(0),
    AtomicI32::new(0),
    AtomicI32::new(0),
    AtomicI32::new(0),
];
static LAST_EV_UNIT: AtomicU32 = AtomicU32::new(0);
static LAST_EV_INDEX: AtomicI32 = AtomicI32::new(-1);

unsafe extern "system" fn mock_batch_c_notify(
    msg: NotifySys,
    p1: NotifyParam,
    p2: NotifyParam,
) -> NotifyRet {
    const HEAP_ZERO_MEMORY: u32 = 0x0000_0008;
    match msg {
        NotifySys::NRS_MALLOC => {
            let p = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, p1.max(1));
            p as usize as NotifyRet
        }
        NotifySys::NRS_MREALLOC => {
            let p = if p1 == 0 {
                HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, p2.max(1))
            } else {
                HeapReAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, p1 as *mut c_void, p2.max(1))
            };
            p as usize as NotifyRet
        }
        NotifySys::NRS_MFREE => {
            if p1 != 0 {
                HeapFree(GetProcessHeap(), 0, p1 as *mut c_void);
            }
            1
        }
        NotifySys::NRS_EVENT_NOTIFY => {
            if p1 != 0 {
                let ev = &*(p1 as *const EventNotify);
                LAST_EV_UNIT.store(ev.unit_id, Ordering::SeqCst);
                LAST_EV_INDEX.store(ev.event_index, Ordering::SeqCst);
                if (0..8).contains(&ev.event_index) {
                    EV_COUNTS[ev.event_index as usize].fetch_add(1, Ordering::SeqCst);
                }
            }
            1
        }
        NotifySys::NRS_EVENT_NOTIFY2 => {
            if p1 != 0 {
                let ev = &*(p1 as *const EventNotify2);
                LAST_EV_UNIT.store(ev.unit_id, Ordering::SeqCst);
                LAST_EV_INDEX.store(ev.event_index, Ordering::SeqCst);
                if (0..8).contains(&ev.event_index) {
                    EV_COUNTS[ev.event_index as usize].fetch_add(1, Ordering::SeqCst);
                }
            }
            1
        }
        _ => 0,
    }
}

pub fn reset_events() {
    for c in &EV_COUNTS {
        c.store(0, Ordering::SeqCst);
    }
    LAST_EV_UNIT.store(0, Ordering::SeqCst);
    LAST_EV_INDEX.store(-1, Ordering::SeqCst);
}

pub fn event_count(idx: i32) -> i32 {
    if (0..8).contains(&idx) {
        EV_COUNTS[idx as usize].load(Ordering::SeqCst)
    } else {
        0
    }
}

#[allow(dead_code)]
pub fn last_event_unit() -> u32 {
    LAST_EV_UNIT.load(Ordering::SeqCst)
}

#[allow(dead_code)]
pub fn last_event_index() -> i32 {
    LAST_EV_INDEX.load(Ordering::SeqCst)
}

pub struct TestHostGuard {
    _lock: MutexGuard<'static, ()>,
    prev_notify: Option<PfnNotifySys>,
    pub host_hwnd: w32::HWND,
}

impl TestHostGuard {
    pub fn new() -> Self {
        let lock = crate::TEST_HOST_LOCK
            .lock()
            .unwrap_or_else(|e| e.into_inner());
        let prev_notify = edk::host::get_notify_sys();
        edk::host::set_notify_sys(Some(mock_batch_c_notify));
        reset_events();

        let host_hwnd = unsafe {
            static REG: OnceLock<()> = OnceLock::new();
            REG.get_or_init(|| {
                let cls = edk::ui::to_wide_nul("KrnlnRsBatchCTestHost");
                let wc = w32::WNDCLASSEXW {
                    cb_size: size_of::<w32::WNDCLASSEXW>() as u32,
                    style: 0,
                    lpfn_wnd_proc: Some(w32::DefWindowProcW),
                    cb_cls_extra: 0,
                    cb_wnd_extra: 0,
                    h_instance: crate::runtime::ui_common::current_hmodule(),
                    h_icon: ptr::null_mut(),
                    h_cursor: ptr::null_mut(),
                    hbr_background: ptr::null_mut(),
                    lpsz_menu_name: ptr::null(),
                    lpsz_class_name: cls.as_ptr(),
                    h_icon_sm: ptr::null_mut(),
                };
                w32::RegisterClassExW(&wc);
            });
            let cls = edk::ui::to_wide_nul("KrnlnRsBatchCTestHost");
            let empty = edk::ui::to_wide_nul("");
            w32::CreateWindowExW(
                0,
                cls.as_ptr(),
                empty.as_ptr(),
                w32::WS_POPUP,
                0,
                0,
                640,
                480,
                ptr::null_mut(),
                ptr::null_mut(),
                crate::runtime::ui_common::current_hmodule(),
                ptr::null_mut(),
            )
        };
        assert!(!host_hwnd.is_null());
        Self {
            _lock: lock,
            prev_notify,
            host_hwnd,
        }
    }
}

impl Drop for TestHostGuard {
    fn drop(&mut self) {
        unsafe {
            if !self.host_hwnd.is_null() && w32::IsWindow(self.host_hwnd) != 0 {
                w32::DestroyWindow(self.host_hwnd);
            }
        }
        edk::host::set_notify_sys(self.prev_notify);
    }
}

pub fn mk_unit_arg(dt: DataType, form_id: u32, unit_id: u32) -> MDataInf {
    let mut v = MDataValue::zeroed();
    v.unit = UnitRef { form_id, unit_id };
    MDataInf {
        value: v,
        dt_data_type: dt,
    }
}
