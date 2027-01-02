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

const TD_BTN_COPY_LOC: i32 = 1001;
const TD_BTN_COPY_ALL: i32 = 1002;
const TD_IDOK: i32 = 1;
const TDF_ENABLE_HYPERLINKS: u32 = 0x0001;
const TDF_ALLOW_DIALOG_CANCELLATION: u32 = 0x0008;
const TDCBF_OK_BUTTON: i32 = 0x0001;
const TDN_BUTTON_CLICKED: u32 = 2;
const TDN_HYPERLINK_CLICKED: u32 = 3;
const TDM_SET_ELEMENT_TEXT: u32 = 0x0400 + 108;
const TDE_FOOTER: usize = 2;
const TD_S_OK: i32 = 0;
const TD_S_FALSE: i32 = 1;
const TD_ERROR_ICON: *const u16 = 0xFFFEusize as *const u16;
const TD_CF_UNICODETEXT: u32 = 13;
const TD_GMEM_MOVEABLE: u32 = 0x0002;

type PfnTaskDialogCallback = unsafe extern "system" fn(
    hwnd: *mut c_void,
    msg: u32,
    wparam: usize,
    lparam: isize,
    ref_data: isize,
) -> i32;

type PfnSendMessageW = unsafe extern "system" fn(*mut c_void, u32, usize, isize) -> isize;

#[repr(C, packed(1))]
#[derive(Copy, Clone)]
struct TaskDialogButton {
    n_button_id: i32,
    psz_button_text: *const u16,
}

#[repr(C, packed(1))]
struct TaskDialogConfig {
    cb_size: u32,
    hwnd_parent: *mut c_void,
    h_instance: *mut c_void,
    dw_flags: u32,
    dw_common_buttons: i32,
    psz_window_title: *const u16,
    psz_main_icon: *const u16,
    psz_main_instruction: *const u16,
    psz_content: *const u16,
    c_buttons: u32,
    p_buttons: *const TaskDialogButton,
    n_default_button: i32,
    c_radio_buttons: u32,
    p_radio_buttons: *const TaskDialogButton,
    n_default_radio_button: i32,
    psz_verification_text: *const u16,
    psz_expanded_information: *const u16,
    psz_expanded_control_text: *const u16,
    psz_collapsed_control_text: *const u16,
    psz_footer_icon: *const u16,
    psz_footer: *const u16,
    pf_callback: Option<PfnTaskDialogCallback>,
    lp_callback_data: isize,
    cx_width: u32,
}

struct RuntimeErrorDialogCtx {
    loc_text: String,
    full_text: String,
    send_message_w: Option<PfnSendMessageW>,
}

