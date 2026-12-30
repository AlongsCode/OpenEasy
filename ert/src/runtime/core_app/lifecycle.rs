use super::*;

// Lazy teardown hook registries so unused subsystems (EDB, media, EPK, timer_rt, file_io)
// are never pulled into static binaries unless actually initialized at runtime.
static EARLY_TEARDOWN_HOOKS: Mutex<Vec<fn()>> = Mutex::new(Vec::new());
static LATE_TEARDOWN_HOOKS: Mutex<Vec<fn()>> = Mutex::new(Vec::new());

pub fn register_early_teardown(hook: fn()) {
    let mut g = EARLY_TEARDOWN_HOOKS.lock().unwrap_or_else(|e| e.into_inner());
    let addr = hook as usize;
    if !g.iter().any(|&f| (f as usize) == addr) {
        g.push(hook);
    }
}

pub fn register_teardown_hook(hook: fn()) {
    let mut g = LATE_TEARDOWN_HOOKS.lock().unwrap_or_else(|e| e.into_inner());
    let addr = hook as usize;
    if !g.iter().any(|&f| (f as usize) == addr) {
        g.push(hook);
    }
}

pub fn run_early_teardown_hooks() {
    let hooks: Vec<fn()> = {
        let g = EARLY_TEARDOWN_HOOKS.lock().unwrap_or_else(|e| e.into_inner());
        g.clone()
    };
    for hook in hooks.into_iter().rev() {
        hook();
    }
}

pub fn run_teardown_hooks() {
    let hooks: Vec<fn()> = {
        let g = LATE_TEARDOWN_HOOKS.lock().unwrap_or_else(|e| e.into_inner());
        g.clone()
    };
    for hook in hooks.into_iter().rev() {
        hook();
    }
}

// 5. Program Configuration, Init, Shutdown, and Error Reporting

/// Configures x86 static runtime metadata from `easycl`'s `@__eapp_info`.
pub fn set_static_eapp_info(info_ptr: *const EAppInfo) {
    if info_ptr.is_null() {
        return;
    }
    let info = unsafe { *info_ptr };
    let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
    g.run_mode = if info.run_mode != 0 { info.run_mode } else { 3 };
    g.is_dll = info.is_dll != 0;
    g.code_base = info.code_base as usize;
    if info.const_data_size > 0 && !info.const_data.is_null() {
        g.const_begin = info.const_data as usize;
        g.const_end = g.const_begin.saturating_add(info.const_data_size as usize);
        HAS_CONST_RANGE.store(g.const_end > g.const_begin, Ordering::Release);
    }
    g.forms_ptr = info.form_archive as usize;
    g.forms_size = info.form_archive_size as usize;
    ID_COUNTER.store(info.initial_id.wrapping_add(1), Ordering::Relaxed);

    g.libraries.clear();
    if info.library_count > 0 && !info.libraries.is_null() {
        for i in 0..info.library_count as usize {
            let p = unsafe { *info.libraries.add(i) };
            g.libraries.push(p as usize);
        }
    }
    #[cfg(not(feature = "static-lib"))]
    if g.libraries.is_empty() {
        g.libraries.push(crate::edk_lib_info() as usize);
    } else if g.libraries[0] == 0 {
        g.libraries[0] = crate::edk_lib_info() as usize;
    }

    if info.dll_command_count > 0 && !info.dll_files.is_null() && !info.dll_commands.is_null() {
        let n = info.dll_command_count as usize;
        g.dll_files.clear();
        g.dll_commands.clear();
        g.dll_modules = vec![0; n];
        g.dll_addrs = vec![0; n];
        for i in 0..n {
            g.dll_files.push(unsafe { *info.dll_files.add(i) as usize });
            g.dll_commands
                .push(unsafe { *info.dll_commands.add(i) as usize });
        }
    }
    g.configured = true;
}

/// Configures x64 static runtime metadata (`krnl_SetStaticProgramInfo`).
pub fn set_static_program_info(
    code_base: *const c_void,
    forms: *const u8,
    forms_size: u32,
    initial_id: u32,
    is_dll: i32,
) {
    let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
    g.run_mode = 3;
    g.is_dll = is_dll != 0;
    g.code_base = code_base as usize;
    g.forms_ptr = forms as usize;
    g.forms_size = forms_size as usize;
    ID_COUNTER.store(initial_id.wrapping_add(1), Ordering::Relaxed);
    #[cfg(not(feature = "static-lib"))]
    if g.libraries.is_empty() {
        g.libraries.push(crate::edk_lib_info() as usize);
    }
    g.configured = true;
}

