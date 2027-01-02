use super::*;
use edk::ui::win32::{
    current_module_from_addr, CreateWindowExW, DefWindowProcW, DestroyWindow,
    RegisterClassExW, SendMessageW, GWLP_USERDATA, HWND, LPARAM, LRESULT, UINT, WNDCLASSEXW,
    WPARAM, WS_CHILD, WS_VISIBLE,
};

#[cfg(target_pointer_width = "64")]
unsafe fn get_wnd_userdata(hwnd: HWND) -> isize {
    edk::ui::win32::GetWindowLongPtrW(hwnd, GWLP_USERDATA)
}
#[cfg(target_pointer_width = "32")]
unsafe fn get_wnd_userdata(hwnd: HWND) -> isize {
    edk::ui::win32::GetWindowLongW(hwnd, GWLP_USERDATA) as isize
}
#[cfg(target_pointer_width = "64")]
unsafe fn set_wnd_userdata(hwnd: HWND, val: isize) -> isize {
    edk::ui::win32::SetWindowLongPtrW(hwnd, GWLP_USERDATA, val)
}
#[cfg(target_pointer_width = "32")]
unsafe fn set_wnd_userdata(hwnd: HWND, val: isize) -> isize {
    edk::ui::win32::SetWindowLongW(hwnd, GWLP_USERDATA, val as i32) as isize
}

use crate::runtime::core_app::win_sys::{
    DispatchMessageW, GetMessageW, IsDialogMessageW, Msg, TranslateMessage,
};

const SW_SHOW: i32 = 5;

const WS_OVERLAPPED: u32 = 0x0000_0000;
const WS_CAPTION: u32 = 0x00C0_0000;
const WS_SYSMENU: u32 = 0x0008_0000;
const WS_MINIMIZEBOX: u32 = 0x0002_0000;
const WS_BORDER: u32 = 0x0080_0000;
const WS_VSCROLL: u32 = 0x0020_0000;
const WS_TABSTOP: u32 = 0x0001_0000;
const WS_EX_CLIENTEDGE: u32 = 0x0000_0200;
const WS_EX_DLGMODALFRAME: u32 = 0x0000_0001;

const ES_AUTOHSCROLL: u32 = 0x0080;
const ES_PASSWORD: u32 = 0x0020;
const ES_MULTILINE: u32 = 0x0004;
const ES_AUTOVSCROLL: u32 = 0x0040;
const ES_READONLY: u32 = 0x0800;
const BS_DEFPUSHBUTTON: u32 = 0x0001;
const LBS_NOTIFY: u32 = 0x0001;

const WM_CREATE: UINT = 0x0001;
const WM_CLOSE: UINT = 0x0010;
const WM_COMMAND: UINT = 0x0111;
const WM_SETFONT: UINT = 0x0030;

const LB_ADDSTRING: UINT = 0x0180;
const LB_RESETCONTENT: UINT = 0x0184;
const LB_SETCURSEL: UINT = 0x0186;
const LB_GETCURSEL: UINT = 0x0188;
const LBN_SELCHANGE: u16 = 1;

const IDOK: u16 = 1;
const IDCANCEL: u16 = 2;
const DEFAULT_GUI_FONT: i32 = 17;
const COLOR_BTNFACE: usize = 15;
const SM_CXSCREEN: i32 = 0;
const SM_CYSCREEN: i32 = 1;

#[allow(clashing_extern_declarations)]
extern "system" {
    fn GetActiveWindow() -> HWND;
    fn EnableWindow(hwnd: HWND, enable: i32) -> i32;
    fn SetFocus(hwnd: HWND) -> HWND;
    fn GetWindowTextLengthW(hwnd: HWND) -> i32;
    fn GetWindowTextW(hwnd: HWND, lp_string: *mut u16, n_max_count: i32) -> i32;
    fn SetWindowTextW(hwnd: HWND, lp_string: *const u16) -> i32;
    fn GetStockObject(i: i32) -> *mut c_void;
    fn GetSystemMetrics(n_index: i32) -> i32;
    fn ShowWindow(hwnd: HWND, n_cmd_show: i32) -> i32;
    fn SetForegroundWindow(hwnd: HWND) -> i32;
    fn UpdateWindow(hwnd: HWND) -> i32;
}

