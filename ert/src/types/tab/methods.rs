#[cfg(windows)]
use core::ptr;

#[cfg(windows)]
use edk::abi::Handle;
use edk::abi::UnitRef;

#[cfg(windows)]
use crate::runtime::ui_common::w32;
#[cfg(windows)]
use crate::runtime::ui_host;

#[cfg(windows)]
use super::state::TabState;
#[cfg(windows)]
use super::{tab_w32, TAB_KIND_TAG};

// Member Method Helpers (`230: 取子夹数目`, `231: 取子夹名称`, `232: 置子夹名称`)

#[cfg(windows)]
unsafe fn with_tab_state<R>(unit: UnitRef, f: impl FnOnce(&mut TabState) -> R) -> Option<R> {
    let hunit = ui_host::resolve_unit_handle(unit.form_id, unit.unit_id, true);
    if hunit != 0 {
        return ui_host::with_unit_state::<TabState, R>(hunit, TAB_KIND_TAG, f);
    }
    // Also support callers passing a raw HWND packed into the UnitRef slot.
    #[cfg(target_pointer_width = "64")]
    let raw_hwnd = ((unit.form_id as usize) | ((unit.unit_id as usize) << 32)) as Handle;
    #[cfg(target_pointer_width = "32")]
    let raw_hwnd = (unit.form_id as usize) as Handle;
    if !raw_hwnd.is_null() && w32::IsWindow(raw_hwnd) != 0 {
        let h2 = ui_host::find_hunit_by_hwnd(raw_hwnd);
        if h2 != 0 {
            return ui_host::with_unit_state::<TabState, R>(h2, TAB_KIND_TAG, f);
        }
    }
    None
}

pub(crate) fn tab_get_count(unit: UnitRef) -> i32 {
    #[cfg(windows)]
    unsafe {
        with_tab_state(unit, |st| st.props.captions.len() as i32).unwrap_or(0)
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
        0
    }
}

pub(crate) fn tab_get_name(unit: UnitRef, index_1based: i32) -> String {
    #[cfg(windows)]
    unsafe {
        with_tab_state(unit, |st| {
            let idx = index_1based - 1;
            if idx >= 0 && (idx as usize) < st.props.captions.len() {
                st.props.captions[idx as usize].clone()
            } else {
                String::new()
            }
        })
        .unwrap_or_default()
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, index_1based);
        String::new()
    }
}

pub(crate) fn tab_set_name(unit: UnitRef, index_1based: i32, name: &str) -> bool {
    #[cfg(windows)]
    unsafe {
        with_tab_state(unit, |st| {
            let idx = index_1based - 1;
            if idx < 0 || (idx as usize) >= st.props.captions.len() {
                return false;
            }
            st.props.captions[idx as usize] = name.to_owned();
            if st.is_native_tab() && !st.hwnd.is_null() && w32::IsWindow(st.hwnd) != 0 {
                let mut wname = edk::ui::to_wide_nul(name);
                let item = tab_w32::TCITEMW {
                    mask: tab_w32::TCIF_TEXT,
                    pszText: wname.as_mut_ptr(),
                    ..Default::default()
                };
                let ok = w32::SendMessageW(
                    st.hwnd,
                    tab_w32::TCM_SETITEMW,
                    idx as usize,
                    (&item as *const tab_w32::TCITEMW) as isize,
                );
                if ok == 0 {
                    return false;
                }
                w32::InvalidateRect(st.hwnd, ptr::null(), 0);
            }
            true
        })
        .unwrap_or(false)
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, index_1based, name);
        false
    }
}