/// Configures x64 static DLL command tables (`krnl_SetStaticDllCommands`).
pub fn set_static_dll_commands(
    count: u32,
    files: *const *const c_char,
    commands: *const *const c_char,
) {
    if count == 0 {
        return;
    }
    if files.is_null() || commands.is_null() {
        report_error("DLL 命令表数据无效", 0, 0, 0);
        return;
    }
    let n = count as usize;
    let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
    g.dll_files.clear();
    g.dll_commands.clear();
    g.dll_modules = vec![0; n];
    g.dll_addrs = vec![0; n];
    for i in 0..n {
        g.dll_files.push(unsafe { *files.add(i) as usize });
        g.dll_commands.push(unsafe { *commands.add(i) as usize });
    }
}

/// Configures dynamic runtime metadata (`EasyDynamicRuntimeApi::configureApp`).
pub fn configure_dynamic_app(cfg_ptr: *const EasyDynamicAppConfig) -> i32 {
    if cfg_ptr.is_null() {
        return 0;
    }
    let cfg = unsafe { *cfg_ptr };
    if (cfg.struct_size as usize) < size_of::<EasyDynamicAppConfig>() {
        return 0;
    }
    if cfg.library_count > 0 && cfg.libraries.is_null() {
        return 0;
    }
    if cfg.dll_command_count > 0 && (cfg.dll_files.is_null() || cfg.dll_commands.is_null()) {
        return 0;
    }

    let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
    g.program_data_applied = false;
    g.run_mode = if cfg.run_mode != 0 { cfg.run_mode } else { 1 };
    g.is_dll = cfg.is_dll != 0 || (cfg.flags & EASY_DYNAMIC_FLAG_DLL) != 0;
    g.is_console = (cfg.flags & EASY_DYNAMIC_FLAG_CONSOLE) != 0;
    g.code_base = cfg.code_base as usize;
    g.const_begin = 0;
    g.const_end = 0;
    HAS_CONST_RANGE.store(false, Ordering::Release);
    g.forms_ptr = cfg.forms_data as usize;
    g.forms_size = cfg.forms_size as usize;
    ID_COUNTER.store(cfg.initial_id.wrapping_add(1), Ordering::Relaxed);

    g.libraries.clear();
    for i in 0..cfg.library_count as usize {
        let p = unsafe { *cfg.libraries.add(i) };
        g.libraries.push(p as usize);
    }
    #[cfg(not(feature = "static-lib"))]
    if g.libraries.is_empty() {
        g.libraries.push(crate::edk_lib_info() as usize);
    } else if g.libraries[0] == 0 {
        g.libraries[0] = crate::edk_lib_info() as usize;
    }

    g.dll_files.clear();
    g.dll_commands.clear();
    let n_dll = cfg.dll_command_count as usize;
    g.dll_modules = vec![0; n_dll];
    g.dll_addrs = vec![0; n_dll];
    for i in 0..n_dll {
        g.dll_files.push(unsafe { *cfg.dll_files.add(i) as usize });
        g.dll_commands
            .push(unsafe { *cfg.dll_commands.add(i) as usize });
    }

    if !cfg.app_dir.is_null() {
        let dir = unsafe { CStr::from_ptr(cfg.app_dir).to_string_lossy().into_owned() };
        if !dir.is_empty() {
            let mut norm = dir;
            if !norm.ends_with('\\') && !norm.ends_with('/') {
                norm.push('\\');
            }
            g.dll_search_path = norm;
        }
    }

    g.configured = true;
    1
}

