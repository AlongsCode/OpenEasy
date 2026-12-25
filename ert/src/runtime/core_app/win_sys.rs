use super::*;

pub const HEAP_ZERO_MEMORY: u32 = 0x0000_0008;
pub const LOAD_WITH_ALTERED_SEARCH_PATH: u32 = 0x0000_0008;
pub const FILE_ATTRIBUTE_DIRECTORY: u32 = 0x0000_0010;
pub const MB_OK: u32 = 0x0000_0000;
pub const MB_ICONERROR: u32 = 0x0000_0010;
#[cfg_attr(not(feature = "ert"), allow(dead_code))]
pub const MB_ICONWARNING: u32 = 0x0000_0030;
pub const MEM_COMMIT: u32 = 0x0000_1000;
pub const MEM_PRIVATE: u32 = 0x0002_0000;
pub const PAGE_NOACCESS: u32 = 0x01;
pub const PAGE_READWRITE: u32 = 0x04;
pub const PAGE_EXECUTE_READWRITE: u32 = 0x40;
pub const PAGE_GUARD: u32 = 0x100;

#[repr(C)]
#[derive(Copy, Clone)]
pub struct MemoryBasicInformation {
    pub base_address: *mut c_void,
    pub allocation_base: *mut c_void,
    pub allocation_protect: u32,
    pub region_size: usize,
    pub state: u32,
    pub protect: u32,
    pub mem_type: u32,
}

impl Default for MemoryBasicInformation {
    fn default() -> Self {
        Self {
            base_address: ptr::null_mut(),
            allocation_base: ptr::null_mut(),
            allocation_protect: 0,
            region_size: 0,
            state: 0,
            protect: 0,
            mem_type: 0,
        }
    }
}

#[allow(clashing_extern_declarations)]
extern "system" {
    pub fn GetProcessHeap() -> *mut c_void;
    pub fn HeapAlloc(h_heap: *mut c_void, dw_flags: u32, dw_bytes: usize) -> *mut c_void;
    pub fn HeapReAlloc(
        h_heap: *mut c_void,
        dw_flags: u32,
        lp_mem: *mut c_void,
        dw_bytes: usize,
    ) -> *mut c_void;
    pub fn HeapFree(h_heap: *mut c_void, dw_flags: u32, lp_mem: *mut c_void) -> i32;
    pub fn HeapSize(h_heap: *mut c_void, dw_flags: u32, lp_mem: *const c_void) -> usize;
    pub fn HeapValidate(h_heap: *mut c_void, dw_flags: u32, lp_mem: *const c_void) -> i32;
    pub fn VirtualQuery(
        lp_address: *const c_void,
        lp_buffer: *mut MemoryBasicInformation,
        dw_length: usize,
    ) -> usize;
    pub fn ExitProcess(exit_code: u32) -> !;
    pub fn DebugBreak();
    pub fn GetConsoleWindow() -> *mut c_void;
    #[cfg_attr(not(feature = "ert"), allow(dead_code))]
    pub fn OutputDebugStringW(lp_output_string: *const u16);
    pub fn GetModuleHandleW(name: *const u16) -> *mut c_void;
    pub fn SetCurrentDirectoryW(path: *const u16) -> i32;
    pub fn SetDllDirectoryW(path: *const u16) -> i32;
    pub fn LoadLibraryW(name: *const u16) -> *mut c_void;
    pub fn LoadLibraryExW(name: *const u16, h_file: *mut c_void, flags: u32) -> *mut c_void;
    pub fn FreeLibrary(h_mod: *mut c_void) -> i32;
    pub fn GetProcAddress(h_mod: *mut c_void, name: *const u8) -> *mut c_void;
}

#[cfg_attr(not(feature = "ert"), allow(dead_code))]
pub fn debug_output(text: &str) {
    let w = edk::ui::to_wide_nul(text);
    unsafe { OutputDebugStringW(w.as_ptr()) };
}

