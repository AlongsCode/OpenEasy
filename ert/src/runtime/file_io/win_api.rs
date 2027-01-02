mod network;
#[cfg(not(feature = "ert"))]
mod desktop;
#[cfg(not(feature = "ert"))]
mod dialogs;
#[cfg(not(feature = "ert"))]
mod registry;

pub use network::*;
#[cfg(not(feature = "ert"))]
pub use desktop::*;
#[cfg(not(feature = "ert"))]
pub use dialogs::*;
#[cfg(not(feature = "ert"))]
pub use registry::*;

#[cfg(not(feature = "ert"))]
use core::ffi::c_int;
use core::ffi::c_void;
use core::mem::{size_of, zeroed};
use core::ptr;

use edk::ui::{from_wide, to_wide_nul};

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