/// Initializes the Easy Language user program (`krnl_InitUserProgram` / `CKrnlApp::LibInitUserProgram`).
pub fn init_user_program() {
    CLEANUP_STARTED.store(false, Ordering::Release);
    #[cfg(windows)]
    small_blocks::open();
    let (libs_to_notify, forms_slice_info, code_base) = {
        let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
        if !g.initialized {
            let paths = program_paths();
            let exe_dir = paths.exe_dir.to_str().unwrap_or_default();
            #[cfg(windows)]
            if !g.is_dll && g.run_mode == 2 {
                paths.init_debug_source();
            }
            let run_dir = paths.run_dir().to_str().unwrap_or(exe_dir);
            let debug_override =
                !g.is_dll && g.run_mode == 2 && paths.run_dir() != paths.exe_dir.as_c_str();
            // DLL 命令默认装载目录与 `取运行目录()` 对齐：发布态为 exe_dir，调试态为工程目录
            // （需覆盖动态启动桩在 configure_program 里填入的临时暂存目录）。
            if (g.dll_search_path.is_empty() || debug_override) && !run_dir.is_empty() {
                g.dll_search_path = run_dir.to_owned();
                if !run_dir.ends_with(std::path::is_separator) {
                    g.dll_search_path.push(std::path::MAIN_SEPARATOR);
                }
            }
            #[cfg(windows)]
            if !g.is_dll {
                // 调试态（run_mode == 2）将进程当前目录与默认 DLL 搜索目录对齐到工程目录（paths.run_dir()），
                // 使裸相对路径、`取运行目录()`、DLL 命令及传递依赖 DLL 都与原版 e.exe 一致；发布态仍为 exe_dir。
                if !run_dir.is_empty() {
                    let w = edk::ui::to_wide_nul(run_dir);
                    unsafe {
                        let _ = win_sys::SetCurrentDirectoryW(w.as_ptr());
                        if debug_override {
                            let _ = win_sys::SetDllDirectoryW(w.as_ptr());
                        }
                    }
                }
                #[cfg(not(feature = "ert"))]
                if !g.ole_inited {
                    g.ole_inited = win_sys::dynamic_ole_init();
                }
            }
            g.initialized = true;
        }

        #[cfg(not(feature = "static-lib"))]
        if g.libraries.is_empty() {
            g.libraries.push(crate::edk_lib_info() as usize);
        }

        if g.program_data_applied {
            return;
        }
        g.program_data_applied = true;

        (
            g.libraries.clone(),
            (g.forms_ptr, g.forms_size),
            g.code_base,
        )
    };

    let core_notify: edk::abi::PfnNotifySys = if notification_heap::enable_from_environment() {
        process_mimalloc_notify
    } else {
        process_notify_sys
    };
    edk::host::set_notify_sys(Some(core_notify));

    #[cfg(all(windows, not(feature = "ert")))]
    {
        ui_common::ensure_common_controls();
        let _ = ui_common::ensure_hide_owner_window();
    }

    // Pre-register built-in ERT named services ("ert.json", "ert.async") before notifying libraries.
    service_registry::ensure_builtins();

    // Third-party callbacks continue to return process-heap blocks on Windows.
    #[cfg(feature = "static-lib")]
    let (core_lib_addr, core_notify_fn) = (
        libs_to_notify.first().copied().unwrap_or(0),
        Some(crate::process_notify_lib as edk::abi::PfnNotifyLib),
    );
    #[cfg(not(feature = "static-lib"))]
    let (core_lib_addr, core_notify_fn) = {
        let core_lib = unsafe { &*crate::edk_lib_info() };
        ((core_lib as *const LibInfo) as usize, core_lib.notify)
    };
    for &lib_addr in &libs_to_notify {
        if lib_addr == 0 {
            continue;
        }
        let lib = unsafe { &*(lib_addr as *const LibInfo) };
        if let Some(notify_fn) = lib.notify {
            let is_core = lib_addr == core_lib_addr
                || core_notify_fn
                    .is_some_and(|core_fn| core::ptr::fn_addr_eq(notify_fn, core_fn));
            let notify: edk::abi::PfnNotifySys = if is_core {
                core_notify
            } else {
                process_notify_sys
            };
            unsafe {
                let _ = notify_fn(
                    NotifyLib::SYS_NOTIFY_FUNCTION,
                    notify as usize,
                    0,
                );
            }
        }
    }

    // Broadcast NotifyLib::REGISTER_SERVICES (1056) right after SYS_NOTIFY_FUNCTION
    // so loaded libraries can register named services via NasRegisterService (1056).
    for &lib_addr in &libs_to_notify {
        if lib_addr == 0 {
            continue;
        }
        let lib = unsafe { &*(lib_addr as *const LibInfo) };
        if let Some(notify_fn) = lib.notify {
            unsafe {
                let _ = notify_fn(
                    NotifyLib::REGISTER_SERVICES,
                    libs_to_notify.as_ptr() as usize,
                    libs_to_notify.len(),
                );
            }
        }
    }

    #[cfg(feature = "ert")]
    if !window_service::attach(&libs_to_notify) {
        report_error("无法初始化 Win32 窗口服务", 0, 0, 0);
        return;
    }

    // Deserialize form archive (if present).
    if forms_slice_info.0 != 0 && forms_slice_info.1 > 0 {
        let bytes =
            unsafe { core::slice::from_raw_parts(forms_slice_info.0 as *const u8, forms_slice_info.1) };
        #[cfg(feature = "ert")]
        if bytes != [0u8; 4] && !window_service::load_archive(bytes, code_base) {
            window_service::stop();
            report_error("当前程序未加载可处理窗体数据的窗口服务", 0, 0, 0);
        }
        #[cfg(not(feature = "ert"))]
        let res = {
            let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
            g.forms.load_archive(bytes, code_base)
        };
        #[cfg(not(feature = "ert"))]
        if res.is_err() {
            report_error("载入窗口模板数据段出错!", 0, 0, 0);
        }
    }
}