#[cfg_attr(not(feature = "ert"), allow(dead_code))]
pub fn dynamic_message_box(caption: &str, text: &str, flags: u32) -> bool {
    let dll = edk::ui::to_wide_nul("user32.dll");
    let h = unsafe { LoadLibraryW(dll.as_ptr()) };
    if h.is_null() {
        return false;
    }
    let proc = unsafe { GetProcAddress(h, b"MessageBoxW\0".as_ptr()) };
    let shown = if !proc.is_null() {
        let f: unsafe extern "system" fn(*mut c_void, *const u16, *const u16, u32) -> i32 =
            unsafe { core::mem::transmute(proc) };
        let w_text = edk::ui::to_wide_nul(text);
        let w_cap = edk::ui::to_wide_nul(caption);
        unsafe { f(ptr::null_mut(), w_text.as_ptr(), w_cap.as_ptr(), flags) != 0 }
    } else {
        false
    };
    unsafe { FreeLibrary(h) };
    shown
}

#[cfg(not(feature = "ert"))]
pub use window::*;

#[cfg(not(feature = "ert"))]
mod window {
    use super::*;

    pub const WM_QUIT: u32 = 0x0012;
    pub const PM_NOREMOVE: u32 = 0x0000;
    pub const GMEM_MOVEABLE: u32 = 0x0002;
    pub const SW_SHOWMAXIMIZED: i32 = 3;

    #[repr(C)]
    #[derive(Copy, Clone, Default)]
    pub struct Msg {
        pub hwnd: *mut c_void,
        pub message: u32,
        pub wparam: usize,
        pub lparam: isize,
        pub time: u32,
        pub pt_x: i32,
        pub pt_y: i32,
    }

    #[repr(C)]
    #[derive(Copy, Clone)]
    pub struct LogFontA {
        pub height: i32,
        pub width: i32,
        pub escapement: i32,
        pub orientation: i32,
        pub weight: i32,
        pub italic: u8,
        pub underline: u8,
        pub strike_out: u8,
        pub char_set: u8,
        pub out_precision: u8,
        pub clip_precision: u8,
        pub quality: u8,
        pub pitch_and_family: u8,
        pub face_name: [u8; 32],
    }

    impl Default for LogFontA {
        fn default() -> Self {
            Self {
                height: 0,
                width: 0,
                escapement: 0,
                orientation: 0,
                weight: 0,
                italic: 0,
                underline: 0,
                strike_out: 0,
                char_set: 0,
                out_precision: 0,
                clip_precision: 0,
                quality: 0,
                pitch_and_family: 0,
                face_name: [0; 32],
            }
        }
    }

    #[repr(C)]
    #[derive(Copy, Clone, Default)]
    pub struct Bitmap {
        pub bm_type: i32,
        pub bm_width: i32,
        pub bm_height: i32,
        pub bm_width_bytes: i32,
        pub bm_planes: u16,
        pub bm_bits_pixel: u16,
        pub bm_bits: *mut c_void,
    }

    #[repr(C, packed(2))]
    #[derive(Copy, Clone, Default)]
    pub struct BitmapFileHeader {
        pub bf_type: u16,
        pub bf_size: u32,
        pub bf_reserved1: u16,
        pub bf_reserved2: u16,
        pub bf_off_bits: u32,
    }

    #[repr(C)]
    #[derive(Copy, Clone, Default)]
    pub struct BitmapInfoHeader {
        pub bi_size: u32,
        pub bi_width: i32,
        pub bi_height: i32,
        pub bi_planes: u16,
        pub bi_bit_count: u16,
        pub bi_compression: u32,
        pub bi_size_image: u32,
        pub bi_x_pels_per_meter: i32,
        pub bi_y_pels_per_meter: i32,
        pub bi_clr_used: u32,
        pub bi_clr_important: u32,
    }