fn copy_text_to_clipboard_dynamic(hwnd_owner: *mut c_void, text: &str) -> bool {
    let k32_name = edk::ui::to_wide_nul("kernel32.dll");
    let h_k32 = unsafe { GetModuleHandleW(k32_name.as_ptr()) };
    if h_k32.is_null() {
        return false;
    }
    let u32_name = edk::ui::to_wide_nul("user32.dll");
    let h_u32 = unsafe { LoadLibraryW(u32_name.as_ptr()) };
    if h_u32.is_null() {
        return false;
    }

    let ok = (|| -> bool {
        let p_alloc = unsafe { GetProcAddress(h_k32, b"GlobalAlloc\0".as_ptr()) };
        let p_lock = unsafe { GetProcAddress(h_k32, b"GlobalLock\0".as_ptr()) };
        let p_unlock = unsafe { GetProcAddress(h_k32, b"GlobalUnlock\0".as_ptr()) };
        let p_free = unsafe { GetProcAddress(h_k32, b"GlobalFree\0".as_ptr()) };
        let p_open = unsafe { GetProcAddress(h_u32, b"OpenClipboard\0".as_ptr()) };
        let p_empty = unsafe { GetProcAddress(h_u32, b"EmptyClipboard\0".as_ptr()) };
        let p_set = unsafe { GetProcAddress(h_u32, b"SetClipboardData\0".as_ptr()) };
        let p_close = unsafe { GetProcAddress(h_u32, b"CloseClipboard\0".as_ptr()) };
        if p_alloc.is_null()
            || p_lock.is_null()
            || p_unlock.is_null()
            || p_free.is_null()
            || p_open.is_null()
            || p_empty.is_null()
            || p_set.is_null()
            || p_close.is_null()
        {
            return false;
        }

        let global_alloc: unsafe extern "system" fn(u32, usize) -> *mut c_void =
            unsafe { core::mem::transmute(p_alloc) };
        let global_lock: unsafe extern "system" fn(*mut c_void) -> *mut c_void =
            unsafe { core::mem::transmute(p_lock) };
        let global_unlock: unsafe extern "system" fn(*mut c_void) -> i32 =
            unsafe { core::mem::transmute(p_unlock) };
        let global_free: unsafe extern "system" fn(*mut c_void) -> *mut c_void =
            unsafe { core::mem::transmute(p_free) };
        let open_cb: unsafe extern "system" fn(*mut c_void) -> i32 =
            unsafe { core::mem::transmute(p_open) };
        let empty_cb: unsafe extern "system" fn() -> i32 =
            unsafe { core::mem::transmute(p_empty) };
        let set_cb: unsafe extern "system" fn(u32, *mut c_void) -> *mut c_void =
            unsafe { core::mem::transmute(p_set) };
        let close_cb: unsafe extern "system" fn() -> i32 =
            unsafe { core::mem::transmute(p_close) };

        let wide = edk::ui::to_wide_nul(text);
        let bytes = wide.len().saturating_mul(2);
        let hmem = unsafe { global_alloc(TD_GMEM_MOVEABLE, bytes) };
        if hmem.is_null() {
            return false;
        }
        let dst = unsafe { global_lock(hmem) as *mut u16 };
        if dst.is_null() {
            unsafe {
                let _ = global_free(hmem);
            }
            return false;
        }
        unsafe {
            ptr::copy_nonoverlapping(wide.as_ptr(), dst, wide.len());
            let _ = global_unlock(hmem);
        }

        let opened = unsafe {
            open_cb(hwnd_owner) != 0 || (!hwnd_owner.is_null() && open_cb(ptr::null_mut()) != 0)
        };
        if !opened {
            unsafe {
                let _ = global_free(hmem);
            }
            return false;
        }
        unsafe {
            let _ = empty_cb();
            let res = set_cb(TD_CF_UNICODETEXT, hmem);
            let _ = close_cb();
            if res.is_null() {
                let _ = global_free(hmem);
                return false;
            }
        }
        true
    })();

    unsafe {
        let _ = FreeLibrary(h_u32);
    }
    ok
}

fn sanitize_syslink_text(s: &str) -> String {
    // TaskDialog SysLink parses `<a ...>` / `</a>` tags; guard raw error text so user/runtime
    // messages containing `<a` cannot break the clickable location link.
    let bytes = s.as_bytes();
    let mut out = String::with_capacity(s.len());
    let mut i = 0;
    while i < bytes.len() {
        if bytes[i] == b'<' {
            let next = bytes.get(i + 1).copied().unwrap_or(0);
            if next == b'a' || next == b'A' || next == b'/' {
                out.push('‹');
                i += 1;
                continue;
            }
        }
        let Some(ch) = s[i..].chars().next() else {
            break;
        };
        out.push(ch);
        i += ch.len_utf8();
    }
    out
}

fn format_task_dialog_content(code: i32, text: &str, line: u32, col: u32) -> String {
    let mut out = String::new();
    if code != 0 {
        out.push_str(&format!("错误代码：{code}\r\n"));
    }
    if !text.is_empty() {
        out.push_str(&format!("错误信息：{}\r\n", sanitize_syslink_text(text)));
    }
    if line != 0 || col != 0 {
        if !out.is_empty() {
            out.push_str("\r\n");
        }
        out.push_str(&format!(
            "错误位置：<a href=\"copy_loc\">{line}, {col}</a>（单击即可复制）"
        ));
    } else {
        if !out.is_empty() {
            out.push_str("\r\n");
        }
        out.push_str("错误位置：0, 0");
    }
    out
}

