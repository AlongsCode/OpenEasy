//! Console stdout/stderr formatting, Win32/Unix stdin reading, and debug output helpers.

use std::io::Write;

use edk::abi::*;

use crate::runtime::{datetime, value};

fn format_console_arg(arg: &MDataInf) -> String {
    let slot = value::copy_slot(arg);
    let val = slot.value;
    unsafe {
        match slot.dt_data_type {
            SDT_BYTE => val.byte_val.to_string(),
            SDT_SHORT => val.short_val.to_string(),
            SDT_UINT16 => val.uint16_val.to_string(),
            SDT_INT => val.int_val.to_string(),
            SDT_UINT32 => val.uint_val.to_string(),
            SDT_INT64 => val.int64_val.to_string(),
            SDT_UINT64 => val.uint64_val.to_string(),
            SDT_INT_PTR => val.intptr_val.to_string(),
            SDT_PTR => val.uintptr_val.to_string(),
            SDT_FLOAT => value::float_to_text(val.float_val),
            SDT_DOUBLE => value::double_to_text(val.double_val),
            SDT_BOOL => {
                if val.bool_val != 0 {
                    "真".to_string()
                } else {
                    "假".to_string()
                }
            }
            SDT_DATE_TIME => datetime::format_datetime_utf8(val.date_val, 1),
            SDT_TEXT => value::read_text_lossy(&slot),
            SDT_SUB_PTR => val.sub_code_adr.to_string(),
            JSON_DATA_TYPE | 52 => crate::runtime::json::format_compound_json(val.compound_data),
            _ => String::new(),
        }
    }
}

pub(crate) fn format_console_args(args: &[MDataInf], append_newline: bool) -> String {
    let mut buf = String::new();
    for arg in args {
        buf.push_str(&format_console_arg(arg));
    }
    if append_newline {
        buf.push('\n');
    }
    buf
}

pub(crate) fn write_console_stream(stderr: bool, args: &[MDataInf], append_newline: bool) {
    let buf = format_console_args(args, append_newline);
    if stderr {
        let stderr = std::io::stderr();
        let mut handle = stderr.lock();
        let _ = handle.write_all(buf.as_bytes());
        let _ = handle.flush();
    } else {
        let stdout = std::io::stdout();
        let mut handle = stdout.lock();
        let _ = handle.write_all(buf.as_bytes());
        let _ = handle.flush();
    }
}

#[cfg(windows)]
pub(super) mod win_stdin {
    use core::ffi::c_void;

    const STD_INPUT_HANDLE: u32 = (-10i32) as u32;
    const ENABLE_ECHO_INPUT: u32 = 0x0004;
    const CP_UTF8: u32 = 65001;
    const CP_GBK: u32 = 936;
    const MAX_PIPE_LINE_BYTES: usize = 1024 * 1024;
    const MAX_CONSOLE_CHARS: usize = 4096;

    extern "system" {
        fn GetStdHandle(n_std_handle: u32) -> *mut c_void;
        fn GetConsoleMode(h_console_handle: *mut c_void, lp_mode: *mut u32) -> i32;
        fn SetConsoleMode(h_console_handle: *mut c_void, dw_mode: u32) -> i32;
        fn ReadConsoleW(
            h_console_input: *mut c_void,
            lp_buffer: *mut u16,
            n_number_of_chars_to_read: u32,
            lp_number_of_chars_read: *mut u32,
            p_input_control: *mut c_void,
        ) -> i32;
        fn ReadFile(
            h_file: *mut c_void,
            lp_buffer: *mut u8,
            n_number_of_bytes_to_read: u32,
            lp_number_of_bytes_read: *mut u32,
            lp_overlapped: *mut c_void,
        ) -> i32;
        fn GetACP() -> u32;
        fn MultiByteToWideChar(
            code_page: u32,
            dw_flags: u32,
            lp_multi_byte_str: *const u8,
            cb_multi_byte: i32,
            lp_wide_char_str: *mut u16,
            cch_wide_char: i32,
        ) -> i32;
    }

    struct EchoGuard {
        handle: *mut c_void,
        prev_mode: u32,
        active: bool,
    }

    impl EchoGuard {
        fn disable_echo(h: *mut c_void, mode: u32) -> Self {
            if (mode & ENABLE_ECHO_INPUT) != 0 {
                unsafe {
                    if SetConsoleMode(h, mode & !ENABLE_ECHO_INPUT) != 0 {
                        return Self {
                            handle: h,
                            prev_mode: mode,
                            active: true,
                        };
                    }
                }
            }
            Self {
                handle: core::ptr::null_mut(),
                prev_mode: 0,
                active: false,
            }
        }
    }

