use core::cell::RefCell;
use core::ffi::c_void;
use core::ptr;
use std::collections::{HashMap, HashSet};
use std::sync::{Mutex, OnceLock};

use crate::runtime::ui_common::w32;

use super::dialog::get_item;
use super::LBN_CHKCHANGE;

pub(super) type Handle = *mut c_void;
pub(super) type DlgUserCallback = unsafe extern "system" fn(usize, u32, usize, isize, isize) -> i32;
type WndProc = unsafe extern "system" fn(Handle, u32, usize, isize) -> isize;

const GWLP_WNDPROC: i32 = -4;

#[repr(C)]
struct MEASUREITEMSTRUCT {
    ctl_type: u32,
    ctl_id: u32,
    item_id: u32,
    item_width: u32,
    item_height: u32,
    item_data: usize,
}

#[link(name = "user32")]
extern "system" {
    fn DrawFrameControl(hdc: Handle, lprc: *mut w32::RECT, u_type: u32, u_state: u32) -> i32;
    fn DrawFocusRect(hdc: Handle, lprc: *const w32::RECT) -> i32;
    fn CallWindowProcW(prev: WndProc, hwnd: Handle, msg: u32, wp: usize, lp: isize) -> isize;
    fn GetParent(hwnd: Handle) -> Handle;
}

#[inline]
unsafe fn set_wnd_long_ptr(hwnd: Handle, idx: i32, val: isize) -> isize {
    #[cfg(target_pointer_width = "64")]
    {
        w32::SetWindowLongPtrW(hwnd, idx, val)
    }
    #[cfg(target_pointer_width = "32")]
    {
        w32::SetWindowLongW(hwnd, idx, val as i32) as isize
    }
}

const WM_COMMAND: u32 = 0x0111;
const WM_NCDESTROY: u32 = 0x0082;
const WM_GETFONT: u32 = 0x0031;
const WM_LBUTTONDOWN: u32 = 0x0201;
const WM_LBUTTONDBLCLK: u32 = 0x0203;
const WM_KEYDOWN: u32 = 0x0100;

const ODT_LISTBOX: u32 = 2;
const ODS_SELECTED: u32 = 0x0001;
const ODS_FOCUS: u32 = 0x0010;
const COLOR_HIGHLIGHT: i32 = 13;
const COLOR_HIGHLIGHTTEXT: i32 = 14;
const DFC_BUTTON: u32 = 4;
const DFCS_BUTTONCHECK: u32 = 0x0000;
const DFCS_INACTIVE: u32 = 0x0100;
const DFCS_CHECKED: u32 = 0x0400;

const LB_ADDSTRING: u32 = 0x0180;
const LB_DELETESTRING: u32 = 0x0182;
const LB_RESETCONTENT: u32 = 0x0184;
const LB_SETCURSEL: u32 = 0x0186;
const LB_GETCURSEL: u32 = 0x0188;
const LB_GETTEXT: u32 = 0x0189;
const LB_GETTEXTLEN: u32 = 0x018A;
const LB_GETCOUNT: u32 = 0x018B;
const LB_GETITEMDATA: u32 = 0x0199;
const LB_SETITEMDATA: u32 = 0x019A;
const LB_SETITEMHEIGHT: u32 = 0x01A0;
const LB_ITEMFROMPOINT: u32 = 0x01A9;

const CHECK_ITEM_HEIGHT: i32 = 17;

#[derive(Copy, Clone, Debug)]
struct CheckItemState {
    checked: bool,
    enabled: bool,
}

impl Default for CheckItemState {
    fn default() -> Self {
        Self {
            checked: false,
            enabled: true,
        }
    }
}

struct CheckListCtrl {
    hwnd: usize,
    orig_proc: usize,
    items: Vec<CheckItemState>,
}

pub(super) struct DlgLaunchSpec {
    pub(super) callback: Option<DlgUserCallback>,
    pub(super) user_data: isize,
    pub(super) is_modal: bool,
    pub(super) check_list_ids: HashSet<u16>,
}

struct DlgSession {
    callback: Option<DlgUserCallback>,
    user_data: isize,
    is_modal: bool,
    check_list_ids: HashSet<u16>,
    check_lists: HashMap<u16, CheckListCtrl>,
}

struct ActiveTable {
    dialogs: HashMap<usize, DlgSession>,
    /// list_hwnd -> (hdlg, ctrl_id)
    lists: HashMap<usize, (usize, u16)>,
}