unsafe extern "system" fn runtime_error_td_callback(
    hwnd: *mut c_void,
    msg: u32,
    wparam: usize,
    lparam: isize,
    ref_data: isize,
) -> i32 {
    crate::runtime::ffi_guard::guard_or(TD_S_OK, || {
        if ref_data == 0 {
            return TD_S_OK;
        }
        let ctx = &*(ref_data as *const RuntimeErrorDialogCtx);
        let update_footer = |tip: &str| {
            if let Some(send_msg) = ctx.send_message_w {
                let w_tip = edk::ui::to_wide_nul(tip);
                let _ = send_msg(
                    hwnd,
                    TDM_SET_ELEMENT_TEXT,
                    TDE_FOOTER,
                    w_tip.as_ptr() as isize,
                );
            }
        };

        match msg {
            TDN_HYPERLINK_CLICKED => {
                let href = if lparam != 0 {
                    let mut len = 0usize;
                    let p = lparam as *const u16;
                    while len < 64 && *p.add(len) != 0 {
                        len += 1;
                    }
                    String::from_utf16_lossy(core::slice::from_raw_parts(p, len))
                } else {
                    String::new()
                };
                if href == "copy_all" {
                    if copy_text_to_clipboard_dynamic(hwnd, &ctx.full_text) {
                        update_footer("已复制完整错误信息到剪贴板。");
                    } else {
                        update_footer("复制到剪贴板失败，可尝试按 Ctrl+C。");
                    }
                } else if copy_text_to_clipboard_dynamic(hwnd, &ctx.loc_text) {
                    update_footer(&format!(
                        "已复制错误位置码：{}（可在易镜 IDE「运行 → 跳到指定的运行时错误位置」直接粘贴定位）",
                        ctx.loc_text
                    ));
                } else {
                    update_footer("复制到剪贴板失败，可尝试按 Ctrl+C。");
                }
                TD_S_OK
            }
            TDN_BUTTON_CLICKED => {
                let btn_id = wparam as i32;
                if btn_id == TD_BTN_COPY_LOC {
                    if copy_text_to_clipboard_dynamic(hwnd, &ctx.loc_text) {
                        update_footer(&format!(
                            "已复制错误位置码：{}（可在易镜 IDE「运行 → 跳到指定的运行时错误位置」直接粘贴定位）",
                            ctx.loc_text
                        ));
                    } else {
                        update_footer("复制到剪贴板失败，可尝试按 Ctrl+C。");
                    }
                    return TD_S_FALSE;
                }
                if btn_id == TD_BTN_COPY_ALL {
                    if copy_text_to_clipboard_dynamic(hwnd, &ctx.full_text) {
                        update_footer("已复制完整错误信息到剪贴板。");
                    } else {
                        update_footer("复制到剪贴板失败，可尝试按 Ctrl+C。");
                    }
                    return TD_S_FALSE;
                }
                TD_S_OK
            }
            _ => TD_S_OK,
        }
    })
}

