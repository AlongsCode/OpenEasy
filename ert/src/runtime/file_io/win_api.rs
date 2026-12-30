use core::ffi::{c_char, c_int, c_void, CStr};
use core::mem::{size_of, zeroed};
use core::ptr;
use std::ffi::CString;
#[cfg(not(feature = "ert"))]
use std::sync::atomic::{AtomicPtr, Ordering};
use std::sync::{Mutex, Once};

#[cfg(not(feature = "ert"))]
use edk::ui::from_wide_nul;
use edk::ui::{from_wide, to_wide_nul};

#[cfg(not(feature = "ert"))]
pub const HKEY_CLASSES_ROOT: *mut c_void = 0x8000_0000usize as *mut c_void;
#[cfg(not(feature = "ert"))]
pub const HKEY_CURRENT_USER: *mut c_void = 0x8000_0001usize as *mut c_void;
#[cfg(not(feature = "ert"))]
pub const HKEY_LOCAL_MACHINE: *mut c_void = 0x8000_0002usize as *mut c_void;
#[cfg(not(feature = "ert"))]
pub const HKEY_USERS: *mut c_void = 0x8000_0003usize as *mut c_void;
#[cfg(not(feature = "ert"))]
pub const HKEY_CURRENT_CONFIG: *mut c_void = 0x8000_0005usize as *mut c_void;

#[cfg(not(feature = "ert"))]
pub fn reg_root_handle(id: i32) -> *mut c_void {
    match id {
        1 => HKEY_CLASSES_ROOT,
        2 => HKEY_CURRENT_CONFIG,
        4 => HKEY_LOCAL_MACHINE,
        5 => HKEY_USERS,
        _ => HKEY_CURRENT_USER,
    }
}

#[repr(C)]
struct Overlapped {
    internal: usize,
    internal_high: usize,
    offset: u32,
    offset_high: u32,
    h_event: *mut c_void,
}

#[repr(C)]
struct FileTime {
    low: u32,
    high: u32,
}

#[repr(C)]
struct Win32FindDataW {
    file_attributes: u32,
    creation_time: FileTime,
    last_access_time: FileTime,
    last_write_time: FileTime,
    file_size_high: u32,
    file_size_low: u32,
    reserved0: u32,
    reserved1: u32,
    file_name: [u16; 260],
    alternate_file_name: [u16; 14],
}

#[repr(C)]
struct StartupInfoW {
    cb: u32,
    reserved: *mut u16,
    desktop: *mut u16,
    title: *mut u16,
    x: u32,
    y: u32,
    x_size: u32,
    y_size: u32,
    x_count_chars: u32,
    y_count_chars: u32,
    fill_attribute: u32,
    flags: u32,
    show_window: u16,
    cb_reserved2: u16,
    lp_reserved2: *mut u8,
    std_input: *mut c_void,
    std_output: *mut c_void,
    std_error: *mut c_void,
}

#[repr(C)]
struct ProcessInformation {
    h_process: *mut c_void,
    h_thread: *mut c_void,
    process_id: u32,
    thread_id: u32,
}

#[cfg(not(feature = "ert"))]
#[repr(C)]
#[derive(Copy, Clone, Default)]
struct Point {
    x: i32,
    y: i32,
}

#[cfg(not(feature = "ert"))]
#[repr(C)]
#[derive(Copy, Clone, Default)]
struct Rect {
    left: i32,
    top: i32,
    right: i32,
    bottom: i32,
}

#[cfg(not(feature = "ert"))]
#[repr(C)]
struct Msg {
    hwnd: *mut c_void,
    message: u32,
    wparam: usize,
    lparam: isize,
    time: u32,
    pt: Point,
}

#[cfg(not(feature = "ert"))]
#[repr(C)]
struct BitmapInfoHeader {
    bi_size: u32,
    bi_width: i32,
    bi_height: i32,
    bi_planes: u16,
    bi_bit_count: u16,
    bi_compression: u32,
    bi_size_image: u32,
    bi_x_pels_per_meter: i32,
    bi_y_pels_per_meter: i32,
    bi_clr_used: u32,
    bi_clr_important: u32,
}

#[repr(C)]
struct RtlOsVersionInfoExW {
    os_version_info_size: u32,
    major_version: u32,
    minor_version: u32,
    build_number: u32,
    platform_id: u32,
    csd_version: [u16; 128],
    service_pack_major: u16,
    service_pack_minor: u16,
    suite_mask: u16,
    product_type: u8,
    reserved: u8,
}

#[cfg(not(feature = "ert"))]
#[repr(C)]
struct OpenFileNameW {
    l_struct_size: u32,
    hwnd_owner: *mut c_void,
    h_instance: *mut c_void,
    lpstr_filter: *const u16,
    lpstr_custom_filter: *mut u16,
    n_max_cust_filter: u32,
    n_filter_index: u32,
    lpstr_file: *mut u16,
    n_max_file: u32,
    lpstr_file_title: *mut u16,
    n_max_file_title: u32,
    lpstr_initial_dir: *const u16,
    lpstr_title: *const u16,
    flags: u32,
    n_file_offset: u16,
    n_file_extension: u16,
    lpstr_def_ext: *const u16,
    l_cust_data: isize,
    lpfn_hook: *mut c_void,
    lp_template_name: *const u16,
    pv_reserved: *mut c_void,
    dw_reserved: u32,
    flags_ex: u32,
}