static ACTIVE: OnceLock<Mutex<ActiveTable>> = OnceLock::new();

fn active() -> &'static Mutex<ActiveTable> {
    ACTIVE.get_or_init(|| {
        Mutex::new(ActiveTable {
            dialogs: HashMap::new(),
            lists: HashMap::new(),
        })
    })
}

thread_local! {
    static PENDING_CHECK_IDS: RefCell<Vec<HashSet<u16>>> = const { RefCell::new(Vec::new()) };
}

pub(super) fn push_pending_check_ids(ids: HashSet<u16>) {
    PENDING_CHECK_IDS.with(|st| st.borrow_mut().push(ids));
}

pub(super) fn pop_pending_check_ids() {
    PENDING_CHECK_IDS.with(|st| {
        let _ = st.borrow_mut().pop();
    });
}

pub(super) unsafe fn on_measure_item(key: usize, lparam: isize) -> isize {
    let mis = &mut *(lparam as *mut MEASUREITEMSTRUCT);
    if mis.ctl_type == ODT_LISTBOX {
        let cid = (mis.ctl_id & 0xFFFF) as u16;
        let is_chk = PENDING_CHECK_IDS.with(|st| {
            st.borrow()
                .last()
                .map(|s| s.contains(&cid))
                .unwrap_or(false)
        }) || {
            let g = active().lock().unwrap_or_else(|e| e.into_inner());
            g.dialogs
                .get(&key)
                .map(|s| s.check_list_ids.contains(&cid))
                .unwrap_or(false)
        };
        if is_chk {
            mis.item_height = CHECK_ITEM_HEIGHT as u32;
            return 1;
        }
    }
    0
}

pub(super) unsafe fn init_dialog_session(
    hdlg: Handle,
    spec: Box<DlgLaunchSpec>,
) -> (Option<DlgUserCallback>, isize) {
    let key = hdlg as usize;
    let mut check_lists = HashMap::new();
    let mut list_links = Vec::new();
    for &cid in &spec.check_list_ids {
        let hlist = get_item(key, cid as i32) as Handle;
        if !hlist.is_null() {
            w32::SendMessageW(hlist, LB_SETITEMHEIGHT, 0, CHECK_ITEM_HEIGHT as isize);
            let orig = set_wnd_long_ptr(
                hlist,
                GWLP_WNDPROC,
                checklist_subclass_proc as *const () as isize,
            ) as usize;
            check_lists.insert(
                cid,
                CheckListCtrl {
                    hwnd: hlist as usize,
                    orig_proc: orig,
                    items: Vec::new(),
                },
            );
            list_links.push((hlist as usize, cid));
        }
    }
    let cb = spec.callback;
    let udata = spec.user_data;
    let mut g = active().lock().unwrap_or_else(|e| e.into_inner());
    for (lh, cid) in list_links {
        g.lists.insert(lh, (key, cid));
    }
    g.dialogs.insert(
        key,
        DlgSession {
            callback: cb,
            user_data: udata,
            is_modal: spec.is_modal,
            check_list_ids: spec.check_list_ids,
            check_lists,
        },
    );
    (cb, udata)
}

pub(super) fn session_callback(key: usize) -> (Option<DlgUserCallback>, isize) {
    let g = active().lock().unwrap_or_else(|e| e.into_inner());
    match g.dialogs.get(&key) {
        Some(s) => (s.callback, s.user_data),
        None => (None, 0),
    }
}

pub(super) fn session_is_modal(key: usize) -> bool {
    let g = active().lock().unwrap_or_else(|e| e.into_inner());
    g.dialogs.get(&key).map(|s| s.is_modal).unwrap_or(true)
}

pub(super) fn remove_dialog_session(key: usize) {
    let mut g = active().lock().unwrap_or_else(|e| e.into_inner());
    if let Some(sess) = g.dialogs.remove(&key) {
        for ctrl in sess.check_lists.values() {
            g.lists.remove(&ctrl.hwnd);
        }
    }
}

fn read_lb_text_utf8(hlist: Handle, idx: i32) -> String {
    unsafe {
        let len = w32::SendMessageW(hlist, LB_GETTEXTLEN, idx as usize, 0);
        if len <= 0 {
            return String::new();
        }
        let mut buf = vec![0u16; (len as usize) + 2];
        let got = w32::SendMessageW(hlist, LB_GETTEXT, idx as usize, buf.as_mut_ptr() as isize);
        if got <= 0 {
            return String::new();
        }
        String::from_utf16_lossy(&buf[..got as usize])
    }
}

