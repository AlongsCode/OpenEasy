use super::*;

pub fn run_process(cmd_line: &str, wait: bool, show_mode: i32) -> bool {
    if cmd_line.is_empty() {
        return false;
    }
    #[cfg(windows)]
    {
        win_api::create_process_w(cmd_line, wait, show_mode)
    }
    #[cfg(target_os = "linux")]
    {
        let _ = show_mode;
        linux::run(cmd_line, wait)
    }
    #[cfg(not(any(windows, target_os = "linux")))]
    {
        let _ = (wait, show_mode);
        false
    }
}

#[cfg(not(feature = "ert"))]
mod win32_desktop_sys {
use super::*;

pub fn clipboard_get_text() -> String {
    #[cfg(windows)]
    {
        win_api::clipboard_get_text()
    }
    #[cfg(target_os = "linux")]
    {
        linux_desktop::read().unwrap_or_default()
    }
    #[cfg(not(any(windows, target_os = "linux")))]
    {
        String::new()
    }
}

pub fn clipboard_set_text(text: &str) -> bool {
    #[cfg(windows)]
    {
        win_api::clipboard_set_text(text)
    }
    #[cfg(target_os = "linux")]
    {
        linux_desktop::write(text)
    }
    #[cfg(not(any(windows, target_os = "linux")))]
    {
        let _ = text;
        false
    }
}

pub fn clipboard_has_text() -> bool {
    #[cfg(windows)]
    {
        win_api::clipboard_has_text()
    }
    #[cfg(target_os = "linux")]
    {
        linux_desktop::read().is_some()
    }
    #[cfg(not(any(windows, target_os = "linux")))]
    {
        false
    }
}

pub fn clipboard_clear() {
    #[cfg(target_os = "linux")]
    linux_desktop::clear();
    #[cfg(windows)]
    {
        win_api::clipboard_clear();
    }
}

pub fn screen_width() -> i32 {
    #[cfg(windows)]
    {
        win_api::get_system_metrics(0)
    }
    #[cfg(target_os = "linux")]
    {
        linux_desktop::width()
    }
    #[cfg(not(any(windows, target_os = "linux")))]
    {
        0
    }
}

pub fn screen_height() -> i32 {
    #[cfg(windows)]
    {
        win_api::get_system_metrics(1)
    }
    #[cfg(target_os = "linux")]
    {
        linux_desktop::height()
    }
    #[cfg(not(any(windows, target_os = "linux")))]
    {
        0
    }
}

pub fn cursor_pos() -> Option<(i32, i32)> {
    #[cfg(windows)]
    {
        win_api::get_cursor_pos()
    }
    #[cfg(target_os = "linux")]
    {
        linux_desktop::cursor()
    }
    #[cfg(not(any(windows, target_os = "linux")))]
    {
        None
    }
}

pub fn color_count() -> i32 {
    #[cfg(windows)]
    {
        win_api::get_color_count()
    }
    #[cfg(target_os = "linux")]
    {
        linux_desktop::colors()
    }
    #[cfg(not(any(windows, target_os = "linux")))]
    {
        0
    }
}

pub fn sys_back_color() -> i32 {
    #[cfg(windows)]
    {
        win_api::get_sys_color(15) // COLOR_3DFACE
    }
    #[cfg(not(windows))]
    {
        0
    }
}

pub fn beep() {
    #[cfg(target_os = "linux")]
    {
        use std::io::IsTerminal;
        if std::io::stderr().is_terminal() {
            let _ = std::io::stderr().write_all(b"\x07");
        }
    }
    #[cfg(windows)]
    {
        win_api::message_beep(0);
    }
}

pub fn set_wait_cursor() {
    #[cfg(windows)]
    {
        win_api::set_wait_cursor();
    }
}

pub fn restore_cursor() {
    #[cfg(windows)]
    {
        win_api::restore_cursor();
    }
}

} // mod win32_desktop_sys

#[cfg(not(feature = "ert"))]
pub use win32_desktop_sys::*;