    #[allow(clashing_extern_declarations)]
    extern "system" {
        pub fn MessageBoxW(
            hwnd: *mut c_void,
            text: *const u16,
            caption: *const u16,
            u_type: u32,
        ) -> i32;
        pub fn PeekMessageW(
            msg: *mut Msg,
            hwnd: *mut c_void,
            min_f: u32,
            max_f: u32,
            remove: u32,
        ) -> i32;
        pub fn GetMessageW(msg: *mut Msg, hwnd: *mut c_void, min_f: u32, max_f: u32) -> i32;
        pub fn TranslateMessage(msg: *const Msg) -> i32;
        pub fn IsDialogMessageW(dialog: *mut c_void, msg: *mut Msg) -> i32;
        pub fn DispatchMessageW(msg: *const Msg) -> isize;
        pub fn TranslateAcceleratorW(
            hwnd: *mut c_void,
            h_accel: *mut c_void,
            msg: *mut Msg,
        ) -> i32;
        pub fn PostQuitMessage(exit_code: i32);
        pub fn WaitMessage() -> i32;
        pub fn GetActiveWindow() -> *mut c_void;
        pub fn SetActiveWindow(hwnd: *mut c_void) -> *mut c_void;
        pub fn IsIconic(hwnd: *mut c_void) -> i32;
        pub fn IsWindowEnabled(hwnd: *mut c_void) -> i32;
        pub fn GetTopWindow(hwnd: *mut c_void) -> *mut c_void;
        pub fn GetWindow(hwnd: *mut c_void, cmd: u32) -> *mut c_void;
        pub fn GetDlgCtrlID(hwnd: *mut c_void) -> i32;
        pub fn MapWindowPoints(
            from: *mut c_void,
            to: *mut c_void,
            pts: *mut w32::POINT,
            count: u32,
        ) -> i32;
        pub fn SetCursorPos(x: i32, y: i32) -> i32;
        pub fn GetObjectW(h: *mut c_void, c: i32, pv: *mut c_void) -> i32;
        pub fn GetDeviceCaps(hdc: *mut c_void, index: i32) -> i32;
        pub fn GlobalAlloc(flags: u32, bytes: usize) -> *mut c_void;
        pub fn GlobalLock(h: *mut c_void) -> *mut c_void;
        pub fn GlobalUnlock(h: *mut c_void) -> i32;
        pub fn GlobalSize(h: *mut c_void) -> usize;
        pub fn GlobalFree(h: *mut c_void) -> *mut c_void;
        pub fn GetDIBits(
            hdc: *mut c_void,
            hbm: *mut c_void,
            start: u32,
            lines: u32,
            bits: *mut c_void,
            bmi: *mut BitmapInfoHeader,
            usage: u32,
        ) -> i32;
        pub fn LoadIconW(h_inst: *mut c_void, name: *const u16) -> *mut c_void;
        pub fn GetDesktopWindow() -> *mut c_void;
        pub fn ScreenToClient(hwnd: *mut c_void, pt: *mut w32::POINT) -> i32;
    }

}

#[cfg(not(feature = "ert"))]
pub unsafe fn get_window_style(hwnd: *mut c_void) -> u32 {
    #[cfg(target_pointer_width = "64")]
    {
        w32::GetWindowLongPtrW(hwnd, w32::GWL_STYLE) as u32
    }
    #[cfg(target_pointer_width = "32")]
    {
        w32::GetWindowLongW(hwnd, w32::GWL_STYLE) as u32
    }
}

#[cfg(not(feature = "ert"))]
pub fn dynamic_ole_init() -> bool {
    let name = edk::ui::to_wide_nul("ole32.dll");
    let h = unsafe { LoadLibraryW(name.as_ptr()) };
    if h.is_null() {
        return false;
    }
    let proc = unsafe { GetProcAddress(h, b"OleInitialize\0".as_ptr()) };
    if proc.is_null() {
        unsafe { FreeLibrary(h) };
        return false;
    }
    let f: unsafe extern "system" fn(*mut c_void) -> i32 =
        unsafe { core::mem::transmute(proc) };
    let hr = unsafe { f(ptr::null_mut()) };
    if hr < 0 {
        unsafe { FreeLibrary(h) };
    }
    hr >= 0
}