pub fn register_free_func(callback: Option<extern "C" fn()>) {
    let Some(f) = callback else {
        return;
    };
    let addr = f as *const () as usize;
    let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
    if !g.free_funcs.contains(&addr) {
        g.free_funcs.push(addr);
    }
}

/// Clean shutdown (`krnl_ShutdownUserProgram` / `CKrnlApp::free`).
pub fn shutdown_user_program() {
    if CLEANUP_STARTED.swap(true, Ordering::AcqRel) {
        return;
    }
    // 0-1. Stop any lazily-initialized timers and unload EPK modules while runtime is still live.
    run_early_teardown_hooks();
    #[cfg(windows)]
    small_blocks::close();

    // 2. Run program-registered free callbacks (`@easy_destroy`) in reverse registration order.
    let free_fns: Vec<usize> = {
        let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
        core::mem::take(&mut g.free_funcs)
    };
    for addr in free_fns.into_iter().rev() {
        if addr != 0 {
            let f: extern "C" fn() = unsafe { core::mem::transmute(addr) };
            f();
        }
    }

    // 3. Destroy any live windows & accelerators, then tear down registered named services.
    #[cfg(feature = "ert")]
    window_service::stop();
    service_registry::shutdown_all();
    #[cfg(all(windows, not(feature = "ert")))]
    {
        SKIP_UNIT_DESTROYED.store(true, Ordering::Release);
        let hwnds = {
            let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
            g.forms.live_top_level_hwnds(0)
        };
        for (_, hwnd) in hwnds {
            if !hwnd.is_null() && unsafe { w32::IsWindow(hwnd) != 0 } {
                unsafe {
                    w32::DestroyWindow(hwnd);
                }
            }
        }
        SKIP_UNIT_DESTROYED.store(false, Ordering::Release);
    }

    // 4. Notify third-party support libraries (`NL_FREE_LIB_DATA`) and release resources.
    let (libs, dll_mods, ole_was_inited) = {
        let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
        #[cfg(not(feature = "ert"))]
        for f in &mut g.forms.forms {
            menu_runtime::destroy_accel(f.haccel);
            f.haccel = 0;
            for u in &mut f.units {
                #[cfg(windows)]
                form_archive::destroy_cursor_handle(u.hcursor);
                u.hcursor = 0;
            }
        }
        #[cfg(not(feature = "ert"))]
        g.forms.clear();
        #[cfg(not(feature = "ert"))]
        g.idle_callbacks.clear();
        g.open_files.clear();
        #[cfg(not(feature = "ert"))]
        g.back_pic_caches.clear();
        g.configured = false;
        g.initialized = false;
        g.program_data_applied = false;
        let libs = core::mem::take(&mut g.libraries);
        #[cfg(target_os = "linux")]
        {
            let extra = core::mem::take(&mut g.redirected_modules);
            g.dll_modules.extend(extra);
            g.next_dll_lib = 0;
            g.next_dll_name.clear();
        }
        g.error_handler = 0;
        let mods = core::mem::take(&mut g.dll_modules);
        g.dll_files.clear();
        g.dll_commands.clear();
        g.dll_addrs.clear();
        let ole = g.ole_inited;
        g.ole_inited = false;
        (libs, mods, ole)
    };

    // The provider borrows the host's list for type resolution. Only ERT sends FREE_LIB_DATA.
    #[cfg(feature = "win32-provider")]
    drop(libs);
    #[cfg(not(feature = "win32-provider"))]
    for lib_addr in libs.into_iter().rev() {
        if lib_addr == 0 {
            continue;
        }
        let lib = unsafe { &*(lib_addr as *const LibInfo) };
        if let Some(notify_fn) = lib.notify {
            unsafe {
                let _ = notify_fn(NotifyLib::FREE_LIB_DATA, 0, 0);
            }
        }
    }

    run_teardown_hooks();
    #[cfg(not(feature = "ert"))]
    image::clear_all();
    #[cfg(not(feature = "ert"))]
    ui_host::shutdown();
    #[cfg(windows)]
    {
        #[cfg(not(feature = "ert"))]
        ui_common::destroy_hide_owner_window();
        for m in dll_mods {
            if m != 0 {
                unsafe {
                    let _ = win_sys::FreeLibrary(m as *mut c_void);
                }
            }
        }
        if ole_was_inited {
            win_sys::dynamic_ole_uninit();
        }
    }
    #[cfg(unix)]
    {
        extern "C" {
            fn dlclose(handle: *mut c_void) -> i32;
        }
        for m in dll_mods {
            if m != 0 {
                unsafe {
                    let _ = dlclose(m as *mut c_void);
                }
            }
        }
        let _ = ole_was_inited;
    }
    #[cfg(not(any(windows, unix)))]
    let _ = (dll_mods, ole_was_inited);
}