#[repr(C)]
struct WsaData {
    w_version: u16,
    w_high_version: u16,
    #[cfg(target_pointer_width = "64")]
    i_max_sockets: u16,
    #[cfg(target_pointer_width = "64")]
    i_max_udp_dg: u16,
    #[cfg(target_pointer_width = "64")]
    lp_vendor_info: *mut c_char,
    sz_description: [c_char; 257],
    sz_system_status: [c_char; 129],
    #[cfg(target_pointer_width = "32")]
    i_max_sockets: u16,
    #[cfg(target_pointer_width = "32")]
    i_max_udp_dg: u16,
    #[cfg(target_pointer_width = "32")]
    lp_vendor_info: *mut c_char,
}

#[repr(C)]
struct SockAddrIn {
    sin_family: u16,
    sin_port: u16,
    sin_addr: u32,
    sin_zero: [u8; 8],
}

#[repr(C)]
struct AddrInfoA {
    ai_flags: c_int,
    ai_family: c_int,
    ai_socktype: c_int,
    ai_protocol: c_int,
    ai_addrlen: usize,
    ai_canonname: *mut c_char,
    ai_addr: *mut c_void,
    ai_next: *mut AddrInfoA,
}

#[repr(C)]
struct IcmpEchoReply {
    address: u32,
    status: u32,
    round_trip_time: u32,
    data_size: u16,
    reserved: u16,
    data: *mut c_void,
    options_ttl: u8,
    options_tos: u8,
    options_flags: u8,
    options_size: u8,
    options_data: *mut u8,
}

#[link(name = "kernel32")]
extern "system" {
    fn LockFileEx(
        hfile: *mut c_void,
        flags: u32,
        reserved: u32,
        bytes_low: u32,
        bytes_high: u32,
        overlapped: *mut Overlapped,
    ) -> i32;
    fn UnlockFileEx(
        hfile: *mut c_void,
        reserved: u32,
        bytes_low: u32,
        bytes_high: u32,
        overlapped: *mut Overlapped,
    ) -> i32;
    fn GetDiskFreeSpaceExW(
        dir: *const u16,
        free_avail: *mut u64,
        total_bytes: *mut u64,
        total_free: *mut u64,
    ) -> i32;
    fn GetVolumeInformationW(
        root: *const u16,
        vol_name: *mut u16,
        vol_size: u32,
        serial: *mut u32,
        max_comp: *mut u32,
        flags: *mut u32,
        fs_name: *mut u16,
        fs_size: u32,
    ) -> i32;
    fn SetVolumeLabelW(root: *const u16, label: *const u16) -> i32;
    #[cfg(not(feature = "ert"))]
    fn SetCurrentDirectoryW(path: *const u16) -> i32;
    fn GetFileAttributesW(path: *const u16) -> u32;
    fn SetFileAttributesW(path: *const u16, attr: u32) -> i32;
    fn FindFirstFileW(pattern: *const u16, data: *mut Win32FindDataW) -> *mut c_void;
    fn FindNextFileW(handle: *mut c_void, data: *mut Win32FindDataW) -> i32;
    fn FindClose(handle: *mut c_void) -> i32;
    fn WaitForSingleObject(handle: *mut c_void, ms: u32) -> u32;
    fn CloseHandle(handle: *mut c_void) -> i32;
    #[cfg(not(feature = "ert"))]
    fn GlobalAlloc(flags: u32, bytes: usize) -> *mut c_void;
    #[cfg(not(feature = "ert"))]
    fn GlobalLock(hmem: *mut c_void) -> *mut c_void;
    #[cfg(not(feature = "ert"))]
    fn GlobalUnlock(hmem: *mut c_void) -> i32;
    #[cfg(not(feature = "ert"))]
    fn GlobalFree(hmem: *mut c_void) -> *mut c_void;
    fn GetLastError() -> u32;
    fn GetTickCount() -> u32;
    #[cfg(feature = "ert")]
    fn FreeLibrary(module: *mut c_void) -> i32;
    fn LoadLibraryW(name: *const u16) -> *mut c_void;
    fn GetModuleHandleW(name: *const u16) -> *mut c_void;
    fn GetProcAddress(hmod: *mut c_void, name: *const u8) -> *mut c_void;
    #[cfg(not(feature = "ert"))]
    fn ExpandEnvironmentStringsW(src: *const u16, dst: *mut u16, size: u32) -> u32;
    fn GetComputerNameExW(name_type: i32, buf: *mut u16, size: *mut u32) -> i32;
}

