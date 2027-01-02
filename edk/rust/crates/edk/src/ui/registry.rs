//! Thread-safe `UnitRegistry` (`HUNIT <-> HWND <-> (form_id, unit_id) <-> user_data`).

use core::ffi::c_void;
use core::ptr;
use std::collections::HashMap;
use std::sync::{Mutex, OnceLock};

use edk_abi::{notify_result, Dword, HUnit, Handle, NotifySys, UnitRef};

use crate::host;
use crate::ui::WindowHandleBase;

#[derive(Copy, Clone)]
struct UnitEntry {
    hwnd: usize,
    user_data: usize,
    owned_wrapper: usize, // non-zero when we allocated a fallback WindowHandleBase
    form_id: Dword,
    unit_id: Dword,
}

#[derive(Default)]
struct RegistryInner {
    by_hunit: HashMap<HUnit, UnitEntry>,
    by_hwnd: HashMap<usize, HUnit>,
    by_id: HashMap<(Dword, Dword), HUnit>,
}

/// Thread-safe component registry tracking live `HUNIT` instances.
pub struct UnitRegistry {
    inner: Mutex<RegistryInner>,
}

impl Default for UnitRegistry {
    fn default() -> Self {
        Self::new()
    }
}

impl UnitRegistry {
    pub fn new() -> Self {
        Self {
            inner: Mutex::new(RegistryInner::default()),
        }
    }

    /// Registers an existing `(hunit, hwnd, user_data)` tuple directly.
    pub fn register_unit(&self, hunit: HUnit, hwnd: Handle, user_data: *mut c_void) {
        if hunit == 0 {
            return;
        }
        let mut guard = self.inner.lock().unwrap_or_else(|e| e.into_inner());
        let hwnd_raw = hwnd as usize;
        guard.by_hunit.insert(
            hunit,
            UnitEntry {
                hwnd: hwnd_raw,
                user_data: user_data as usize,
                owned_wrapper: 0,
                form_id: 0,
                unit_id: 0,
            },
        );
        if hwnd_raw != 0 {
            guard.by_hwnd.insert(hwnd_raw, hunit);
        }
    }

    /// Wraps a newly created `HWND` into an Easy Language `HUNIT` and registers it:
    /// 1. Prefers `host::cwnd::wrap_hwnd(hwnd)` (`NotifySys 1007`, standard IDE / `krnln` path).
    /// 2. Falls back to an owned opaque `Box<WindowHandleBase>` when the host does not implement `1007`.
    pub fn register_with_hwnd(
        &self,
        hwnd: Handle,
        user_data: *mut c_void,
        kind_tag: u32,
    ) -> HUnit {
        self.register_with_hwnd_and_id(hwnd, user_data, kind_tag, 0, 0)
    }

    /// Same as `register_with_hwnd`, additionally indexing `(form_id, unit_id)` so
    /// member methods receiving `UnitRef` can always resolve their `HWND` and state.
    pub fn register_with_hwnd_and_id(
        &self,
        hwnd: Handle,
        user_data: *mut c_void,
        kind_tag: u32,
        form_id: Dword,
        unit_id: Dword,
    ) -> HUnit {
        if hwnd.is_null() {
            return 0;
        }
        let host_hunit = host::cwnd::wrap_hwnd(hwnd);
        let (hunit, owned_wrapper) = if host_hunit != 0 {
            (host_hunit, 0usize)
        } else {
            let boxed = Box::new(WindowHandleBase::new(hwnd as usize, user_data, kind_tag));
            let ptr = Box::into_raw(boxed) as usize;
            (ptr as HUnit, ptr)
        };

        let mut guard = self.inner.lock().unwrap_or_else(|e| e.into_inner());
        let hwnd_raw = hwnd as usize;
        guard.by_hunit.insert(
            hunit,
            UnitEntry {
                hwnd: hwnd_raw,
                user_data: user_data as usize,
                owned_wrapper,
                form_id,
                unit_id,
            },
        );
        guard.by_hwnd.insert(hwnd_raw, hunit);
        if form_id != 0 || unit_id != 0 {
            guard.by_id.insert((form_id, unit_id), hunit);
        }
        hunit
    }