pub fn exit_process(exit_code: i32) -> ! {
    shutdown_user_program();
    #[cfg(windows)]
    unsafe {
        win_sys::ExitProcess(exit_code as u32);
    }
    #[cfg(not(windows))]
    std::process::exit(exit_code);
}

pub fn report_error_index(err_idx: i32, method_id: u32, offset: u32) {
    let text = if err_idx >= 1 && (err_idx as usize) <= RUNTIME_ERR_TEXTS.len() {
        RUNTIME_ERR_TEXTS[(err_idx - 1) as usize]
    } else {
        "运行时出错"
    };
    #[cfg(all(feature = "ert", any(test, target_os = "android")))]
    if host_call::record(text, err_idx, method_id, offset) {
        return;
    }
    report_error(text, err_idx, method_id, offset);
}

#[cfg(not(feature = "win32-provider"))]
pub(crate) fn set_error_handler(address: usize) {
    app_state().lock().unwrap_or_else(|e| e.into_inner()).error_handler = address;
}

pub fn report_error(text: &str, code: i32, line: u32, col: u32) {
    NO_EVENT_DEPTH.fetch_add(1, Ordering::AcqRel);
    let (run_mode, is_console, err_handler) = {
        let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
        (g.run_mode, g.is_console, g.error_handler)
    };

    let mut handled = false;
    if err_handler != 0 && !ERROR_REPORTING.swap(true, Ordering::AcqRel) {
        let detail = format!("{text}\r\n{line}, {col}\r\n");
        if let Ok(cs) = CString::new(detail) {
            let f: extern "C" fn(i32, *const c_char) -> i32 =
                unsafe { core::mem::transmute(err_handler) };
            handled = f(code, cs.as_ptr()) != 0;
        }
        ERROR_REPORTING.store(false, Ordering::Release);
    }

    if !handled {
        let mut msg = String::from("运行时出错!\r\n");
        if code != 0 {
            msg.push_str(&format!("\r\n错误代码：{code}\r\n"));
        }
        if !text.is_empty() {
            msg.push_str(&format!("\r\n错误信息：{text}\r\n"));
        }
        msg.push_str(&format!("\r\n{line}, {col}\r\n"));

        #[cfg(all(windows, not(feature = "ert")))]
        {
            let use_stderr = is_console || unsafe { !win_sys::GetConsoleWindow().is_null() };
            if use_stderr {
                use std::io::Write;
                let _ = std::io::stderr().write_all(msg.as_bytes());
            } else {
                let w_msg = edk::ui::to_wide_nul(&msg);
                let w_cap = edk::ui::to_wide_nul("易镜运行时错误");
                unsafe {
                    let _ = win_sys::MessageBoxW(
                        ptr::null_mut(),
                        w_msg.as_ptr(),
                        w_cap.as_ptr(),
                        win_sys::MB_OK | win_sys::MB_ICONERROR,
                    );
                }
            }
        }
        #[cfg(all(windows, feature = "ert"))]
        {
            eprintln!("{msg}");
            win_sys::debug_output(&msg);
            let use_stderr = is_console
                || unsafe { !win_sys::GetConsoleWindow().is_null() }
                || std::env::var_os("EASY_NO_MSGBOX").is_some();
            if !use_stderr && !cfg!(test) {
                let _ = win_sys::dynamic_message_box(
                    "易镜运行时错误",
                    &msg,
                    win_sys::MB_OK | win_sys::MB_ICONERROR,
                );
            }
        }
        #[cfg(not(windows))]
        {
            let _ = is_console;
            eprintln!("{msg}");
        }
    }

    #[cfg(windows)]
    if run_mode == 2 {
        unsafe { win_sys::DebugBreak() };
    }
    #[cfg(not(windows))]
    let _ = run_mode;

    {
        let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
        g.free_funcs.clear();
    }
    exit_process(-1);
}

