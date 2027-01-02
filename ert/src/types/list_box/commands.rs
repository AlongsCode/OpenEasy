//! `ListBox` 成员命令实现与 Win32 `*W` 文本读取辅助函数（其中 11 项供 `ChkListBox` 复用）。

#[cfg(windows)]
use core::ptr;

use edk::abi::*;

#[cfg(windows)]
use crate::runtime::ui_common::{self, w32};
#[cfg(windows)]
use crate::runtime::ui_host;

#[cfg(windows)]
use super::{
    LBS_EXTENDEDSEL, LBS_MULTIPLESEL, LB_ADDSTRING, LB_DELETESTRING, LB_ERR, LB_GETCARETINDEX,
    LB_GETCOUNT, LB_GETCURSEL, LB_GETITEMDATA, LB_GETSEL, LB_GETSELCOUNT, LB_GETTEXT,
    LB_GETTEXTLEN, LB_GETTOPINDEX, LB_INSERTSTRING, LB_RESETCONTENT, LB_SELECTSTRING,
    LB_SETCARETINDEX, LB_SETCURSEL, LB_SETITEMDATA, LB_SETSEL, LB_SETTOPINDEX,
};

#[cfg(windows)]
pub(crate) unsafe fn read_lb_text_utf8(hwnd: Handle, idx: i32) -> String {
    if hwnd.is_null() || idx < 0 {
        return String::new();
    }
    let len = w32::SendMessageW(hwnd, LB_GETTEXTLEN, idx as usize, 0);
    if len == LB_ERR || len <= 0 {
        return String::new();
    }
    let mut buf = vec![0u16; (len as usize) + 1];
    let got = w32::SendMessageW(hwnd, LB_GETTEXT, idx as usize, buf.as_mut_ptr() as isize);
    if got == LB_ERR || got <= 0 {
        return String::new();
    }
    edk::ui::from_wide(&buf[..got as usize])
}

#[cfg(windows)]
pub(crate) fn resolve_unit_ref_hwnd(unit: UnitRef) -> Handle {
    let h = ui_host::resolve_unit_hwnd(unit.form_id, unit.unit_id, true);
    if !h.is_null() {
        return h;
    }
    #[cfg(target_pointer_width = "64")]
    let raw = (((unit.unit_id as u64) << 32) | (unit.form_id as u64)) as usize as Handle;
    #[cfg(target_pointer_width = "32")]
    let raw = (unit.form_id as usize) as Handle;
    if !raw.is_null()
        && ui_host::find_hunit_by_hwnd(raw) != 0
        && unsafe { w32::IsWindow(raw) } != 0
    {
        return raw;
    }
    ptr::null_mut()
}

pub(crate) fn lb_get_top_index(unit: UnitRef) -> i32 {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        if !hwnd.is_null() {
            unsafe { w32::SendMessageW(hwnd, LB_GETTOPINDEX, 0, 0) as i32 }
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

pub(crate) fn lb_set_top_index(unit: UnitRef, idx: i32) -> bool {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        !hwnd.is_null()
            && unsafe {
                w32::SendMessageW(hwnd, LB_SETTOPINDEX, idx as isize as usize, 0) != LB_ERR
            }
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, idx);
        false
    }
}

