//! `ComboBox` 成员命令实现（slots 234..245）。

use edk::abi::*;

#[cfg(windows)]
use crate::runtime::ui_common::w32;
#[cfg(windows)]
use crate::types::list_box::resolve_unit_ref_hwnd;

#[cfg(windows)]
use super::{
    CB_ADDSTRING, CB_DELETESTRING, CB_ERR, CB_GETCOUNT, CB_GETCURSEL, CB_GETITEMDATA, CB_GETLBTEXT,
    CB_GETLBTEXTLEN, CB_GETTOPINDEX, CB_INSERTSTRING, CB_RESETCONTENT, CB_SELECTSTRING,
    CB_SETCURSEL, CB_SETITEMDATA, CB_SETTOPINDEX,
};

#[cfg(windows)]
unsafe fn read_cb_text_utf8(hwnd: Handle, idx: i32) -> String {
    if hwnd.is_null() || idx < 0 {
        return String::new();
    }
    let len = w32::SendMessageW(hwnd, CB_GETLBTEXTLEN, idx as usize, 0);
    if len == CB_ERR || len <= 0 {
        return String::new();
    }
    let mut buf = vec![0u16; (len as usize) + 1];
    let got = w32::SendMessageW(hwnd, CB_GETLBTEXT, idx as usize, buf.as_mut_ptr() as isize);
    if got == CB_ERR || got <= 0 {
        return String::new();
    }
    edk::ui::from_wide(&buf[..got as usize])
}

pub(crate) fn cb_get_top_index(unit: UnitRef) -> i32 {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        if !hwnd.is_null() {
            unsafe { w32::SendMessageW(hwnd, CB_GETTOPINDEX, 0, 0) as i32 }
        } else {
            -1
        }
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
        -1
    }
}

pub(crate) fn cb_set_top_index(unit: UnitRef, idx: i32) -> bool {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        !hwnd.is_null()
            && unsafe {
                w32::SendMessageW(hwnd, CB_SETTOPINDEX, idx as isize as usize, 0) != CB_ERR
            }
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, idx);
        false
    }
}

pub(crate) fn cb_get_count(unit: UnitRef) -> i32 {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        if !hwnd.is_null() {
            unsafe { w32::SendMessageW(hwnd, CB_GETCOUNT, 0, 0) as i32 }
        } else {
            0
        }
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
        0
    }
}

pub(crate) fn cb_get_item_data(unit: UnitRef, idx: i32) -> i32 {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        if !hwnd.is_null() && idx >= 0 {
            let cnt = unsafe { w32::SendMessageW(hwnd, CB_GETCOUNT, 0, 0) as i32 };
            if idx < cnt {
                return unsafe { w32::SendMessageW(hwnd, CB_GETITEMDATA, idx as usize, 0) as i32 };
            }
        }
        -1
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, idx);
        -1
    }
}

pub(crate) fn cb_set_item_data(unit: UnitRef, idx: i32, data: i32) -> bool {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        !hwnd.is_null()
            && unsafe {
                w32::SendMessageW(hwnd, CB_SETITEMDATA, idx as isize as usize, data as isize)
                    != CB_ERR
            }
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, idx, data);
        false
    }
}

pub(crate) fn cb_get_item_text(unit: UnitRef, idx: i32) -> String {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        if !hwnd.is_null() && idx >= 0 {
            let cnt = unsafe { w32::SendMessageW(hwnd, CB_GETCOUNT, 0, 0) as i32 };
            if idx < cnt {
                return unsafe { read_cb_text_utf8(hwnd, idx) };
            }
        }
        String::new()
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, idx);
        String::new()
    }
}

pub(crate) fn cb_set_item_text(unit: UnitRef, idx: i32, text: &str) -> bool {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        if hwnd.is_null() || idx < 0 {
            return false;
        }
        unsafe {
            let cnt = w32::SendMessageW(hwnd, CB_GETCOUNT, 0, 0) as i32;
            if idx >= cnt {
                return false;
            }
            let cur_sel = w32::SendMessageW(hwnd, CB_GETCURSEL, 0, 0);
            let str_old = read_cb_text_utf8(hwnd, idx);
            if text != str_old {
                let item_data = w32::SendMessageW(hwnd, CB_GETITEMDATA, idx as usize, 0);
                w32::SendMessageW(hwnd, CB_DELETESTRING, idx as usize, 0);
                let wnew = edk::ui::to_wide_nul(text);
                let new_idx = w32::SendMessageW(
                    hwnd,
                    CB_INSERTSTRING,
                    idx as usize,
                    wnew.as_ptr() as isize,
                );
                if new_idx >= 0 {
                    w32::SendMessageW(hwnd, CB_SETITEMDATA, new_idx as usize, item_data);
                }
                if cur_sel != CB_ERR {
                    w32::SendMessageW(hwnd, CB_SETCURSEL, cur_sel as usize, 0);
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

pub(crate) fn cb_add_string(unit: UnitRef, text: &str, data: Option<i32>) -> i32 {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        if hwnd.is_null() {
            return -1;
        }
        let wtxt = edk::ui::to_wide_nul(text);
        let idx = unsafe { w32::SendMessageW(hwnd, CB_ADDSTRING, 0, wtxt.as_ptr() as isize) };
        if idx >= 0 {
            let val = data.unwrap_or(0) as isize;
            unsafe {
                w32::SendMessageW(hwnd, CB_SETITEMDATA, idx as usize, val);
            }
            idx as i32
        } else {
            -1
        }
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, text, data);
        -1
    }
}

pub(crate) fn cb_insert_string(unit: UnitRef, pos: i32, text: &str, data: Option<i32>) -> i32 {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        if hwnd.is_null() || pos < 0 {
            return -1;
        }
        let wtxt = edk::ui::to_wide_nul(text);
        let idx = unsafe {
            w32::SendMessageW(hwnd, CB_INSERTSTRING, pos as usize, wtxt.as_ptr() as isize)
        };
        if idx >= 0 {
            let val = data.unwrap_or(0) as isize;
            unsafe {
                w32::SendMessageW(hwnd, CB_SETITEMDATA, idx as usize, val);
            }
            idx as i32
        } else {
            -1
        }
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, pos, text, data);
        -1
    }
}

pub(crate) fn cb_delete_string(unit: UnitRef, idx: i32) -> bool {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        !hwnd.is_null()
            && unsafe {
                w32::SendMessageW(hwnd, CB_DELETESTRING, idx as isize as usize, 0) != CB_ERR
            }
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, idx);
        false
    }
}

pub(crate) fn cb_clear(unit: UnitRef) {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        if !hwnd.is_null() {
            unsafe {
                w32::SendMessageW(hwnd, CB_RESETCONTENT, 0, 0);
            }
        }
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
    }
}

pub(crate) fn cb_sel_item(unit: UnitRef, text: &str) -> i32 {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        if hwnd.is_null() {
            return -1;
        }
        let wtxt = edk::ui::to_wide_nul(text);
        unsafe {
            w32::SendMessageW(
                hwnd,
                CB_SELECTSTRING,
                (-1isize) as usize,
                wtxt.as_ptr() as isize,
            ) as i32
        }
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, text);
        -1
    }
}