fn toggle_check_at(hdlg: usize, ctrl_id: u16, idx: i32) -> Option<Handle> {
    let mut g = active().lock().unwrap_or_else(|e| e.into_inner());
    let sess = g.dialogs.get_mut(&hdlg)?;
    let ctrl = sess.check_lists.get_mut(&ctrl_id)?;
    let ui = idx as usize;
    if ui >= ctrl.items.len() {
        ctrl.items.resize(ui + 1, CheckItemState::default());
    }
    if !ctrl.items[ui].enabled {
        return None;
    }
    ctrl.items[ui].checked = !ctrl.items[ui].checked;
    Some(ctrl.hwnd as Handle)
}

unsafe extern "system" fn checklist_subclass_proc(
    hwnd: Handle,
    msg: u32,
    wparam: usize,
    lparam: isize,
) -> isize {
    let (hdlg, ctrl_id, orig_proc) = {
        let g = active().lock().unwrap_or_else(|e| e.into_inner());
        let Some(&(hdlg, cid)) = g.lists.get(&(hwnd as usize)) else {
            return w32::DefWindowProcW(hwnd, msg, wparam, lparam);
        };
        let orig = g
            .dialogs
            .get(&hdlg)
            .and_then(|s| s.check_lists.get(&cid))
            .map(|c| c.orig_proc)
            .unwrap_or(0);
        (hdlg, cid, orig)
    };
    let call_orig = |m, wp, lp| -> isize {
        if orig_proc != 0 {
            let proc: WndProc = core::mem::transmute(orig_proc);
            CallWindowProcW(proc, hwnd, m, wp, lp)
        } else {
            w32::DefWindowProcW(hwnd, m, wp, lp)
        }
    };

    match msg {
        WM_LBUTTONDOWN | WM_LBUTTONDBLCLK => {
            let x = (lparam as i16) as i32;
            let res = w32::SendMessageW(hwnd, LB_ITEMFROMPOINT, 0, lparam) as u32;
            let outside = (res >> 16) != 0;
            let idx = (res & 0xFFFF) as i32;
            if !outside && idx >= 0 && (x <= 18 || msg == WM_LBUTTONDBLCLK) {
                let prev_ret = call_orig(WM_LBUTTONDOWN, wparam, lparam);
                if let Some(hl) = toggle_check_at(hdlg, ctrl_id, idx) {
                    w32::InvalidateRect(hl, ptr::null(), 0);
                    let parent = GetParent(hl);
                    if !parent.is_null() {
                        let wp = ((LBN_CHKCHANGE as usize) << 16) | (ctrl_id as usize);
                        w32::SendMessageW(parent, WM_COMMAND, wp, hl as isize);
                    }
                }
                return prev_ret;
            }
        }
        WM_KEYDOWN => {
            if wparam == 0x20 {
                // VK_SPACE
                let idx = w32::SendMessageW(hwnd, LB_GETCURSEL, 0, 0) as i32;
                if idx >= 0 {
                    if let Some(hl) = toggle_check_at(hdlg, ctrl_id, idx) {
                        w32::InvalidateRect(hl, ptr::null(), 0);
                        let parent = GetParent(hl);
                        if !parent.is_null() {
                            let wp = ((LBN_CHKCHANGE as usize) << 16) | (ctrl_id as usize);
                            w32::SendMessageW(parent, WM_COMMAND, wp, hl as isize);
                        }
                    }
                    return 0;
                }
            }
        }
        LB_RESETCONTENT => {
            let mut g = active().lock().unwrap_or_else(|e| e.into_inner());
            if let Some(ctrl) = g
                .dialogs
                .get_mut(&hdlg)
                .and_then(|s| s.check_lists.get_mut(&ctrl_id))
            {
                ctrl.items.clear();
            }
        }
        LB_DELETESTRING => {
            let mut g = active().lock().unwrap_or_else(|e| e.into_inner());
            if let Some(ctrl) = g
                .dialogs
                .get_mut(&hdlg)
                .and_then(|s| s.check_lists.get_mut(&ctrl_id))
            {
                if wparam < ctrl.items.len() {
                    ctrl.items.remove(wparam);
                }
            }
        }
        WM_NCDESTROY => {
            let mut g = active().lock().unwrap_or_else(|e| e.into_inner());
            g.lists.remove(&(hwnd as usize));
        }
        _ => {}
    }

    call_orig(msg, wparam, lparam)
}

