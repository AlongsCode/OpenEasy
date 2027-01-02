use core::ffi::c_void;
use core::ptr;

use edk::abi::MDataInf;

use crate::runtime::ui_common::w32;

use super::checklist::{
    draw_checklist_item, init_dialog_session, on_measure_item, pop_pending_check_ids,
    push_pending_check_ids, remove_dialog_session, session_callback, session_is_modal,
    DlgLaunchSpec, DlgUserCallback, Handle,
};
use super::model::{arg_ptr_usize, ensure_obj, extract_slot};

// Win32 原生对话框执行引擎（DialogBoxIndirectParamW / CreateDialogIndirectParamW）

type DlgProc = unsafe extern "system" fn(Handle, u32, usize, isize) -> isize;

#[link(name = "user32")]
extern "system" {
    fn DialogBoxIndirectParamW(
        hinstance: Handle,
        template: *const c_void,
        parent: Handle,
        dlg_proc: Option<DlgProc>,
        init_param: isize,
    ) -> isize;
    fn CreateDialogIndirectParamW(
        hinstance: Handle,
        template: *const c_void,
        parent: Handle,
        dlg_proc: Option<DlgProc>,
        init_param: isize,
    ) -> Handle;
    fn EndDialog(hdlg: Handle, result: isize) -> i32;
    fn GetDlgItem(hdlg: Handle, id: i32) -> Handle;
    fn GetDlgItemTextW(hdlg: Handle, id: i32, buf: *mut u16, max_count: i32) -> u32;
    fn SetDlgItemTextW(hdlg: Handle, id: i32, text: *const u16) -> i32;
    fn GetWindowTextLengthW(hwnd: Handle) -> i32;
    fn GetActiveWindow() -> Handle;
    fn ShowWindow(hwnd: Handle, cmd: i32) -> i32;
}

const WM_INITDIALOG: u32 = 0x0110;
const WM_MEASUREITEM: u32 = 0x002C;
const WM_DRAWITEM: u32 = 0x002B;
const WM_COMMAND: u32 = 0x0111;
const WM_CLOSE: u32 = 0x0010;
const WM_NCDESTROY: u32 = 0x0082;

unsafe extern "system" fn dlg_trampoline(
    hdlg: Handle,
    msg: u32,
    wparam: usize,
    lparam: isize,
) -> isize {
    let key = hdlg as usize;

    if msg == WM_MEASUREITEM && lparam != 0 {
        return on_measure_item(key, lparam);
    }

    if msg == WM_INITDIALOG {
        if lparam != 0 {
            let spec = Box::from_raw(lparam as *mut DlgLaunchSpec);
            let (cb, udata) = init_dialog_session(hdlg, spec);
            if let Some(f) = cb {
                let r = f(key, msg, wparam, lparam, udata);
                return if r != 0 { r as isize } else { 1 };
            }
            return 1;
        }
        return 1;
    }

    if msg == WM_DRAWITEM && lparam != 0 {
        let dis = &*(lparam as *const w32::DRAWITEMSTRUCT);
        if draw_checklist_item(key, dis) {
            return 1;
        }
    }

    let (cb, udata) = session_callback(key);

    if msg == WM_NCDESTROY {
        if let Some(f) = cb {
            let _ = f(key, msg, wparam, lparam, udata);
        }
        remove_dialog_session(key);
        return 0;
    }

    if let Some(f) = cb {
        let r = f(key, msg, wparam, lparam, udata);
        if r != 0 {
            return r as isize;
        }
    }

    // 默认处理 Esc / 关闭按钮 / 取消(IDCANCEL=2)
    if msg == WM_CLOSE {
        end_dialog_hwnd(hdlg, 2);
        return 1;
    }
    if msg == WM_COMMAND && (wparam & 0xFFFF) == 2 && ((wparam >> 16) & 0xFFFF) == 0 {
        end_dialog_hwnd(hdlg, 2);
        return 1;
    }
    0
}

pub fn end_dialog_hwnd(hdlg: Handle, result: i32) -> bool {
    if hdlg.is_null() {
        return false;
    }
    let is_modal = session_is_modal(hdlg as usize);
    unsafe {
        if is_modal {
            EndDialog(hdlg, result as isize) != 0
        } else {
            w32::DestroyWindow(hdlg) != 0
        }
    }
}

