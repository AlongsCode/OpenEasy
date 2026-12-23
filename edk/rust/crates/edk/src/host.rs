//! Thread-safe Easy Language host bridge (`NotifySys` wrapper).
//!
//! Covers host heap allocation (`NRS_MALLOC` / `NRS_MREALLOC` / `NRS_MFREE`),
//! runtime error & panic reporting (`NRS_RUNTIME_ERR`), UTF-8 text/binary/array
//! cloning, UI event dispatch (`NRS_EVENT_NOTIFY` / `NRS_EVENT_NOTIFY2` /
//! `NRS_UNIT_DESTROIED`), cross-platform host image services (`1003`,
//! `1030..1032`), and `CWnd` wrapper helpers (`1007..1011`).

use core::any::Any;
use core::ffi::{c_char, c_void};
use core::mem::size_of;
use core::ptr;
use core::sync::atomic::{AtomicPtr, Ordering};
use std::ffi::CString;

use edk_abi::{
    notify_ptr, notify_result, AsyncVTable, Bool, Byte, DecodedImageRgba, Dword, EventNotify,
    EventNotify2, HUnit, Handle, ImageDecodeRequest, JsonVTable, NotifyParam, NotifyRet,
    NotifySys, PfnNotifySys, ASYNC_ABI_VERSION, JSON_ABI_VERSION,
};

static NOTIFY_SYS_FN: AtomicPtr<c_void> = AtomicPtr::new(ptr::null_mut());

/// Stores the host `PFN_NOTIFY_SYS` callback received during `NL_SYS_NOTIFY_FUNCTION`.
#[inline]
pub fn set_notify_sys(func: Option<PfnNotifySys>) {
    let raw = match func {
        Some(f) => f as *mut c_void,
        None => ptr::null_mut(),
    };
    NOTIFY_SYS_FN.store(raw, Ordering::Release);
}

/// Stores the host `PFN_NOTIFY_SYS` callback from a raw `NotifyParam` (`dwParam1`).
#[inline]
pub fn set_notify_sys_raw(param: NotifyParam) {
    NOTIFY_SYS_FN.store(param as *mut c_void, Ordering::Release);
}

/// Returns the currently registered host `PFN_NOTIFY_SYS`, if any.
#[inline]
pub fn get_notify_sys() -> Option<PfnNotifySys> {
    let raw = NOTIFY_SYS_FN.load(Ordering::Acquire);
    if raw.is_null() {
        None
    } else {
        // SAFETY: `NOTIFY_SYS_FN` is only ever populated from a valid `PfnNotifySys`.
        Some(unsafe { core::mem::transmute::<*mut c_void, PfnNotifySys>(raw) })
    }
}

/// Sends a notification to the Easy Language host. Returns `0` if no host callback is set.
#[inline]
pub fn notify(msg: NotifySys, p1: NotifyParam, p2: NotifyParam) -> NotifyRet {
    if let Some(func) = get_notify_sys() {
        unsafe { func(msg, p1, p2) }
    } else {
        0
    }
}

/// Queries the process-wide core library `JsonVTable` via `NotifySys::NAS_GET_JSON_VTABLE (1035)`.
///
/// Returns `core::ptr::null()` if the host does not expose the JSON C-ABI or if
/// `abi_version` / `struct_size` validation fails.
pub fn json_vtable() -> *const JsonVTable {
    let ret = notify(NotifySys::NAS_GET_JSON_VTABLE, 0, 0);
    if ret == 0 || ret == notify_result::ERR {
        return ptr::null();
    }
    let vt = ret as *const JsonVTable;
    unsafe {
        if (*vt).abi_version != JSON_ABI_VERSION
            || ((*vt).struct_size as usize) < size_of::<JsonVTable>()
        {
            return ptr::null();
        }
    }
    vt
}

/// Queries the process-wide core library `AsyncVTable` via `NotifySys::NAS_GET_ASYNC_VTABLE (1045)`.
pub fn async_vtable() -> *const AsyncVTable {
    let ret = notify(NotifySys::NAS_GET_ASYNC_VTABLE, 0, 0);
    if ret == 0 || ret == notify_result::ERR {
        return ptr::null();
    }
    let vt = ret as *const AsyncVTable;
    unsafe {
        if (*vt).abi_version != ASYNC_ABI_VERSION
            || ((*vt).struct_size as usize) < size_of::<AsyncVTable>()
        {
            return ptr::null();
        }
    }
    vt
}

