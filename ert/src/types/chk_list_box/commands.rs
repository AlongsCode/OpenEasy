//! `ChkListBox` 专属成员命令实现（其余 11 项复用 `list_box`）。

use edk::abi::*;

#[cfg(windows)]
use crate::runtime::ui_common::w32;
#[cfg(windows)]
use crate::runtime::ui_host;
#[cfg(windows)]
use crate::types::list_box::{
    read_lb_text_utf8, LB_DELETESTRING, LB_ERR, LB_GETCOUNT, LB_GETCURSEL, LB_GETITEMDATA,
    LB_INSERTSTRING, LB_SETCURSEL, LB_SETITEMDATA,
};

#[cfg(windows)]
use super::state::ChkListBoxState;
#[cfg(windows)]
use super::KIND_TAG_CHK_LIST_BOX;

#[cfg(windows)]
unsafe fn resolve_chk_state_ptr(unit: UnitRef) -> *mut ChkListBoxState {
    let mut hunit = ui_host::resolve_unit_handle(unit.form_id, unit.unit_id, true);
    if hunit == 0 {
        #[cfg(target_pointer_width = "64")]
        let raw = (((unit.unit_id as u64) << 32) | (unit.form_id as u64)) as usize as Handle;
        #[cfg(target_pointer_width = "32")]
        let raw = (unit.form_id as usize) as Handle;
        if !raw.is_null() && w32::IsWindow(raw) != 0 {
            hunit = ui_host::find_hunit_by_hwnd(raw);
        }
    }
    ui_host::find_unit_state_ptr(hunit, KIND_TAG_CHK_LIST_BOX) as *mut ChkListBoxState
}

pub(crate) fn clb_set_item_text(unit: UnitRef, idx: i32, text: &str) -> bool {
    #[cfg(windows)]
    {
        let state_ptr = unsafe { resolve_chk_state_ptr(unit) };
        if state_ptr.is_null() || idx < 0 {
            return false;
        }
        unsafe {
            let hwnd = (*state_ptr).hwnd;
            if hwnd.is_null() || w32::IsWindow(hwnd) == 0 {
                return false;
            }
            let cnt = w32::SendMessageW(hwnd, LB_GETCOUNT, 0, 0) as i32;
            if idx >= cnt {
                return false;
            }
            let cur_sel = w32::SendMessageW(hwnd, LB_GETCURSEL, 0, 0);
            let str_old = read_lb_text_utf8(hwnd, idx);
            if text != str_old {
                (*state_ptr).sync_states_size();
                let was_enabled = (*state_ptr).is_enabled(idx);
                let was_checked = (*state_ptr).is_checked(idx);
                let item_data = w32::SendMessageW(hwnd, LB_GETITEMDATA, idx as usize, 0);
                w32::SendMessageW(hwnd, LB_DELETESTRING, idx as usize, 0);
                let wnew = edk::ui::to_wide_nul(text);
                let new_idx = w32::SendMessageW(
                    hwnd,
                    LB_INSERTSTRING,
                    idx as usize,
                    wnew.as_ptr() as isize,
                );
                if new_idx >= 0 {
                    (*state_ptr).set_enabled(new_idx as i32, was_enabled);
                    (*state_ptr).set_check(new_idx as i32, was_checked);
                    w32::SendMessageW(hwnd, LB_SETITEMDATA, new_idx as usize, item_data);
                }
                if cur_sel != LB_ERR {
                    w32::SendMessageW(hwnd, LB_SETCURSEL, cur_sel as usize, 0);
                }
            }
        }
        true
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, idx, text);
        false
    }
}

pub(crate) fn clb_is_checked(unit: UnitRef, idx: i32) -> bool {
    #[cfg(windows)]
    {
        let state_ptr = unsafe { resolve_chk_state_ptr(unit) };
        if !state_ptr.is_null() && idx >= 0 {
            unsafe {
                let hwnd = (*state_ptr).hwnd;
                if !hwnd.is_null() && w32::IsWindow(hwnd) != 0 {
                    let cnt = w32::SendMessageW(hwnd, LB_GETCOUNT, 0, 0) as i32;
                    (*state_ptr).sync_states_size();
                    return idx < cnt && (*state_ptr).is_checked(idx);
                }
            }
        }
        false
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, idx);
        false
    }
}

pub(crate) fn clb_set_check(unit: UnitRef, idx: i32, check: Option<bool>) -> bool {
    #[cfg(windows)]
    {
        let state_ptr = unsafe { resolve_chk_state_ptr(unit) };
        if !state_ptr.is_null() && idx >= 0 {
            unsafe {
                let hwnd = (*state_ptr).hwnd;
                if !hwnd.is_null() && w32::IsWindow(hwnd) != 0 {
                    let cnt = w32::SendMessageW(hwnd, LB_GETCOUNT, 0, 0) as i32;
                    if idx < cnt {
                        (*state_ptr).set_check(idx, check.unwrap_or(true));
                        return true;
                    }
                }
            }
        }
        false
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, idx, check);
        false
    }
}

pub(crate) fn clb_is_enabled(unit: UnitRef, idx: i32) -> bool {
    #[cfg(windows)]
    {
        let state_ptr = unsafe { resolve_chk_state_ptr(unit) };
        if !state_ptr.is_null() && idx >= 0 {
            unsafe {
                let hwnd = (*state_ptr).hwnd;
                if !hwnd.is_null() && w32::IsWindow(hwnd) != 0 {
                    let cnt = w32::SendMessageW(hwnd, LB_GETCOUNT, 0, 0) as i32;
                    (*state_ptr).sync_states_size();
                    return idx < cnt && (*state_ptr).is_enabled(idx);
                }
            }
        }
        false
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, idx);
        false
    }
}

pub(crate) fn clb_enable(unit: UnitRef, idx: i32, enable: Option<bool>) -> bool {
    #[cfg(windows)]
    {
        let state_ptr = unsafe { resolve_chk_state_ptr(unit) };
        if !state_ptr.is_null() && idx >= 0 {
            unsafe {
                let hwnd = (*state_ptr).hwnd;
                if !hwnd.is_null() && w32::IsWindow(hwnd) != 0 {
                    let cnt = w32::SendMessageW(hwnd, LB_GETCOUNT, 0, 0) as i32;
                    if idx < cnt {
                        (*state_ptr).set_enabled(idx, enable.unwrap_or(true));
                        return true;
                    }
                }
            }
        }
        false
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, idx, enable);
        false
    }
}