#[cfg(not(feature = "ert"))]
#[link(name = "user32")]
extern "system" {
    #[cfg(not(feature = "ert"))]
    fn WaitForInputIdle(hproc: *mut c_void, ms: u32) -> u32;
    fn OpenClipboard(hwnd: *mut c_void) -> i32;
    fn CloseClipboard() -> i32;
    fn EmptyClipboard() -> i32;
    fn GetClipboardData(fmt: u32) -> *mut c_void;
    fn SetClipboardData(fmt: u32, hmem: *mut c_void) -> *mut c_void;
    fn IsClipboardFormatAvailable(fmt: u32) -> i32;
    fn GetSystemMetrics(index: c_int) -> c_int;
    fn GetCursorPos(pt: *mut Point) -> i32;
    fn SetCursorPos(x: c_int, y: c_int) -> i32;
    fn GetDC(hwnd: *mut c_void) -> *mut c_void;
    fn GetWindowDC(hwnd: *mut c_void) -> *mut c_void;
    fn ReleaseDC(hwnd: *mut c_void, hdc: *mut c_void) -> c_int;
    fn GetSysColor(index: c_int) -> u32;
    fn MessageBeep(utype: u32) -> i32;
    fn LoadCursorW(hinst: *mut c_void, name: *const u16) -> *mut c_void;
    fn SetCursor(hcur: *mut c_void) -> *mut c_void;
    fn MessageBoxW(
        hwnd: *mut c_void,
        text: *const u16,
        caption: *const u16,
        utype: u32,
    ) -> c_int;
    fn IsWindow(hwnd: *mut c_void) -> i32;
    fn GetWindowRect(hwnd: *mut c_void, rc: *mut Rect) -> i32;
    fn ReleaseCapture() -> i32;
    fn EnableWindow(hwnd: *mut c_void, enable: i32) -> i32;
    fn ShowWindow(hwnd: *mut c_void, cmd: c_int) -> i32;
    fn SetFocus(hwnd: *mut c_void) -> *mut c_void;
    fn GetWindowTextLengthW(hwnd: *mut c_void) -> c_int;
    fn GetWindowTextW(hwnd: *mut c_void, buf: *mut u16, max_count: c_int) -> c_int;
    fn SendMessageW(hwnd: *mut c_void, msg: u32, wp: usize, lp: isize) -> isize;
    fn DestroyWindow(hwnd: *mut c_void) -> i32;
    fn CreateWindowExW(
        ex_style: u32,
        class_name: *const u16,
        window_name: *const u16,
        style: u32,
        x: c_int,
        y: c_int,
        w: c_int,
        h: c_int,
        parent: *mut c_void,
        menu: *mut c_void,
        hinst: *mut c_void,
        param: *mut c_void,
    ) -> *mut c_void;
    fn DefWindowProcW(hwnd: *mut c_void, msg: u32, wp: usize, lp: isize) -> isize;
    fn RegisterClassExW(wc: *const edk::ui::win32::WNDCLASSEXW) -> u16;
    #[cfg(target_pointer_width = "64")]
    fn SetWindowLongPtrW(hwnd: *mut c_void, idx: c_int, val: isize) -> isize;
    #[cfg(target_pointer_width = "64")]
    fn GetWindowLongPtrW(hwnd: *mut c_void, idx: c_int) -> isize;
    #[cfg(target_pointer_width = "32")]
    fn SetWindowLongW(hwnd: *mut c_void, idx: c_int, val: isize) -> isize;
    #[cfg(target_pointer_width = "32")]
    fn GetWindowLongW(hwnd: *mut c_void, idx: c_int) -> isize;
    fn SetForegroundWindow(hwnd: *mut c_void) -> i32;
}

pub fn find_first_entry(pattern: &str) -> Option<(*mut c_void, u32, String)> {
    let wide = to_wide_nul(pattern);
    let mut wfd: Win32FindDataW = unsafe { core::mem::zeroed() };
    let h = unsafe { FindFirstFileW(wide.as_ptr(), &mut wfd) };
    if h.is_null() || h == (-1isize) as *mut c_void {
        return None;
    }
    let len = wfd.file_name.iter().position(|&c| c == 0).unwrap_or(wfd.file_name.len());
    let name = String::from_utf16_lossy(&wfd.file_name[..len]);
    Some((h, wfd.file_attributes, name))
}

pub fn find_next_entry(handle: *mut c_void) -> Option<(u32, String)> {
    if handle.is_null() {
        return None;
    }
    let mut wfd: Win32FindDataW = unsafe { core::mem::zeroed() };
    if unsafe { FindNextFileW(handle, &mut wfd) } == 0 {
        return None;
    }
    let len = wfd.file_name.iter().position(|&c| c == 0).unwrap_or(wfd.file_name.len());
    let name = String::from_utf16_lossy(&wfd.file_name[..len]);
    Some((wfd.file_attributes, name))
}

pub fn find_close_raw(handle: *mut c_void) {
    if !handle.is_null() {
        unsafe {
            let _ = FindClose(handle);
        }
    }
}

#[cfg(not(feature = "ert"))]
#[inline]
unsafe fn set_window_long_ptr(hwnd: *mut c_void, idx: c_int, val: isize) -> isize {
    #[cfg(target_pointer_width = "64")]
    {
        SetWindowLongPtrW(hwnd, idx, val)
    }
    #[cfg(target_pointer_width = "32")]
    {
        SetWindowLongW(hwnd, idx, val)
    }
}

#[cfg(not(feature = "ert"))]
#[inline]
unsafe fn get_window_long_ptr(hwnd: *mut c_void, idx: c_int) -> isize {
    #[cfg(target_pointer_width = "64")]
    {
        GetWindowLongPtrW(hwnd, idx)
    }
    #[cfg(target_pointer_width = "32")]
    {
        GetWindowLongW(hwnd, idx)
    }
}

#[cfg(not(feature = "ert"))]
#[link(name = "gdi32")]
extern "system" {
    fn GetDeviceCaps(hdc: *mut c_void, idx: c_int) -> c_int;
    fn CreateCompatibleDC(hdc: *mut c_void) -> *mut c_void;
    fn DeleteDC(hdc: *mut c_void) -> i32;
    fn CreateCompatibleBitmap(hdc: *mut c_void, w: c_int, h: c_int) -> *mut c_void;
    fn SelectObject(hdc: *mut c_void, obj: *mut c_void) -> *mut c_void;
    fn DeleteObject(obj: *mut c_void) -> i32;
    fn SetStretchBltMode(hdc: *mut c_void, mode: c_int) -> c_int;
    fn BitBlt(
        dst: *mut c_void,
        x: c_int,
        y: c_int,
        w: c_int,
        h: c_int,
        src: *mut c_void,
        sx: c_int,
        sy: c_int,
        rop: u32,
    ) -> i32;
    fn StretchBlt(
        dst: *mut c_void,
        x: c_int,
        y: c_int,
        w: c_int,
        h: c_int,
        src: *mut c_void,
        sx: c_int,
        sy: c_int,
        sw: c_int,
        sh: c_int,
        rop: u32,
    ) -> i32;
    fn GetDIBits(
        hdc: *mut c_void,
        hbmp: *mut c_void,
        start: u32,
        lines: u32,
        bits: *mut c_void,
        bmi: *mut BitmapInfoHeader,
        usage: u32,
    ) -> c_int;
    fn GetStockObject(idx: c_int) -> *mut c_void;
}