pub(crate) fn lb_get_count(unit: UnitRef) -> i32 {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        if !hwnd.is_null() {
            unsafe { w32::SendMessageW(hwnd, LB_GETCOUNT, 0, 0) as i32 }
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

pub(crate) fn lb_get_item_data(unit: UnitRef, idx: i32) -> i32 {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        if !hwnd.is_null() && idx >= 0 {
            let cnt = unsafe { w32::SendMessageW(hwnd, LB_GETCOUNT, 0, 0) as i32 };
            if idx < cnt {
                return unsafe { w32::SendMessageW(hwnd, LB_GETITEMDATA, idx as usize, 0) as i32 };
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

pub(crate) fn lb_set_item_data(unit: UnitRef, idx: i32, data: i32) -> bool {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        !hwnd.is_null()
            && unsafe {
                w32::SendMessageW(hwnd, LB_SETITEMDATA, idx as isize as usize, data as isize)
                    != LB_ERR
            }
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, idx, data);
        false
    }
}

pub(crate) fn lb_get_item_text(unit: UnitRef, idx: i32) -> String {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        if !hwnd.is_null() && idx >= 0 {
            let cnt = unsafe { w32::SendMessageW(hwnd, LB_GETCOUNT, 0, 0) as i32 };
            if idx < cnt {
                return unsafe { read_lb_text_utf8(hwnd, idx) };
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

pub(crate) fn lb_set_item_text(unit: UnitRef, idx: i32, text: &str) -> bool {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        if hwnd.is_null() || idx < 0 {
            return false;
        }
        unsafe {
            let cnt = w32::SendMessageW(hwnd, LB_GETCOUNT, 0, 0) as i32;
            if idx >= cnt {
                return false;
            }
            let cur_sel = w32::SendMessageW(hwnd, LB_GETCURSEL, 0, 0);
            let top_idx = w32::SendMessageW(hwnd, LB_GETTOPINDEX, 0, 0);
            let caret_idx = w32::SendMessageW(hwnd, LB_GETCARETINDEX, 0, 0);
            let str_old = read_lb_text_utf8(hwnd, idx);
            if text != str_old {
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
                    w32::SendMessageW(hwnd, LB_SETITEMDATA, new_idx as usize, item_data);
                }
                if cur_sel != LB_ERR {
                    w32::SendMessageW(hwnd, LB_SETCURSEL, cur_sel as usize, 0);
                }
                if top_idx != LB_ERR {
                    w32::SendMessageW(hwnd, LB_SETTOPINDEX, top_idx as usize, 0);
                }
                if caret_idx != LB_ERR {
                    w32::SendMessageW(hwnd, LB_SETCARETINDEX, caret_idx as usize, 1);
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

pub(crate) fn lb_get_sel_count(unit: UnitRef) -> i32 {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        if hwnd.is_null() {
            return 0;
        }
        let st = unsafe { ui_common::get_window_style(hwnd) };
        if (st & (LBS_MULTIPLESEL | LBS_EXTENDEDSEL)) != 0 {
            let cnt = unsafe { w32::SendMessageW(hwnd, LB_GETSELCOUNT, 0, 0) };
            if cnt == LB_ERR { 0 } else { cnt as i32 }
        } else if unsafe { w32::SendMessageW(hwnd, LB_GETCURSEL, 0, 0) } != LB_ERR {
            1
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

pub(crate) fn lb_get_sel_items(unit: UnitRef) -> Vec<i32> {
    let mut items = Vec::new();
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        if !hwnd.is_null() {
            unsafe {
                let st = ui_common::get_window_style(hwnd);
                if (st & (LBS_MULTIPLESEL | LBS_EXTENDEDSEL)) != 0 {
                    let cnt = w32::SendMessageW(hwnd, LB_GETCOUNT, 0, 0);
                    for i in 0..cnt {
                        if w32::SendMessageW(hwnd, LB_GETSEL, i as usize, 0) > 0 {
                            items.push(i as i32);
                        }
                    }
                } else {
                    let sel = w32::SendMessageW(hwnd, LB_GETCURSEL, 0, 0);
                    if sel != LB_ERR {
                        items.push(sel as i32);
                    }
                }
            }
        }
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
    }
    items
}

pub(crate) fn lb_is_selected(unit: UnitRef, idx: i32) -> bool {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        if !hwnd.is_null() && idx >= 0 {
            unsafe {
                let cnt = w32::SendMessageW(hwnd, LB_GETCOUNT, 0, 0) as i32;
                idx < cnt && w32::SendMessageW(hwnd, LB_GETSEL, idx as usize, 0) > 0
            }
        } else {
            false
        }
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, idx);
        false
    }
}

pub(crate) fn lb_select(unit: UnitRef, idx: i32, sel: Option<bool>) -> bool {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        if hwnd.is_null() || idx < 0 {
            return false;
        }
        unsafe {
            let cnt = w32::SendMessageW(hwnd, LB_GETCOUNT, 0, 0) as i32;
            if idx >= cnt {
                return false;
            }
            let b_sel = sel.unwrap_or(true);
            let st = ui_common::get_window_style(hwnd);
            let r = if (st & (LBS_MULTIPLESEL | LBS_EXTENDEDSEL)) != 0 {
                w32::SendMessageW(hwnd, LB_SETSEL, if b_sel { 1 } else { 0 }, idx as isize)
            } else {
                let w = if b_sel { idx as usize } else { (-1isize) as usize };
                w32::SendMessageW(hwnd, LB_SETCURSEL, w, 0)
            };
            r != LB_ERR
        }
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, idx, sel);
        false
    }
}

pub(crate) fn lb_get_caret_index(unit: UnitRef) -> i32 {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        if !hwnd.is_null() {
            unsafe { w32::SendMessageW(hwnd, LB_GETCARETINDEX, 0, 0) as i32 }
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

pub(crate) fn lb_set_caret_index(unit: UnitRef, idx: i32) -> bool {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        if hwnd.is_null() {
            return false;
        }
        unsafe {
            let st = ui_common::get_window_style(hwnd);
            let r = if (st & (LBS_MULTIPLESEL | LBS_EXTENDEDSEL)) != 0 {
                w32::SendMessageW(hwnd, LB_SETCARETINDEX, idx as isize as usize, 1)
            } else {
                w32::SendMessageW(hwnd, LB_SETCURSEL, idx as isize as usize, 0)
            };
            r != LB_ERR
        }
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, idx);
        false
    }
}

pub(crate) fn lb_add_string(unit: UnitRef, text: &str, data: Option<i32>) -> i32 {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        if hwnd.is_null() {
            return -1;
        }
        let wtxt = edk::ui::to_wide_nul(text);
        let idx = unsafe { w32::SendMessageW(hwnd, LB_ADDSTRING, 0, wtxt.as_ptr() as isize) };
        if idx >= 0 {
            let val = data.unwrap_or(0) as isize;
            unsafe {
                w32::SendMessageW(hwnd, LB_SETITEMDATA, idx as usize, val);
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

pub(crate) fn lb_insert_string(unit: UnitRef, pos: i32, text: &str, data: Option<i32>) -> i32 {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        if hwnd.is_null() || pos < 0 {
            return -1;
        }
        let wtxt = edk::ui::to_wide_nul(text);
        let idx = unsafe {
            w32::SendMessageW(hwnd, LB_INSERTSTRING, pos as usize, wtxt.as_ptr() as isize)
        };
        if idx >= 0 {
            let val = data.unwrap_or(0) as isize;
            unsafe {
                w32::SendMessageW(hwnd, LB_SETITEMDATA, idx as usize, val);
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

pub(crate) fn lb_delete_string(unit: UnitRef, idx: i32) -> bool {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        !hwnd.is_null()
            && unsafe {
                w32::SendMessageW(hwnd, LB_DELETESTRING, idx as isize as usize, 0) != LB_ERR
            }
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, idx);
        false
    }
}

pub(crate) fn lb_clear(unit: UnitRef) {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        if !hwnd.is_null() {
            unsafe {
                w32::SendMessageW(hwnd, LB_RESETCONTENT, 0, 0);
            }
        }
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
    }
}

pub(crate) fn lb_sel_item(unit: UnitRef, text: &str) -> i32 {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        if hwnd.is_null() {
            return -1;
        }
        let st = unsafe { ui_common::get_window_style(hwnd) };
        if (st & (LBS_MULTIPLESEL | LBS_EXTENDEDSEL)) != 0 {
            return -1;
        }
        let wtxt = edk::ui::to_wide_nul(text);
        unsafe {
            w32::SendMessageW(
                hwnd,
                LB_SELECTSTRING,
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
