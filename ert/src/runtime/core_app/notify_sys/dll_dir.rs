//! 动态 DLL 命令解析（`_GetDllCmdAdr`）与目录枚举（`_krnl_MADir` / `_krnl_MAFindClose`）。

use crate::runtime::core_app::*;

#[cfg(windows)]
fn parse_dll_export_key(name: *const c_char) -> Option<*const u8> {
    if name.is_null() {
        return None;
    }
    let bytes = unsafe { CStr::from_ptr(name).to_bytes() };
    if bytes.is_empty() {
        return None;
    }
    if bytes[0] != b'#' {
        return Some(name as *const u8);
    }
    let s = core::str::from_utf8(&bytes[1..]).ok()?;
    let ord: u16 = s.parse().ok()?;
    if ord == 0 {
        None
    } else {
        Some(ord as usize as *const u8)
    }
}

#[cfg(not(feature = "win32-provider"))]
pub(crate) fn set_dll_search_path(path: &str) -> String {
    let mut next = path.to_owned();
    if !next.is_empty() && !next.ends_with(std::path::MAIN_SEPARATOR) && !next.ends_with('/') {
        next.push(std::path::MAIN_SEPARATOR);
    }
    let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
    std::mem::replace(&mut g.dll_search_path, next)
}

#[cfg(target_os = "linux")]
pub(crate) fn redirect_library(file: &str, name: &str) -> bool {
    if file.is_empty() {
        let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
        g.next_dll_lib = 0;
        g.next_dll_name.clear();
        return true;
    }
    let (Ok(path), Ok(symbol)) = (CString::new(file), CString::new(name)) else { return false };
    // Module constructors and destructors may reenter the runtime.
    let handle = unsafe { libc::dlopen(path.as_ptr(), libc::RTLD_NOW | libc::RTLD_LOCAL) };
    if handle.is_null() { return false; }
    if !name.is_empty() && unsafe { libc::dlsym(handle, symbol.as_ptr()) }.is_null() {
        unsafe { libc::dlclose(handle); }
        return false;
    }
    let duplicate = {
        let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
        g.next_dll_lib = handle as usize;
        g.next_dll_name = name.to_owned();
        // The function pointer must outlive the call, including reentrant calls.
        !g.redirected_modules.insert(handle as usize)
    };
    if duplicate { unsafe { libc::dlclose(handle); } }
    true
}

