//! 原版拨号上网（RAS）与网络连接在线检测实现（槽位 `19..=24`）。

// ============================================================================
// 4. 拨号上网与在线检测（槽位 19..=24）
// ============================================================================

#[cfg(windows)]
mod ras_win {
    use core::ffi::{c_char, c_void};
    use core::ptr;
    use std::sync::atomic::{AtomicUsize, Ordering};

    const RAS_MAX_ENTRY_NAME: usize = 256;
    const RAS_MAX_PHONE_NUMBER: usize = 128;
    const RAS_MAX_CALLBACK_NUMBER: usize = 128;
    const UNLEN: usize = 256;
    const PWLEN: usize = 256;
    const DNLEN: usize = 15;
    const ERROR_BUFFER_TOO_SMALL: u32 = 603;

    #[repr(C)]
    struct RasEntryNameW {
        dw_size: u32,
        sz_entry_name: [u16; RAS_MAX_ENTRY_NAME + 1],
        dw_flags: u32,
        sz_phonebook_path: [u16; 261],
    }

    #[repr(C)]
    struct RasDialParamsW {
        dw_size: u32,
        sz_entry_name: [u16; RAS_MAX_ENTRY_NAME + 1],
        sz_phone_number: [u16; RAS_MAX_PHONE_NUMBER + 1],
        sz_callback_number: [u16; RAS_MAX_CALLBACK_NUMBER + 1],
        sz_user_name: [u16; UNLEN + 1],
        sz_password: [u16; PWLEN + 1],
        sz_domain: [u16; DNLEN + 1],
        dw_sub_entry: u32,
        dw_callback_id: usize,
        dw_if_index: u32,
    }

    #[repr(C)]
    struct RasConnW {
        dw_size: u32,
        hrasconn: usize,
        sz_entry_name: [u16; RAS_MAX_ENTRY_NAME + 1],
        sz_device_type: [u16; 17],
        sz_device_name: [u16; 129],
        sz_phonebook: [u16; 260],
        dw_sub_entry: u32,
        guid_entry: [u8; 16],
        dw_flags: u32,
        luid: u64,
        guid_correlation_id: [u8; 16],
    }

    type FnRasEnumEntriesW = unsafe extern "system" fn(
        *const u16,
        *const u16,
        *mut RasEntryNameW,
        *mut u32,
        *mut u32,
    ) -> u32;
    type FnRasGetEntryDialParamsW =
        unsafe extern "system" fn(*const u16, *mut RasDialParamsW, *mut i32) -> u32;
    type FnRasDialW = unsafe extern "system" fn(
        *const c_void,
        *const u16,
        *mut RasDialParamsW,
        u32,
        *const c_void,
        *mut usize,
    ) -> u32;
    type FnRasHangUpW = unsafe extern "system" fn(usize) -> u32;
    type FnRasEnumConnectionsW =
        unsafe extern "system" fn(*mut RasConnW, *mut u32, *mut u32) -> u32;
    type FnInternetGetConnectedState = unsafe extern "system" fn(*mut u32, u32) -> i32;

    #[link(name = "kernel32")]
    extern "system" {
        fn LoadLibraryA(lp_lib_file_name: *const c_char) -> *mut c_void;
        fn GetProcAddress(h_module: *mut c_void, lp_proc_name: *const c_char) -> *mut c_void;
    }

    static ACTIVE_RAS_CONN: AtomicUsize = AtomicUsize::new(0);

    unsafe fn ras_proc(name: &[u8]) -> *mut c_void {
        let h = LoadLibraryA(b"rasapi32.dll\0".as_ptr() as *const c_char);
        if h.is_null() {
            return ptr::null_mut();
        }
        GetProcAddress(h, name.as_ptr() as *const c_char)
    }

    fn utf16_to_string(buf: &[u16]) -> String {
        let end = buf.iter().position(|&c| c == 0).unwrap_or(buf.len());
        String::from_utf16_lossy(&buf[..end])
    }

    fn write_utf16(dst: &mut [u16], s: &str) {
        dst.fill(0);
        let max_len = dst.len().saturating_sub(1);
        for (slot, ch) in dst.iter_mut().take(max_len).zip(s.encode_utf16()) {
            *slot = ch;
        }
    }