/// Producer side of an ASYNC command. Return `id()` to the caller and
/// move the producer into the operation that supplies its final result.
/// The caller owns the ERT task reference. A cancelled or released ID is
/// considered done and ERT ignores any late completion.
#[must_use = "complete the task or report its error on every exit path"]
pub struct AsyncTask {
    api: &'static AsyncVTable,
    id: i64,
    source: &'static str,
}

impl AsyncTask {
    pub fn new(source: &'static str) -> Option<Self> {
        // The process-wide table belongs to the host, as for async_vtable().
        let api = unsafe { async_vtable().as_ref()? };
        let id = unsafe { (api.create_task)() };
        (id > 0).then_some(Self { api, id, source })
    }

    pub fn id(&self) -> i64 {
        self.id
    }

    pub fn is_done(&self) -> bool {
        unsafe { (self.api.is_done)(self.id) != 0 }
    }

    pub fn complete_bool(self, value: bool) {
        let mut result = edk_abi::MDataInf::zeroed();
        result.dt_data_type = edk_abi::SDT_BOOL;
        result.value.bool_val = i32::from(value);
        unsafe { (self.api.complete_mdata)(self.id, &result) }
    }

    pub fn complete_i64(self, value: i64) {
        unsafe { (self.api.complete_i64)(self.id, value) }
    }

    pub fn fail(self, code: i32, message: &str) {
        unsafe {
            (self.api.complete_error)(
                self.id,
                code,
                message.as_ptr(),
                message.len(),
                self.source.as_ptr(),
                self.source.len(),
            )
        }
    }
}

/// Allocates `bytes` from the Easy Language host allocator (`NRS_MALLOC`).
#[inline]
pub fn alloc(bytes: usize) -> *mut c_void {
    notify(NotifySys::NRS_MALLOC, bytes.max(1), 0) as *mut c_void
}

/// Reallocates a host-owned buffer (`NRS_MREALLOC`).
#[inline]
pub fn realloc(ptr: *mut c_void, new_bytes: usize) -> *mut c_void {
    notify(NotifySys::NRS_MREALLOC, ptr as usize, new_bytes.max(1)) as *mut c_void
}

/// Frees a host-owned buffer allocated via `NRS_MALLOC` (`NRS_MFREE`).
#[inline]
pub fn free(ptr: *mut c_void) {
    if !ptr.is_null() {
        let _ = notify(NotifySys::NRS_MFREE, ptr as usize, 0);
    }
}

/// Reports a UTF-8 runtime error message to the host via `NRS_RUNTIME_ERR`.
pub fn report_error(msg: &str) {
    let sanitized: String = msg
        .chars()
        .map(|c| if c == '\0' { ' ' } else { c })
        .collect();
    if let Ok(cstr) = CString::new(sanitized) {
        let _ = notify(NotifySys::NRS_RUNTIME_ERR, cstr.as_ptr() as usize, 0);
    } else {
        let fallback = b"runtime error\0";
        let _ = notify(NotifySys::NRS_RUNTIME_ERR, fallback.as_ptr() as usize, 0);
    }
}

/// Reports a caught Rust panic payload cleanly via `NRS_RUNTIME_ERR` without unwinding across FFI.
pub fn report_panic(payload: Box<dyn Any + Send>) {
    let text = if let Some(s) = payload.downcast_ref::<&str>() {
        format!("Rust panic: {s}")
    } else if let Some(s) = payload.downcast_ref::<String>() {
        format!("Rust panic: {s}")
    } else {
        "Rust panic: unknown payload".to_string()
    };
    report_error(&text);
}

/// Clones a UTF-8 string into a NUL-terminated host-allocated buffer (`NRS_MALLOC`).
pub fn clone_text(s: &str) -> *mut c_char {
    let bytes = s.as_bytes();
    let len = bytes.len();
    let Some(total) = len.checked_add(1) else {
        report_error("text length overflow");
        return ptr::null_mut();
    };
    let p = alloc(total) as *mut u8;
    if p.is_null() {
        return ptr::null_mut();
    }
    unsafe {
        if len > 0 {
            ptr::copy_nonoverlapping(bytes.as_ptr(), p, len);
        }
        *p.add(len) = 0;
    }
    p as *mut c_char
}