#[cfg(feature = "ert")]
pub(crate) fn report_warning(title: &str, text: &str) {
    if std::env::var_os("EASY_SILENT_MISSING_NOTIFY").is_some() {
        return;
    }
    let is_console = {
        let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
        g.is_console
    };
    eprintln!("[ERT] {text}");
    #[cfg(windows)]
    {
        win_sys::debug_output(&format!("[ERT] {text}\r\n"));
        let use_stderr = is_console
            || unsafe { !win_sys::GetConsoleWindow().is_null() }
            || std::env::var_os("EASY_NO_MSGBOX").is_some();
        if !use_stderr && !cfg!(test) {
            let _ = win_sys::dynamic_message_box(
                title,
                text,
                win_sys::MB_OK | win_sys::MB_ICONWARNING,
            );
        }
    }
    #[cfg(not(windows))]
    let _ = (title, is_console);
}

/// Runs a statically-linked executable (`krnl_RunStaticExe`): runs `EStartup`, then shuts down.
pub fn run_static_exe(startup: Option<extern "C" fn() -> i32>) -> i32 {
    let result = match startup {
        Some(f) => f(),
        None => 1,
    };
    shutdown_user_program();
    result
}

// 6. Data Type Lookup (`GetLibDataTypeInfo`)

pub(super) fn get_lib_data_type_info_from_libs(
    libraries: &[usize],
    dt: DataType,
    mut out_lib: Option<&mut *const LibInfo>,
) -> *const LibDataTypeInfo {
    if let Some(ref mut o) = out_lib {
        **o = ptr::null();
    }
    if get_data_type_kind(dt) != DataTypeKind::LIBRARY {
        return ptr::null();
    }
    let lib_idx = ((dt >> 16) as i32) - 1;
    let type_idx = ((dt & 0xFFFF) as i32) - 1;
    if lib_idx < 0 || type_idx < 0 {
        return ptr::null();
    }

    let lib_ptr: *const LibInfo = if let Some(&addr) = libraries.get(lib_idx as usize) {
        addr as *const LibInfo
    } else {
        #[cfg(not(feature = "static-lib"))]
        if lib_idx == 0 {
            crate::edk_lib_info()
        } else {
            ptr::null()
        }
        #[cfg(feature = "static-lib")]
        ptr::null()
    };

    #[cfg(not(feature = "static-lib"))]
    let lib_ptr = if lib_ptr.is_null() && lib_idx == 0 {
        crate::edk_lib_info()
    } else {
        lib_ptr
    };
    if lib_ptr.is_null() {
        return ptr::null();
    }
    if let Some(o) = out_lib {
        *o = lib_ptr;
    }

    let lib = unsafe { &*lib_ptr };
    if !lib.data_type.is_null() && type_idx < lib.data_type_count {
        let entry = unsafe { lib.data_type.add(type_idx as usize) };
        #[cfg(not(feature = "static-lib"))]
        // In dynamic builds or fallback lookups, fill missing slot-0 entries from krnln's built-in table.
        if lib_idx == 0 && unsafe { (*entry).get_interface.is_none() && (*entry).name.is_null() } {
            let core_lib = unsafe { &*crate::edk_lib_info() };
            if !core_lib.data_type.is_null() && type_idx < core_lib.data_type_count {
                return unsafe { core_lib.data_type.add(type_idx as usize) };
            }
        }
        return entry;
    }

    #[cfg(not(feature = "static-lib"))]
    if lib_idx == 0 {
        let core_lib = unsafe { &*crate::edk_lib_info() };
        if !core_lib.data_type.is_null() && type_idx < core_lib.data_type_count {
            return unsafe { core_lib.data_type.add(type_idx as usize) };
        }
    }
    ptr::null()
}