fn read_wnd_text(hwnd: HWND) -> String {
    unsafe {
        let len = GetWindowTextLengthW(hwnd);
        if len <= 0 {
            return String::new();
        }
        let mut buf = vec![0u16; (len as usize) + 1];
        let got = GetWindowTextW(hwnd, buf.as_mut_ptr(), buf.len() as i32);
        if got <= 0 {
            return String::new();
        }
        String::from_utf16_lossy(&buf[..got as usize])
    }
}

fn set_wnd_text(hwnd: HWND, s: &str) {
    let w = edk::ui::to_wide_nul(s);
    unsafe {
        let _ = SetWindowTextW(hwnd, w.as_ptr());
    }
}

fn apply_gui_font(hwnd: HWND) {
    unsafe {
        let hfont = GetStockObject(DEFAULT_GUI_FONT);
        let _ = SendMessageW(hwnd, WM_SETFONT, hfont as WPARAM, 1);
    }
}

// ---- 1. Password Input Dialog (`密码输入框`, id=569) ----
struct PwdDlgState {
    edit: HWND,
    done: bool,
    accepted: bool,
    password: String,
}

unsafe extern "system" fn pwd_dlg_proc(
    hwnd: HWND,
    msg: UINT,
    wparam: WPARAM,
    lparam: LPARAM,
) -> LRESULT {
    crate::runtime::ffi_guard::guard_or_else(
        || DefWindowProcW(hwnd, msg, wparam, lparam),
        || pwd_dlg_proc_inner(hwnd, msg, wparam, lparam),
    )
}

unsafe fn pwd_dlg_proc_inner(
    hwnd: HWND,
    msg: UINT,
    wparam: WPARAM,
    lparam: LPARAM,
) -> LRESULT {
    let st_ptr = get_wnd_userdata(hwnd) as *mut PwdDlgState;
    match msg {
        WM_COMMAND => {
            let id = (wparam & 0xFFFF) as u16;
            if !st_ptr.is_null() {
                let st = &mut *st_ptr;
                if id == IDOK {
                    st.password = read_wnd_text(st.edit);
                    st.accepted = true;
                    st.done = true;
                    return 0;
                } else if id == IDCANCEL {
                    st.accepted = false;
                    st.done = true;
                    return 0;
                }
            }
            0
        }
        WM_CLOSE => {
            if !st_ptr.is_null() {
                let st = &mut *st_ptr;
                st.accepted = false;
                st.done = true;
            }
            0
        }
        _ => DefWindowProcW(hwnd, msg, wparam, lparam),
    }
}

