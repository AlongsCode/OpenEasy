//! Process, environment, DLL redirection, and console app execution helpers.

use core::ffi::c_char;
use core::mem::size_of;
use core::ptr;

use edk::abi::*;

use crate::runtime::value;

pub(crate) fn exit_program() {
    if edk::host::get_notify_sys().is_some() {
        let _ = edk::host::notify(NotifySys::NRS_EXIT_PROGRAM, 0, 0);
    } else {
        std::process::exit(0);
    }
}

pub(crate) fn get_cmd_line(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_null(ret);
        let Some(target) = args.first() else {
            return;
        };
        unsafe {
            let old_ptr = value::read_var_array_ptr(target);
            if !old_ptr.is_null() {
                value::free_array_and_elements(old_ptr, SDT_TEXT);
                value::write_var_array_ptr(target, ptr::null_mut());
            }
            // 跳过程序名，非 UTF-8 参数按文本有损转换，避免 args() 在 Unix 上触发 panic。
            let items = std::env::args_os().skip(1);
            let count = items.len().min(i32::MAX as usize);
            let (ary_ptr, data_ptr) = value::alloc_array_raw(&[count as i32], size_of::<*mut c_char>());
            if ary_ptr.is_null() {
                return;
            }
            let dst = data_ptr as *mut *mut c_char;
            for (i, item) in items.take(count).enumerate() {
                ptr::write_unaligned(dst.add(i), edk::host::clone_text(&item.to_string_lossy()));
            }
            value::write_var_array_ptr(target, ary_ptr);
        }
}

pub(crate) fn get_env(arg1: &str) -> String {
    if arg1.is_empty() || arg1.contains('\0') {
        return String::new();
    }
    #[cfg(windows)]
    {
        extern "system" {
            fn GetEnvironmentVariableW(
                lp_name: *const u16,
                lp_buffer: *mut u16,
                n_size: u32,
            ) -> u32;
        }
        let wname = edk::ui::to_wide_nul(arg1);
        let needed = unsafe { GetEnvironmentVariableW(wname.as_ptr(), core::ptr::null_mut(), 0) };
        if needed == 0 {
            return String::new();
        }
        let mut buf = vec![0u16; needed as usize];
        let written = unsafe { GetEnvironmentVariableW(wname.as_ptr(), buf.as_mut_ptr(), needed) };
        if written == 0 || written >= needed {
            return String::new();
        }
        edk::ui::from_wide(&buf[..written as usize])
    }
    #[cfg(not(windows))]
    {
        std::env::var(arg1).unwrap_or_default()
    }
}

pub(crate) fn put_env(arg1: &str, arg2: &str) -> bool {
    if arg1.is_empty() || arg1.contains('\0') || arg1.contains('=') || arg2.contains('\0') {
        return false;
    }
    #[cfg(windows)]
    {
        extern "system" {
            fn SetEnvironmentVariableW(lp_name: *const u16, lp_value: *const u16) -> i32;
        }
        let wname = edk::ui::to_wide_nul(arg1);
        if arg2.is_empty() {
            unsafe { SetEnvironmentVariableW(wname.as_ptr(), core::ptr::null()) != 0 }
        } else {
            let wval = edk::ui::to_wide_nul(arg2);
            unsafe { SetEnvironmentVariableW(wname.as_ptr(), wval.as_ptr()) != 0 }
        }
    }
    #[cfg(not(windows))]
    {
        if arg2.is_empty() {
            std::env::remove_var(arg1);
        } else {
            std::env::set_var(arg1, arg2);
        }
        true
    }
}

pub(crate) fn stop_debugger() {
    #[cfg(target_os = "linux")]
    {
        // Unhandled SIGTRAP terminates the process when no debugger is attached.
        let attached = std::fs::read_to_string("/proc/thread-self/status").is_ok_and(|s| {
            s.lines().find_map(|line| line.strip_prefix("TracerPid:"))
                .and_then(|v| v.trim().parse::<u32>().ok()).is_some_and(|pid| pid > 0)
        });
        if attached {
            unsafe { libc::raise(libc::SIGTRAP); }
        }
    }
    #[cfg(windows)]
        {
            #[link(name = "kernel32")]
            extern "system" {
                fn OutputDebugStringW(lpOutputString: *const u16);
                fn IsDebuggerPresent() -> i32;
                fn DebugBreak();
            }
            let w = crate::runtime::value::utf8_to_wide_null("* 程序执行被“暂停”命令所中断 *\n");
            unsafe {
                OutputDebugStringW(w.as_ptr());
                if IsDebuggerPresent() != 0 {
                    DebugBreak();
                }
            }
        }
}