#[cfg(not(feature = "ert"))]
#[link(name = "advapi32")]
extern "system" {
    fn RegOpenKeyExW(
        hkey: *mut c_void,
        sub_key: *const u16,
        options: u32,
        sam: u32,
        result: *mut *mut c_void,
    ) -> i32;
    fn RegCreateKeyExW(
        hkey: *mut c_void,
        sub_key: *const u16,
        reserved: u32,
        class: *mut u16,
        options: u32,
        sam: u32,
        sec: *mut c_void,
        result: *mut *mut c_void,
        disp: *mut u32,
    ) -> i32;
    fn RegQueryValueExW(
        hkey: *mut c_void,
        val_name: *const u16,
        reserved: *mut u32,
        val_type: *mut u32,
        data: *mut u8,
        cb_data: *mut u32,
    ) -> i32;
    fn RegSetValueExW(
        hkey: *mut c_void,
        val_name: *const u16,
        reserved: u32,
        val_type: u32,
        data: *const u8,
        cb_data: u32,
    ) -> i32;
    fn RegDeleteValueW(hkey: *mut c_void, val_name: *const u16) -> i32;
    fn RegDeleteKeyW(hkey: *mut c_void, sub_key: *const u16) -> i32;
    fn RegCloseKey(hkey: *mut c_void) -> i32;
}

#[link(name = "ws2_32")]
extern "system" {
    fn WSAStartup(ver: u16, data: *mut WsaData) -> c_int;
    fn gethostname(name: *mut c_char, len: c_int) -> c_int;
    fn getaddrinfo(
        node: *const c_char,
        service: *const c_char,
        hints: *const AddrInfoA,
        res: *mut *mut AddrInfoA,
    ) -> c_int;
    fn freeaddrinfo(res: *mut AddrInfoA);
    fn getnameinfo(
        sa: *const c_void,
        salen: c_int,
        host: *mut c_char,
        hostlen: u32,
        serv: *mut c_char,
        servlen: u32,
        flags: c_int,
    ) -> c_int;
    fn inet_pton(family: c_int, src: *const c_char, dst: *mut c_void) -> c_int;
    fn inet_ntop(
        family: c_int,
        src: *const c_void,
        dst: *mut c_char,
        size: usize,
    ) -> *const c_char;
}

pub fn load_library_w(name: &str) -> *mut c_void {
    let w = to_wide_nul(name);
    unsafe { LoadLibraryW(w.as_ptr()) }
}

pub fn get_proc_address(hmod: *mut c_void, name_nul: &[u8]) -> *mut c_void {
    unsafe { GetProcAddress(hmod, name_nul.as_ptr()) }
}

pub fn lock_file_ex(hfile: *mut c_void, offset: u64, count: u64) -> bool {
    let mut ov = Overlapped {
        internal: 0,
        internal_high: 0,
        offset: (offset & 0xFFFF_FFFF) as u32,
        offset_high: (offset >> 32) as u32,
        h_event: ptr::null_mut(),
    };
    // LOCKFILE_EXCLUSIVE_LOCK (2) | LOCKFILE_FAIL_IMMEDIATELY (1)
    unsafe {
        LockFileEx(
            hfile,
            3,
            0,
            (count & 0xFFFF_FFFF) as u32,
            (count >> 32) as u32,
            &mut ov,
        ) != 0
    }
}

pub fn unlock_file_ex(hfile: *mut c_void, offset: u64, count: u64) -> bool {
    let mut ov = Overlapped {
        internal: 0,
        internal_high: 0,
        offset: (offset & 0xFFFF_FFFF) as u32,
        offset_high: (offset >> 32) as u32,
        h_event: ptr::null_mut(),
    };
    unsafe {
        UnlockFileEx(
            hfile,
            0,
            (count & 0xFFFF_FFFF) as u32,
            (count >> 32) as u32,
            &mut ov,
        ) != 0
    }
}

pub fn get_disk_space_kb(root: &str, free: bool) -> i32 {
    let w = to_wide_nul(root);
    let (mut avail, mut total, mut total_free) = (0u64, 0u64, 0u64);
    let ok = unsafe {
        GetDiskFreeSpaceExW(w.as_ptr(), &mut avail, &mut total, &mut total_free) != 0
    };
    if !ok {
        return -1;
    }
    let bytes = if free { avail } else { total };
    (bytes >> 10) as i32
}

pub fn get_volume_label(root: &str) -> String {
    let w = to_wide_nul(root);
    let mut vol = [0u16; 260];
    let (mut max_comp, mut flags) = (0u32, 0u32);
    let ok = unsafe {
        GetVolumeInformationW(
            w.as_ptr(),
            vol.as_mut_ptr(),
            vol.len() as u32,
            ptr::null_mut(),
            &mut max_comp,
            &mut flags,
            ptr::null_mut(),
            0,
        ) != 0
    };
    if ok {
        from_wide(&vol)
    } else {
        String::new()
    }
}

pub fn set_volume_label(root: &str, label: &str) -> bool {
    let wr = to_wide_nul(root);
    let wl = to_wide_nul(label);
    unsafe { SetVolumeLabelW(wr.as_ptr(), wl.as_ptr()) != 0 }
}