pub fn get_last_error() -> i32 {
    #[cfg(windows)]
    {
        win_api::get_last_error() as i32
    }
    #[cfg(target_os = "linux")]
    {
        std::io::Error::last_os_error().raw_os_error().unwrap_or(0)
    }
    #[cfg(not(any(windows, target_os = "linux")))]
    {
        0
    }
}

pub fn get_sys_ver() -> i32 {
    #[cfg(windows)]
    {
        3
    }
    #[cfg(not(windows))]
    {
        4
    }
}

pub fn get_sys_ver2() -> i32 {
    #[cfg(windows)]
    {
        win_api::get_sys_ver2()
    }
    #[cfg(not(windows))]
    {
        4
    }
}

pub fn get_tick_count() -> i32 {
    #[cfg(windows)]
    {
        win_api::get_tick_count() as i32
    }
    #[cfg(target_os = "linux")]
    {
        linux::uptime_ms()
    }
    #[cfg(not(any(windows, target_os = "linux")))]
    {
        static EPOCH: OnceLock<Instant> = OnceLock::new();
        let start = EPOCH.get_or_init(Instant::now);
        (start.elapsed().as_millis() & 0xFFFF_FFFF) as i32
    }
}

#[cfg(not(feature = "ert"))]
mod win32_dialog_reg_sys {
use super::*;

pub fn resolve_parent_hwnd(arg: Option<&MDataInf>) -> *mut c_void {
    let Some(a) = arg else {
        return ptr::null_mut();
    };
    let slot = value::copy_slot(a);
    #[cfg(not(feature = "ert"))]
    const DTP_WIN: DataType = 0x0001_0001;
    let data_type = slot.dt_data_type;
    unsafe {
        match data_type {
            #[cfg(not(feature = "ert"))]
            dt if dt == crate::runtime::form_archive::window_data_type(DTP_WIN) => {
                let hunit = edk::host::notify(
                    edk::abi::NotifySys::NRS_GET_UNIT_PTR,
                    slot.value.unit.form_id as usize,
                    slot.value.unit.unit_id as usize,
                );
                if hunit == 0 {
                    return ptr::null_mut();
                }
                let hwnd = crate::runtime::ui_host::get_hwnd_of_cwnd_object(hunit);
                if !hwnd.is_null() {
                    hwnd
                } else {
                    edk::host::cwnd::get_hwnd_from_hunit(hunit)
                }
            }
            SDT_INT => slot.value.int_val as isize as *mut c_void,
            SDT_INT_PTR => slot.value.intptr_val as *mut c_void,
            SDT_PTR => slot.value.uintptr_val as *mut c_void,
            _ => ptr::null_mut(),
        }
    }
}

pub fn msg_box(text: &str, buttons: i32, caption: &str, parent: *mut c_void) -> i32 {
    #[cfg(windows)]
    {
        win_api::message_box_w(parent, text, caption, buttons as u32)
    }
    #[cfg(not(windows))]
    {
        let _ = (text, buttons, caption, parent);
        0
    }
}

pub fn input_box(
    prompt: &str,
    title: &str,
    initial: &str,
    mode: i32,
    parent: *mut c_void,
) -> Option<String> {
    #[cfg(windows)]
    {
        win_api::run_input_box(parent, prompt, title, initial, mode)
    }
    #[cfg(not(windows))]
    {
        let _ = (prompt, title, initial, mode, parent);
        None
    }
}

pub fn open_many_file_dialog(
    title: &str,
    filter: &str,
    filter_idx: i32,
    init_dir: Option<&str>,
    no_change_dir: bool,
    parent: *mut c_void,
) -> Vec<String> {
    #[cfg(windows)]
    {
        win_api::open_many_file_dialog(
            parent,
            title,
            filter,
            filter_idx,
            init_dir,
            no_change_dir,
        )
    }
    #[cfg(not(windows))]
    {
        let _ = (title, filter, filter_idx, init_dir, no_change_dir, parent);
        Vec::new()
    }
}

pub fn capture_win_pic(hwnd_opt: Option<i32>, out_w: i32, out_h: i32) -> Vec<u8> {
    #[cfg(windows)]
    {
        let hwnd = hwnd_opt
            .filter(|&h| h != 0)
            .map(|h| h as isize as *mut c_void)
            .unwrap_or(ptr::null_mut());
        win_api::capture_window_bmp(hwnd, out_w, out_h)
    }
    #[cfg(not(windows))]
    {
        let _ = (hwnd_opt, out_w, out_h);
        Vec::new()
    }
}

// ---- Registry Helpers ----

#[cfg(windows)]
fn split_reg_path(root_id: i32, full_path: &str) -> (*mut c_void, String, String) {
    let hroot = win_api::reg_root_handle(root_id);
    match full_path.rfind('\\') {
        None => (hroot, String::new(), full_path.to_string()),
        Some(pos) => (
            hroot,
            full_path[..pos].to_string(),
            full_path[pos + 1..].to_string(),
        ),
    }
}

pub fn reg_get_setting_text(app: &str, sec: &str, key: &str, def: &str) -> String {
    #[cfg(windows)]
    {
        let sub = format!("Software\\{app}\\{sec}");
        win_api::reg_query_text(win_api::HKEY_CURRENT_USER, &sub, key)
            .unwrap_or_else(|| def.to_string())
    }
    #[cfg(not(windows))]
    {
        let _ = (app, sec, key);
        def.to_string()
    }
}

pub fn reg_get_setting_num(app: &str, sec: &str, key: &str, def: i32) -> i32 {
    #[cfg(windows)]
    {
        let sub = format!("Software\\{app}\\{sec}");
        win_api::reg_query_dword(win_api::HKEY_CURRENT_USER, &sub, key).unwrap_or(def)
    }
    #[cfg(not(windows))]
    {
        let _ = (app, sec, key);
        def
    }
}

pub fn reg_get_setting_bin(app: &str, sec: &str, key: &str, def: &[u8]) -> Vec<u8> {
    #[cfg(windows)]
    {
        let sub = format!("Software\\{app}\\{sec}");
        win_api::reg_query_bin(win_api::HKEY_CURRENT_USER, &sub, key)
            .unwrap_or_else(|| def.to_vec())
    }
    #[cfg(not(windows))]
    {
        let _ = (app, sec, key);
        def.to_vec()
    }
}

pub fn reg_save_setting(app: &str, sec: &str, key: &str, val: &MDataInf) -> bool {
    #[cfg(windows)]
    {
        let sub = format!("Software\\{app}\\{sec}");
        reg_write_mdata(win_api::HKEY_CURRENT_USER, &sub, key, val)
    }
    #[cfg(not(windows))]
    {
        let _ = (app, sec, key, val);
        false
    }
}

pub fn reg_delete_setting(app: &str, sec: Option<&str>, key: Option<&str>) -> bool {
    #[cfg(windows)]
    {
        let sec = sec.filter(|s| !s.is_empty());
        let key = key.filter(|s| !s.is_empty());
        match (sec, key) {
            (Some(s), Some(k)) => {
                let sub = format!("Software\\{app}\\{s}");
                win_api::reg_delete_value(win_api::HKEY_CURRENT_USER, &sub, k)
            }
            (Some(s), None) => {
                let sub = format!("Software\\{app}");
                win_api::reg_delete_key(win_api::HKEY_CURRENT_USER, &sub, s)
            }
            (None, _) => win_api::reg_delete_key(win_api::HKEY_CURRENT_USER, "Software", app),
        }
    }
    #[cfg(not(windows))]
    {
        let _ = (app, sec, key);
        false
    }
}

pub fn reg_get_item_text(root_id: i32, full_path: &str, def: &str) -> String {
    #[cfg(windows)]
    {
        let (hroot, sub, val_name) = split_reg_path(root_id, full_path);
        win_api::reg_query_text(hroot, &sub, &val_name).unwrap_or_else(|| def.to_string())
    }
    #[cfg(not(windows))]
    {
        let _ = (root_id, full_path);
        def.to_string()
    }
}

pub fn reg_get_item_num(root_id: i32, full_path: &str, def: i32) -> i32 {
    #[cfg(windows)]
    {
        let (hroot, sub, val_name) = split_reg_path(root_id, full_path);
        win_api::reg_query_dword(hroot, &sub, &val_name).unwrap_or(def)
    }
    #[cfg(not(windows))]
    {
        let _ = (root_id, full_path);
        def
    }
}

pub fn reg_get_item_bin(root_id: i32, full_path: &str, def: &[u8]) -> Vec<u8> {
    #[cfg(windows)]
    {
        let (hroot, sub, val_name) = split_reg_path(root_id, full_path);
        win_api::reg_query_bin(hroot, &sub, &val_name).unwrap_or_else(|| def.to_vec())
    }
    #[cfg(not(windows))]
    {
        let _ = (root_id, full_path);
        def.to_vec()
    }
}

pub fn reg_save_item(root_id: i32, full_path: &str, val: &MDataInf) -> bool {
    #[cfg(windows)]
    {
        let (hroot, sub, val_name) = split_reg_path(root_id, full_path);
        reg_write_mdata(hroot, &sub, &val_name, val)
    }
    #[cfg(not(windows))]
    {
        let _ = (root_id, full_path, val);
        false
    }
}

pub fn reg_delete_item(root_id: i32, full_path: &str) -> bool {
    #[cfg(windows)]
    {
        let (hroot, sub, val_name) = split_reg_path(root_id, full_path);
        if win_api::reg_delete_value(hroot, &sub, &val_name) {
            return true;
        }
        win_api::reg_delete_key(hroot, "", full_path)
    }
    #[cfg(not(windows))]
    {
        let _ = (root_id, full_path);
        false
    }
}

pub fn reg_item_exists(root_id: i32, full_path: &str) -> bool {
    #[cfg(windows)]
    {
        let (hroot, sub, val_name) = split_reg_path(root_id, full_path);
        win_api::reg_value_exists(hroot, &sub, &val_name)
    }
    #[cfg(not(windows))]
    {
        let _ = (root_id, full_path);
        false
    }
}

#[cfg(windows)]
fn reg_write_mdata(hroot: *mut c_void, sub: &str, val_name: &str, arg: &MDataInf) -> bool {
    let slot = value::copy_slot(arg);
    if value::is_numeric_type(slot.dt_data_type) {
        let v = value::read_i32(&slot) as u32;
        win_api::reg_set_dword(hroot, sub, val_name, v)
    } else if slot.dt_data_type == SDT_TEXT {
        let s = unsafe { value::read_text(&slot) };
        win_api::reg_set_text(hroot, sub, val_name, s)
    } else if slot.dt_data_type == SDT_BIN {
        let b = unsafe { value::read_bytes(&slot) };
        win_api::reg_set_bin(hroot, sub, val_name, b)
    } else {
        false
    }
}

} // mod win32_dialog_reg_sys