pub fn resolve_dll_command(index: u32) -> *mut c_void {
    #[cfg(unix)]
    {
        const RTLD_NOW: i32 = 2;
        extern "C" {
            fn dlopen(filename: *const c_char, flags: i32) -> *mut c_void;
            fn dlsym(handle: *mut c_void, symbol: *const c_char) -> *mut c_void;
            fn dlclose(handle: *mut c_void) -> i32;
        }
        let idx = index as usize;
        #[cfg(target_os = "linux")]
        {
            let redirect = {
                let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
                if g.next_dll_lib == 0 || idx >= g.dll_commands.len() {
                    None
                } else {
                    let handle = core::mem::take(&mut g.next_dll_lib);
                    let name = core::mem::take(&mut g.next_dll_name);
                    let original = g.dll_commands[idx] as *const c_char;
                    let symbol = if name.is_empty() && !original.is_null() {
                        unsafe { CStr::from_ptr(original).to_owned() }
                    } else {
                        CString::new(name).unwrap_or_default()
                    };
                    Some((handle, symbol))
                }
            };
            if let Some((handle, symbol)) = redirect {
                let p = unsafe { libc::dlsym(handle as *mut c_void, symbol.as_ptr()) };
                if p.is_null() {
                    report_error(&format!("找不到转向后的共享库符号 {}", symbol.to_string_lossy()), 0, 0, 0);
                }
                return p;
            }
        }
        let (file_ptr, cmd_ptr, search_dir) = {
            let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
            if idx >= g.dll_addrs.len() || idx >= g.dll_files.len() || idx >= g.dll_commands.len() {
                return ptr::null_mut();
            }
            if g.dll_addrs[idx] != 0 {
                return g.dll_addrs[idx] as *mut c_void;
            }
            (
                g.dll_files[idx] as *const c_char,
                g.dll_commands[idx] as *const c_char,
                g.dll_search_path.clone(),
            )
        };
        if cmd_ptr.is_null() {
            return ptr::null_mut();
        }
        let cmd_str = unsafe { CStr::from_ptr(cmd_ptr).to_string_lossy().into_owned() };
        let Ok(cmd_cstr) = CString::new(cmd_str.as_str()) else {
            return ptr::null_mut();
        };
        let file_str = if file_ptr.is_null() {
            String::new()
        } else {
            unsafe { CStr::from_ptr(file_ptr).to_string_lossy().trim().to_string() }
        };

        let mut loaded_mod: *mut c_void = ptr::null_mut();
        let mut found: *mut c_void = ptr::null_mut();

        if file_str.is_empty() {
            // 优先在全局符号表（libc/libm 等已载入库）中解析
            let p = unsafe { dlsym(ptr::null_mut(), cmd_cstr.as_ptr()) };
            if !p.is_null() {
                found = p;
            } else {
                for sys in ["libc.so.6", "libm.so.6", "libdl.so.2", "libpthread.so.0"] {
                    if let Ok(cs) = CString::new(sys) {
                        let h = unsafe { dlopen(cs.as_ptr(), RTLD_NOW) };
                        if !h.is_null() {
                            let p = unsafe { dlsym(h, cmd_cstr.as_ptr()) };
                            if !p.is_null() {
                                loaded_mod = h;
                                found = p;
                                break;
                            }
                            unsafe { let _ = dlclose(h); }
                        }
                    }
                }
            }
        } else {
            let mut candidates: Vec<String> = Vec::new();
            let push_variants = |list: &mut Vec<String>, base: &str| {
                list.push(base.to_string());
                if !base.contains(".so") {
                    list.push(format!("{base}.so"));
                }
            };
            if !search_dir.is_empty() && !std::path::Path::new(&file_str).is_absolute() {
                let p = std::path::Path::new(&search_dir).join(&file_str);
                push_variants(&mut candidates, &p.to_string_lossy());
            }
            if !std::path::Path::new(&file_str).is_absolute() {
                let dir = program_paths().exe_dir.to_str().unwrap_or_default();
                if !dir.is_empty() && dir != search_dir {
                    let p = std::path::Path::new(dir).join(&file_str);
                    push_variants(&mut candidates, &p.to_string_lossy());
                }
            }
            push_variants(&mut candidates, &file_str);

            for cand in candidates {
                let Ok(cs) = CString::new(cand.as_str()) else { continue };
                let h = unsafe { dlopen(cs.as_ptr(), RTLD_NOW) };
                if !h.is_null() {
                    let p = unsafe { dlsym(h, cmd_cstr.as_ptr()) };
                    if !p.is_null() {
                        loaded_mod = h;
                        found = p;
                        break;
                    }
                    unsafe { let _ = dlclose(h); }
                }
            }
        }

        if found.is_null() {
            report_error(
                &format!("无法找到指定共享库文件“{file_str}”中的输出命令“{cmd_str}”"),
                0,
                0,
                0,
            );
            return ptr::null_mut();
        }

        let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
        if idx < g.dll_addrs.len() {
            if g.dll_addrs[idx] == 0 {
                g.dll_modules[idx] = loaded_mod as usize;
                g.dll_addrs[idx] = found as usize;
            } else if !loaded_mod.is_null() {
                unsafe { let _ = dlclose(loaded_mod); }
            }
            return g.dll_addrs[idx] as *mut c_void;
        }
        found
    }
    #[cfg(not(any(windows, unix)))]
    {
        let _ = index;
        ptr::null_mut()
    }
    #[cfg(windows)]
    {
        let idx = index as usize;
        // 1. Check one-shot override (`next_dll_lib`) or cached address.
        let (file_ptr, cmd_ptr, search_dir) = {
            let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
            if g.next_dll_lib != 0 {
                let hlib = g.next_dll_lib as *mut c_void;
                let override_name = core::mem::take(&mut g.next_dll_name);
                g.next_dll_lib = 0;
                let name_cstr = if !override_name.is_empty() {
                    CString::new(override_name).ok()
                } else {
                    None
                };
                let raw_name = if let Some(ref cs) = name_cstr {
                    cs.as_ptr()
                } else if idx < g.dll_commands.len() {
                    g.dll_commands[idx] as *const c_char
                } else {
                    ptr::null()
                };
                drop(g);
                if let Some(key) = parse_dll_export_key(raw_name) {
                    let pfn = unsafe { win_sys::GetProcAddress(hlib, key) };
                    if !pfn.is_null() {
                        return pfn;
                    }
                }
                let disp = if raw_name.is_null() {
                    String::new()
                } else {
                    unsafe { CStr::from_ptr(raw_name).to_string_lossy().into_owned() }
                };
                report_error(&format!("无法找到指定DLL库文件中的输出命令“{disp}”"), 0, 0, 0);
                return ptr::null_mut();
            }

            if idx >= g.dll_addrs.len() || idx >= g.dll_files.len() || idx >= g.dll_commands.len() {
                return ptr::null_mut();
            }
            if g.dll_addrs[idx] != 0 {
                return g.dll_addrs[idx] as *mut c_void;
            }
            (
                g.dll_files[idx] as *const c_char,
                g.dll_commands[idx] as *const c_char,
                g.dll_search_path.clone(),
            )
        };

        let Some(export_key) = parse_dll_export_key(cmd_ptr) else {
            return ptr::null_mut();
        };
        let file_str = if file_ptr.is_null() {
            String::new()
        } else {
            unsafe { CStr::from_ptr(file_ptr).to_string_lossy().trim().to_string() }
        };

        let mut loaded_mod: *mut c_void = ptr::null_mut();
        let mut found: *mut c_void = ptr::null_mut();

        if file_str.is_empty() {
            // Empty DLL file name -> search standard Windows system DLLs (exact Easy Language rule).
            const SYS_DLLS: [&str; 9] = [
                "user32.dll",
                "kernel32.dll",
                "gdi32.dll",
                "advapi32.dll",
                "shell32.dll",
                "winmm.dll",
                "comdlg32.dll",
                "ole32.dll",
                "oleaut32.dll",
            ];
            for sys in SYS_DLLS {
                let w = edk::ui::to_wide_nul(sys);
                let h = unsafe { win_sys::LoadLibraryW(w.as_ptr()) };
                if !h.is_null() {
                    let p = unsafe { win_sys::GetProcAddress(h, export_key) };
                    if !p.is_null() {
                        loaded_mod = h;
                        found = p;
                        break;
                    }
                    unsafe {
                        let _ = win_sys::FreeLibrary(h);
                    }
                }
            }
        } else {
            let mut candidates = Vec::new();
            let has_sep = file_str.contains('\\') || file_str.contains('/');
            if !has_sep && !search_dir.is_empty() {
                candidates.push(format!("{search_dir}{file_str}"));
            }
            candidates.push(file_str.clone());
            if !file_str.to_ascii_lowercase().ends_with(".dll") {
                if !has_sep && !search_dir.is_empty() {
                    candidates.push(format!("{search_dir}{file_str}.dll"));
                }
                candidates.push(format!("{file_str}.dll"));
            }
            for cand in candidates {
                let w = edk::ui::to_wide_nul(&cand);
                let flags = if cand.contains('\\') || cand.contains('/') {
                    win_sys::LOAD_WITH_ALTERED_SEARCH_PATH
                } else {
                    0
                };
                let h = unsafe {
                    if flags != 0 {
                        win_sys::LoadLibraryExW(w.as_ptr(), ptr::null_mut(), flags)
                    } else {
                        win_sys::LoadLibraryW(w.as_ptr())
                    }
                };
                if !h.is_null() {
                    let p = unsafe { win_sys::GetProcAddress(h, export_key) };
                    if !p.is_null() {
                        loaded_mod = h;
                        found = p;
                        break;
                    }
                    unsafe {
                        let _ = win_sys::FreeLibrary(h);
                    }
                }
            }
        }

        if found.is_null() {
            let cmd_disp = if cmd_ptr.is_null() {
                String::new()
            } else {
                unsafe { CStr::from_ptr(cmd_ptr).to_string_lossy().into_owned() }
            };
            report_error(
                &format!("无法找到指定DLL库文件“{file_str}”中的输出命令“{cmd_disp}”"),
                0,
                0,
                0,
            );
            return ptr::null_mut();
        }

        let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
        if idx < g.dll_addrs.len() {
            if g.dll_addrs[idx] == 0 {
                g.dll_modules[idx] = loaded_mod as usize;
                g.dll_addrs[idx] = found as usize;
            } else if !loaded_mod.is_null() {
                unsafe {
                    let _ = win_sys::FreeLibrary(loaded_mod);
                }
            }
            return g.dll_addrs[idx] as *mut c_void;
        }
        found
    }
}

