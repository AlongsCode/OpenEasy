use core::ffi::{c_int, c_void};
use core::mem::{size_of, zeroed};
use core::ptr;
use std::sync::Once;

use edk::ui::{from_wide, to_wide_nul};

use super::*;

pub fn message_box_w(hwnd: *mut c_void, text: &str, caption: &str, mut utype: u32) -> i32 {
    const MB_SYSTEMMODAL: u32 = 0x1000;
    const MB_TASKMODAL: u32 = 0x2000;
    if (utype & MB_SYSTEMMODAL) == 0 {
        utype |= MB_TASKMODAL;
    }
    let wt = to_wide_nul(text);
    let wc = to_wide_nul(caption);
    let ret = unsafe { MessageBoxW(hwnd, wt.as_ptr(), wc.as_ptr(), utype) };
    match ret {
        3 => 2, // IDABORT
        2 => 1, // IDCANCEL
        5 => 4, // IDIGNORE
        7 => 6, // IDNO
        6 => 5, // IDYES
        4 => 3, // IDRETRY
        _ => 0, // IDOK
    }
}

// ---- Pure-Win32 Modal `InputBox` ----

struct InputBoxState {
    edit_hwnd: *mut c_void,
    ok: bool,
    done: bool,
    result: String,
}

unsafe extern "system" fn input_box_proc(
    hwnd: *mut c_void,
    msg: u32,
    wp: usize,
    lp: isize,
) -> isize {
    crate::runtime::ffi_guard::guard_or_else(
        || DefWindowProcW(hwnd, msg, wp, lp),
        || {
            const GWLP_USERDATA: c_int = -21;
            const WM_COMMAND: u32 = 0x0111;
            const WM_CLOSE: u32 = 0x0010;
            const IDOK: usize = 1;
            const IDCANCEL: usize = 2;

            let st_ptr = get_window_long_ptr(hwnd, GWLP_USERDATA) as *mut InputBoxState;
            match msg {
                WM_COMMAND => {
                    let id = wp & 0xFFFF;
                    if !st_ptr.is_null() && (id == IDOK || id == IDCANCEL) {
                        let st = &mut *st_ptr;
                        if id == IDOK && !st.edit_hwnd.is_null() {
                            let len = GetWindowTextLengthW(st.edit_hwnd);
                            if len > 0 {
                                let mut buf = vec![0u16; (len as usize) + 1];
                                let got = GetWindowTextW(st.edit_hwnd, buf.as_mut_ptr(), buf.len() as c_int);
                                if got > 0 {
                                    st.result = from_wide(&buf[..got as usize]);
                                }
                            }
                            st.ok = true;
                        }
                        st.done = true;
                        return 0;
                    }
                }
                WM_CLOSE => {
                    if !st_ptr.is_null() {
                        (*st_ptr).done = true;
                    }
                    return 0;
                }
                _ => {}
            }
            DefWindowProcW(hwnd, msg, wp, lp)
        },
    )
}