    impl Drop for EchoGuard {
        fn drop(&mut self) {
            if self.active {
                unsafe {
                    let _ = SetConsoleMode(self.handle, self.prev_mode);
                }
            }
        }
    }

    fn decode_mbcs(code_page: u32, bytes: &[u8]) -> Option<String> {
        if bytes.is_empty() {
            return Some(String::new());
        }
        let len = i32::try_from(bytes.len()).ok()?;
        unsafe {
            let need = MultiByteToWideChar(
                code_page,
                0,
                bytes.as_ptr(),
                len,
                core::ptr::null_mut(),
                0,
            );
            if need <= 0 {
                return None;
            }
            let mut wbuf = vec![0u16; need as usize];
            let got = MultiByteToWideChar(
                code_page,
                0,
                bytes.as_ptr(),
                len,
                wbuf.as_mut_ptr(),
                need,
            );
            if got <= 0 {
                return None;
            }
            Some(String::from_utf16_lossy(&wbuf[..got as usize]))
        }
    }

    pub fn decode_line_bytes_with_acp(bytes: &[u8], acp: u32) -> String {
        if let Ok(s) = core::str::from_utf8(bytes) {
            return s.to_owned();
        }
        let cp = if acp != CP_UTF8 && acp != 0 { acp } else { CP_GBK };
        decode_mbcs(cp, bytes).unwrap_or_else(|| String::from_utf8_lossy(bytes).into_owned())
    }

    pub fn decode_line_bytes(bytes: &[u8]) -> String {
        decode_line_bytes_with_acp(bytes, unsafe { GetACP() })
    }

    pub fn read_line(echo: bool) -> String {
        let h = unsafe { GetStdHandle(STD_INPUT_HANDLE) };
        if h.is_null() || (h as isize) == -1 {
            return String::new();
        }

        let mut mode = 0u32;
        let is_console = unsafe { GetConsoleMode(h, &mut mode) != 0 };
        if is_console {
            let _guard = if !echo {
                Some(EchoGuard::disable_echo(h, mode))
            } else {
                None
            };
            let mut wbuf = vec![0u16; MAX_CONSOLE_CHARS];
            let mut nread = 0u32;
            let ok = unsafe {
                ReadConsoleW(
                    h,
                    wbuf.as_mut_ptr(),
                    wbuf.len() as u32,
                    &mut nread,
                    core::ptr::null_mut(),
                )
            };
            if ok == 0 || nread == 0 {
                return String::new();
            }
            let mut slice = &wbuf[..nread as usize];
            if slice.last() == Some(&(b'\n' as u16)) {
                slice = &slice[..slice.len() - 1];
            }
            if slice.last() == Some(&(b'\r' as u16)) {
                slice = &slice[..slice.len() - 1];
            }
            return String::from_utf16_lossy(slice);
        }

        // Redirected pipe or disk file: read 1 byte at a time so we never over-buffer
        // past the line delimiter and starve subsequent ReadFile / console.InPut callers.
        let mut raw = Vec::with_capacity(128);
        while raw.len() < MAX_PIPE_LINE_BYTES {
            let mut b = 0u8;
            let mut nread = 0u32;
            let ok = unsafe { ReadFile(h, &mut b, 1, &mut nread, core::ptr::null_mut()) };
            if ok == 0 || nread == 0 {
                break;
            }
            if b == b'\n' {
                break;
            }
            raw.push(b);
        }
        if raw.last() == Some(&b'\r') {
            raw.pop();
        }
        decode_line_bytes(&raw)
    }
}

#[cfg(unix)]
mod unix_stdin {
    use core::ffi::c_void;

    const STDIN_FD: i32 = 0;
    const MAX_PIPE_LINE_BYTES: usize = 1024 * 1024;

    extern "C" {
        fn read(fd: i32, buf: *mut c_void, count: usize) -> isize;
    }

    #[cfg(target_os = "linux")]
    mod tty_echo {
        const TCSANOW: i32 = 0;
        const ECHO: u32 = 0x0008;

