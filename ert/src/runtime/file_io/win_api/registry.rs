use core::ffi::c_void;
use core::ptr;

use edk::ui::{from_wide, to_wide_nul};

use super::*;

pub const HKEY_CLASSES_ROOT: *mut c_void = 0x8000_0000usize as *mut c_void;
pub const HKEY_CURRENT_USER: *mut c_void = 0x8000_0001usize as *mut c_void;
pub const HKEY_LOCAL_MACHINE: *mut c_void = 0x8000_0002usize as *mut c_void;
pub const HKEY_USERS: *mut c_void = 0x8000_0003usize as *mut c_void;
pub const HKEY_CURRENT_CONFIG: *mut c_void = 0x8000_0005usize as *mut c_void;

pub fn reg_root_handle(id: i32) -> *mut c_void {
    match id {
        1 => HKEY_CLASSES_ROOT,
        2 => HKEY_CURRENT_CONFIG,
        4 => HKEY_LOCAL_MACHINE,
        5 => HKEY_USERS,
        _ => HKEY_CURRENT_USER,
    }
}

// ---- Pure `*W` Registry Helpers ----

const KEY_READ: u32 = 0x20019;
const KEY_WRITE: u32 = 0x20006;
const REG_SZ: u32 = 1;
const REG_EXPAND_SZ: u32 = 2;
const REG_BINARY: u32 = 3;
const REG_DWORD: u32 = 4;

pub fn reg_query_text(hroot: *mut c_void, sub: &str, val_name: &str) -> Option<String> {
    let ws = to_wide_nul(sub);
    let wv = to_wide_nul(val_name);
    unsafe {
        let mut hkey: *mut c_void = ptr::null_mut();
        if RegOpenKeyExW(hroot, ws.as_ptr(), 0, KEY_READ, &mut hkey) != 0 {
            return None;
        }
        let mut ty = 0u32;
        let mut cb = 0u32;
        let st = RegQueryValueExW(
            hkey,
            wv.as_ptr(),
            ptr::null_mut(),
            &mut ty,
            ptr::null_mut(),
            &mut cb,
        );
        if st != 0 || (ty != REG_SZ && ty != REG_EXPAND_SZ) {
            let _ = RegCloseKey(hkey);
            return None;
        }
        let u16_len = (cb as usize).div_ceil(2) + 1;
        let mut buf = vec![0u16; u16_len];
        let mut cb2 = (buf.len() * 2) as u32;
        let ok = RegQueryValueExW(
            hkey,
            wv.as_ptr(),
            ptr::null_mut(),
            ptr::null_mut(),
            buf.as_mut_ptr() as *mut u8,
            &mut cb2,
        ) == 0;
        let _ = RegCloseKey(hkey);
        if !ok {
            return None;
        }
        if ty == REG_EXPAND_SZ {
            let needed = ExpandEnvironmentStringsW(buf.as_ptr(), ptr::null_mut(), 0);
            if needed > 0 {
                let mut exp = vec![0u16; needed as usize + 1];
                let written = ExpandEnvironmentStringsW(buf.as_ptr(), exp.as_mut_ptr(), exp.len() as u32);
                if written > 0 {
                    return Some(from_wide(&exp));
                }
            }
        }
        Some(from_wide(&buf))
    }
}

pub fn reg_query_dword(hroot: *mut c_void, sub: &str, val_name: &str) -> Option<i32> {
    let ws = to_wide_nul(sub);
    let wv = to_wide_nul(val_name);
    unsafe {
        let mut hkey: *mut c_void = ptr::null_mut();
        if RegOpenKeyExW(hroot, ws.as_ptr(), 0, KEY_READ, &mut hkey) != 0 {
            return None;
        }
        let mut ty = 0u32;
        let mut dw = 0u32;
        let mut cb = 4u32;
        let st = RegQueryValueExW(
            hkey,
            wv.as_ptr(),
            ptr::null_mut(),
            &mut ty,
            &mut dw as *mut u32 as *mut u8,
            &mut cb,
        );
        let _ = RegCloseKey(hkey);
        if st == 0 && ty == REG_DWORD {
            Some(dw as i32)
        } else {
            None
        }
    }
}

pub fn reg_query_bin(hroot: *mut c_void, sub: &str, val_name: &str) -> Option<Vec<u8>> {
    let ws = to_wide_nul(sub);
    let wv = to_wide_nul(val_name);
    unsafe {
        let mut hkey: *mut c_void = ptr::null_mut();
        if RegOpenKeyExW(hroot, ws.as_ptr(), 0, KEY_READ, &mut hkey) != 0 {
            return None;
        }
        let mut ty = 0u32;
        let mut cb = 0u32;
        let st = RegQueryValueExW(
            hkey,
            wv.as_ptr(),
            ptr::null_mut(),
            &mut ty,
            ptr::null_mut(),
            &mut cb,
        );
        if st != 0 || ty != REG_BINARY {
            let _ = RegCloseKey(hkey);
            return None;
        }
        let mut buf = vec![0u8; cb as usize];
        let mut cb2 = cb;
        let ok = if cb == 0 {
            true
        } else {
            RegQueryValueExW(
                hkey,
                wv.as_ptr(),
                ptr::null_mut(),
                ptr::null_mut(),
                buf.as_mut_ptr(),
                &mut cb2,
            ) == 0
        };
        let _ = RegCloseKey(hkey);
        if ok {
            buf.truncate(cb2 as usize);
            Some(buf)
        } else {
            None
        }
    }
}

