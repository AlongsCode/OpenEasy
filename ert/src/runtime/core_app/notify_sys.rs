use super::*;

// 10. Dynamic DLL Command Resolution (`_GetDllCmdAdr`) & Directory Search (`_krnl_MADir`)

#[cfg(windows)]
pub(super) fn parse_dll_export_key(name: *const c_char) -> Option<*const u8> {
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

// 11. Full `ProcessNotifySys` (`NAS_*` + `NRS_*` Host Notification Dispatcher)

pub(super) fn convert_num_to_int(inf: &MDataInf) -> i32 {
    let real = unsafe {
        match inf.dt_data_type {
            SDT_BYTE => return inf.value.byte_val as i32,
            SDT_SHORT => return inf.value.short_val as i32,
            SDT_UINT16 => return inf.value.uint16_val as i32,
            SDT_INT => return inf.value.int_val,
            SDT_UINT32 => return inf.value.uint_val as i32,
            SDT_INT64 => return inf.value.int64_val as i32,
            SDT_UINT64 => return inf.value.uint64_val as i32,
            SDT_FLOAT => inf.value.float_val as f64,
            SDT_DOUBLE => inf.value.double_val,
            _ => {
                report_error("欲转换数据类型不是数值", 0, 0, 0);
                return 0;
            }
        }
    };
    const LIMIT: f64 = 9_223_372_036_854_775_808.0;
    if real >= -LIMIT && real < LIMIT {
        (real as i64) as i32
    } else {
        0
    }
}

pub(super) unsafe extern "system" fn process_mimalloc_notify(
    msg: NotifySys,
    p1: NotifyParam,
    p2: NotifyParam,
) -> NotifyRet {
    let bytes = match msg {
        NotifySys::NRS_MALLOC => p1 as u32,
        NotifySys::NRS_MREALLOC if p1 == 0 => p2 as u32,
        _ => return process_notify_sys(msg, p1, p2),
    };
    let p = notification_heap::alloc(bytes, true);
    if p.is_null() && (msg != NotifySys::NRS_MALLOC || p2 == 0) {
        report_error(&format!("分配 {bytes} 字节内存失败!"), 0, 0, 0);
    }
    p as NotifyRet
}

/// ABI callback used by legacy support libraries and the default core.
pub unsafe extern "system" fn process_notify_sys(
    msg: NotifySys,
    p1: NotifyParam,
    p2: NotifyParam,
) -> NotifyRet {
    match msg {
        // ---- NAS_* (Shared IDE / Runtime Services) ----
        #[cfg(not(feature = "ert"))]
        NotifySys::NAS_GET_APP_ICON => {
            #[cfg(windows)]
            if p1 != 0 {
                #[repr(C)]
                struct AppIcon {
                    big: Handle,
                    small: Handle,
                }
                let out = &mut *(p1 as *mut AppIcon);
                let hinst = ui_common::current_hmodule();
                let mut ico = win_sys::LoadIconW(hinst, 1usize as *const u16);
                if ico.is_null() {
                    ico = win_sys::LoadIconW(ptr::null_mut(), 32512usize as *const u16);
                }
                out.big = ico;
                out.small = ico;
            }
            0
        }
        NotifySys::NAS_GET_LIB_DATA_TYPE_INFO => {
            get_lib_data_type_info(p1 as DataType, None) as NotifyRet
        }
        #[cfg(not(feature = "ert"))]
        NotifySys::NAS_GET_HBITMAP => image::try_dispatch_notify_image(
            NotifyLib::NAS_GET_HBITMAP,
            p1,
            p2,
        )
        .unwrap_or(0),
        NotifySys::NAS_GET_LANG_ID => Lang::UTF8.raw() as NotifyRet,
        NotifySys::NAS_GET_VER => if cfg!(feature = "ert") { 1 } else { 0x0007_0005 },
        NotifySys::NAS_GET_PATH => {
            if p2 != 0 {
                // 旧 NAS 接口规定调用方提供 MAX_PATH 字节。
                program_paths().nas_path(p1, &mut *(p2 as *mut [u8; 260]));
            }
            0
        }
        #[cfg(not(feature = "ert"))]
        NotifySys::NAS_CREATE_CWND_OBJECT_FROM_HWND => {
            ui_host::try_dispatch_notify_lib(NotifyLib::NAS_CREATE_CWND_OBJECT_FROM_HWND, p1, p2)
                .unwrap_or(0)
        }
        #[cfg(not(feature = "ert"))]
        NotifySys::NAS_DELETE_CWND_OBJECT => {
            ui_host::try_dispatch_notify_lib(NotifyLib::NAS_DELETE_CWND_OBJECT, p1, p2)
                .unwrap_or(notify_result::ERR)
        }
        #[cfg(not(feature = "ert"))]
        NotifySys::NAS_DETACH_CWND_OBJECT => {
            ui_host::try_dispatch_notify_lib(NotifyLib::NAS_DETACH_CWND_OBJECT, p1, p2).unwrap_or(0)
        }
        #[cfg(not(feature = "ert"))]
        NotifySys::NAS_GET_HWND_OF_CWND_OBJECT => {
            ui_host::try_dispatch_notify_lib(NotifyLib::NAS_GET_HWND_OF_CWND_OBJECT, p1, p2)
                .unwrap_or(0)
        }
        #[cfg(not(feature = "ert"))]
        NotifySys::NAS_ATTACH_CWND_OBJECT => {
            ui_host::try_dispatch_notify_lib(NotifyLib::NAS_ATTACH_CWND_OBJECT, p1, p2).unwrap_or(0)
        }
        #[cfg(not(feature = "ert"))]
        NotifySys::NAS_REGISTER_IDLE_CALLBACK => {
            if p1 != 0 {
                #[repr(C)]
                struct Req {
                    hwnd: Handle,
                    cb: Option<extern "C" fn(*mut c_void)>,
                    arg: *mut c_void,
                }
                let r = &*(p1 as *const Req);
                register_idle_callback(r.hwnd, r.cb, r.arg);
            }
            0
        }
        #[cfg(not(feature = "ert"))]
        NotifySys::NAS_UNREGISTER_IDLE_CALLBACK => {
            unregister_idle_callback(p1 as Handle);
            0
        }
        #[cfg(not(feature = "ert"))]
        NotifySys::NAS_IS_EWIN => {
            let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
            if g.forms.is_e_win(p1 as Handle) { 1 } else { 0 }
        }
        #[cfg(not(feature = "ert"))]
        NotifySys::NAS_GET_PIC_DATA_TYPE => {
            image::try_dispatch_notify_image(NotifyLib::NAS_GET_PIC_DATA_TYPE, p1, p2).unwrap_or(0)
        }
        #[cfg(not(feature = "ert"))]
        NotifySys::NAS_DECODE_IMAGE_RGBA => {
            image::try_dispatch_notify_image(NotifyLib::NAS_DECODE_IMAGE_RGBA, p1, p2).unwrap_or(0)
        }
        #[cfg(not(feature = "ert"))]
        NotifySys::NAS_FREE_DECODED_IMAGE => {
            image::try_dispatch_notify_image(NotifyLib::NAS_FREE_DECODED_IMAGE, p1, p2).unwrap_or(0)
        }
        #[cfg(not(feature = "ert"))]
        NotifySys::NAS_GET_GUI_VTABLE => crate::runtime::gui::query(),
        NotifySys::NAS_GET_JSON_VTABLE => notify_ptr(json::vtable()),
        NotifySys::NAS_GET_ASYNC_VTABLE => notify_ptr(async_rt::vtable()),
        NotifySys::NAS_REGISTER_SERVICE => {
            service_registry::register_service_raw(p1 as *const edk::abi::ServiceDesc) as NotifyRet
        }
        NotifySys::NAS_UNREGISTER_SERVICE => {
            service_registry::unregister_service_raw(p1 as *const c_char) as NotifyRet
        }
        NotifySys::NAS_QUERY_SERVICE => {
            service_registry::query_service_raw(p1 as *mut edk::abi::ServiceQuery) as NotifyRet
        }
        NotifySys::NAS_BROADCAST_UNIVERSAL_WIDGETS => {
            if p1 == 0 {
                return 0;
            }
            let libs: Vec<usize> = {
                let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
                g.libraries.clone()
            };
            #[cfg(feature = "static-lib")]
            let core_lib = libs.first().copied().unwrap_or(0);
            #[cfg(not(feature = "static-lib"))]
            let core_lib = crate::edk_lib_info() as usize;
            let mut total: usize = 0;
            for &lib_addr in &libs {
                if lib_addr == 0 || lib_addr == core_lib {
                    continue;
                }
                let lib = &*(lib_addr as *const LibInfo);
                if !lib.guid.is_null() {
                    if let Ok(g) = CStr::from_ptr(lib.guid).to_str() {
                        if g.eq_ignore_ascii_case("3b5158792b1848d5ac8e6c358753ddd6") {
                            continue;
                        }
                    }
                }
                if let Some(notify_fn) = lib.notify {
                    let r = notify_fn(NotifyLib::REGISTER_UNIVERSAL_WIDGETS, p1, p2);
                    if r != notify_result::ERR {
                        total = total.saturating_add(r);
                    }
                }
            }
            total as NotifyRet
        }
        NotifySys::NAS_REGISTER_UI_TIMER_HOST => {
            if crate::runtime::timer_rt::set_ui_timer_host(p1 as *const edk::abi::UiTimerHostVTable) {
                1
            } else {
                0
            }
        }

        // ---- NRS_* (Runtime Services) ----
        NotifySys::NRS_CONVERT_NUM_TO_INT => {
            if p1 != 0 {
                convert_num_to_int(&*(p1 as *const MDataInf)) as isize as NotifyRet
            } else {
                0
            }
        }
        NotifySys::NRS_GET_EXE_PATH_STR => program_paths().run_dir().as_ptr() as NotifyRet,
        NotifySys::NRS_GET_EXE_NAME => program_paths().exe_name.as_ptr() as NotifyRet,
        #[cfg(not(feature = "ert"))]
        NotifySys::NRS_LOAD_WINFORM => {
            #[cfg(windows)]
            {
                if p1 == 0 {
                    return (!0usize) as NotifyRet;
                }
                #[repr(C)]
                struct LoadWinReq {
                    form_id: u32,
                    parent_hunit: HUnit,
                    mode: i32,
                }
                let req = &*(p1 as *const LoadWinReq);
                let parent_hwnd = if req.parent_hunit != 0 {
                    ui_host::get_hwnd_of_cwnd_object(req.parent_hunit)
                } else {
                    ptr::null_mut()
                };
                if create_form_win(req.form_id, 0, req.mode != 0, parent_hwnd) {
                    0
                } else {
                    !0usize
                }
            }
            #[cfg(not(windows))]
            {
                !0usize
            }
        }
        #[cfg(not(feature = "ert"))]
        NotifySys::NRS_EVENT_NOTIFY => {
            if p1 != 0 {
                process_event1(&mut *(p1 as *mut EventNotify)) as NotifyRet
            } else {
                0
            }
        }
        #[cfg(not(feature = "ert"))]
        NotifySys::NRS_EVENT_NOTIFY2 => {
            if p1 != 0 {
                process_event2(&mut *(p1 as *mut EventNotify2)) as NotifyRet
            } else {
                0
            }
        }
        #[cfg(not(feature = "ert"))]
        NotifySys::NRS_DO_EVENTS_DISABLE_EVENT => {
            do_events();
            NO_EVENT_DEPTH.fetch_add(1, Ordering::AcqRel);
            0
        }
        #[cfg(not(feature = "ert"))]
        NotifySys::NRS_DO_EVENTS_ENABLE_EVENT => {
            do_events();
            if NO_EVENT_DEPTH.load(Ordering::Acquire) > 0 {
                NO_EVENT_DEPTH.fetch_sub(1, Ordering::AcqRel);
            }
            0
        }
        NotifySys::NRS_GET_FILE_OPEN_MODE => {
            let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
            g.open_files
                .iter()
                .find(|&&(k, _)| k == p1)
                .map(|&(_, mode)| mode as NotifyRet)
                .unwrap_or((!0usize) as NotifyRet)
        }
        NotifySys::NRS_REGISTER_OPEN_FILE => {
            let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
            if !g.open_files.iter().any(|&(k, _)| k == p1) {
                g.open_files.push((p1, p2 as u8));
            }
            0
        }
        NotifySys::NRS_UNREGISTER_OPEN_FILE => {
            let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
            if let Some(pos) = g.open_files.iter().position(|&(k, _)| k == p1) {
                g.open_files.remove(pos);
                1
            } else {
                0
            }
        }
        NotifySys::NRS_CLOSE_ALL_FILE => {
            {
                let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
                g.open_files.clear();
            }
            file_io::close_all_files();
            0
        }
        NotifySys::NRS_PLAY_MUSIC => {
            if p1 != 0 {
                #[repr(C)]
                struct PlayReq {
                    data: *const u8,
                    size: i32,
                    repeat: i32,
                }
                let r = &*(p1 as *const PlayReq);
                if !r.data.is_null() && r.size > 0 {
                    let sl = core::slice::from_raw_parts(r.data, r.size as usize);
                    return if file_io::media::play_music_bytes(sl, r.repeat != 0) {
                        1
                    } else {
                        0
                    };
                }
            }
            0
        }
        NotifySys::NRS_STOP_PLAY => {
            file_io::media::stop_all();
            0
        }
        #[cfg(not(feature = "ert"))]
        NotifySys::NRS_GET_EVENT_SOURCE_ID => {
            if p1 != 0 {
                let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
                if g.event_form_id != 0 {
                    let ids = p1 as *mut u32;
                    *ids = g.event_form_id;
                    *ids.add(1) = g.event_unit_id;
                    return 1;
                }
            }
            0
        }
        #[cfg(not(feature = "ert"))]
        NotifySys::NRS_DO_EVENTS => {
            do_events();
            0
        }
        #[cfg(not(feature = "ert"))]
        NotifySys::NRS_REGISTER_BACKPIC_CACHE => {
            let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
            if !g.back_pic_caches.iter().any(|&(k, _)| k == p1) {
                g.back_pic_caches.push((p1, p2 != 0));
            }
            0
        }
        #[cfg(not(feature = "ert"))]
        NotifySys::NRS_FREE_BACKPIC_CACHE => {
            let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
            if let Some(pos) = g.back_pic_caches.iter().position(|&(k, _)| k == p1) {
                g.back_pic_caches.remove(pos);
            }
            0
        }
        #[cfg(not(feature = "ert"))]
        NotifySys::NRS_IS_BACKPIC_CACHE => {
            let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
            if g.back_pic_caches.iter().any(|&(k, _)| k == p1) { 1 } else { 0 }
        }
        NotifySys::NRS_FREE_ARY => {
            if p2 != 0 {
                let arr = p2 as *mut u8;
                let base_ty = (p1 as u32) & 0xDFFF_FFFF;
                if base_ty == SDT_TEXT || base_ty == SDT_BIN {
                    let dims = *(arr as *const i32);
                    if dims > 0 && dims <= 64 {
                        let mut count = 1usize;
                        for i in 0..dims as usize {
                            let d = *((arr as *const i32).add(1 + i));
                            if d <= 0 {
                                count = 0;
                                break;
                            }
                            count = count.saturating_mul(d as usize);
                        }
                        let items = arr.add(4 + (dims as usize) * 4) as *const *mut c_void;
                        for i in 0..count {
                            krnl_free(*items.add(i));
                        }
                    }
                }
                krnl_free(arr as *mut c_void);
            }
            0
        }
        NotifySys::NRS_MALLOC => {
            if p2 != 0 {
                krnl_malloc_no_check(p1 as u32) as NotifyRet
            } else {
                krnl_malloc(p1 as u32) as NotifyRet
            }
        }
        NotifySys::NRS_MFREE => {
            krnl_free(p1 as *mut c_void);
            0
        }
        NotifySys::NRS_MREALLOC => krnl_realloc(p1 as *mut c_void, p2 as u32) as NotifyRet,
        NotifySys::NRS_RUNTIME_ERR => {
            let text = if p1 != 0 {
                CStr::from_ptr(p1 as *const c_char)
                    .to_string_lossy()
                    .into_owned()
            } else {
                String::new()
            };
            #[cfg(all(feature = "ert", any(test, target_os = "android")))]
            if host_call::record(&text, -1, 0, 0) {
                return 0;
            }
            report_error(&text, 0, 0, 0);
            0
        }
        NotifySys::NRS_EXIT_PROGRAM => exit_process(p1 as i32),
        NotifySys::NRS_GET_DATA_TYPE_KIND => {
            let ti = get_lib_data_type_info(p1 as DataType, None);
            if !ti.is_null() {
                let st = (*ti).state.raw();
                if (st & 0x4) != 0 {
                    return 2;
                }
                if (st & DataTypeState::WINDOW_UNIT.raw()) != 0 {
                    return 1;
                }
            }
            0
        }
        NotifySys::NRS_GET_PRG_TYPE => {
            let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
            g.run_mode as NotifyRet
        }
        #[cfg(not(feature = "ert"))]
        NotifySys::NRS_GET_WINFORM_COUNT => {
            let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
            g.forms.len() as NotifyRet
        }
        #[cfg(not(feature = "ert"))]
        NotifySys::NRS_GET_WINFORM_HWND => {
            #[cfg(windows)]
            {
                let h = {
                    let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
                    g.forms.forms.get(p1).map(|f| f.main_hunit()).unwrap_or(0)
                };
                if h != 0 {
                    let w = ui_host::get_hwnd_of_cwnd_object(h);
                    if !w.is_null() && w32::IsWindow(w) != 0 {
                        return w as NotifyRet;
                    }
                }
            }
            0
        }
        #[cfg(not(feature = "ert"))]
        NotifySys::NRS_GET_BITMAP_DATA => {
            #[cfg(windows)]
            {
                win_sys::bitmap_to_hglobal_24bpp(p1 as *mut c_void) as NotifyRet
            }
            #[cfg(not(windows))]
            {
                0
            }
        }
        NotifySys::NRS_FREE_COM_OBJECT => {
            if p1 != 0 {
                #[repr(C)]
                struct ComRecord {
                    info: *mut *const usize, // IRecordInfo*
                    data: *mut c_void,
                }
                let rec = &mut *(p1 as *mut ComRecord);
                if !rec.info.is_null() {
                    let vtbl = *rec.info;
                    if !vtbl.is_null() {
                        if !rec.data.is_null() {
                            // IRecordInfo::RecordDestroy is vtable slot 18 (oaidl.h)
                            let destroy: unsafe extern "system" fn(*mut c_void, *mut c_void) -> i32 =
                                core::mem::transmute(*vtbl.add(18));
                            let _ = destroy(rec.info as *mut c_void, rec.data);
                            rec.data = ptr::null_mut();
                        }
                        // IUnknown::Release is vtable slot 2
                        let release: unsafe extern "system" fn(*mut c_void) -> u32 =
                            core::mem::transmute(*vtbl.add(2));
                        let _ = release(rec.info as *mut c_void);
                    }
                    rec.info = ptr::null_mut();
                } else if !rec.data.is_null() {
                    krnl_free(rec.data);
                    rec.data = ptr::null_mut();
                }
            }
            0
        }
        #[cfg(not(feature = "ert"))]
        NotifySys::NRS_GET_MENU_ITEM_INFO => {
            if p1 != 0 {
                let q = &mut *(p1 as *mut MenuItemQuery);
                let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
                if let Some(form) = g.forms.find_form(q.form_id) {
                    if menu_runtime::query_menu_item(form, q) {
                        return 1;
                    }
                }
            }
            0
        }
        NotifySys::NRS_GET_COM_INTERFACE_IID => {
            if p2 != 0 && is_core_or_win32_type(p1 as DataType, 0x0030) {
                // IID_IUnknown = {00000000-0000-0000-C000-000000000046}
                const IID_IUNKNOWN: [u8; 16] = [
                    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                    0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46,
                ];
                ptr::copy_nonoverlapping(IID_IUNKNOWN.as_ptr(), p2 as *mut u8, 16);
                return 1;
            }
            let mut lib_ptr: *const LibInfo = ptr::null();
            if !get_lib_data_type_info(p1 as DataType, Some(&mut lib_ptr)).is_null()
                && !lib_ptr.is_null()
            {
                if let Some(notify_fn) = (*lib_ptr).notify {
                    let type_idx = ((p1 as u32) & 0xFFFF).saturating_sub(1) as NotifyParam;
                    return notify_fn(NotifyLib::GET_COM_INTERFACE_IID, type_idx, p2);
                }
            }
            0
        }
        #[cfg(not(feature = "ert"))]
        NotifySys::NRS_UNIT_DESTROIED => {
            if SKIP_UNIT_DESTROYED.load(Ordering::Acquire) {
                return 0;
            }
            let form_id = p1 as u32;
            let unit_id = p2 as u32;
            let mut modal_to_restore: Vec<(usize, bool)> = Vec::new();
            let mut should_post_quit = false;
            let mut closed_modal = false;
            {
                let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
                if let Some(form) = g.forms.find_form_mut(form_id) {
                    let main_uid = form.main_unit_id();
                    if unit_id == 0 || unit_id == main_uid {
                        modal_to_restore = core::mem::take(&mut form.modal_disabled);
                        menu_runtime::destroy_accel(form.haccel);
                        form.haccel = 0;
                        for u in &mut form.units {
                            #[cfg(windows)]
                            form_archive::destroy_cursor_handle(u.hcursor);
                            u.hcursor = 0;
                        }
                        form.restore_template_snapshot();
                        if MODAL_FORM_ID.load(Ordering::Acquire) == form_id {
                            closed_modal = true;
                            MODAL_FORM_ID.store(0, Ordering::Release);
                        }
                    } else if let Some(u) = form.find_unit_mut(unit_id) {
                        if !u.is_menu {
                            #[cfg(windows)]
                            form_archive::destroy_cursor_handle(u.hcursor);
                            u.hcursor = 0;
                            u.hunit = 0;
                            #[cfg(feature = "win32-provider")]
                            if u.instance_root != 0 {
                                form.units.retain(|v| v.id != unit_id);
                            }
                            form.event_targets.retain(|&from, to| from != unit_id && *to != unit_id);
                        }
                    }
                }
                // Closing the last modal window already stops its nested loop.
                // A queued WM_QUIT would also stop the next dialog opened by the caller.
                if !closed_modal
                    && MSG_LOOP_ACTIVE.load(Ordering::Acquire)
                    && MODAL_FORM_ID.load(Ordering::Acquire) == 0
                    && !g.forms.has_live_window()
                {
                    should_post_quit = true;
                }
            }
            #[cfg(windows)]
            {
                for (oh, was_en) in modal_to_restore {
                    let w = oh as Handle;
                    if !w.is_null() && w32::IsWindow(w) != 0 && was_en {
                        w32::EnableWindow(w, 1);
                    }
                }
                if should_post_quit {
                    win_sys::PostQuitMessage(0);
                }
            }
            #[cfg(not(windows))]
            let _ = (modal_to_restore, should_post_quit);
            0
        }
        #[cfg(not(feature = "ert"))]
        NotifySys::NRS_GET_UNIT_PTR | NotifySys::NRS_GET_AND_CHECK_UNIT_PTR => {
            let form_id = p1 as u32;
            let unit_id = p2 as u32;
            let hunit = {
                let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
                g.forms
                    .find_form(form_id)
                    .and_then(|f| f.find_unit(unit_id))
                    .filter(|u| !u.is_menu)
                    .map(|u| u.hunit)
                    .unwrap_or(0)
            };
            if hunit != 0 {
                return hunit;
            }
            if msg == NotifySys::NRS_GET_AND_CHECK_UNIT_PTR {
                report_error("指定窗口或窗口组件不存在或尚未载入", 0, form_id, unit_id);
            }
            0
        }
        #[cfg(not(feature = "ert"))]
        NotifySys::NRS_GET_UNIT_DATA_TYPE => {
            let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
            g.forms
                .find_form(p1 as u32)
                .and_then(|f| f.find_unit(p2 as u32))
                .map(|u| u.data_type() as NotifyRet)
                .unwrap_or(0)
        }
        #[cfg(not(feature = "ert"))]
        NotifySys::NRS_SET_MENU_CHANGED => {
            #[cfg(windows)]
            {
                let pending = {
                    let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
                    if let Some(form) = g.forms.find_form_mut(p1 as u32) {
                        if let Some(root) = form.units.first_mut() {
                            let fl = root.flags();
                            root.set_flags(fl | UNIT_FLAG_OWNER_DRAW_MENU);
                        }
                        let mw = ui_host::get_hwnd_of_cwnd_object(form.main_hunit());
                        menu_runtime::prepare_refresh_form_menu(form, mw)
                    } else {
                        None
                    }
                };
                if let Some(pending) = pending {
                    menu_runtime::apply_refresh_form_menu(pending);
                }
            }
            0
        }
        #[cfg(not(feature = "ert"))]
        NotifySys::NRS_REFRESH_MENU => {
            #[cfg(windows)]
            {
                let pending = {
                    let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
                    if let Some(form) = g.forms.find_form_mut(p1 as u32) {
                        let mw = ui_host::get_hwnd_of_cwnd_object(form.main_hunit());
                        menu_runtime::prepare_refresh_form_menu(form, mw)
                    } else {
                        None
                    }
                };
                if let Some(pending) = pending {
                    menu_runtime::apply_refresh_form_menu(pending);
                }
            }
            0
        }
        #[cfg(not(feature = "ert"))]
        NotifySys::NRS_CHK_TAB_VISIBLE => {
            #[cfg(windows)]
            if p2 != 0 {
                let tab_snapshot = {
                    let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
                    g.forms
                        .find_form(p1 as u32)
                        .and_then(|form| form.tab_children_snapshot(p2 as u32))
                };
                if let Some((tab_hwnd, children)) = tab_snapshot {
                    form_archive::apply_tab_visibility(tab_hwnd, &children);
                }
            }
            0
        }
        #[cfg(feature = "ert")]
        _ => window_service::notify_sys(msg, p1, p2),
        #[cfg(not(feature = "ert"))]
        _ => 0,
    }
}