        #[repr(C)]
        #[derive(Copy, Clone)]
        struct Termios {
            c_iflag: u32,
            c_oflag: u32,
            c_cflag: u32,
            c_lflag: u32,
            c_line: u8,
            c_cc: [u8; 32],
            c_ispeed: u32,
            c_ospeed: u32,
        }

        extern "C" {
            fn isatty(fd: i32) -> i32;
            fn tcgetattr(fd: i32, termios_p: *mut Termios) -> i32;
            fn tcsetattr(fd: i32, optional_actions: i32, termios_p: *const Termios) -> i32;
        }

        pub struct EchoGuard {
            fd: i32,
            prev: Termios,
            active: bool,
        }

        impl EchoGuard {
            pub fn disable_echo(fd: i32) -> Self {
                let mut prev = Termios {
                    c_iflag: 0,
                    c_oflag: 0,
                    c_cflag: 0,
                    c_lflag: 0,
                    c_line: 0,
                    c_cc: [0u8; 32],
                    c_ispeed: 0,
                    c_ospeed: 0,
                };
                unsafe {
                    if isatty(fd) != 0 && tcgetattr(fd, &mut prev) == 0 && (prev.c_lflag & ECHO) != 0 {
                        let mut next = prev;
                        next.c_lflag &= !ECHO;
                        if tcsetattr(fd, TCSANOW, &next) == 0 {
                            return Self {
                                fd,
                                prev,
                                active: true,
                            };
                        }
                    }
                }
                Self {
                    fd,
                    prev,
                    active: false,
                }
            }
        }

        impl Drop for EchoGuard {
            fn drop(&mut self) {
                if self.active {
                    unsafe {
                        let _ = tcsetattr(self.fd, TCSANOW, &self.prev);
                    }
                }
            }
        }
    }

    pub fn read_line(echo: bool) -> String {
        #[cfg(target_os = "linux")]
        let _guard = if !echo {
            Some(tty_echo::EchoGuard::disable_echo(STDIN_FD))
        } else {
            None
        };
        #[cfg(not(target_os = "linux"))]
        let _ = echo;

        let mut raw = Vec::with_capacity(128);
        while raw.len() < MAX_PIPE_LINE_BYTES {
            let mut b = 0u8;
            let n = unsafe { read(STDIN_FD, (&mut b as *mut u8).cast::<c_void>(), 1) };
            if n == 0 {
                break;
            }
            if n < 0 {
                if std::io::Error::last_os_error().kind() == std::io::ErrorKind::Interrupted {
                    continue;
                }
                break;
            }
            if b == b'\n' {
                break;
            }
            raw.push(b);
        }
        if raw.last() == Some(&b'\r') {
            raw.pop();
        }
        String::from_utf8_lossy(&raw).into_owned()
    }
}

pub(crate) fn read_stdin_line(echo: bool) -> String {
    #[cfg(windows)]
    {
        win_stdin::read_line(echo)
    }
    #[cfg(unix)]
    {
        unix_stdin::read_line(echo)
    }
    #[cfg(not(any(windows, unix)))]
    {
        let _ = echo;
        String::new()
    }
}

pub(crate) fn emit_debug_line(line: &str) {
    let mut buf = String::with_capacity(line.len() + 1);
    buf.push_str(line);
    buf.push('\n');
    let _ = std::io::stderr().write_all(buf.as_bytes());
    let _ = std::io::stderr().flush();
    #[cfg(windows)]
    {
        // EasyLens 调试窗口程序时启用 stderr 管道接收完整调试输出并设置该标记，
        // 此时跳过 OutputDebugStringW，避免同一条日志被管道和调试事件各采集一遍。
        static SUPPRESS_ODS: std::sync::OnceLock<bool> = std::sync::OnceLock::new();
        let suppress_ods = *SUPPRESS_ODS.get_or_init(|| {
            std::env::var_os("EASYLENS_DEBUG_STDERR_PIPE").is_some_and(|v| v == "1")
        });
        if !suppress_ods {
            #[link(name = "kernel32")]
            extern "system" {
                fn OutputDebugStringW(lpOutputString: *const u16);
            }
            let w = value::utf8_to_wide_null(&buf);
            unsafe { OutputDebugStringW(w.as_ptr()) };
        }
    }
}

pub(crate) fn output_debug_text(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_null(ret);
    let mut line = String::new();
    for (i, a) in args.iter().enumerate() {
        if i > 0 {
            line.push_str(" | ");
        }
        line.push_str(&value::format_mdata_debug(a));
    }
    emit_debug_line(&line);
}