pub(crate) fn get_sys_lang() -> i32 {
    let lang = edk::host::notify(NotifySys::NAS_GET_LANG_ID, 0, 0) as i32;
    if (1..=4).contains(&lang) {
        lang
    } else {
        1
    }
}

pub(crate) fn set_dll_cmd_inf(arg1: Option<&str>, arg2: Option<&str>) -> bool {
    let dll = arg1.unwrap_or("").trim();
    let cmd = arg2.unwrap_or("").trim();
    #[cfg(target_os = "linux")]
    {
        crate::runtime::core_app::redirect_library(dll, cmd)
    }
    #[cfg(not(any(windows, target_os = "linux")))]
    {
        let _ = (dll, cmd);
        false
    }
    #[cfg(windows)]
    {
        use std::sync::{Mutex, OnceLock};
        static NEXT_DLL_INF: OnceLock<Mutex<Option<(String, String)>>> = OnceLock::new();
        let store = NEXT_DLL_INF.get_or_init(|| Mutex::new(None));
        if dll.is_empty() {
            if let Ok(mut g) = store.lock() {
                *g = None;
            }
            return true;
        }
        use core::ffi::c_void;
        use std::ffi::CString;
        #[link(name = "kernel32")]
        extern "system" {
            fn LoadLibraryW(lpLibFileName: *const u16) -> *mut c_void;
            fn GetProcAddress(hModule: *mut c_void, lpProcName: *const u8) -> *mut c_void;
            fn FreeLibrary(hLibModule: *mut c_void) -> i32;
        }
        let w = crate::runtime::value::utf8_to_wide_null(dll);
        let hmod = unsafe { LoadLibraryW(w.as_ptr()) };
        if hmod.is_null() {
            return false;
        }
        let ok = if cmd.is_empty() {
            true
        } else if let Some(ord_str) = cmd.strip_prefix('#') {
            match ord_str.trim().parse::<u16>() {
                Ok(ord) => unsafe { !GetProcAddress(hmod, (ord as usize) as *const u8).is_null() },
                Err(_) => false,
            }
        } else if let Ok(cs) = CString::new(cmd) {
            unsafe { !GetProcAddress(hmod, cs.as_ptr() as *const u8).is_null() }
        } else {
            false
        };
        unsafe { FreeLibrary(hmod) };
        if ok {
            if let Ok(mut g) = store.lock() {
                *g = Some((dll.to_string(), cmd.to_string()));
            }
        }
        ok
    }
}

pub(crate) fn get_app_name(arg1: i32) -> String {
    let Ok(exe) = std::env::current_exe() else {
        return String::new();
    };
    match arg1 {
        3 => exe.to_string_lossy().into_owned(),
        4 | 6 => exe
            .file_stem()
            .map(|s| s.to_string_lossy().into_owned())
            .unwrap_or_default(),
        _ => String::new(),
    }
}

pub(crate) fn get_u_text_bin(arg1: &str, arg2: Option<bool>, arg3: Option<bool>) -> edk::Bytes {
    let to_utf16 = arg2.unwrap_or(true);
    let add_nul = arg3.unwrap_or(true);
    if to_utf16 {
        let mut out = Vec::with_capacity(arg1.len() * 2 + 2);
        for u in arg1.encode_utf16() {
            out.extend_from_slice(&u.to_le_bytes());
        }
        if add_nul {
            out.extend_from_slice(&[0u8, 0u8]);
        }
        edk::Bytes(out)
    } else {
        let mut out = arg1.as_bytes().to_vec();
        if add_nul {
            out.push(0);
        }
        edk::Bytes(out)
    }
}

pub(crate) fn get_u_text_length(arg1: &str, arg2: Option<bool>) -> i32 {
    if arg2.unwrap_or(true) {
        arg1.encode_utf16().count() as i32
    } else {
        arg1.len() as i32
    }
}