pub fn get_lib_data_type_info(
    dt: DataType,
    out_lib: Option<&mut *const LibInfo>,
) -> *const LibDataTypeInfo {
    let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
    get_lib_data_type_info_from_libs(&g.libraries, dt, out_lib)
}

#[cfg(not(any(feature = "ert", feature = "win32-provider")))]
const CORE_LIB_GUID: &[u8] = b"d09f2340818511d396f6aaf844c7e325";
const WIN32_LIB_GUID: &[u8] = b"207b557719734aceb6554da832b44d7e";

#[inline]
unsafe fn lib_has_guid(lib: *const LibInfo, expected: &[u8]) -> bool {
    if lib.is_null() {
        return false;
    }
    let guid = (*lib).guid;
    !guid.is_null() && CStr::from_ptr(guid).to_bytes().eq_ignore_ascii_case(expected)
}

/// Returns the 0-based library slot of the active Win32 provider (`WIN32_LIB_GUID`), if loaded.
pub fn win32_provider_slot() -> Option<u32> {
    let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
    g.libraries
        .iter()
        .position(|&addr| unsafe { lib_has_guid(addr as *const LibInfo, WIN32_LIB_GUID) })
        .map(|idx| idx as u32)
}

/// Checks whether `dt` refers to a core or Win32-provider built-in library type with the
/// given 1-based ordinal (`dt & 0xFFFF`, e.g. `0x0030` for `ComObject`, `0x0031` for `Variant`).
///
/// Matches legacy slot-0 (`0x0001_0000 | ordinal`) and any registered Win32 provider slot
/// (`0xN0000 | ordinal` where `libraries[N - 1]` has `WIN32_LIB_GUID` or `CORE_LIB_GUID`),
/// without falsely matching third-party support libraries.
pub fn is_core_or_win32_type(dt: DataType, ordinal: u16) -> bool {
    if get_data_type_kind(dt) != DataTypeKind::LIBRARY {
        return false;
    }
    if (dt & 0xFFFF) as u16 != ordinal {
        return false;
    }
    let lib_id = dt >> 16;
    if lib_id == 0 {
        return false;
    }
    let lib_idx = (lib_id - 1) as usize;
    if lib_idx == 0 {
        return true;
    }
    let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
    let Some(&addr) = g.libraries.get(lib_idx) else {
        return false;
    };
    unsafe {
        let lib = addr as *const LibInfo;
        #[cfg(not(any(feature = "ert", feature = "win32-provider")))]
        if lib_has_guid(lib, CORE_LIB_GUID) {
            return true;
        }
        lib_has_guid(lib, WIN32_LIB_GUID)
    }
}

#[cfg(test)]
pub(crate) fn with_test_libraries<R>(libs: &[usize], f: impl FnOnce() -> R) -> R {
    struct Restore(Vec<usize>);
    impl Drop for Restore {
        fn drop(&mut self) {
            let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
            g.libraries = core::mem::take(&mut self.0);
        }
    }
    let prev = {
        let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
        core::mem::replace(&mut g.libraries, libs.to_vec())
    };
    let _guard = Restore(prev);
    f()
}