pub(super) unsafe fn draw_checklist_item(hdlg: usize, dis: &w32::DRAWITEMSTRUCT) -> bool {
    if dis.ctl_type != ODT_LISTBOX || dis.hdc.is_null() {
        return false;
    }
    let cid = (dis.ctl_id & 0xFFFF) as u16;
    let (hlist, state) = {
        let g = active().lock().unwrap_or_else(|e| e.into_inner());
        let Some(ctrl) = g.dialogs.get(&hdlg).and_then(|s| s.check_lists.get(&cid)) else {
            return false;
        };
        if dis.item_id == u32::MAX {
            return true;
        }
        let st = ctrl
            .items
            .get(dis.item_id as usize)
            .copied()
            .unwrap_or_default();
        (ctrl.hwnd as Handle, st)
    };

    let idx = dis.item_id as i32;
    let selected = (dis.item_state & ODS_SELECTED) != 0;
    let bg = w32::GetSysColor(if selected && state.enabled {
        COLOR_HIGHLIGHT
    } else {
        w32::COLOR_WINDOW
    });
    let fg = if state.enabled {
        w32::GetSysColor(if selected {
            COLOR_HIGHLIGHTTEXT
        } else {
            w32::COLOR_WINDOWTEXT
        })
    } else {
        w32::GetSysColor(w32::COLOR_GRAYTEXT)
    };

    let hbr = w32::CreateSolidBrush(bg);
    if !hbr.is_null() {
        w32::FillRect(dis.hdc, &dis.rc_item, hbr);
        w32::DeleteObject(hbr);
    }

    const GLYPH: i32 = 13;
    const CHECK_AREA_W: i32 = 18;
    let item_h = dis.rc_item.bottom - dis.rc_item.top;
    let gy = dis.rc_item.top + 0.max((item_h - GLYPH) / 2);
    let mut rc_chk = w32::RECT {
        left: dis.rc_item.left + 2,
        top: gy,
        right: dis.rc_item.left + 2 + GLYPH,
        bottom: gy + GLYPH,
    };
    let mut flags = DFCS_BUTTONCHECK;
    if state.checked {
        flags |= DFCS_CHECKED;
    }
    if !state.enabled {
        flags |= DFCS_INACTIVE;
    }
    DrawFrameControl(dis.hdc, &mut rc_chk, DFC_BUTTON, flags);

    let text = read_lb_text_utf8(hlist, idx);
    let wtxt = edk::ui::to_wide_nul(&text);
    let mut rc_text = dis.rc_item;
    rc_text.left += CHECK_AREA_W;
    let hf_msg = w32::SendMessageW(hlist, WM_GETFONT, 0, 0) as Handle;
    let hf = if !hf_msg.is_null() {
        hf_msg
    } else {
        w32::GetStockObject(w32::DEFAULT_GUI_FONT)
    };
    let old_font = w32::SelectObject(dis.hdc, hf);
    let old_bk = w32::SetBkMode(dis.hdc, w32::TRANSPARENT);
    let old_fg = w32::SetTextColor(dis.hdc, fg);
    w32::DrawTextW(
        dis.hdc,
        wtxt.as_ptr(),
        -1,
        &mut rc_text,
        w32::DT_LEFT | w32::DT_VCENTER | w32::DT_SINGLELINE | w32::DT_NOPREFIX,
    );
    w32::SetTextColor(dis.hdc, old_fg);
    w32::SetBkMode(dis.hdc, old_bk);
    if !old_font.is_null() {
        w32::SelectObject(dis.hdc, old_font);
    }

    if (dis.item_state & ODS_FOCUS) != 0 {
        let mut rc_focus = dis.rc_item;
        rc_focus.left += CHECK_AREA_W - 1;
        DrawFocusRect(dis.hdc, &rc_focus);
    }
    true
}

pub fn chk_clear(hdlg: usize, id: i32) {
    let hlist = get_item(hdlg, id) as Handle;
    if !hlist.is_null() {
        unsafe {
            w32::SendMessageW(hlist, LB_RESETCONTENT, 0, 0);
        }
    }
}