fn resolve_parent(arg: Option<&MDataInf>) -> Handle {
    let mut h = crate::runtime::file_io::sys::resolve_parent_hwnd(arg);
    if h.is_null() {
        if let Some(a) = arg {
            let raw = unsafe { arg_ptr_usize(Some(a)) };
            if raw != 0 {
                h = raw as Handle;
            }
        }
    }
    if h.is_null() {
        h = unsafe { GetActiveWindow() };
    }
    h
}

pub fn do_modal(args: &[MDataInf]) -> i32 {
    let Some(data) = args
        .first()
        .and_then(|a| unsafe { ensure_obj(extract_slot(a)) })
    else {
        return -1;
    };
    let (tpl_bytes, check_ids) = {
        let st = data.lock().unwrap_or_else(|e| e.into_inner());
        (st.to_bytes(), st.check_list_ids.clone())
    };
    if tpl_bytes.len() < 18 {
        return -1;
    }
    let parent = resolve_parent(args.get(1));
    let cb_addr = unsafe { arg_ptr_usize(args.get(2)) };
    let user_data = unsafe { arg_ptr_usize(args.get(3)) } as isize;
    let callback = if cb_addr != 0 {
        Some(unsafe { core::mem::transmute::<usize, DlgUserCallback>(cb_addr) })
    } else {
        None
    };
    let spec = Box::new(DlgLaunchSpec {
        callback,
        user_data,
        is_modal: true,
        check_list_ids: check_ids.clone(),
    });
    push_pending_check_ids(check_ids);
    let hinst = unsafe { w32::GetModuleHandleW(ptr::null()) };
    let res = unsafe {
        DialogBoxIndirectParamW(
            hinst,
            tpl_bytes.as_ptr() as *const c_void,
            parent,
            Some(dlg_trampoline),
            Box::into_raw(spec) as isize,
        )
    };
    pop_pending_check_ids();
    res as i32
}

pub fn create_modeless(args: &[MDataInf]) -> usize {
    let Some(data) = args
        .first()
        .and_then(|a| unsafe { ensure_obj(extract_slot(a)) })
    else {
        return 0;
    };
    let (tpl_bytes, check_ids) = {
        let st = data.lock().unwrap_or_else(|e| e.into_inner());
        (st.to_bytes(), st.check_list_ids.clone())
    };
    if tpl_bytes.len() < 18 {
        return 0;
    }
    let parent = resolve_parent(args.get(1));
    let cb_addr = unsafe { arg_ptr_usize(args.get(2)) };
    let user_data = unsafe { arg_ptr_usize(args.get(3)) } as isize;
    let callback = if cb_addr != 0 {
        Some(unsafe { core::mem::transmute::<usize, DlgUserCallback>(cb_addr) })
    } else {
        None
    };
    let spec = Box::new(DlgLaunchSpec {
        callback,
        user_data,
        is_modal: false,
        check_list_ids: check_ids.clone(),
    });
    push_pending_check_ids(check_ids);
    let hinst = unsafe { w32::GetModuleHandleW(ptr::null()) };
    let hdlg = unsafe {
        CreateDialogIndirectParamW(
            hinst,
            tpl_bytes.as_ptr() as *const c_void,
            parent,
            Some(dlg_trampoline),
            Box::into_raw(spec) as isize,
        )
    };
    pop_pending_check_ids();
    if !hdlg.is_null() {
        unsafe {
            ShowWindow(hdlg, 5); // SW_SHOW
        }
    }
    hdlg as usize
}

pub fn get_item(hdlg: usize, id: i32) -> usize {
    if hdlg == 0 {
        return 0;
    }
    unsafe { GetDlgItem(hdlg as Handle, id) as usize }
}

pub fn get_item_text(hdlg: usize, id: i32) -> String {
    if hdlg == 0 {
        return String::new();
    }
    unsafe {
        let hctrl = GetDlgItem(hdlg as Handle, id);
        if hctrl.is_null() {
            return String::new();
        }
        let len = GetWindowTextLengthW(hctrl);
        if len <= 0 {
            return String::new();
        }
        let mut buf = vec![0u16; (len as usize) + 2];
        let got = GetDlgItemTextW(hdlg as Handle, id, buf.as_mut_ptr(), buf.len() as i32);
        String::from_utf16_lossy(&buf[..got as usize])
    }
}

pub fn set_item_text(hdlg: usize, id: i32, text: &str) -> bool {
    if hdlg == 0 {
        return false;
    }
    let wide = edk::ui::to_wide_nul(text);
    unsafe { SetDlgItemTextW(hdlg as Handle, id, wide.as_ptr()) != 0 }
}