    /// Looks up the `user_data` pointer associated with `hunit`.
    pub fn find_unit(&self, hunit: HUnit) -> *mut c_void {
        if hunit == 0 {
            return ptr::null_mut();
        }
        let guard = self.inner.lock().unwrap_or_else(|e| e.into_inner());
        if let Some(entry) = guard.by_hunit.get(&hunit) {
            return entry.user_data as *mut c_void;
        }
        drop(guard);

        // Fallback via host 1010 -> by_hwnd lookup if registered under another wrapper
        let hwnd = host::cwnd::get_hwnd_from_hunit(hunit) as usize;
        if hwnd != 0 {
            let guard = self.inner.lock().unwrap_or_else(|e| e.into_inner());
            if let Some(&mapped_hunit) = guard.by_hwnd.get(&hwnd) {
                if let Some(entry) = guard.by_hunit.get(&mapped_hunit) {
                    return entry.user_data as *mut c_void;
                }
            }
        }
        ptr::null_mut()
    }

    /// Looks up the `user_data` pointer associated with `hwnd`.
    pub fn find_unit_by_hwnd(&self, hwnd: Handle) -> *mut c_void {
        if hwnd.is_null() {
            return ptr::null_mut();
        }
        let guard = self.inner.lock().unwrap_or_else(|e| e.into_inner());
        if let Some(&hunit) = guard.by_hwnd.get(&(hwnd as usize)) {
            if let Some(entry) = guard.by_hunit.get(&hunit) {
                return entry.user_data as *mut c_void;
            }
        }
        ptr::null_mut()
    }

    /// Looks up the `HWND` associated with `hunit`.
    pub fn find_hwnd(&self, hunit: HUnit) -> Handle {
        if hunit == 0 {
            return ptr::null_mut();
        }
        let guard = self.inner.lock().unwrap_or_else(|e| e.into_inner());
        if let Some(entry) = guard.by_hunit.get(&hunit) {
            return entry.hwnd as Handle;
        }
        drop(guard);
        host::cwnd::get_hwnd_from_hunit(hunit)
    }

    /// Looks up the `HUNIT` associated with `(form_id, unit_id)`.
    pub fn find_hunit_by_id(&self, form_id: Dword, unit_id: Dword) -> HUnit {
        if form_id == 0 && unit_id == 0 {
            return 0;
        }
        let guard = self.inner.lock().unwrap_or_else(|e| e.into_inner());
        guard.by_id.get(&(form_id, unit_id)).copied().unwrap_or(0)
    }

    /// Resolves an Easy Language `UnitRef` (`args[0]` in member methods) to its live `HWND`.
    /// Tries host `NRS_GET_AND_CHECK_UNIT_PTR (2007)` / `NRS_GET_UNIT_PTR (2006)` first,
    /// then falls back to the registry's `(form_id, unit_id)` map.
    pub fn resolve_unit_hwnd(&self, unit: UnitRef) -> Handle {
        let hunit_host = {
            let r1 = host::notify(
                NotifySys::NRS_GET_AND_CHECK_UNIT_PTR,
                unit.form_id as usize,
                unit.unit_id as usize,
            );
            if r1 != 0 && r1 != notify_result::ERR {
                r1
            } else {
                let r2 = host::notify(
                    NotifySys::NRS_GET_UNIT_PTR,
                    unit.form_id as usize,
                    unit.unit_id as usize,
                );
                if r2 != 0 && r2 != notify_result::ERR {
                    r2
                } else {
                    0
                }
            }
        };
        if hunit_host != 0 {
            let hwnd = self.find_hwnd(hunit_host);
            if !hwnd.is_null() {
                return hwnd;
            }
        }
        let local_hunit = self.find_hunit_by_id(unit.form_id, unit.unit_id);
        if local_hunit != 0 {
            return self.find_hwnd(local_hunit);
        }
        ptr::null_mut()
    }