pub fn run_input_box(
    parent: *mut c_void,
    prompt: &str,
    title: &str,
    initial: &str,
    mode: i32,
) -> Option<String> {
    const WS_POPUP: u32 = 0x8000_0000;
    const WS_CAPTION: u32 = 0x00C0_0000;
    const WS_SYSMENU: u32 = 0x0008_0000;
    const WS_CHILD: u32 = 0x4000_0000;
    const WS_VISIBLE: u32 = 0x1000_0000;
    const WS_TABSTOP: u32 = 0x0001_0000;
    const WS_BORDER: u32 = 0x0080_0000;
    const WS_EX_DLGMODALFRAME: u32 = 0x0000_0001;
    const WS_EX_CLIENTEDGE: u32 = 0x0000_0200;
    const ES_AUTOHSCROLL: u32 = 0x0080;
    const ES_PASSWORD: u32 = 0x0020;
    const ES_NUMBER: u32 = 0x2000;
    const BS_DEFPUSHBUTTON: u32 = 0x0001;
    const WM_SETFONT: u32 = 0x0030;
    const DEFAULT_GUI_FONT: c_int = 17;
    const GWLP_USERDATA: c_int = -21;

    static REG_ONCE: Once = Once::new();
    let cls_w = to_wide_nul("_KRNLN_RS_InputBox");
    unsafe {
        let _ = ReleaseCapture();
        let hinst = edk::ui::win32::current_module_from_addr(input_box_proc as *const c_void);
        REG_ONCE.call_once(|| {
            let wc = edk::ui::win32::WNDCLASSEXW {
                cb_size: size_of::<edk::ui::win32::WNDCLASSEXW>() as u32,
                style: 0,
                lpfn_wnd_proc: Some(input_box_proc),
                cb_cls_extra: 0,
                cb_wnd_extra: 0,
                h_instance: hinst,
                h_icon: ptr::null_mut(),
                h_cursor: LoadCursorW(ptr::null_mut(), 32512usize as *const u16),
                hbr_background: 16usize as *mut c_void, // COLOR_BTNFACE + 1
                lpsz_menu_name: ptr::null(),
                lpsz_class_name: cls_w.as_ptr(),
                h_icon_sm: ptr::null_mut(),
            };
            let _ = RegisterClassExW(&wc);
        });

        let has_prompt = !prompt.is_empty();
        let dlg_w = 380;
        let dlg_h = if has_prompt { 165 } else { 115 };
        let sx = GetSystemMetrics(0);
        let sy = GetSystemMetrics(1);
        let x = (sx - dlg_w) / 2;
        let y = (sy - dlg_h) / 2;

        let title_w = to_wide_nul(title);
        let dlg = CreateWindowExW(
            WS_EX_DLGMODALFRAME,
            cls_w.as_ptr(),
            title_w.as_ptr(),
            WS_POPUP | WS_CAPTION | WS_SYSMENU,
            x,
            y,
            dlg_w,
            dlg_h,
            parent,
            ptr::null_mut(),
            hinst,
            ptr::null_mut(),
        );
        if dlg.is_null() {
            return None;
        }

        let hfont = GetStockObject(DEFAULT_GUI_FONT);
        let mut edit_y = 14;
        if has_prompt {
            let st_cls = to_wide_nul("STATIC");
            let prompt_w = to_wide_nul(prompt);
            let hst = CreateWindowExW(
                0,
                st_cls.as_ptr(),
                prompt_w.as_ptr(),
                WS_CHILD | WS_VISIBLE,
                14,
                12,
                dlg_w - 36,
                48,
                dlg,
                ptr::null_mut(),
                hinst,
                ptr::null_mut(),
            );
            if !hst.is_null() {
                let _ = SendMessageW(hst, WM_SETFONT, hfont as usize, 1);
            }
            edit_y = 66;
        }

        let mut edit_style = WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL;
        if mode == 4 {
            edit_style |= ES_PASSWORD;
        } else if mode == 2 {
            edit_style |= ES_NUMBER;
        }
        let ed_cls = to_wide_nul("EDIT");
        let init_w = to_wide_nul(initial);
        let hedit = CreateWindowExW(
            WS_EX_CLIENTEDGE,
            ed_cls.as_ptr(),
            init_w.as_ptr(),
            edit_style,
            14,
            edit_y,
            dlg_w - 36,
            24,
            dlg,
            100usize as *mut c_void,
            hinst,
            ptr::null_mut(),
        );
        if !hedit.is_null() {
            let _ = SendMessageW(hedit, WM_SETFONT, hfont as usize, 1);
        }

        let btn_cls = to_wide_nul("BUTTON");
        let ok_w = to_wide_nul("确认输入");
        let cancel_w = to_wide_nul("取消");
        let btn_y = edit_y + 34;
        let hok = CreateWindowExW(
            0,
            btn_cls.as_ptr(),
            ok_w.as_ptr(),
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
            dlg_w - 190,
            btn_y,
            82,
            26,
            dlg,
            1usize as *mut c_void,
            hinst,
            ptr::null_mut(),
        );
        let hcancel = CreateWindowExW(
            0,
            btn_cls.as_ptr(),
            cancel_w.as_ptr(),
            WS_CHILD | WS_VISIBLE | WS_TABSTOP,
            dlg_w - 100,
            btn_y,
            78,
            26,
            dlg,
            2usize as *mut c_void,
            hinst,
            ptr::null_mut(),
        );
        if !hok.is_null() {
            let _ = SendMessageW(hok, WM_SETFONT, hfont as usize, 1);
        }
        if !hcancel.is_null() {
            let _ = SendMessageW(hcancel, WM_SETFONT, hfont as usize, 1);
        }

        let mut state = InputBoxState {
            edit_hwnd: hedit,
            ok: false,
            done: false,
            result: String::new(),
        };
        let _ = set_window_long_ptr(dlg, GWLP_USERDATA, &mut state as *mut InputBoxState as isize);

        let disabled_parent = !parent.is_null() && IsWindow(parent) != 0;
        if disabled_parent {
            let _ = EnableWindow(parent, 0);
        }
        let _ = ShowWindow(dlg, 5); // SW_SHOW
        let _ = SetForegroundWindow(dlg);
        if !hedit.is_null() {
            let _ = SetFocus(hedit);
        }

        type FnGetMessageW = unsafe extern "system" fn(*mut Msg, *mut c_void, u32, u32) -> i32;
        type FnTranslateMessage = unsafe extern "system" fn(*const Msg) -> i32;
        type FnDispatchMessageW = unsafe extern "system" fn(*const Msg) -> isize;
        type FnIsDialogMessageW = unsafe extern "system" fn(*mut c_void, *mut Msg) -> i32;

        let w_u32 = to_wide_nul("user32.dll");
        let hu32 = GetModuleHandleW(w_u32.as_ptr());
        let p_gm = GetProcAddress(hu32, b"GetMessageW\0".as_ptr());
        let p_tm = GetProcAddress(hu32, b"TranslateMessage\0".as_ptr());
        let p_dm = GetProcAddress(hu32, b"DispatchMessageW\0".as_ptr());
        let p_idm = GetProcAddress(hu32, b"IsDialogMessageW\0".as_ptr());

        if !p_gm.is_null() && !p_tm.is_null() && !p_dm.is_null() && !p_idm.is_null() {
            let get_msg: FnGetMessageW = core::mem::transmute(p_gm);
            let trans_msg: FnTranslateMessage = core::mem::transmute(p_tm);
            let disp_msg: FnDispatchMessageW = core::mem::transmute(p_dm);
            let is_dlg_msg: FnIsDialogMessageW = core::mem::transmute(p_idm);
            let mut msg: Msg = zeroed();
            while !state.done && get_msg(&mut msg, ptr::null_mut(), 0, 0) > 0 {
                if is_dlg_msg(dlg, &mut msg) == 0 {
                    let _ = trans_msg(&msg);
                    let _ = disp_msg(&msg);
                }
            }
        }

        if disabled_parent {
            let _ = EnableWindow(parent, 1);
            let _ = SetForegroundWindow(parent);
        }
        let _ = set_window_long_ptr(dlg, GWLP_USERDATA, 0);
        let _ = DestroyWindow(dlg);

        if state.ok {
            Some(state.result)
        } else {
            None
        }
    }
}