pub fn chk_add(
    hdlg: usize,
    id: i32,
    text: &str,
    item_data: i32,
    checked: bool,
    enabled: bool,
) -> i32 {
    let hlist = get_item(hdlg, id) as Handle;
    if hlist.is_null() {
        return -1;
    }
    let wide = edk::ui::to_wide_nul(text);
    let idx = unsafe { w32::SendMessageW(hlist, LB_ADDSTRING, 0, wide.as_ptr() as isize) } as i32;
    if idx < 0 {
        return -1;
    }
    unsafe {
        w32::SendMessageW(hlist, LB_SETITEMDATA, idx as usize, item_data as isize);
    }
    let cid = (id & 0xFFFF) as u16;
    {
        let mut g = active().lock().unwrap_or_else(|e| e.into_inner());
        if let Some(ctrl) = g
            .dialogs
            .get_mut(&hdlg)
            .and_then(|s| s.check_lists.get_mut(&cid))
        {
            let ui = idx as usize;
            if ui >= ctrl.items.len() {
                ctrl.items.resize(ui + 1, CheckItemState::default());
            }
            ctrl.items[ui] = CheckItemState { checked, enabled };
        }
    }
    unsafe {
        w32::InvalidateRect(hlist, ptr::null(), 0);
    }
    idx
}

pub fn chk_count(hdlg: usize, id: i32) -> i32 {
    let hlist = get_item(hdlg, id) as Handle;
    if hlist.is_null() {
        return 0;
    }
    unsafe { w32::SendMessageW(hlist, LB_GETCOUNT, 0, 0) as i32 }.max(0)
}

pub fn chk_get_cur_sel(hdlg: usize, id: i32) -> i32 {
    let hlist = get_item(hdlg, id) as Handle;
    if hlist.is_null() {
        return -1;
    }
    unsafe { w32::SendMessageW(hlist, LB_GETCURSEL, 0, 0) as i32 }
}

pub fn chk_set_cur_sel(hdlg: usize, id: i32, idx: i32) -> bool {
    let hlist = get_item(hdlg, id) as Handle;
    if hlist.is_null() {
        return false;
    }
    unsafe { w32::SendMessageW(hlist, LB_SETCURSEL, idx as usize, 0) >= 0 || idx < 0 }
}

pub fn chk_get_data(hdlg: usize, id: i32, idx: i32) -> i32 {
    let hlist = get_item(hdlg, id) as Handle;
    if hlist.is_null() || idx < 0 {
        return 0;
    }
    unsafe { w32::SendMessageW(hlist, LB_GETITEMDATA, idx as usize, 0) as i32 }
}

pub fn chk_is_checked(hdlg: usize, id: i32, idx: i32) -> bool {
    if idx < 0 {
        return false;
    }
    let cid = (id & 0xFFFF) as u16;
    let g = active().lock().unwrap_or_else(|e| e.into_inner());
    g.dialogs
        .get(&hdlg)
        .and_then(|s| s.check_lists.get(&cid))
        .and_then(|c| c.items.get(idx as usize))
        .map(|it| it.checked)
        .unwrap_or(false)
}

pub fn chk_set_checked(hdlg: usize, id: i32, idx: i32, checked: bool) -> bool {
    if idx < 0 {
        return false;
    }
    let cid = (id & 0xFFFF) as u16;
    let hlist = {
        let mut g = active().lock().unwrap_or_else(|e| e.into_inner());
        let Some(ctrl) = g
            .dialogs
            .get_mut(&hdlg)
            .and_then(|s| s.check_lists.get_mut(&cid))
        else {
            return false;
        };
        let ui = idx as usize;
        if ui >= ctrl.items.len() {
            ctrl.items.resize(ui + 1, CheckItemState::default());
        }
        ctrl.items[ui].checked = checked;
        ctrl.hwnd as Handle
    };
    if !hlist.is_null() {
        unsafe {
            w32::InvalidateRect(hlist, ptr::null(), 0);
        }
    }
    true
}

pub fn chk_set_enabled(hdlg: usize, id: i32, idx: i32, enabled: bool) -> bool {
    if idx < 0 {
        return false;
    }
    let cid = (id & 0xFFFF) as u16;
    let hlist = {
        let mut g = active().lock().unwrap_or_else(|e| e.into_inner());
        let Some(ctrl) = g
            .dialogs
            .get_mut(&hdlg)
            .and_then(|s| s.check_lists.get_mut(&cid))
        else {
            return false;
        };
        let ui = idx as usize;
        if ui >= ctrl.items.len() {
            ctrl.items.resize(ui + 1, CheckItemState::default());
        }
        ctrl.items[ui].enabled = enabled;
        ctrl.hwnd as Handle
    };
    if !hlist.is_null() {
        unsafe {
            w32::InvalidateRect(hlist, ptr::null(), 0);
        }
    }
    true
}