pub(crate) fn run_console_app(
    arg1: &str,
    arg2: Option<edk::ByRef<'_, String>>,
    arg3: Option<edk::ByRef<'_, String>>,
    arg4: Option<edk::ByRef<'_, i32>>,
) -> bool {
    #[cfg(windows)]
        {
            use core::ffi::c_void;
            use std::thread;
            use crate::runtime::value;

            #[repr(C)]
            struct SecurityAttributes {
                n_length: u32,
                lp_security_descriptor: *mut c_void,
                b_inherit_handle: i32,
            }

            #[repr(C)]
            struct StartupInfoW {
                cb: u32,
                lp_reserved: *mut u16,
                lp_desktop: *mut u16,
                lp_title: *mut u16,
                dw_x: u32,
                dw_y: u32,
                dw_x_size: u32,
                dw_y_size: u32,
                dw_x_count_chars: u32,
                dw_y_count_chars: u32,
                dw_fill_attribute: u32,
                dw_flags: u32,
                w_show_window: u16,
                cb_reserved2: u16,
                lp_reserved2: *mut u8,
                h_std_input: *mut c_void,
                h_std_output: *mut c_void,
                h_std_error: *mut c_void,
            }

            #[repr(C)]
            struct ProcessInformation {
                h_process: *mut c_void,
                h_thread: *mut c_void,
                dw_process_id: u32,
                dw_thread_id: u32,
            }

            #[link(name = "kernel32")]
            extern "system" {
                fn CreatePipe(
                    hReadPipe: *mut *mut c_void,
                    hWritePipe: *mut *mut c_void,
                    lpPipeAttributes: *mut SecurityAttributes,
                    nSize: u32,
                ) -> i32;
                fn SetHandleInformation(hObject: *mut c_void, dwMask: u32, dwFlags: u32) -> i32;
                fn CreateProcessW(
                    lpApplicationName: *const u16,
                    lpCommandLine: *mut u16,
                    lpProcessAttributes: *mut c_void,
                    lpThreadAttributes: *mut c_void,
                    bInheritHandles: i32,
                    dwCreationFlags: u32,
                    lpEnvironment: *mut c_void,
                    lpCurrentDirectory: *const u16,
                    lpStartupInfo: *const StartupInfoW,
                    lpProcessInformation: *mut ProcessInformation,
                ) -> i32;
                fn ReadFile(
                    hFile: *mut c_void,
                    lpBuffer: *mut u8,
                    nNumberOfBytesToRead: u32,
                    lpNumberOfBytesRead: *mut u32,
                    lpOverlapped: *mut c_void,
                ) -> i32;
                fn WaitForSingleObject(hHandle: *mut c_void, dwMilliseconds: u32) -> u32;
                fn GetExitCodeProcess(hProcess: *mut c_void, lpExitCode: *mut u32) -> i32;
                fn CloseHandle(hObject: *mut c_void) -> i32;
            }

            const HANDLE_FLAG_INHERIT: u32 = 0x0000_0001;
            const STARTF_USESHOWWINDOW: u32 = 0x0000_0001;
            const STARTF_USESTDHANDLES: u32 = 0x0000_0100;
            const CREATE_NO_WINDOW: u32 = 0x0800_0000;
            const INFINITE: u32 = 0xFFFF_FFFF;

            if arg1.trim().is_empty() {
                return false;
            }

            let mut sa = SecurityAttributes {
                n_length: core::mem::size_of::<SecurityAttributes>() as u32,
                lp_security_descriptor: core::ptr::null_mut(),
                b_inherit_handle: 1,
            };

            let mut out_r: *mut c_void = core::ptr::null_mut();
            let mut out_w: *mut c_void = core::ptr::null_mut();
            let mut err_r: *mut c_void = core::ptr::null_mut();
            let mut err_w: *mut c_void = core::ptr::null_mut();

            unsafe {
                if CreatePipe(&mut out_r, &mut out_w, &mut sa, 0) == 0 {
                    return false;
                }
                if CreatePipe(&mut err_r, &mut err_w, &mut sa, 0) == 0 {
                    CloseHandle(out_r);
                    CloseHandle(out_w);
                    return false;
                }
                SetHandleInformation(out_r, HANDLE_FLAG_INHERIT, 0);
                SetHandleInformation(err_r, HANDLE_FLAG_INHERIT, 0);
            }

            let si = StartupInfoW {
                cb: core::mem::size_of::<StartupInfoW>() as u32,
                lp_reserved: core::ptr::null_mut(),
                lp_desktop: core::ptr::null_mut(),
                lp_title: core::ptr::null_mut(),
                dw_x: 0,
                dw_y: 0,
                dw_x_size: 0,
                dw_y_size: 0,
                dw_x_count_chars: 0,
                dw_y_count_chars: 0,
                dw_fill_attribute: 0,
                dw_flags: STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW,
                w_show_window: 0,
                cb_reserved2: 0,
                lp_reserved2: core::ptr::null_mut(),
                h_std_input: core::ptr::null_mut(),
                h_std_output: out_w,
                h_std_error: err_w,
            };
            let mut pi = ProcessInformation {
                h_process: core::ptr::null_mut(),
                h_thread: core::ptr::null_mut(),
                dw_process_id: 0,
                dw_thread_id: 0,
            };

            let mut cmd_wide = value::utf8_to_wide_null(arg1);
            let ok = unsafe {
                CreateProcessW(
                    core::ptr::null(),
                    cmd_wide.as_mut_ptr(),
                    core::ptr::null_mut(),
                    core::ptr::null_mut(),
                    1,
                    CREATE_NO_WINDOW,
                    core::ptr::null_mut(),
                    core::ptr::null(),
                    &si,
                    &mut pi,
                )
            };

            unsafe {
                CloseHandle(out_w);
                CloseHandle(err_w);
            }

            if ok == 0 {
                unsafe {
                    CloseHandle(out_r);
                    CloseHandle(err_r);
                }
                return false;
            }

            let out_raw = out_r as usize;
            let err_raw = err_r as usize;
            let drain_pipe = |h_raw: usize| -> Vec<u8> {
                let h = h_raw as *mut c_void;
                let mut data = Vec::new();
                let mut chunk = [0u8; 4096];
                loop {
                    let mut got: u32 = 0;
                    let r = unsafe {
                        ReadFile(
                            h,
                            chunk.as_mut_ptr(),
                            chunk.len() as u32,
                            &mut got,
                            core::ptr::null_mut(),
                        )
                    };
                    if r == 0 || got == 0 {
                        break;
                    }
                    data.extend_from_slice(&chunk[..got as usize]);
                }
                unsafe { CloseHandle(h) };
                data
            };

            let t_out = thread::spawn(move || drain_pipe(out_raw));
            let t_err = thread::spawn(move || drain_pipe(err_raw));

            let mut exit_code: u32 = u32::MAX;
            unsafe {
                WaitForSingleObject(pi.h_process, INFINITE);
                GetExitCodeProcess(pi.h_process, &mut exit_code);
                CloseHandle(pi.h_thread);
                CloseHandle(pi.h_process);
            }

            let out_bytes = t_out.join().unwrap_or_default();
            let err_bytes = t_err.join().unwrap_or_default();

            if let Some(ref br) = arg2 {
                br.set(String::from_utf8_lossy(&out_bytes).into_owned());
            }
            if let Some(ref br) = arg3 {
                br.set(String::from_utf8_lossy(&err_bytes).into_owned());
            }
            if let Some(ref br) = arg4 {
                br.set(exit_code as i32);
            }
            true
        }
        #[cfg(target_os = "linux")]
        {
            use std::os::unix::process::ExitStatusExt;
            use std::process::Stdio;
            let Some(mut cmd) = crate::runtime::file_io::linux::command(arg1) else { return false };
            if arg2.is_none() { cmd.stdout(Stdio::null()); }
            if arg3.is_none() { cmd.stderr(Stdio::null()); }
            let Ok(output) = cmd.output() else { return false };
            if let Some(out) = arg2 {
                out.set(String::from_utf8_lossy(&output.stdout).into_owned());
            }
            if let Some(err) = arg3 {
                err.set(String::from_utf8_lossy(&output.stderr).into_owned());
            }
            if let Some(code) = arg4 {
                code.set(output.status.code().unwrap_or_else(|| 128 + output.status.signal().unwrap_or(0)));
            }
            true
        }
        #[cfg(not(any(windows, target_os = "linux")))]
        {
            let _ = (arg1, arg2, arg3, arg4);
            false
        }
}

pub(crate) fn delay_ms(arg1: i32) {
    if arg1 <= 0 {
        return;
    }
    let deadline = std::time::Instant::now() + std::time::Duration::from_millis(arg1 as u64);
    let max_slice = std::time::Duration::from_millis(10);
    loop {
        let _ = edk::host::notify(NotifySys::NRS_DO_EVENTS, 0, 0);
        let now = std::time::Instant::now();
        if now >= deadline {
            break;
        }
        let remaining = deadline.saturating_duration_since(now);
        std::thread::sleep(remaining.min(max_slice));
    }
}