#[cfg(not(feature = "ert"))]
pub use win32_dialog_reg_sys::*;

/// Runtime variable swap for `[669] 交换变量` and `[670] 强制交换变量`.
pub fn swap_vars(a: &MDataInf, b: &MDataInf, check_same_type: bool) {
    let sa = value::copy_slot(a);
    let sb = value::copy_slot(b);
    if check_same_type && sa.dt_data_type != sb.dt_data_type {
        return;
    }
    let sz_a = if value::is_array_dt(sa.dt_data_type) {
        core::mem::size_of::<*mut c_void>()
    } else {
        value::sys_data_type_size(sa.dt_data_type)
    };
    let sz_b = if value::is_array_dt(sb.dt_data_type) {
        core::mem::size_of::<*mut c_void>()
    } else {
        value::sys_data_type_size(sb.dt_data_type)
    };
    if sz_a == 0 || sz_a != sz_b {
        return;
    }
    unsafe {
        let pa = sa.value.p_int as *mut u8;
        let pb = sb.value.p_int as *mut u8;
        if pa.is_null() || pb.is_null() || pa == pb {
            return;
        }
        for i in 0..sz_a {
            let va = ptr::read_unaligned(pa.add(i));
            let vb = ptr::read_unaligned(pb.add(i));
            ptr::write_unaligned(pa.add(i), vb);
            ptr::write_unaligned(pb.add(i), va);
        }
    }
}