/// Clones a byte slice into an Easy Language binary buffer `[1i32, len_i32, payload...]`
/// allocated via `NRS_MALLOC`.
pub fn clone_bin(data: &[u8]) -> *mut Byte {
    if data.len() > i32::MAX as usize {
        report_error("binary data exceeds ABI 2 GiB length limit");
        return ptr::null_mut();
    }
    let total = 8usize + data.len();
    let p = alloc(total) as *mut u8;
    if p.is_null() {
        return ptr::null_mut();
    }
    let dims: i32 = 1;
    let len: i32 = data.len() as i32;
    unsafe {
        ptr::copy_nonoverlapping(dims.to_ne_bytes().as_ptr(), p, 4);
        ptr::copy_nonoverlapping(len.to_ne_bytes().as_ptr(), p.add(4), 4);
        if !data.is_empty() {
            ptr::copy_nonoverlapping(data.as_ptr(), p.add(8), data.len());
        }
    }
    p
}

/// Clones a slice of POD scalar elements into an Easy Language 1D array
/// `[1i32, len_i32, elems...]` allocated via `NRS_MALLOC`.
pub fn clone_array<T: Copy>(items: &[T]) -> *mut c_void {
    let elem_size = size_of::<T>();
    let header = 8usize;
    if items.len() > i32::MAX as usize {
        report_error("array length exceeds ABI limit");
        return ptr::null_mut();
    }
    let Some(payload_bytes) = items.len().checked_mul(elem_size) else {
        report_error("array byte size overflow");
        return ptr::null_mut();
    };
    let Some(total) = header.checked_add(payload_bytes) else {
        report_error("array total size overflow");
        return ptr::null_mut();
    };
    let raw = alloc(total) as *mut u8;
    if raw.is_null() {
        return ptr::null_mut();
    }
    let dims: i32 = 1;
    let len: i32 = items.len() as i32;
    unsafe {
        ptr::copy_nonoverlapping(dims.to_ne_bytes().as_ptr(), raw, 4);
        ptr::copy_nonoverlapping(len.to_ne_bytes().as_ptr(), raw.add(4), 4);
        if payload_bytes > 0 {
            ptr::copy_nonoverlapping(items.as_ptr() as *const u8, raw.add(8), payload_bytes);
        }
    }
    raw as *mut c_void
}

/// Clones a slice of `bool` values into an Easy Language 1D `SDT_BOOL` (`i32`) array.
pub fn clone_bool_array(items: &[bool]) -> *mut c_void {
    let raw_bools: Vec<Bool> = items.iter().map(|&b| if b { 1 } else { 0 }).collect();
    clone_array(&raw_bools)
}

/// Clones a slice of UTF-8 strings into an Easy Language 1D `SDT_TEXT` (`*mut c_char`) array.
pub fn clone_text_array<S: AsRef<str>>(items: &[S]) -> *mut c_void {
    let ptr_size = size_of::<*mut c_char>();
    let header = 8usize;
    if items.len() > i32::MAX as usize {
        report_error("text array length exceeds ABI limit");
        return ptr::null_mut();
    }
    let Some(total) = items.len().checked_mul(ptr_size).and_then(|n| n.checked_add(header)) else {
        report_error("text array size overflow");
        return ptr::null_mut();
    };
    let raw = alloc(total) as *mut u8;
    if raw.is_null() {
        return ptr::null_mut();
    }
    let dims: i32 = 1;
    let len: i32 = items.len() as i32;
    unsafe {
        ptr::copy_nonoverlapping(dims.to_ne_bytes().as_ptr(), raw, 4);
        ptr::copy_nonoverlapping(len.to_ne_bytes().as_ptr(), raw.add(4), 4);
        let slots = raw.add(8) as *mut *mut c_char;
        for (i, item) in items.iter().enumerate() {
            let p = clone_text(item.as_ref());
            if p.is_null() {
                for j in 0..i {
                    free(*slots.add(j) as *mut c_void);
                }
                free(raw as *mut c_void);
                return ptr::null_mut();
            }
            *slots.add(i) = p;
        }
    }
    raw as *mut c_void
}