/// `_krnl_MADir` — UTF-8 Win32 `FindFirstFileW` / `FindNextFileW` with Easy Language attribute filter.
pub fn krnl_dir(
    pattern: *const c_char,
    attr: i32,
    flag: i32,
    pp_find: *mut *mut c_void,
) -> *mut c_char {
    #[cfg(target_os = "linux")]
    {
        let mut cursor = if pp_find.is_null() { 0 } else { unsafe { *pp_find as usize } };
        let pattern = if pattern.is_null() { None } else {
            Some(unsafe { CStr::from_ptr(pattern) }.to_string_lossy())
        };
        let mask = if flag != 0 { -1 } else { attr & 0x37 };
        let name = file_io::linux::find_next(&mut cursor, pattern.as_deref(), mask);
        if pp_find.is_null() {
            file_io::linux::find_close(cursor);
        } else {
            unsafe { *pp_find = cursor as *mut c_void };
        }
        name.map_or(ptr::null_mut(), |name| clone_text_bytes(name.as_bytes()))
    }
    #[cfg(not(any(windows, target_os = "linux")))]
    {
        let _ = (pattern, attr, flag, pp_find);
        ptr::null_mut()
    }
    #[cfg(windows)]
    {
        let mask: u32 = if flag != 0 { u32::MAX } else { (attr as u32) & 0x37 };
        let mut is_continue = pattern.is_null() || unsafe { *pattern == 0 };
        let mut h_find = if !pp_find.is_null() {
            unsafe { *pp_find }
        } else {
            ptr::null_mut()
        };

        if is_continue && h_find.is_null() {
            if !pp_find.is_null() {
                unsafe { *pp_find = ptr::null_mut() };
            }
            return ptr::null_mut();
        }

        let mut found_name: Option<String> = None;

        loop {
            let (attrs, name) = if !is_continue {
                if !h_find.is_null() {
                    file_io::find_close_raw(h_find);
                }
                let pat = unsafe { CStr::from_ptr(pattern).to_string_lossy() };
                match file_io::find_first_entry(&pat) {
                    Some((h, a, n)) => {
                        h_find = h;
                        is_continue = true;
                        (a, n)
                    }
                    None => {
                        h_find = ptr::null_mut();
                        break;
                    }
                }
            } else {
                match file_io::find_next_entry(h_find) {
                    Some((a, n)) => (a, n),
                    None => break,
                }
            };

            let matched = if mask == 0 {
                attrs == 0
            } else if mask == u32::MAX {
                (attrs & win_sys::FILE_ATTRIBUTE_DIRECTORY) == 0
            } else {
                (attrs & mask) != 0
            };
            if matched {
                found_name = Some(name);
                break;
            }
        }

        if found_name.is_none() && !h_find.is_null() {
            file_io::find_close_raw(h_find);
            h_find = ptr::null_mut();
        }
        if !pp_find.is_null() {
            unsafe { *pp_find = h_find };
        } else if !h_find.is_null() {
            file_io::find_close_raw(h_find);
        }
        match found_name {
            Some(name) => clone_text_bytes(name.as_bytes()),
            None => ptr::null_mut(),
        }
    }
}

pub fn krnl_find_close(h_find: *mut c_void) {
    #[cfg(windows)]
    file_io::find_close_raw(h_find);
    #[cfg(target_os = "linux")]
    file_io::linux::find_close(h_find as usize);
    #[cfg(not(any(windows, target_os = "linux")))]
    let _ = h_find;
}