    /// Unregisters `hunit` and frees any fallback `WindowHandleBase` owned by the registry.
    pub fn unregister_unit(&self, hunit: HUnit) -> Option<*mut c_void> {
        if hunit == 0 {
            return None;
        }
        let entry = {
            let mut guard = self.inner.lock().unwrap_or_else(|e| e.into_inner());
            let entry = guard.by_hunit.remove(&hunit)?;
            if entry.hwnd != 0 && guard.by_hwnd.get(&entry.hwnd) == Some(&hunit) {
                guard.by_hwnd.remove(&entry.hwnd);
            }
            if (entry.form_id != 0 || entry.unit_id != 0)
                && guard.by_id.get(&(entry.form_id, entry.unit_id)) == Some(&hunit)
            {
                guard.by_id.remove(&(entry.form_id, entry.unit_id));
            }
            entry
        };
        if entry.owned_wrapper != 0 {
            unsafe {
                drop(Box::from_raw(entry.owned_wrapper as *mut WindowHandleBase));
            }
        }
        Some(entry.user_data as *mut c_void)
    }

    /// Unregisters the entry bound to `hwnd` (typically invoked during `WM_NCDESTROY`).
    pub fn unregister_by_hwnd(&self, hwnd: Handle) -> Option<*mut c_void> {
        if hwnd.is_null() {
            return None;
        }
        let hunit = {
            let guard = self.inner.lock().unwrap_or_else(|e| e.into_inner());
            guard.by_hwnd.get(&(hwnd as usize)).copied()
        }?;
        self.unregister_unit(hunit)
    }

    /// Clears all entries and drops any fallback `WindowHandleBase` wrappers owned by the registry.
    pub fn clear_all(&self) {
        let owned: Vec<usize> = {
            let mut guard = self.inner.lock().unwrap_or_else(|e| e.into_inner());
            let list = guard
                .by_hunit
                .values()
                .filter_map(|e| {
                    if e.owned_wrapper != 0 {
                        Some(e.owned_wrapper)
                    } else {
                        None
                    }
                })
                .collect();
            guard.by_hunit.clear();
            guard.by_hwnd.clear();
            guard.by_id.clear();
            list
        };
        for ptr_raw in owned {
            unsafe {
                drop(Box::from_raw(ptr_raw as *mut WindowHandleBase));
            }
        }
    }

    pub fn len(&self) -> usize {
        self.inner
            .lock()
            .unwrap_or_else(|e| e.into_inner())
            .by_hunit
            .len()
    }

    pub fn is_empty(&self) -> bool {
        self.len() == 0
    }
}

static DEFAULT_REGISTRY: OnceLock<UnitRegistry> = OnceLock::new();

/// Returns the default process-wide `UnitRegistry` instance.
#[inline]
pub fn default_registry() -> &'static UnitRegistry {
    DEFAULT_REGISTRY.get_or_init(UnitRegistry::new)
}

#[inline]
pub fn register_unit(hunit: HUnit, hwnd: Handle, user_data: *mut c_void) {
    default_registry().register_unit(hunit, hwnd, user_data);
}

/// Ergonomic wrapper for any Win32 `HWND`: calls host `NotifySys(1007, hwnd, 0)` first
/// (keying `state_ptr` in `default_registry()` by both returned `HUNIT` and `HWND`), and
/// falls back to an owned opaque `WindowHandleBase` if `1007` is unavailable.
#[inline]
pub fn wrap_hwnd_or_fallback(hwnd: Handle, state_ptr: *mut c_void) -> HUnit {
    default_registry().register_with_hwnd(hwnd, state_ptr, 0)
}

/// Same as `wrap_hwnd_or_fallback`, additionally recording `kind_tag` and `(form_id, unit_id)`.
#[inline]
pub fn wrap_hwnd_or_fallback_with_id(
    hwnd: Handle,
    state_ptr: *mut c_void,
    kind_tag: u32,
    form_id: Dword,
    unit_id: Dword,
) -> HUnit {
    default_registry().register_with_hwnd_and_id(hwnd, state_ptr, kind_tag, form_id, unit_id)
}

#[inline]
pub fn find_unit(hunit: HUnit) -> *mut c_void {
    default_registry().find_unit(hunit)
}

#[inline]
pub fn resolve_unit_hwnd(unit: UnitRef) -> Handle {
    default_registry().resolve_unit_hwnd(unit)
}

#[inline]
pub fn unregister_unit(hunit: HUnit) -> Option<*mut c_void> {
    default_registry().unregister_unit(hunit)
}

#[inline]
pub fn clear_all() {
    default_registry().clear_all();
}