fn reg_open_or_create_write(hroot: *mut c_void, sub: &str) -> *mut c_void {
    let ws = to_wide_nul(sub);
    unsafe {
        let mut hkey: *mut c_void = ptr::null_mut();
        if RegOpenKeyExW(hroot, ws.as_ptr(), 0, KEY_WRITE, &mut hkey) == 0 {
            return hkey;
        }
        let mut disp = 0u32;
        if RegCreateKeyExW(
            hroot,
            ws.as_ptr(),
            0,
            ptr::null_mut(),
            0,
            KEY_WRITE,
            ptr::null_mut(),
            &mut hkey,
            &mut disp,
        ) == 0
        {
            hkey
        } else {
            ptr::null_mut()
        }
    }
}

pub fn reg_set_text(hroot: *mut c_void, sub: &str, val_name: &str, text: &str) -> bool {
    let hkey = reg_open_or_create_write(hroot, sub);
    if hkey.is_null() {
        return false;
    }
    let wv = to_wide_nul(val_name);
    let wt = to_wide_nul(text);
    let ok = unsafe {
        RegSetValueExW(
            hkey,
            wv.as_ptr(),
            0,
            REG_SZ,
            wt.as_ptr() as *const u8,
            (wt.len() * 2) as u32,
        ) == 0
    };
    unsafe {
        let _ = RegCloseKey(hkey);
    }
    ok
}

pub fn reg_set_dword(hroot: *mut c_void, sub: &str, val_name: &str, val: u32) -> bool {
    let hkey = reg_open_or_create_write(hroot, sub);
    if hkey.is_null() {
        return false;
    }
    let wv = to_wide_nul(val_name);
    let ok = unsafe {
        RegSetValueExW(
            hkey,
            wv.as_ptr(),
            0,
            REG_DWORD,
            &val as *const u32 as *const u8,
            4,
        ) == 0
    };
    unsafe {
        let _ = RegCloseKey(hkey);
    }
    ok
}

pub fn reg_set_bin(hroot: *mut c_void, sub: &str, val_name: &str, data: &[u8]) -> bool {
    let hkey = reg_open_or_create_write(hroot, sub);
    if hkey.is_null() {
        return false;
    }
    let wv = to_wide_nul(val_name);
    let ptr_data = if data.is_empty() {
        &0u8 as *const u8
    } else {
        data.as_ptr()
    };
    let ok = unsafe {
        RegSetValueExW(hkey, wv.as_ptr(), 0, REG_BINARY, ptr_data, data.len() as u32) == 0
    };
    unsafe {
        let _ = RegCloseKey(hkey);
    }
    ok
}

pub fn reg_delete_value(hroot: *mut c_void, sub: &str, val_name: &str) -> bool {
    let ws = to_wide_nul(sub);
    let wv = to_wide_nul(val_name);
    unsafe {
        let mut hkey: *mut c_void = ptr::null_mut();
        if RegOpenKeyExW(hroot, ws.as_ptr(), 0, KEY_WRITE, &mut hkey) != 0 {
            return false;
        }
        let ok = RegDeleteValueW(hkey, wv.as_ptr()) == 0;
        let _ = RegCloseKey(hkey);
        ok
    }
}

pub fn reg_delete_key(hroot: *mut c_void, parent: &str, sub: &str) -> bool {
    if parent.is_empty() {
        let ws = to_wide_nul(sub);
        return unsafe { RegDeleteKeyW(hroot, ws.as_ptr()) == 0 };
    }
    let wp = to_wide_nul(parent);
    let ws = to_wide_nul(sub);
    unsafe {
        let mut hkey: *mut c_void = ptr::null_mut();
        if RegOpenKeyExW(hroot, wp.as_ptr(), 0, KEY_WRITE, &mut hkey) != 0 {
            return false;
        }
        let ok = RegDeleteKeyW(hkey, ws.as_ptr()) == 0;
        let _ = RegCloseKey(hkey);
        ok
    }
}

pub fn reg_value_exists(hroot: *mut c_void, sub: &str, val_name: &str) -> bool {
    let ws = to_wide_nul(sub);
    let wv = to_wide_nul(val_name);
    unsafe {
        let mut hkey: *mut c_void = ptr::null_mut();
        if RegOpenKeyExW(hroot, ws.as_ptr(), 0, KEY_READ, &mut hkey) != 0 {
            return false;
        }
        let mut ty = 0u32;
        let mut cb = 0u32;
        let ok = RegQueryValueExW(
            hkey,
            wv.as_ptr(),
            ptr::null_mut(),
            &mut ty,
            ptr::null_mut(),
            &mut cb,
        ) == 0;
        let _ = RegCloseKey(hkey);
        ok
    }
}