// ---- Dynamic `comdlg32.dll` `GetOpenFileNameW` for `多文件对话框` ----

pub fn open_many_file_dialog(
    parent: *mut c_void,
    title: &str,
    filter: &str,
    filter_idx: i32,
    init_dir: Option<&str>,
    no_change_dir: bool,
) -> Vec<String> {
    type FnGetOpenFileNameW = unsafe extern "system" fn(*mut OpenFileNameW) -> i32;
    const OFN_HIDEREADONLY: u32 = 0x0000_0004;
    const OFN_NOCHANGEDIR: u32 = 0x0000_0008;
    const OFN_ALLOWMULTISELECT: u32 = 0x0000_0200;
    const OFN_PATHMUSTEXIST: u32 = 0x0000_0800;
    const OFN_FILEMUSTEXIST: u32 = 0x0000_1000;
    const OFN_EXPLORER: u32 = 0x0008_0000;

    let hmod = load_library_w("comdlg32.dll");
    if hmod.is_null() {
        return Vec::new();
    }
    let p = get_proc_address(hmod, b"GetOpenFileNameW\0");
    if p.is_null() {
        return Vec::new();
    }
    let get_open_fn: FnGetOpenFileNameW = unsafe { core::mem::transmute(p) };

    let mut filter_w: Vec<u16> = Vec::new();
    let trimmed = filter.trim_end();
    if !trimmed.is_empty() {
        for ch in trimmed.encode_utf16() {
            filter_w.push(if ch == b'|' as u16 { 0 } else { ch });
        }
        while filter_w.ends_with(&[0, 0, 0]) {
            filter_w.pop();
        }
        if !filter_w.ends_with(&[0, 0]) {
            if !filter_w.ends_with(&[0]) {
                filter_w.push(0);
            }
            filter_w.push(0);
        }
    }

    let title_w = to_wide_nul(title);
    let dir_w = init_dir.filter(|s| !s.is_empty()).map(to_wide_nul);
    let mut file_buf = vec![0u16; 65536];

    let mut flags = OFN_ALLOWMULTISELECT
        | OFN_EXPLORER
        | OFN_HIDEREADONLY
        | OFN_FILEMUSTEXIST
        | OFN_PATHMUSTEXIST;
    if no_change_dir {
        flags |= OFN_NOCHANGEDIR;
    }

    unsafe {
        let mut ofn: OpenFileNameW = zeroed();
        ofn.l_struct_size = size_of::<OpenFileNameW>() as u32;
        ofn.hwnd_owner = parent;
        ofn.lpstr_filter = if filter_w.is_empty() {
            ptr::null()
        } else {
            filter_w.as_ptr()
        };
        ofn.n_filter_index = if filter_w.is_empty() {
            0
        } else if filter_idx < 0 {
            1
        } else {
            (filter_idx + 1) as u32
        };
        ofn.lpstr_file = file_buf.as_mut_ptr();
        ofn.n_max_file = file_buf.len() as u32;
        ofn.lpstr_initial_dir = dir_w.as_ref().map_or(ptr::null(), |v| v.as_ptr());
        ofn.lpstr_title = title_w.as_ptr();
        ofn.flags = flags;

        if get_open_fn(&mut ofn) == 0 {
            return Vec::new();
        }
    }

    // Parse single file (`fullpath\0\0`) vs multi-file (`dir\0f1\0f2\0\0`)
    let mut parts: Vec<String> = Vec::new();
    let mut start = 0usize;
    while start < file_buf.len() && file_buf[start] != 0 {
        let end = file_buf[start..]
            .iter()
            .position(|&c| c == 0)
            .map(|r| start + r)
            .unwrap_or(file_buf.len());
        parts.push(String::from_utf16_lossy(&file_buf[start..end]));
        start = end + 1;
    }
    if parts.len() <= 1 {
        return parts;
    }
    let dir = parts[0].trim_end_matches(['\\', '/']);
    parts[1..]
        .iter()
        .map(|name| format!("{dir}\\{name}"))
        .collect()
}