/// Clones a slice of byte buffers into an Easy Language 1D `SDT_BIN` (`*mut Byte`) array.
pub fn clone_bin_array<B: AsRef<[u8]>>(items: &[B]) -> *mut c_void {
    let ptr_size = size_of::<*mut Byte>();
    let header = 8usize;
    if items.len() > i32::MAX as usize {
        report_error("binary array length exceeds ABI limit");
        return ptr::null_mut();
    }
    let Some(total) = items.len().checked_mul(ptr_size).and_then(|n| n.checked_add(header)) else {
        report_error("binary array size overflow");
        return ptr::null_mut();
    };
    let raw = alloc(total) as *mut u8;
    if raw.is_null() {
        return ptr::null_mut();
    }
    let dims: i32 = 1;
    let len: i32 = items.len() as i32;
    unsafe {
        ptr::copy_nonoverlapping(dims.to_ne_bytes().as_ptr(), raw, 4);
        ptr::copy_nonoverlapping(len.to_ne_bytes().as_ptr(), raw.add(4), 4);
        let slots = raw.add(8) as *mut *mut Byte;
        for (i, item) in items.iter().enumerate() {
            let p = clone_bin(item.as_ref());
            if p.is_null() {
                for j in 0..i {
                    free(*slots.add(j) as *mut c_void);
                }
                free(raw as *mut c_void);
                return ptr::null_mut();
            }
            *slots.add(i) = p;
        }
    }
    raw as *mut c_void
}

/// Fires a 0-argument component event via `NRS_EVENT_NOTIFY`.
pub fn fire_unit_event(form_id: Dword, unit_id: Dword, event_index: i32) -> bool {
    let mut ev = EventNotify::new(form_id, unit_id, event_index);
    notify(NotifySys::NRS_EVENT_NOTIFY, notify_ptr(&mut ev), 0) != 0
}

/// Fires a component event with up to 5 integer arguments via `NRS_EVENT_NOTIFY`.
/// Returns `Some(ret_val)` if the user handler supplied a return value.
pub fn fire_unit_event_args(
    form_id: Dword,
    unit_id: Dword,
    event_index: i32,
    args: &[i32],
) -> Option<i32> {
    let mut ev = EventNotify::new(form_id, unit_id, event_index);
    let n = args.len().min(5);
    ev.arg_count = n as i32;
    ev.arg_value[..n].copy_from_slice(&args[..n]);
    let _ = notify(NotifySys::NRS_EVENT_NOTIFY, notify_ptr(&mut ev), 0);
    if ev.has_ret_val != 0 {
        Some(ev.ret_val)
    } else {
        None
    }
}

/// Fires an Event v2 notification via `NRS_EVENT_NOTIFY2`.
pub fn fire_unit_event2(ev: &mut EventNotify2) -> bool {
    notify(NotifySys::NRS_EVENT_NOTIFY2, notify_ptr(ev), 0) != 0
}

/// Notifies the runtime host that a component window has been destroyed (`NRS_UNIT_DESTROIED`).
pub fn notify_unit_destroyed(form_id: Dword, unit_id: Dword) {
    let _ = notify(
        NotifySys::NRS_UNIT_DESTROIED,
        form_id as usize,
        unit_id as usize,
    );
}

/// Host cross-platform image decoding service wrappers (`NAS 1003`, `1030..1032`).
pub mod image {
    use super::*;

    /// RAII guard for a host-decoded RGBA buffer freed via `NAS_FREE_DECODED_IMAGE (1032)`.
    pub struct HostDecodedImage {
        raw: DecodedImageRgba,
    }

    impl HostDecodedImage {
        #[inline]
        pub fn width(&self) -> u32 {
            self.raw.width
        }
        #[inline]
        pub fn height(&self) -> u32 {
            self.raw.height
        }
        #[inline]
        pub fn format(&self) -> i32 {
            self.raw.format
        }
        #[inline]
        pub fn has_alpha(&self) -> bool {
            self.raw.has_alpha != 0
        }
        #[inline]
        pub fn hotspot(&self) -> (u16, u16) {
            (self.raw.hotspot_x, self.raw.hotspot_y)
        }
        #[inline]
        pub fn rgba_pixels(&self) -> &[u8] {
            if self.raw.rgba.is_null() {
                return &[];
            }
            let len = (self.raw.width as usize)
                .saturating_mul(self.raw.height as usize)
                .saturating_mul(4);
            unsafe { core::slice::from_raw_parts(self.raw.rgba, len) }
        }
    }

    impl Drop for HostDecodedImage {
        fn drop(&mut self) {
            if !self.raw.rgba.is_null() {
                let _ = notify(
                    NotifySys::NAS_FREE_DECODED_IMAGE,
                    notify_ptr(&mut self.raw),
                    0,
                );
                self.raw.rgba = ptr::null_mut();
            }
        }
    }