#[cfg(not(feature = "ert"))]
pub fn set_current_directory(path: &str) -> bool {
    let w = to_wide_nul(path);
    unsafe { SetCurrentDirectoryW(w.as_ptr()) != 0 }
}

pub fn get_file_attributes(path: &str) -> i32 {
    let w = to_wide_nul(path);
    let attr = unsafe { GetFileAttributesW(w.as_ptr()) };
    if attr == u32::MAX {
        -1
    } else {
        (attr & 0x37) as i32
    }
}

pub fn set_file_attributes(path: &str, attr: u32) -> bool {
    let w = to_wide_nul(path);
    unsafe { SetFileAttributesW(w.as_ptr(), attr) != 0 }
}

pub fn find_first_file(pattern: &str) -> Option<(*mut c_void, u32, String)> {
    let w = to_wide_nul(pattern);
    unsafe {
        let mut data: Win32FindDataW = zeroed();
        let h = FindFirstFileW(w.as_ptr(), &mut data);
        if h.is_null() || h == (-1isize as *mut c_void) {
            return None;
        }
        Some((h, data.file_attributes, from_wide(&data.file_name)))
    }
}

pub fn find_next_file(handle: *mut c_void) -> Option<(u32, String)> {
    unsafe {
        let mut data: Win32FindDataW = zeroed();
        if FindNextFileW(handle, &mut data) == 0 {
            return None;
        }
        Some((data.file_attributes, from_wide(&data.file_name)))
    }
}

pub fn find_close(handle: *mut c_void) {
    unsafe {
        let _ = FindClose(handle);
    }
}

pub fn create_process_w(cmd_line: &str, wait: bool, show_mode: i32) -> bool {
    type FnCreateProcessW = unsafe extern "system" fn(
        *const u16,
        *mut u16,
        *mut c_void,
        *mut c_void,
        i32,
        u32,
        *mut c_void,
        *const u16,
        *mut StartupInfoW,
        *mut ProcessInformation,
    ) -> i32;
    let mut cmd_w = to_wide_nul(cmd_line);
    unsafe {
        let w_k32 = to_wide_nul("kernel32.dll");
        let hk32 = GetModuleHandleW(w_k32.as_ptr());
        if hk32.is_null() {
            return false;
        }
        let p_cp = GetProcAddress(hk32, b"CreateProcessW\0".as_ptr());
        if p_cp.is_null() {
            return false;
        }
        let cp_fn: FnCreateProcessW = core::mem::transmute(p_cp);
        let mut si: StartupInfoW = zeroed();
        si.cb = size_of::<StartupInfoW>() as u32;
        si.flags = 1; // STARTF_USESHOWWINDOW
        si.show_window = match show_mode.clamp(1, 6) {
            1 => 0, // SW_HIDE
            2 => 1, // SW_SHOWNORMAL
            3 => 2, // SW_SHOWMINIMIZED
            4 => 3, // SW_SHOWMAXIMIZED
            5 => 4, // SW_SHOWNOACTIVATE
            _ => 6, // SW_MINIMIZE
        };
        let mut pi: ProcessInformation = zeroed();
        let ok = cp_fn(
            ptr::null(),
            cmd_w.as_mut_ptr(),
            ptr::null_mut(),
            ptr::null_mut(),
            0,
            0,
            ptr::null_mut(),
            ptr::null(),
            &mut si,
            &mut pi,
        );
        if ok == 0 {
            return false;
        }
        if wait {
            let _ = WaitForSingleObject(pi.h_process, u32::MAX);
        } else {
            #[cfg(not(feature = "ert"))]
            let _ = WaitForInputIdle(pi.h_process, 1000);
            // Console-only programs must not import USER32 just for the optional
            // one-second idle wait when launching another program.
            #[cfg(feature = "ert")]
            {
                let user = load_library_w("user32.dll");
                if !user.is_null() {
                    let addr = GetProcAddress(user, b"WaitForInputIdle\0".as_ptr());
                    if !addr.is_null() {
                        let wait_idle: unsafe extern "system" fn(*mut c_void, u32) -> u32 =
                            core::mem::transmute(addr);
                        wait_idle(pi.h_process, 1000);
                    }
                    FreeLibrary(user);
                }
            }
        }
        let _ = CloseHandle(pi.h_thread);
        let _ = CloseHandle(pi.h_process);
        true
    }
}

#[cfg(not(feature = "ert"))]
mod win32_desktop_api {
use super::*;

pub fn clipboard_get_text() -> String {
    const CF_UNICODETEXT: u32 = 13;
    unsafe {
        if OpenClipboard(ptr::null_mut()) == 0 {
            return String::new();
        }
        let mut out = String::new();
        let h = GetClipboardData(CF_UNICODETEXT);
        if !h.is_null() {
            let p = GlobalLock(h) as *const u16;
            if !p.is_null() {
                out = from_wide_nul(p);
                let _ = GlobalUnlock(h);
            }
        }
        let _ = CloseClipboard();
        out
    }
}

pub fn clipboard_set_text(text: &str) -> bool {
    const CF_UNICODETEXT: u32 = 13;
    const GMEM_MOVEABLE: u32 = 0x0002;
    const GMEM_ZEROINIT: u32 = 0x0040;
    let wide = to_wide_nul(text);
    let bytes = wide.len() * size_of::<u16>();
    unsafe {
        if OpenClipboard(ptr::null_mut()) == 0 {
            return false;
        }
        let _ = EmptyClipboard();
        let hmem = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, bytes);
        let mut ok = false;
        if !hmem.is_null() {
            let dst = GlobalLock(hmem) as *mut u16;
            if !dst.is_null() {
                ptr::copy_nonoverlapping(wide.as_ptr(), dst, wide.len());
                let _ = GlobalUnlock(hmem);
                if !SetClipboardData(CF_UNICODETEXT, hmem).is_null() {
                    ok = true;
                } else {
                    let _ = GlobalFree(hmem);
                }
            } else {
                let _ = GlobalFree(hmem);
            }
        }
        let _ = CloseClipboard();
        ok
    }
}