    fn enum_entries() -> Vec<String> {
        unsafe {
            let p = ras_proc(b"RasEnumEntriesW\0");
            if p.is_null() {
                return Vec::new();
            }
            let f: FnRasEnumEntriesW = core::mem::transmute(p);
            let mut cb = core::mem::size_of::<RasEntryNameW>() as u32;
            let mut count = 0u32;
            let mut first: RasEntryNameW = core::mem::zeroed();
            first.dw_size = cb;
            let ret = f(ptr::null(), ptr::null(), &mut first, &mut cb, &mut count);
            if ret == 0 {
                if count == 0 {
                    return Vec::new();
                }
                return vec![utf16_to_string(&first.sz_entry_name)];
            }
            if ret != ERROR_BUFFER_TOO_SMALL || cb == 0 {
                return Vec::new();
            }
            let entry_sz = core::mem::size_of::<RasEntryNameW>();
            let n = ((cb as usize) + entry_sz - 1) / entry_sz;
            let mut buf: Vec<RasEntryNameW> = (0..n)
                .map(|_| {
                    let mut e: RasEntryNameW = core::mem::zeroed();
                    e.dw_size = entry_sz as u32;
                    e
                })
                .collect();
            let mut cb2 = (n * entry_sz) as u32;
            let mut count2 = 0u32;
            if f(ptr::null(), ptr::null(), buf.as_mut_ptr(), &mut cb2, &mut count2) != 0 {
                return Vec::new();
            }
            buf.into_iter()
                .take(count2 as usize)
                .map(|e| utf16_to_string(&e.sz_entry_name))
                .collect()
        }
    }

    pub fn get_entries_count() -> i32 {
        enum_entries().len() as i32
    }

    pub fn get_entry_name(idx: i32) -> String {
        if idx < 0 {
            return String::new();
        }
        enum_entries()
            .into_iter()
            .nth(idx as usize)
            .unwrap_or_default()
    }

    pub fn get_user_name(idx: i32) -> String {
        let name = get_entry_name(idx);
        if name.is_empty() {
            return String::new();
        }
        unsafe {
            let p = ras_proc(b"RasGetEntryDialParamsW\0");
            if p.is_null() {
                return String::new();
            }
            let f: FnRasGetEntryDialParamsW = core::mem::transmute(p);
            let mut params: RasDialParamsW = core::mem::zeroed();
            params.dw_size = core::mem::size_of::<RasDialParamsW>() as u32;
            write_utf16(&mut params.sz_entry_name, &name);
            let mut has_pass = 0i32;
            if f(ptr::null(), &mut params, &mut has_pass) != 0 {
                return String::new();
            }
            utf16_to_string(&params.sz_user_name)
        }
    }

    pub fn ras_dial(phone: &str, user: &str, pass: &str, _wait: bool) -> bool {
        let phone = phone.trim();
        if phone.is_empty() {
            return false;
        }
        unsafe {
            let p = ras_proc(b"RasDialW\0");
            if p.is_null() {
                return false;
            }
            let f: FnRasDialW = core::mem::transmute(p);
            let mut params: RasDialParamsW = core::mem::zeroed();
            params.dw_size = core::mem::size_of::<RasDialParamsW>() as u32;
            if let Some(rest) = phone.strip_prefix('@') {
                if let Ok(idx) = rest.trim().parse::<i32>() {
                    let entry = get_entry_name(idx);
                    if entry.is_empty() {
                        return false;
                    }
                    write_utf16(&mut params.sz_entry_name, &entry);
                } else {
                    write_utf16(&mut params.sz_phone_number, phone);
                }
            } else {
                write_utf16(&mut params.sz_phone_number, phone);
            }
            write_utf16(&mut params.sz_user_name, user);
            write_utf16(&mut params.sz_password, pass);
            let mut hconn: usize = 0;
            let ret = f(ptr::null(), ptr::null(), &mut params, 0, ptr::null(), &mut hconn);
            if ret == 0 {
                ACTIVE_RAS_CONN.store(hconn, Ordering::Release);
                true
            } else {
                if hconn != 0 {
                    let p_hang = ras_proc(b"RasHangUpW\0");
                    if !p_hang.is_null() {
                        let fh: FnRasHangUpW = core::mem::transmute(p_hang);
                        let _ = fh(hconn);
                    }
                }
                false
            }
        }
    }