    /// Sniffs the image container format (`0..=8`) via `NAS_GET_PIC_DATA_TYPE (1030)`.
    pub fn sniff_via_host(data: &[u8]) -> i32 {
        if data.is_empty() {
            return 0;
        }
        let ret = notify(
            NotifySys::NAS_GET_PIC_DATA_TYPE,
            data.as_ptr() as usize,
            data.len(),
        );
        if ret == notify_result::ERR {
            0
        } else {
            ret as i32
        }
    }

    /// Decodes an encoded image buffer into RGBA8888 pixels via `NAS_DECODE_IMAGE_RGBA (1031)`.
    pub fn decode_rgba_via_host(data: &[u8], desired_icon_size: i32) -> Option<HostDecodedImage> {
        if data.is_empty() || data.len() > u32::MAX as usize {
            return None;
        }
        let req = ImageDecodeRequest {
            data: data.as_ptr(),
            size: data.len() as u32,
            desired_icon_size,
        };
        let mut out = DecodedImageRgba::zeroed();
        let ret = notify(
            NotifySys::NAS_DECODE_IMAGE_RGBA,
            notify_ptr(&req),
            notify_ptr(&mut out),
        );
        if ret == 0 || ret == notify_result::ERR || out.rgba.is_null() {
            None
        } else {
            Some(HostDecodedImage { raw: out })
        }
    }

    /// Requests a Win32 `HBITMAP` from encoded image bytes via `NAS_GET_HBITMAP (1003)`.
    pub fn get_hbitmap_via_host(data: &[u8]) -> Handle {
        if data.is_empty() {
            return ptr::null_mut();
        }
        let ret = notify(
            NotifySys::NAS_GET_HBITMAP,
            data.as_ptr() as usize,
            data.len(),
        );
        if ret == 0 || ret == notify_result::ERR {
            ptr::null_mut()
        } else {
            ret as Handle
        }
    }
}

/// Host window wrapper (`CWnd` / `HUNIT`) bridge helpers (`NAS 1007..1011`).
pub mod cwnd {
    use super::*;

    /// Wraps a live Win32 `HWND` via `NAS_CREATE_CWND_OBJECT_FROM_HWND (1007)`.
    pub fn wrap_hwnd(hwnd: Handle) -> HUnit {
        if hwnd.is_null() {
            return 0;
        }
        let ret = notify(NotifySys::NAS_CREATE_CWND_OBJECT_FROM_HWND, hwnd as usize, 0);
        if ret == notify_result::ERR {
            0
        } else {
            ret
        }
    }

    /// Deletes a wrapped `HUNIT` via `NAS_DELETE_CWND_OBJECT (1008)`.
    /// Set `destroy_window = false` to free only the wrapper (`dwParam2 = 1`).
    pub fn delete_wrapped_hwnd(hunit: HUnit, destroy_window: bool) -> bool {
        if hunit == 0 {
            return false;
        }
        let ret = notify(
            NotifySys::NAS_DELETE_CWND_OBJECT,
            hunit,
            if destroy_window { 0 } else { 1 },
        );
        ret != 0 && ret != notify_result::ERR
    }

    /// Detaches an `HWND` from its wrapper via `NAS_DETACH_CWND_OBJECT (1009)` without destroying it.
    pub fn detach_wrapped_hwnd(hunit: HUnit) -> Handle {
        if hunit == 0 {
            return ptr::null_mut();
        }
        let ret = notify(NotifySys::NAS_DETACH_CWND_OBJECT, hunit, 0);
        if ret == 0 || ret == notify_result::ERR {
            ptr::null_mut()
        } else {
            ret as Handle
        }
    }

    /// Resolves a wrapped `HUNIT` back to its `HWND` via `NAS_GET_HWND_OF_CWND_OBJECT (1010)`.
    pub fn get_hwnd_from_hunit(hunit: HUnit) -> Handle {
        if hunit == 0 {
            return ptr::null_mut();
        }
        let ret = notify(NotifySys::NAS_GET_HWND_OF_CWND_OBJECT, hunit, 0);
        if ret == 0 || ret == notify_result::ERR {
            ptr::null_mut()
        } else {
            ret as Handle
        }
    }

    /// Re-attaches an `HWND` (`dwParam1`) to a detached wrapper `HUNIT` (`dwParam2`) via `NAS 1011`.
    pub fn attach_wrapped_hwnd(hwnd: Handle, hunit: HUnit) -> bool {
        if hwnd.is_null() || hunit == 0 {
            return false;
        }
        let ret = notify(NotifySys::NAS_ATTACH_CWND_OBJECT, hwnd as usize, hunit);
        ret != 0 && ret != notify_result::ERR
    }
}