pub fn clipboard_has_text() -> bool {
    const CF_TEXT: u32 = 1;
    const CF_UNICODETEXT: u32 = 13;
    unsafe {
        IsClipboardFormatAvailable(CF_UNICODETEXT) != 0
            || IsClipboardFormatAvailable(CF_TEXT) != 0
    }
}

pub fn clipboard_clear() {
    unsafe {
        if OpenClipboard(ptr::null_mut()) != 0 {
            let _ = EmptyClipboard();
            let _ = CloseClipboard();
        }
    }
}

pub fn get_system_metrics(idx: c_int) -> i32 {
    unsafe { GetSystemMetrics(idx) }
}

pub fn get_cursor_pos() -> Option<(i32, i32)> {
    let mut pt = Point::default();
    if unsafe { GetCursorPos(&mut pt) != 0 } {
        Some((pt.x, pt.y))
    } else {
        None
    }
}

pub fn get_color_count() -> i32 {
    const BITSPIXEL: c_int = 12;
    const PLANES: c_int = 14;
    unsafe {
        let hdc = GetDC(ptr::null_mut());
        if hdc.is_null() {
            return 0;
        }
        let bits = GetDeviceCaps(hdc, BITSPIXEL);
        let planes = GetDeviceCaps(hdc, PLANES);
        let _ = ReleaseDC(ptr::null_mut(), hdc);
        let total_bits = (bits * planes).clamp(0, 62);
        (2.0_f64.powi(total_bits) as i64) as i32
    }
}

pub fn get_sys_color(idx: c_int) -> i32 {
    unsafe { GetSysColor(idx) as i32 }
}

pub fn message_beep(utype: u32) {
    unsafe {
        let _ = MessageBeep(utype);
    }
}

static PREV_WAIT_CURSOR: AtomicPtr<c_void> = AtomicPtr::new(ptr::null_mut());

pub fn set_wait_cursor() {
    const IDC_WAIT: usize = 32514;
    unsafe {
        let hcur = LoadCursorW(ptr::null_mut(), IDC_WAIT as *const u16);
        let prev = SetCursor(hcur);
        let _ = PREV_WAIT_CURSOR.compare_exchange(
            ptr::null_mut(),
            prev,
            Ordering::AcqRel,
            Ordering::Relaxed,
        );
    }
}

pub fn restore_cursor() {
    unsafe {
        let prev = PREV_WAIT_CURSOR.swap(ptr::null_mut(), Ordering::AcqRel);
        if !prev.is_null() {
            let _ = SetCursor(prev);
        }
        let mut pt = Point::default();
        if GetCursorPos(&mut pt) != 0 {
            let _ = SetCursorPos(pt.x, pt.y);
        }
    }
}

} // mod win32_desktop_api

#[cfg(not(feature = "ert"))]
pub use win32_desktop_api::*;

pub fn get_last_error() -> u32 {
    unsafe { GetLastError() }
}

pub fn get_tick_count() -> u32 {
    unsafe { GetTickCount() }
}

pub fn get_sys_ver2() -> i32 {
    type FnRtlGetVersion = unsafe extern "system" fn(*mut RtlOsVersionInfoExW) -> i32;
    unsafe {
        let w_nt = to_wide_nul("ntdll.dll");
        let hmod = GetModuleHandleW(w_nt.as_ptr());
        if hmod.is_null() {
            return 3;
        }
        let p = GetProcAddress(hmod, b"RtlGetVersion\0".as_ptr());
        if p.is_null() {
            return 3;
        }
        let rtl_get_ver: FnRtlGetVersion = core::mem::transmute(p);
        let mut vi: RtlOsVersionInfoExW = zeroed();
        vi.os_version_info_size = size_of::<RtlOsVersionInfoExW>() as u32;
        if rtl_get_ver(&mut vi) != 0 {
            return 3;
        }
        let is_server = vi.product_type != 1; // VER_NT_WORKSTATION
        if vi.major_version >= 10 {
            return if is_server { 6 } else { 5 };
        }
        if vi.major_version == 6 {
            return match vi.minor_version {
                3 => if is_server { 8 } else { 7 },
                2 => if is_server { 10 } else { 9 },
                1 => if is_server { 12 } else { 11 },
                0 => if is_server { 13 } else { 14 },
                _ => 3,
            };
        }
        3
    }
}