pub fn show_runtime_error_dialog(
    caption: &str,
    code: i32,
    text: &str,
    line: u32,
    col: u32,
    full_msg: &str,
) -> bool {
    let comctl_name = edk::ui::to_wide_nul("comctl32.dll");
    let h_comctl = unsafe { LoadLibraryW(comctl_name.as_ptr()) };
    if !h_comctl.is_null() {
        let p_td = unsafe { GetProcAddress(h_comctl, b"TaskDialogIndirect\0".as_ptr()) };
        if !p_td.is_null() {
            let u32_name = edk::ui::to_wide_nul("user32.dll");
            let h_u32 = unsafe { LoadLibraryW(u32_name.as_ptr()) };
            let send_message_w: Option<PfnSendMessageW> = if !h_u32.is_null() {
                let p = unsafe { GetProcAddress(h_u32, b"SendMessageW\0".as_ptr()) };
                if !p.is_null() {
                    Some(unsafe { core::mem::transmute(p) })
                } else {
                    None
                }
            } else {
                None
            };

            let task_dialog_indirect: unsafe extern "system" fn(
                *const TaskDialogConfig,
                *mut i32,
                *mut i32,
                *mut i32,
            ) -> i32 = unsafe { core::mem::transmute(p_td) };

            let has_loc = line != 0 || col != 0;
            let w_cap = edk::ui::to_wide_nul(caption);
            let w_inst = edk::ui::to_wide_nul("运行时出错！");
            let content = format_task_dialog_content(code, text, line, col);
            let w_content = edk::ui::to_wide_nul(&content);
            let w_footer = edk::ui::to_wide_nul(if has_loc {
                "单击上方位置码可直接复制；在易镜 IDE「运行 → 跳到指定的运行时错误位置」粘贴即可定位。"
            } else {
                "可点击「复制全部信息」或按 Ctrl+C 复制完整报错内容。"
            });
            let w_btn_loc = edk::ui::to_wide_nul("复制位置码");
            let w_btn_all = edk::ui::to_wide_nul("复制全部信息");

            let buttons_with_loc = [
                TaskDialogButton {
                    n_button_id: TD_BTN_COPY_LOC,
                    psz_button_text: w_btn_loc.as_ptr(),
                },
                TaskDialogButton {
                    n_button_id: TD_BTN_COPY_ALL,
                    psz_button_text: w_btn_all.as_ptr(),
                },
            ];
            let buttons_no_loc = [TaskDialogButton {
                n_button_id: TD_BTN_COPY_ALL,
                psz_button_text: w_btn_all.as_ptr(),
            }];
            let (c_buttons, p_buttons) = if has_loc {
                (buttons_with_loc.len() as u32, buttons_with_loc.as_ptr())
            } else {
                (buttons_no_loc.len() as u32, buttons_no_loc.as_ptr())
            };

            let ctx = RuntimeErrorDialogCtx {
                loc_text: format!("{line}, {col}"),
                full_text: full_msg.to_owned(),
                send_message_w,
            };

            let cfg = TaskDialogConfig {
                cb_size: size_of::<TaskDialogConfig>() as u32,
                hwnd_parent: ptr::null_mut(),
                h_instance: ptr::null_mut(),
                dw_flags: TDF_ENABLE_HYPERLINKS | TDF_ALLOW_DIALOG_CANCELLATION,
                dw_common_buttons: TDCBF_OK_BUTTON,
                psz_window_title: w_cap.as_ptr(),
                psz_main_icon: TD_ERROR_ICON,
                psz_main_instruction: w_inst.as_ptr(),
                psz_content: w_content.as_ptr(),
                c_buttons,
                p_buttons,
                n_default_button: TD_IDOK,
                c_radio_buttons: 0,
                p_radio_buttons: ptr::null(),
                n_default_radio_button: 0,
                psz_verification_text: ptr::null(),
                psz_expanded_information: ptr::null(),
                psz_expanded_control_text: ptr::null(),
                psz_collapsed_control_text: ptr::null(),
                psz_footer_icon: ptr::null(),
                psz_footer: w_footer.as_ptr(),
                pf_callback: Some(runtime_error_td_callback),
                lp_callback_data: (&ctx as *const RuntimeErrorDialogCtx) as isize,
                cx_width: 0,
            };

            let mut clicked: i32 = 0;
            let hr = unsafe {
                task_dialog_indirect(&cfg, &mut clicked, ptr::null_mut(), ptr::null_mut())
            };
            if !h_u32.is_null() {
                unsafe {
                    let _ = FreeLibrary(h_u32);
                }
            }
            unsafe {
                let _ = FreeLibrary(h_comctl);
            }
            if hr >= 0 {
                return true;
            }
        } else {
            unsafe {
                let _ = FreeLibrary(h_comctl);
            }
        }
    }

    dynamic_message_box(caption, full_msg, MB_OK | MB_ICONERROR)
}

#[cfg(test)]
mod runtime_error_dialog_tests {
    use super::*;

    #[test]
    fn task_dialog_abi_sizes_match_commctrl_pshpack1() {
        assert_eq!(
            size_of::<TaskDialogButton>(),
            if cfg!(target_pointer_width = "64") { 12 } else { 8 }
        );
        assert_eq!(
            size_of::<TaskDialogConfig>(),
            if cfg!(target_pointer_width = "64") { 160 } else { 96 }
        );
    }

    #[test]
    fn runtime_error_content_formats_hyperlink_and_guards_tags() {
        let s = format_task_dialog_content(4, "数组成员引用下标必须大于等于1", 67108885, 91);
        assert!(s.contains("错误代码：4"));
        assert!(s.contains("错误信息：数组成员引用下标必须大于等于1"));
        assert!(s.contains("<a href=\"copy_loc\">67108885, 91</a>"));

        let g = sanitize_syslink_text("bad <a href=\"x\">tag</a> and 1 < 2");
        assert!(!g.contains("<a"));
        assert!(!g.contains("</a>"));
        assert!(g.contains("1 < 2"));
    }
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
        #[allow(dead_code)]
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