pub fn dynamic_ole_uninit() {
    let name = edk::ui::to_wide_nul("ole32.dll");
    let h = unsafe { GetModuleHandleW(name.as_ptr()) };
    if h.is_null() {
        return;
    }
    let proc = unsafe { GetProcAddress(h, b"OleUninitialize\0".as_ptr()) };
    if !proc.is_null() {
        let f: unsafe extern "system" fn() = unsafe { core::mem::transmute(proc) };
        unsafe { f() };
    }
    unsafe { FreeLibrary(h) };
}

#[cfg(not(feature = "ert"))]
pub fn bitmap_to_hglobal_24bpp(hbitmap: *mut c_void) -> *mut c_void {
    if hbitmap.is_null() {
        return ptr::null_mut();
    }
    let mut bm = Bitmap::default();
    let got = unsafe { GetObjectW(hbitmap, size_of::<Bitmap>() as i32, &mut bm as *mut _ as *mut c_void) };
    if got != size_of::<Bitmap>() as i32 || bm.bm_width <= 0 || bm.bm_height <= 0 {
        return ptr::null_mut();
    }
    let stride = (((bm.bm_width as u64) * 3) + 3) & !3u64;
    let image_bytes = stride.saturating_mul(bm.bm_height as u64);
    let pixel_off = (size_of::<BitmapFileHeader>() + size_of::<BitmapInfoHeader>()) as u64;
    if image_bytes > (u32::MAX as u64).saturating_sub(pixel_off) {
        return ptr::null_mut();
    }
    let file_size = (pixel_off + image_bytes) as usize;
    let hglob = unsafe { GlobalAlloc(GMEM_MOVEABLE, file_size) };
    if hglob.is_null() {
        return ptr::null_mut();
    }
    let bytes = unsafe { GlobalLock(hglob) as *mut u8 };
    if bytes.is_null() {
        unsafe {
            let _ = GlobalFree(hglob);
        }
        return ptr::null_mut();
    }
    let fh = BitmapFileHeader {
        bf_type: 0x4D42,
        bf_size: file_size as u32,
        bf_reserved1: 0,
        bf_reserved2: 0,
        bf_off_bits: pixel_off as u32,
    };
    let mut ih = BitmapInfoHeader {
        bi_size: size_of::<BitmapInfoHeader>() as u32,
        bi_width: bm.bm_width,
        bi_height: bm.bm_height,
        bi_planes: 1,
        bi_bit_count: 24,
        bi_compression: 0, // BI_RGB
        bi_size_image: image_bytes as u32,
        ..Default::default()
    };
    let dc = unsafe { w32::GetDC(ptr::null_mut()) };
    let rows = if !dc.is_null() {
        unsafe {
            GetDIBits(
                dc,
                hbitmap,
                0,
                bm.bm_height as u32,
                bytes.add(pixel_off as usize) as *mut c_void,
                &mut ih,
                0, // DIB_RGB_COLORS
            )
        }
    } else {
        0
    };
    if !dc.is_null() {
        unsafe {
            w32::ReleaseDC(ptr::null_mut(), dc);
        }
    }
    unsafe {
        ptr::copy_nonoverlapping(
            &fh as *const _ as *const u8,
            bytes,
            size_of::<BitmapFileHeader>(),
        );
        ptr::copy_nonoverlapping(
            &ih as *const _ as *const u8,
            bytes.add(size_of::<BitmapFileHeader>()),
            size_of::<BitmapInfoHeader>(),
        );
        let _ = GlobalUnlock(hglob);
    }
    if rows == bm.bm_height {
        hglob
    } else {
        unsafe {
            let _ = GlobalFree(hglob);
        }
        ptr::null_mut()
    }
}