pub fn show_password_dialog(attempts: i32) -> Option<String> {
    unsafe {
        let hinst = current_module_from_addr(pwd_dlg_proc as *const c_void);
        let cls_w = edk::ui::to_wide_nul("_KRNLN_RS_EDB_PWD_DLG");
        let wc = WNDCLASSEXW {
            cb_size: core::mem::size_of::<WNDCLASSEXW>() as UINT,
            style: 0,
            lpfn_wnd_proc: Some(pwd_dlg_proc),
            cb_cls_extra: 0,
            cb_wnd_extra: 0,
            h_instance: hinst,
            h_icon: ptr::null_mut(),
            h_cursor: ptr::null_mut(),
            hbr_background: (COLOR_BTNFACE + 1) as *mut c_void,
            lpsz_menu_name: ptr::null(),
            lpsz_class_name: cls_w.as_ptr(),
            h_icon_sm: ptr::null_mut(),
        };
        let _ = RegisterClassExW(&wc);

        let owner = GetActiveWindow();
        let w = 360i32;
        let h = 150i32;
        let x = (GetSystemMetrics(SM_CXSCREEN) - w) / 2;
        let y = (GetSystemMetrics(SM_CYSCREEN) - h) / 2;

        let title_w = edk::ui::to_wide_nul("输入数据库密码");
        let hwnd = CreateWindowExW(
            WS_EX_DLGMODALFRAME,
            cls_w.as_ptr(),
            title_w.as_ptr(),
            WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
            x,
            y,
            w,
            h,
            owner,
            ptr::null_mut(),
            hinst,
            ptr::null_mut(),
        );
        if hwnd.is_null() {
            return None;
        }

        let rem = (3 - attempts.max(0)).clamp(1, 3);
        let prompt = format!("请输入数据库访问密码 (剩余可重试次数: {rem}):");
        let static_cls = edk::ui::to_wide_nul("STATIC");
        let edit_cls = edk::ui::to_wide_nul("EDIT");
        let btn_cls = edk::ui::to_wide_nul("BUTTON");
        let prompt_w = edk::ui::to_wide_nul(&prompt);
        let empty_w = edk::ui::to_wide_nul("");
        let ok_w = edk::ui::to_wide_nul("确定");
        let cancel_w = edk::ui::to_wide_nul("取消");

        let lbl = CreateWindowExW(
            0,
            static_cls.as_ptr(),
            prompt_w.as_ptr(),
            WS_CHILD | WS_VISIBLE,
            16,
            14,
            320,
            20,
            hwnd,
            ptr::null_mut(),
            hinst,
            ptr::null_mut(),
        );
        apply_gui_font(lbl);

        let edit = CreateWindowExW(
            WS_EX_CLIENTEDGE,
            edit_cls.as_ptr(),
            empty_w.as_ptr(),
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_PASSWORD | ES_AUTOHSCROLL,
            16,
            40,
            320,
            24,
            hwnd,
            101usize as *mut c_void,
            hinst,
            ptr::null_mut(),
        );
        apply_gui_font(edit);

        let btn_ok = CreateWindowExW(
            0,
            btn_cls.as_ptr(),
            ok_w.as_ptr(),
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
            156,
            78,
            84,
            26,
            hwnd,
            (IDOK as usize) as *mut c_void,
            hinst,
            ptr::null_mut(),
        );
        apply_gui_font(btn_ok);

        let btn_cancel = CreateWindowExW(
            0,
            btn_cls.as_ptr(),
            cancel_w.as_ptr(),
            WS_CHILD | WS_VISIBLE | WS_TABSTOP,
            252,
            78,
            84,
            26,
            hwnd,
            (IDCANCEL as usize) as *mut c_void,
            hinst,
            ptr::null_mut(),
        );
        apply_gui_font(btn_cancel);

        let mut state = PwdDlgState {
            edit,
            done: false,
            accepted: false,
            password: String::new(),
        };
        set_wnd_userdata(hwnd, (&mut state as *mut PwdDlgState) as isize);

        if !owner.is_null() {
            EnableWindow(owner, 0);
        }
        ShowWindow(hwnd, SW_SHOW);
        UpdateWindow(hwnd);
        SetFocus(edit);

        let mut msg: Msg = core::mem::zeroed();
        while !state.done && GetMessageW(&mut msg, ptr::null_mut(), 0, 0) > 0 {
            if IsDialogMessageW(hwnd, &mut msg) == 0 {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }

        set_wnd_userdata(hwnd, 0);
        if !owner.is_null() {
            EnableWindow(owner, 1);
            SetForegroundWindow(owner);
        }
        DestroyWindow(hwnd);
        if state.accepted {
            Some(state.password)
        } else {
            None
        }
    }
}

// ---- 2. Database Record Editor Dialog (`编辑`, id=412) ----
const ID_LIST_FIELDS: u16 = 201;
const ID_EDIT_VAL: u16 = 202;
const ID_BTN_FIRST: u16 = 210;
const ID_BTN_PREV: u16 = 211;
const ID_BTN_NEXT: u16 = 212;
const ID_BTN_LAST: u16 = 213;
const ID_BTN_SAVE: u16 = 214;
const ID_BTN_ADD: u16 = 215;
const ID_BTN_DEL: u16 = 216;

struct EditDlgState {
    status_lbl: HWND,
    field_list: HWND,
    val_edit: HWND,
    field_indices: Vec<usize>,
    flags: u32,
    read_only: bool,
    done: bool,
}

impl EditDlgState {
    fn selected_field(&self) -> Option<usize> {
        let sel = unsafe { SendMessageW(self.field_list, LB_GETCURSEL, 0, 0) };
        if sel < 0 || (sel as usize) >= self.field_indices.len() {
            None
        } else {
            Some(self.field_indices[sel as usize])
        }
    }

    fn refresh_ui(&self) {
        let (rec_no, total, del, val_str) = with_workspace(|ws| {
            let Some(db) = ws.cur_db_mut() else {
                return (0, 0, false, String::new());
            };
            let total = db.record_count();
            let cur = db.current_record();
            let rec_no = if total > 0 && cur >= 0 && cur < total {
                cur + 1
            } else {
                0
            };
            let del = db.is_deleted().unwrap_or(false);
            let val_str = if let Some(fidx) = self.selected_field() {
                format_field_display(db, fidx)
            } else {
                String::new()
            };
            (rec_no, total, del, val_str)
        });
        let status = format!(
            "记录: {rec_no} / {total}{}",
            if del { "  [已标记删除]" } else { "" }
        );
        set_wnd_text(self.status_lbl, &status);
        set_wnd_text(self.val_edit, &val_str);
    }

    fn save_current_field(&self) {
        if self.read_only || (self.flags & 1) != 0 {
            return;
        }
        let Some(fidx) = self.selected_field() else {
            return;
        };
        let text = read_wnd_text(self.val_edit);
        with_workspace(|ws| {
            if let Some(db) = ws.cur_db_mut() {
                let ft = db.get_field(fidx).map(|f| f.field_type).unwrap_or(0);
                let err = match ft {
                    1 => db.write_field_raw(fidx, &[value::parse_text_to_i64(&text) as u8], None),
                    2 => db.write_field_raw(fidx, &(value::parse_text_to_i64(&text) as i16).to_le_bytes(), None),
                    3 => db.write_field_raw(fidx, &(value::parse_text_to_i64(&text) as i32).to_le_bytes(), None),
                    4 => db.write_field_raw(fidx, &value::parse_text_to_i64(&text).to_le_bytes(), None),
                    5 => db.write_field_raw(fidx, &(value::parse_text_to_f64(&text) as f32).to_le_bytes(), None),
                    6 => db.write_field_raw(fidx, &value::parse_text_to_f64(&text).to_le_bytes(), None),
                    7 => {
                        let t = text.trim();
                        let b = t == "真" || t.eq_ignore_ascii_case("true") || t == "1";
                        db.write_field_raw(fidx, &[if b { 1 } else { 0 }], None)
                    }
                    8 => {
                        let d = datetime::parse_datetime_utf8(&text)
                            .unwrap_or(datetime::MIN_OLE_DATE);
                        db.write_field_raw(fidx, &d.to_le_bytes(), None)
                    }
                    9 => db.write_field_raw(fidx, &(value::parse_text_to_i64(&text) as u32).to_le_bytes(), None),
                    10 | 11 | 12 => db.write_field_raw(fidx, text.as_bytes(), None),
                    _ => -17,
                };
                ws.set_error(err);
            }
        });
        self.refresh_ui();
    }
}

fn format_field_display(db: &mut Database, fidx: usize) -> String {
    let Some(ft) = db.get_field(fidx).map(|f| f.field_type) else {
        return String::new();
    };
    let Ok(raw) = db.read_field_raw(fidx, None) else {
        return String::new();
    };
    match ft {
        1 => raw.first().copied().unwrap_or(0).to_string(),
        2 if raw.len() >= 2 => rd_i16(&raw, 0).to_string(),
        3 if raw.len() >= 4 => rd_i32(&raw, 0).to_string(),
        4 if raw.len() >= 8 => rd_i64(&raw, 0).to_string(),
        5 if raw.len() >= 4 => value::float_to_text(rd_f32(&raw, 0)),
        6 if raw.len() >= 8 => value::double_to_text(rd_f64(&raw, 0)),
        7 => {
            if raw.first().copied().unwrap_or(0) != 0 {
                "真".to_owned()
            } else {
                "假".to_owned()
            }
        }
        8 if raw.len() >= 8 => datetime::format_datetime_utf8(rd_f64(&raw, 0), 1),
        9 if raw.len() >= 4 => rd_u32(&raw, 0).to_string(),
        10 | 12 => String::from_utf8_lossy(&raw).into_owned(),
        11 => format!("<字节集 {} 字节>", raw.len()),
        _ => String::new(),
    }
}

unsafe extern "system" fn edit_dlg_proc(
    hwnd: HWND,
    msg: UINT,
    wparam: WPARAM,
    lparam: LPARAM,
) -> LRESULT {
    crate::runtime::ffi_guard::guard_or_else(
        || DefWindowProcW(hwnd, msg, wparam, lparam),
        || edit_dlg_proc_inner(hwnd, msg, wparam, lparam),
    )
}

unsafe fn edit_dlg_proc_inner(
    hwnd: HWND,
    msg: UINT,
    wparam: WPARAM,
    lparam: LPARAM,
) -> LRESULT {
    let st_ptr = get_wnd_userdata(hwnd) as *mut EditDlgState;
    match msg {
        WM_CREATE => 0,
        WM_COMMAND => {
            let id = (wparam & 0xFFFF) as u16;
            let code = ((wparam >> 16) & 0xFFFF) as u16;
            if !st_ptr.is_null() {
                let st = &mut *st_ptr;
                match id {
                    ID_LIST_FIELDS if code == LBN_SELCHANGE => st.refresh_ui(),
                    ID_BTN_FIRST => {
                        with_workspace(|ws| {
                            if let Some(db) = ws.cur_db_mut() {
                                db.go_top();
                            }
                        });
                        st.refresh_ui();
                    }
                    ID_BTN_PREV => {
                        with_workspace(|ws| {
                            if let Some(db) = ws.cur_db_mut() {
                                let _ = db.skip(-1);
                                if db.is_bof() {
                                    db.go_top();
                                }
                            }
                        });
                        st.refresh_ui();
                    }
                    ID_BTN_NEXT => {
                        with_workspace(|ws| {
                            if let Some(db) = ws.cur_db_mut() {
                                let _ = db.skip(1);
                                if db.is_eof() {
                                    let _ = db.go_bottom();
                                }
                            }
                        });
                        st.refresh_ui();
                    }
                    ID_BTN_LAST => {
                        with_workspace(|ws| {
                            if let Some(db) = ws.cur_db_mut() {
                                let _ = db.go_bottom();
                            }
                        });
                        st.refresh_ui();
                    }
                    ID_BTN_SAVE => st.save_current_field(),
                    ID_BTN_ADD if !st.read_only && (st.flags & 2) == 0 => {
                        with_workspace(|ws| {
                            if let Some(db) = ws.cur_db_mut() {
                                let _ = db.append_blank();
                            }
                        });
                        st.refresh_ui();
                    }
                    ID_BTN_DEL if !st.read_only && (st.flags & 4) == 0 => {
                        with_workspace(|ws| {
                            if let Some(db) = ws.cur_db_mut() {
                                let del = db.is_deleted().unwrap_or(false);
                                let r = db.current_record();
                                let _ = db.set_record_deleted(r, !del);
                            }
                        });
                        st.refresh_ui();
                    }
                    IDCANCEL | IDOK => st.done = true,
                    _ => {}
                }
            }
            0
        }
        WM_CLOSE => {
            if !st_ptr.is_null() {
                (*st_ptr).done = true;
            }
            0
        }
        _ => DefWindowProcW(hwnd, msg, wparam, lparam),
    }
}

pub fn show_edit_dialog(title: &str, flags: u32, field_indices: &[usize]) {
    let (read_only, field_names) = with_workspace(|ws| {
        let Some(db) = ws.cur_db() else {
            return (true, Vec::new());
        };
        let names: Vec<String> = field_indices
            .iter()
            .filter_map(|&fi| db.get_field(fi).map(|f| f.name_str().to_owned()))
            .collect();
        (db.is_read_only(), names)
    });
    if field_names.is_empty() {
        return;
    }

    unsafe {
        let hinst = current_module_from_addr(edit_dlg_proc as *const c_void);
        let cls_w = edk::ui::to_wide_nul("_KRNLN_RS_EDB_EDIT_DLG");
        let wc = WNDCLASSEXW {
            cb_size: core::mem::size_of::<WNDCLASSEXW>() as UINT,
            style: 0,
            lpfn_wnd_proc: Some(edit_dlg_proc),
            cb_cls_extra: 0,
            cb_wnd_extra: 0,
            h_instance: hinst,
            h_icon: ptr::null_mut(),
            h_cursor: ptr::null_mut(),
            hbr_background: (COLOR_BTNFACE + 1) as *mut c_void,
            lpsz_menu_name: ptr::null(),
            lpsz_class_name: cls_w.as_ptr(),
            h_icon_sm: ptr::null_mut(),
        };
        let _ = RegisterClassExW(&wc);

        let owner = GetActiveWindow();
        let w = 620i32;
        let h = 420i32;
        let x = (GetSystemMetrics(SM_CXSCREEN) - w) / 2;
        let y = (GetSystemMetrics(SM_CYSCREEN) - h) / 2;

        let title_w = edk::ui::to_wide_nul(if title.is_empty() {
            "数据库记录编辑"
        } else {
            title
        });
        let hwnd = CreateWindowExW(
            WS_EX_DLGMODALFRAME,
            cls_w.as_ptr(),
            title_w.as_ptr(),
            WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
            x,
            y,
            w,
            h,
            owner,
            ptr::null_mut(),
            hinst,
            ptr::null_mut(),
        );
        if hwnd.is_null() {
            return;
        }

        let static_cls = edk::ui::to_wide_nul("STATIC");
        let lb_cls = edk::ui::to_wide_nul("LISTBOX");
        let edit_cls = edk::ui::to_wide_nul("EDIT");
        let btn_cls = edk::ui::to_wide_nul("BUTTON");
        let empty_w = edk::ui::to_wide_nul("");

        let status_lbl = CreateWindowExW(
            0,
            static_cls.as_ptr(),
            empty_w.as_ptr(),
            WS_CHILD | WS_VISIBLE,
            12,
            10,
            580,
            22,
            hwnd,
            ptr::null_mut(),
            hinst,
            ptr::null_mut(),
        );
        apply_gui_font(status_lbl);

        let field_list = CreateWindowExW(
            WS_EX_CLIENTEDGE,
            lb_cls.as_ptr(),
            empty_w.as_ptr(),
            WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_BORDER | WS_TABSTOP | LBS_NOTIFY,
            12,
            38,
            180,
            290,
            hwnd,
            (ID_LIST_FIELDS as usize) as *mut c_void,
            hinst,
            ptr::null_mut(),
        );
        apply_gui_font(field_list);
        let _ = SendMessageW(field_list, LB_RESETCONTENT, 0, 0);
        for name in &field_names {
            let nw = edk::ui::to_wide_nul(name);
            let _ = SendMessageW(field_list, LB_ADDSTRING, 0, nw.as_ptr() as LPARAM);
        }
        let _ = SendMessageW(field_list, LB_SETCURSEL, 0, 0);

        let edit_style = WS_CHILD
            | WS_VISIBLE
            | WS_VSCROLL
            | WS_TABSTOP
            | ES_MULTILINE
            | ES_AUTOVSCROLL
            | if read_only || (flags & 1) != 0 {
                ES_READONLY
            } else {
                0
            };
        let val_edit = CreateWindowExW(
            WS_EX_CLIENTEDGE,
            edit_cls.as_ptr(),
            empty_w.as_ptr(),
            edit_style,
            202,
            38,
            396,
            290,
            hwnd,
            (ID_EDIT_VAL as usize) as *mut c_void,
            hinst,
            ptr::null_mut(),
        );
        apply_gui_font(val_edit);

        let btns: &[(u16, &str, i32, bool)] = &[
            (ID_BTN_FIRST, "首条", 12, true),
            (ID_BTN_PREV, "上一条", 82, true),
            (ID_BTN_NEXT, "下一条", 152, true),
            (ID_BTN_LAST, "尾条", 222, true),
            (ID_BTN_SAVE, "保存", 298, !read_only && (flags & 1) == 0),
            (ID_BTN_ADD, "添加", 368, !read_only && (flags & 2) == 0),
            (ID_BTN_DEL, "删/恢", 438, !read_only && (flags & 4) == 0),
            (IDCANCEL, "关闭", 520, true),
        ];
        for &(id, label, bx, enabled) in btns {
            let lw = edk::ui::to_wide_nul(label);
            let b = CreateWindowExW(
                0,
                btn_cls.as_ptr(),
                lw.as_ptr(),
                WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                bx,
                342,
                64,
                28,
                hwnd,
                (id as usize) as *mut c_void,
                hinst,
                ptr::null_mut(),
            );
            apply_gui_font(b);
            if !enabled {
                EnableWindow(b, 0);
            }
        }

        let mut state = EditDlgState {
            status_lbl,
            field_list,
            val_edit,
            field_indices: field_indices.to_vec(),
            flags,
            read_only,
            done: false,
        };
        set_wnd_userdata(hwnd, (&mut state as *mut EditDlgState) as isize);
        state.refresh_ui();

        if !owner.is_null() {
            EnableWindow(owner, 0);
        }
        ShowWindow(hwnd, SW_SHOW);
        UpdateWindow(hwnd);

        let mut msg: Msg = core::mem::zeroed();
        while !state.done && GetMessageW(&mut msg, ptr::null_mut(), 0, 0) > 0 {
            if IsDialogMessageW(hwnd, &mut msg) == 0 {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }

        set_wnd_userdata(hwnd, 0);
        if !owner.is_null() {
            EnableWindow(owner, 1);
            SetForegroundWindow(owner);
        }
        DestroyWindow(hwnd);
    }
}