    pub fn is_online() -> bool {
        if ACTIVE_RAS_CONN.load(Ordering::Acquire) != 0 {
            return true;
        }
        unsafe {
            let h = LoadLibraryA(b"wininet.dll\0".as_ptr() as *const c_char);
            if !h.is_null() {
                let p = GetProcAddress(h, b"InternetGetConnectedState\0".as_ptr() as *const c_char);
                if !p.is_null() {
                    let f: FnInternetGetConnectedState = core::mem::transmute(p);
                    let mut flags = 0u32;
                    return f(&mut flags, 0) != 0;
                }
            }
        }
        false
    }

    pub fn ras_hang_up() {
        unsafe {
            let p_hang = ras_proc(b"RasHangUpW\0");
            if p_hang.is_null() {
                return;
            }
            let fh: FnRasHangUpW = core::mem::transmute(p_hang);
            let cur = ACTIVE_RAS_CONN.swap(0, Ordering::AcqRel);
            if cur != 0 {
                let _ = fh(cur);
                return;
            }
            let p_enum = ras_proc(b"RasEnumConnectionsW\0");
            if p_enum.is_null() {
                return;
            }
            let fe: FnRasEnumConnectionsW = core::mem::transmute(p_enum);
            let mut conn: RasConnW = core::mem::zeroed();
            conn.dw_size = core::mem::size_of::<RasConnW>() as u32;
            let mut cb = conn.dw_size;
            let mut count = 0u32;
            if fe(&mut conn, &mut cb, &mut count) == 0 && count > 0 && conn.hrasconn != 0 {
                let _ = fh(conn.hrasconn);
            }
        }
    }
}

#[cfg(not(windows))]
mod ras_unix {
    use std::fs;

    pub fn get_entries_count() -> i32 {
        0
    }
    pub fn get_entry_name(_idx: i32) -> String {
        String::new()
    }
    pub fn get_user_name(_idx: i32) -> String {
        String::new()
    }
    pub fn ras_dial(_phone: &str, _user: &str, _pass: &str, _wait: bool) -> bool {
        false
    }
    pub fn is_online() -> bool {
        if let Ok(entries) = fs::read_dir("/sys/class/net") {
            for ent in entries.flatten() {
                let name = ent.file_name();
                if name == "lo" {
                    continue;
                }
                if let Ok(st) = fs::read_to_string(ent.path().join("operstate")) {
                    if st.trim().eq_ignore_ascii_case("up") {
                        return true;
                    }
                }
            }
        }
        false
    }
    pub fn ras_hang_up() {}
}

pub fn get_entries_count() -> i32 {
    #[cfg(windows)]
    {
        ras_win::get_entries_count()
    }
    #[cfg(not(windows))]
    {
        ras_unix::get_entries_count()
    }
}

pub fn get_entry_name(idx: i32) -> String {
    #[cfg(windows)]
    {
        ras_win::get_entry_name(idx)
    }
    #[cfg(not(windows))]
    {
        ras_unix::get_entry_name(idx)
    }
}

pub fn get_user_name(idx: i32) -> String {
    #[cfg(windows)]
    {
        ras_win::get_user_name(idx)
    }
    #[cfg(not(windows))]
    {
        ras_unix::get_user_name(idx)
    }
}

pub fn ras_dial(phone: &str, user: &str, pass: &str, wait: bool) -> bool {
    #[cfg(windows)]
    {
        ras_win::ras_dial(phone, user, pass, wait)
    }
    #[cfg(not(windows))]
    {
        ras_unix::ras_dial(phone, user, pass, wait)
    }
}

pub fn is_online() -> bool {
    #[cfg(windows)]
    {
        ras_win::is_online()
    }
    #[cfg(not(windows))]
    {
        ras_unix::is_online()
    }
}

pub fn ras_hang_up() {
    #[cfg(windows)]
    {
        ras_win::ras_hang_up()
    }
    #[cfg(not(windows))]
    {
        ras_unix::ras_hang_up()
    }
}