#[cfg(not(feature = "ert"))]
mod win32_dialog_reg_api {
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

// ---- Pure-GDI Window / Screen Snapshot -> BMP24 ----

pub fn capture_window_bmp(hwnd: *mut c_void, req_w: i32, req_h: i32) -> Vec<u8> {
    const SRCCOPY: u32 = 0x00CC_0020;
    const HALFTONE: c_int = 4;
    const DIB_RGB_COLORS: u32 = 0;

    unsafe {
        let (src_dc, release_hwnd, src_w, src_h) = if !hwnd.is_null() {
            if IsWindow(hwnd) == 0 {
                return Vec::new();
            }
            let mut rc = Rect::default();
            if GetWindowRect(hwnd, &mut rc) == 0 {
                return Vec::new();
            }
            let w = rc.right - rc.left;
            let h = rc.bottom - rc.top;
            if w <= 0 || h <= 0 {
                return Vec::new();
            }
            let dc = GetWindowDC(hwnd);
            (dc, hwnd, w, h)
        } else {
            let w = GetSystemMetrics(0);
            let h = GetSystemMetrics(1);
            if w <= 0 || h <= 0 {
                return Vec::new();
            }
            let dc = GetDC(ptr::null_mut());
            (dc, ptr::null_mut(), w, h)
        };

        if src_dc.is_null() {
            return Vec::new();
        }

        let dst_w = if req_w == 0 {
            src_w
        } else if req_w < 0 {
            let pct = (-req_w).max(10);
            ((src_w as i64 * pct as i64) / 100).max(1) as i32
        } else {
            req_w
        };
        let dst_h = if req_h == 0 {
            src_h
        } else if req_h < 0 {
            let pct = (-req_h).max(10);
            ((src_h as i64 * pct as i64) / 100).max(1) as i32
        } else {
            req_h
        };

        let mem_dc = CreateCompatibleDC(src_dc);
        if mem_dc.is_null() {
            let _ = ReleaseDC(release_hwnd, src_dc);
            return Vec::new();
        }
        let hbmp = CreateCompatibleBitmap(src_dc, dst_w, dst_h);
        if hbmp.is_null() {
            let _ = DeleteDC(mem_dc);
            let _ = ReleaseDC(release_hwnd, src_dc);
            return Vec::new();
        }
        let old = SelectObject(mem_dc, hbmp);
        if dst_w == src_w && dst_h == src_h {
            let _ = BitBlt(mem_dc, 0, 0, dst_w, dst_h, src_dc, 0, 0, SRCCOPY);
        } else {
            let _ = SetStretchBltMode(mem_dc, HALFTONE);
            let _ = StretchBlt(
                mem_dc, 0, 0, dst_w, dst_h, src_dc, 0, 0, src_w, src_h, SRCCOPY,
            );
        }
        let _ = SelectObject(mem_dc, old);

        let stride = ((dst_w as usize) * 3 + 3) & !3;
        let img_bytes = stride.saturating_mul(dst_h as usize);
        let mut pixels = vec![0u8; img_bytes];
        let mut bih = BitmapInfoHeader {
            bi_size: size_of::<BitmapInfoHeader>() as u32,
            bi_width: dst_w,
            bi_height: dst_h,
            bi_planes: 1,
            bi_bit_count: 24,
            bi_compression: 0,
            bi_size_image: img_bytes as u32,
            bi_x_pels_per_meter: 0,
            bi_y_pels_per_meter: 0,
            bi_clr_used: 0,
            bi_clr_important: 0,
        };
        let got = GetDIBits(
            mem_dc,
            hbmp,
            0,
            dst_h as u32,
            pixels.as_mut_ptr() as *mut c_void,
            &mut bih,
            DIB_RGB_COLORS,
        );
        let _ = DeleteObject(hbmp);
        let _ = DeleteDC(mem_dc);
        let _ = ReleaseDC(release_hwnd, src_dc);

        if got == 0 {
            return Vec::new();
        }

        let file_size = (14 + 40 + img_bytes) as u32;
        let mut out = Vec::with_capacity(file_size as usize);
        // BITMAPFILEHEADER (14 bytes)
        out.extend_from_slice(b"BM");
        out.extend_from_slice(&file_size.to_le_bytes());
        out.extend_from_slice(&0u32.to_le_bytes());
        out.extend_from_slice(&54u32.to_le_bytes());
        // BITMAPINFOHEADER (40 bytes)
        out.extend_from_slice(&40u32.to_le_bytes());
        out.extend_from_slice(&dst_w.to_le_bytes());
        out.extend_from_slice(&dst_h.to_le_bytes());
        out.extend_from_slice(&1u16.to_le_bytes());
        out.extend_from_slice(&24u16.to_le_bytes());
        out.extend_from_slice(&0u32.to_le_bytes());
        out.extend_from_slice(&(img_bytes as u32).to_le_bytes());
        out.extend_from_slice(&0i32.to_le_bytes());
        out.extend_from_slice(&0i32.to_le_bytes());
        out.extend_from_slice(&0u32.to_le_bytes());
        out.extend_from_slice(&0u32.to_le_bytes());
        out.extend_from_slice(&pixels);
        out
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

} // mod win32_dialog_reg_api

#[cfg(not(feature = "ert"))]
pub use win32_dialog_reg_api::*;

// ---- Winsock2 & Dynamic `iphlpapi.dll` ICMP Echo ----

fn ensure_wsa() {
    static WSA_INIT: Once = Once::new();
    WSA_INIT.call_once(|| unsafe {
        let mut data: WsaData = zeroed();
        let _ = WSAStartup(0x0202, &mut data);
    });
}

pub fn net_get_host_name() -> String {
    // ComputerNameDnsHostname (1) returns the exact UTF-16 host name on Win7+ without CP_ACP loss.
    const COMPUTER_NAME_DNS_HOSTNAME: i32 = 1;
    let mut len: u32 = 0;
    let _ = unsafe { GetComputerNameExW(COMPUTER_NAME_DNS_HOSTNAME, ptr::null_mut(), &mut len) };
    if len > 0 {
        let mut wide = vec![0u16; len as usize];
        let mut cap = len;
        if unsafe { GetComputerNameExW(COMPUTER_NAME_DNS_HOSTNAME, wide.as_mut_ptr(), &mut cap) } != 0
        {
            return String::from_utf16_lossy(&wide[..(cap as usize).min(wide.len())]);
        }
    }
    ensure_wsa();
    let mut buf = [0u8; 256];
    let rc = unsafe { gethostname(buf.as_mut_ptr() as *mut c_char, (buf.len() - 1) as c_int) };
    if rc != 0 {
        return String::new();
    }
    let bytes = unsafe { CStr::from_ptr(buf.as_ptr() as *const c_char) }.to_bytes();
    if let Ok(s) = core::str::from_utf8(bytes) {
        return s.to_owned();
    }
    crate::runtime::legacy_text::decode_legacy_gbk(bytes)
        .unwrap_or_else(|| String::from_utf8_lossy(bytes).into_owned())
}

fn resolve_ipv4_u32(host: &str) -> Option<u32> {
    const AF_INET: c_int = 2;
    ensure_wsa();
    let c_host = CString::new(host).ok()?;
    let mut addr_net: u32 = 0;
    if unsafe { inet_pton(AF_INET, c_host.as_ptr(), &mut addr_net as *mut u32 as *mut c_void) }
        == 1
    {
        return Some(addr_net);
    }
    unsafe {
        let mut hints: AddrInfoA = zeroed();
        hints.ai_family = AF_INET;
        let mut res: *mut AddrInfoA = ptr::null_mut();
        if getaddrinfo(c_host.as_ptr(), ptr::null(), &hints, &mut res) != 0 || res.is_null() {
            return None;
        }
        let mut out = None;
        let mut cur = res;
        while !cur.is_null() {
            let ai = &*cur;
            if ai.ai_family == AF_INET && !ai.ai_addr.is_null() {
                let sin = &*(ai.ai_addr as *const SockAddrIn);
                out = Some(sin.sin_addr);
                break;
            }
            cur = ai.ai_next;
        }
        freeaddrinfo(res);
        out
    }
}

pub fn net_host_to_ip(host: &str) -> String {
    const AF_INET: c_int = 2;
    let Some(addr_net) = resolve_ipv4_u32(host) else {
        return String::new();
    };
    let mut buf = [0u8; 64];
    let p = unsafe {
        inet_ntop(
            AF_INET,
            &addr_net as *const u32 as *const c_void,
            buf.as_mut_ptr() as *mut c_char,
            buf.len(),
        )
    };
    if p.is_null() {
        return String::new();
    }
    unsafe { CStr::from_ptr(p) }.to_string_lossy().into_owned()
}

pub fn net_ip_to_host(ip: &str) -> String {
    const AF_INET: c_int = 2;
    ensure_wsa();
    let Ok(c_ip) = CString::new(ip) else {
        return String::new();
    };
    let mut addr_net: u32 = 0;
    if unsafe { inet_pton(AF_INET, c_ip.as_ptr(), &mut addr_net as *mut u32 as *mut c_void) }
        != 1
    {
        return String::new();
    }
    let sin = SockAddrIn {
        sin_family: AF_INET as u16,
        sin_port: 0,
        sin_addr: addr_net,
        sin_zero: [0; 8],
    };
    let mut host = [0u8; 256];
    let rc = unsafe {
        getnameinfo(
            &sin as *const SockAddrIn as *const c_void,
            size_of::<SockAddrIn>() as c_int,
            host.as_mut_ptr() as *mut c_char,
            host.len() as u32,
            ptr::null_mut(),
            0,
            0,
        )
    };
    if rc != 0 {
        return String::new();
    }
    unsafe { CStr::from_ptr(host.as_ptr() as *const c_char) }
        .to_string_lossy()
        .into_owned()
}

pub fn net_ping(host: &str, timeout_ms: u32) -> i32 {
    type FnIcmpCreateFile = unsafe extern "system" fn() -> *mut c_void;
    type FnIcmpCloseHandle = unsafe extern "system" fn(*mut c_void) -> i32;
    type FnIcmpSendEcho = unsafe extern "system" fn(
        *mut c_void,
        u32,
        *mut c_void,
        u16,
        *mut c_void,
        *mut c_void,
        u32,
        u32,
    ) -> u32;

    static ICMP_LOCK: Mutex<()> = Mutex::new(());
    let _guard = ICMP_LOCK.lock().unwrap_or_else(|e| e.into_inner());

    let Some(addr_net) = resolve_ipv4_u32(host) else {
        return -1;
    };
    let hmod = load_library_w("iphlpapi.dll");
    if hmod.is_null() {
        return -1;
    }
    let p_create = get_proc_address(hmod, b"IcmpCreateFile\0");
    let p_close = get_proc_address(hmod, b"IcmpCloseHandle\0");
    let p_send = get_proc_address(hmod, b"IcmpSendEcho\0");
    if p_create.is_null() || p_close.is_null() || p_send.is_null() {
        return -1;
    }
    unsafe {
        let icmp_create: FnIcmpCreateFile = core::mem::transmute(p_create);
        let icmp_close: FnIcmpCloseHandle = core::mem::transmute(p_close);
        let icmp_send: FnIcmpSendEcho = core::mem::transmute(p_send);

        let h = icmp_create();
        if h.is_null() || h == (-1isize as *mut c_void) {
            return -1;
        }
        let mut payload = *b"openert_ping_echo_payload_32byte";
        let reply_len = size_of::<IcmpEchoReply>() + payload.len() + 64;
        let mut reply_buf = vec![0u8; reply_len];
        let count = icmp_send(
            h,
            addr_net,
            payload.as_mut_ptr() as *mut c_void,
            payload.len() as u16,
            ptr::null_mut(),
            reply_buf.as_mut_ptr() as *mut c_void,
            reply_buf.len() as u32,
            timeout_ms,
        );
        let _ = icmp_close(h);
        if count == 0 {
            return -1;
        }
        let reply = &*(reply_buf.as_ptr() as *const IcmpEchoReply);
        if reply.status == 0 {
            reply.round_trip_time as i32
        } else {
            -1
        }
    }
}
