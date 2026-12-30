//! adaptive container reflection (`'EDKR'`), alpha-blended image drawing, icon/region builders,
//! and hidden `_EL_HideOwner` management for `ert` UI components.

use core::ffi::{c_char, c_void, CStr};
use core::mem::size_of;
use core::ptr;
use std::cell::Cell;
use std::collections::HashSet;
use std::sync::{Mutex, OnceLock};

use edk::abi::{
    notify_ptr, DataType, EventNotify, Handle, MDataInf, NotifySys, PfnCnv, UnitPropertyValue,
    SDT_BIN, SDT_TEXT,
};

use crate::runtime::image::{self, ImageFormat, ImageRgba};
use crate::runtime::value;

// 1. Common Constants, UnitKindTag & Private Coordination Messages

pub const CLR_DEFAULT: u32 = 0xFF00_0000;
pub const CLR_INVALID: u32 = 0xFFFF_FFFF;

pub mod kind_tag {
    pub const NONE: u32 = 0;
    pub const WIN_FORM: u32 = 0x4B57_4630; // 'KWF0' (type 0)
    pub const EDIT_BOX: u32 = 0x4B45_4434; // 'KED4' (type 4)
    pub const LABEL: u32 = 0x4B4C_4239; // 'KLB9' (type 9)
    pub const BUTTON: u32 = 0x4B42_5441; // 'KBTA' (type 10)
    pub const FOREIGN: u32 = 0x4B46_4F52; // 'KFOR' (foreign 1007 HWND)
}

/// Private Win32 messages shared between `window.rs`, child controls, and `class_window_*` methods.
pub const K_MSG_TRAY_CALLBACK: u32 = 0x8000 + 100; // WM_APP + 100
pub const K_MSG_DESTROY_FORM: u32 = 0x8000 + 101; // WM_APP + 101
pub const K_MSG_DIALOG_KEY: u32 = 0x8000 + 102; // WM_APP + 102
pub const K_MSG_SET_TRAY_ICON: u32 = 0x8000 + 103; // WM_APP + 103
pub const K_MSG_SET_TOPMOST: u32 = 0x8000 + 104; // WM_APP + 104

#[cfg(windows)]
pub use edk::ui::win32::{
    is_reflected_msg, reflect_msg, unreflect_msg, EDK_REFLECT_MAGIC, WM_EDK_QUERY_REFLECT,
    WM_EDK_REFLECT_BASE,
};

// 2. Binary Property Archive (100% compatible with E-Language .e / CArchive)

// Only the Win32 designer's explicit archive conversion enters this scope.
// ITF_LANG_CNV owns the component's layout, including nested string arrays.
// Its in-place text callback cannot expand GBK to UTF-8, so convert at the
// reader/writer boundary where the correct byte lengths are known.
#[cfg(all(windows, feature = "win32-provider"))]
mod design_archive {
    use super::*;
    use edk::abi::{InterfaceId, PfnLangCnv};

    #[derive(Clone, Copy, PartialEq)]
    pub(super) enum Mode { Native, ReadGbk, WriteGbk, Failed }
    thread_local! {
        pub(super) static MODE: Cell<Mode> = const { Cell::new(Mode::Native) };
    }

    pub(super) fn encode(text: &str) -> Option<Vec<u8>> {
        extern "system" {
            fn WideCharToMultiByte(page: u32, flags: u32, input: *const u16, len: i32,
                output: *mut u8, cap: i32, default_char: *const u8, lossy: *mut i32) -> i32;
        }
        const WC_NO_BEST_FIT_CHARS: u32 = 0x400;
        let wide: Vec<_> = text.encode_utf16().collect();
        let len = i32::try_from(wide.len()).ok()?;
        let cap = len.checked_mul(2)?;
        let mut bytes = vec![0u8; cap as usize];
        let mut lossy = 0;
        let n = unsafe { WideCharToMultiByte(936, WC_NO_BEST_FIT_CHARS, wide.as_ptr(), len,
                                            bytes.as_mut_ptr(), cap, ptr::null(), &mut lossy) };
        if n <= 0 || lossy != 0 { return None; }
        bytes.truncate(n as usize);
        Some(bytes)
    }

    unsafe extern "system" fn keep_text(_: *mut c_char, _: u32, _: isize) {}

    /// Convert the private archive of a Win32 component, returning an owned
    /// HGLOBAL and its logical byte count. No HWND or live instance is needed.
    #[no_mangle]
    pub unsafe extern "C" fn win32_ConvertDesignProperties(
        index: i32, data: *mut u8, size: *mut i32, to_gbk: i32,
    ) -> Handle {
        if size.is_null() || data.is_null() || *size <= 0 { return ptr::null_mut(); }
        let types = &*crate::types::TYPES.get();
        let Some(get) = types.get(index as usize).and_then(|t| t.get_interface) else {
            return ptr::null_mut();
        };
        let Some(raw) = get(InterfaceId::LANG_CNV) else { return ptr::null_mut(); };
        let convert: PfnLangCnv = core::mem::transmute(raw);
        let previous = MODE.replace(if to_gbk != 0 { Mode::WriteGbk } else { Mode::ReadGbk });
        let archive = convert(data, size, Some(keep_text), 0);
        if MODE.replace(previous) == Mode::Failed {
            if !archive.is_null() { w32::GlobalFree(archive); }
            *size = 0;
            return ptr::null_mut();
        }
        archive
    }
}

pub struct PropReader<'a> {
    data: &'a [u8],
    pos: usize,
    ok: bool,
}

impl<'a> PropReader<'a> {
    #[inline]
    pub fn new(data: &'a [u8]) -> Self {
        Self {
            data,
            pos: 0,
            ok: true,
        }
    }

    #[inline]
    pub unsafe fn from_raw(ptr_data: *const u8, size: i32) -> Self {
        if ptr_data.is_null() || size <= 0 {
            Self::new(&[])
        } else {
            Self::new(core::slice::from_raw_parts(ptr_data, size as usize))
        }
    }

    #[inline]
    pub fn is_ok(&self) -> bool {
        self.ok
    }

    #[inline]
    pub fn remaining(&self) -> usize {
        self.data.len().saturating_sub(self.pos)
    }

    pub fn read_u32(&mut self) -> Option<u32> {
        if !self.ok || self.remaining() < 4 {
            self.ok = false;
            return None;
        }
        let mut b = [0u8; 4];
        b.copy_from_slice(&self.data[self.pos..self.pos + 4]);
        self.pos += 4;
        Some(u32::from_le_bytes(b))
    }

    pub fn read_i32(&mut self) -> Option<i32> {
        self.read_u32().map(|v| v as i32)
    }

    pub fn read_u16(&mut self) -> Option<u16> {
        if !self.ok || self.remaining() < 2 {
            self.ok = false;
            return None;
        }
        let mut b = [0u8; 2];
        b.copy_from_slice(&self.data[self.pos..self.pos + 2]);
        self.pos += 2;
        Some(u16::from_le_bytes(b))
    }

    pub fn read_i16(&mut self) -> Option<i16> {
        self.read_u16().map(|v| v as i16)
    }

    pub fn read_u8(&mut self) -> Option<u8> {
        if !self.ok || self.remaining() < 1 {
            self.ok = false;
            return None;
        }
        let v = self.data[self.pos];
        self.pos += 1;
        Some(v)
    }

    pub fn read_f64(&mut self) -> Option<f64> {
        if !self.ok || self.remaining() < 8 {
            self.ok = false;
            return None;
        }
        let mut b = [0u8; 8];
        b.copy_from_slice(&self.data[self.pos..self.pos + 8]);
        self.pos += 8;
        Some(f64::from_le_bytes(b))
    }

    pub fn read_bytes(&mut self, n: usize) -> Option<&'a [u8]> {
        if !self.ok || self.remaining() < n {
            self.ok = false;
            return None;
        }
        let out = &self.data[self.pos..self.pos + n];
        self.pos += n;
        Some(out)
    }

    pub fn read_blob(&mut self) -> Option<Vec<u8>> {
        let len = self.read_i32()?;
        if len < 0 || (len as usize) > self.remaining() {
            self.ok = false;
            return None;
        }
        let n = len as usize;
        let out = self.data[self.pos..self.pos + n].to_vec();
        self.pos += n;
        Some(out)
    }

    pub fn read_string(&mut self, allow_short_read: bool) -> Option<String> {
        let len = self.read_i32()?;
        if len < 0 {
            if allow_short_read {
                return Some(String::new());
            }
            self.ok = false;
            return None;
        }
        let want = len as usize;
        let slice = if want > self.remaining() {
            if !allow_short_read {
                self.ok = false;
                return None;
            }
            let avail = self.remaining();
            let s = &self.data[self.pos..self.pos + avail];
            self.pos += avail;
            s
        } else {
            let s = &self.data[self.pos..self.pos + want];
            self.pos += want;
            s
        };
        let end = slice.iter().position(|&b| b == 0).unwrap_or(slice.len());
        self.decode_string(&slice[..end])
    }

    /// Reads a raw NUL-terminated C string (for legacy formats like `CPIEdit` / `CPILabel` if needed).
    pub fn read_cstr_nul(&mut self) -> Option<String> {
        if !self.ok {
            return None;
        }
        let rest = &self.data[self.pos..];
        let end = rest.iter().position(|&b| b == 0).unwrap_or(rest.len());
        self.pos += (end + 1).min(rest.len());
        self.decode_string(&rest[..end])
    }

    fn decode_string(&mut self, bytes: &[u8]) -> Option<String> {
        #[cfg(all(windows, feature = "win32-provider"))]
        if design_archive::MODE.get() == design_archive::Mode::ReadGbk {
            let decoded = decode_legacy_gbk(bytes);
            if decoded.is_none() {
                self.ok = false;
                design_archive::MODE.set(design_archive::Mode::Failed);
            }
            return decoded;
        }
        Some(decode_utf8_or_gbk(bytes))
    }
}

#[derive(Default)]
pub struct PropWriter {
    buf: Vec<u8>,
}

impl PropWriter {
    pub fn new() -> Self {
        Self { buf: Vec::new() }
    }

    pub fn with_capacity(cap: usize) -> Self {
        Self {
            buf: Vec::with_capacity(cap),
        }
    }

    pub fn write_u32(&mut self, v: u32) {
        self.buf.extend_from_slice(&v.to_le_bytes());
    }

    pub fn write_i32(&mut self, v: i32) {
        self.buf.extend_from_slice(&v.to_le_bytes());
    }

    pub fn write_u16(&mut self, v: u16) {
        self.buf.extend_from_slice(&v.to_le_bytes());
    }

    pub fn write_i16(&mut self, v: i16) {
        self.buf.extend_from_slice(&v.to_le_bytes());
    }

    pub fn write_u8(&mut self, v: u8) {
        self.buf.push(v);
    }

    pub fn write_f64(&mut self, v: f64) {
        self.buf.extend_from_slice(&v.to_le_bytes());
    }

    pub fn write_bytes(&mut self, data: &[u8]) {
        self.buf.extend_from_slice(data);
    }

    pub fn write_blob(&mut self, blob: &[u8]) {
        self.write_i32(blob.len() as i32);
        self.buf.extend_from_slice(blob);
    }

    pub fn write_string(&mut self, s: &str) {
        #[cfg(all(windows, feature = "win32-provider"))]
        if !s.is_ascii() && design_archive::MODE.get() == design_archive::Mode::WriteGbk {
            if let Some(encoded) = design_archive::encode(s) {
                self.write_blob(&encoded);
            } else {
                design_archive::MODE.set(design_archive::Mode::Failed);
            }
            return;
        }
        self.write_blob(s.as_bytes());
    }

    pub fn bytes(&self) -> &[u8] {
        &self.buf
    }

    pub fn into_bytes(self) -> Vec<u8> {
        self.buf
    }

    #[cfg(windows)]
    pub fn to_hglobal(&self, out_size: Option<&mut i32>) -> Handle {
        let h = bytes_to_hglobal(&self.buf);
        if let Some(sz) = out_size {
            *sz = if h.is_null() { 0 } else { self.buf.len() as i32 };
        }
        h
    }
}

/// Decodes valid UTF-8 directly, falling back to CP936 only when reading legacy `.e` property bytes.
pub fn decode_utf8_or_gbk(bytes: &[u8]) -> String {
    if bytes.is_empty() {
        return String::new();
    }
    if let Ok(s) = core::str::from_utf8(bytes) {
        return s.to_owned();
    }
    decode_legacy_gbk(bytes).unwrap_or_else(|| String::from_utf8_lossy(bytes).into_owned())
}

pub(crate) use crate::runtime::legacy_text::decode_legacy_gbk;

/// 进程内部文本统一按纯 UTF-8 解码（不依赖进程清单 `CP_ACP`）；
/// 仅当输入字节不是合法 UTF-8 时，才按 CP936 / 系统代码页回退。
pub fn decode_runtime_text(bytes: &[u8]) -> String {
    if bytes.is_empty() {
        return String::new();
    }
    if let Ok(s) = core::str::from_utf8(bytes) {
        return s.to_owned();
    }
    decode_legacy_gbk(bytes).unwrap_or_else(|| decode_code_page(bytes, 0))
}

fn decode_code_page(bytes: &[u8], _code_page: u32) -> String {
    #[cfg(windows)]
    let code_page = _code_page;
    #[cfg(windows)]
    {
        let n = unsafe {
            w32::MultiByteToWideChar(code_page, 0, bytes.as_ptr(), bytes.len() as i32, ptr::null_mut(), 0)
        };
        if n > 0 {
            let mut w = vec![0u16; n as usize];
            let got = unsafe {
                w32::MultiByteToWideChar(
                    code_page,
                    0,
                    bytes.as_ptr(),
                    bytes.len() as i32,
                    w.as_mut_ptr(),
                    n,
                )
            };
            if got > 0 {
                return String::from_utf16_lossy(&w[..got as usize]);
            }
        }
    }
    String::from_utf8_lossy(bytes).into_owned()
}

#[cfg(windows)]
pub fn bytes_to_hglobal(data: &[u8]) -> Handle {
    let n = data.len();
    unsafe {
        let h = w32::GlobalAlloc(w32::GMEM_MOVEABLE, n.max(1));
        if h.is_null() {
            return ptr::null_mut();
        }
        let dst = w32::GlobalLock(h) as *mut u8;
        if dst.is_null() {
            w32::GlobalFree(h);
            return ptr::null_mut();
        }
        if n > 0 {
            ptr::copy_nonoverlapping(data.as_ptr(), dst, n);
        } else {
            *dst = 0;
        }
        w32::GlobalUnlock(h);
        h
    }
}

pub fn apply_lang_cnv_string(s: &mut String, convert: Option<PfnCnv>, ctx: isize) {
    let Some(cnv) = convert else {
        return;
    };
    let mut tmp = Vec::with_capacity(s.len() + 1);
    tmp.extend_from_slice(s.as_bytes());
    tmp.push(0);
    unsafe {
        cnv(tmp.as_mut_ptr() as *mut c_char, edk::abi::LangCnvFlag::NONE.raw(), ctx);
        let cstr = CStr::from_ptr(tmp.as_ptr() as *const c_char);
        *s = cstr.to_string_lossy().into_owned();
    }
}

pub fn apply_lang_cnv_font(font_bytes: &mut [u8], convert: Option<PfnCnv>, ctx: isize) {
    // LOGFONTA is an opaque binary property. Keep its original CP936 face and padding.
    #[cfg(all(windows, feature = "win32-provider"))]
    if design_archive::MODE.get() != design_archive::Mode::Native { return; }
    // Wire LOGFONTA is 60 bytes; lfFaceName[32] begins at byte offset 28.
    let Some(cnv) = convert else {
        return;
    };
    if font_bytes.len() != 60 {
        return;
    }
    font_bytes[59] = 0;
    unsafe {
        cnv(
            font_bytes.as_mut_ptr().add(28) as *mut c_char,
            edk::abi::LangCnvFlag::FONT_NAME.raw(),
            ctx,
        );
    }
    font_bytes[59] = 0;
}

#[inline]
pub unsafe fn cstr_to_string(p: *const c_char) -> String {
    if p.is_null() {
        String::new()
    } else {
        decode_utf8_or_gbk(CStr::from_ptr(p).to_bytes())
    }
}

#[inline]
pub unsafe fn set_blob_from_prop(dst: &mut Vec<u8>, val: &UnitPropertyValue) -> bool {
    let d = val.data;
    if d.data_size < 0 {
        return false;
    }
    if d.data_size == 0 || d.data.is_null() {
        dst.clear();
        return true;
    }
    let slice = core::slice::from_raw_parts(d.data, d.data_size as usize);
    dst.clear();
    dst.extend_from_slice(slice);
    true
}

/// Writes `s` + NUL into `cache` and returns a stable `*mut c_char` suitable for `GetPropertyData`.
#[inline]
pub fn write_cstring_cache(cache: &mut Vec<u8>, s: &str) -> *mut c_char {
    cache.clear();
    cache.extend_from_slice(s.as_bytes());
    cache.push(0);
    cache.as_mut_ptr() as *mut c_char
}

/// Reads an image/icon binary payload from either an `SDT_BIN` or a UTF-8 file path `SDT_TEXT` argument.
pub fn load_blob_from_arg(args: &[MDataInf], index: usize) -> Option<Vec<u8>> {
    let slot = value::arg_at(args, index)?;
    match slot.dt_data_type {
        SDT_BIN => {
            let b = unsafe { value::read_bytes(&slot) };
            if b.is_empty() {
                None
            } else {
                Some(b.to_vec())
            }
        }
        SDT_TEXT => {
            let path = value::read_text_lossy(&slot);
            if path.is_empty() {
                return None;
            }
            let data = std::fs::read(&path).ok()?;
            if data.is_empty() || data.len() > 64 * 1024 * 1024 {
                None
            } else {
                Some(data)
            }
        }
        _ => None,
    }
}

// 3. Event Dispatch Helper (Supports Full Return Value & Veto Semantics)

/// Fires `NRS_EVENT_NOTIFY` with up to 5 integer args, returning `(handled, has_ret_val, ret_val)`.
pub fn fire_unit_event_full(
    form_id: u32,
    unit_id: u32,
    event_index: i32,
    args: &[i32],
) -> (bool, bool, i32) {
    let mut ev = EventNotify::new(form_id, unit_id, event_index);
    let n = args.len().min(5);
    ev.arg_count = n as i32;
    ev.arg_value[..n].copy_from_slice(&args[..n]);
    let handled = edk::host::notify(NotifySys::NRS_EVENT_NOTIFY, notify_ptr(&mut ev), 0) != 0;
    (handled, ev.has_ret_val != 0, ev.ret_val)
}

#[inline]
pub fn notify_unit_destroyed(form_id: u32, unit_id: u32) {
    edk::host::notify_unit_destroyed(form_id, unit_id);
}

// 4. Comprehensive Pure-Win32 FFI (`pub mod w32`)

#[cfg(windows)]
#[allow(dead_code, non_camel_case_types, non_snake_case, clashing_extern_declarations)]
pub mod w32 {
    use core::ffi::c_void;
    use core::ptr;

    pub use edk::ui::win32::{
        BeginPaint, CreateFontW, CreatePen, CreateSolidBrush, CreateWindowExW, DefSubclassProc,
        DefWindowProcW, DeleteObject, DestroyWindow, DrawTextW, EndPaint, FillRect, GetClientRect,
        GetDlgItem, GetLastError, GetModuleHandleExW, GetModuleHandleW, GetParent, GetSysColor,
        GetSysColorBrush, GetWindowTextLengthW, GetWindowTextW, GlobalAlloc, GlobalFree,
        GlobalLock, GlobalSize, GlobalUnlock, InitCommonControlsEx, InvalidateRect, IsWindow,
        LoadCursorW, RegisterClassExW, RemoveWindowSubclass, RoundRect, SelectObject, SendMessageW,
        SetBkColor, SetBkMode, SetTextColor, SetWindowSubclass, SetWindowTextW, UnregisterClassW,
        ATOM, BOOL, COLORREF, COMPAREITEMSTRUCT, DELETEITEMSTRUCT, DRAWITEMSTRUCT, DWORD,
        DWORD_PTR, HBRUSH, HDC, HFONT, HGDIOBJ, HGLOBAL, HICON, HINSTANCE, HMENU, HMODULE, HPEN,
        HWND, INITCOMMONCONTROLSEX, LPARAM, LRESULT, MEASUREITEMSTRUCT, NMHDR, PAINTSTRUCT, RECT,
        SUBCLASSPROC, UINT, UINT_PTR, WNDCLASSEXW, WNDPROC, WPARAM,
    };

    pub type HBITMAP = *mut c_void;
    pub type HRGN = *mut c_void;
    pub type HCURSOR = *mut c_void;

    // Memory / GMEM
    pub const GMEM_MOVEABLE: UINT = 0x0002;

    // Class styles
    pub const CS_VREDRAW: UINT = 0x0001;
    pub const CS_HREDRAW: UINT = 0x0002;
    pub const CS_DBLCLKS: UINT = 0x0008;

    // Window styles
    pub const WS_OVERLAPPED: DWORD = 0x0000_0000;
    pub const WS_POPUP: DWORD = 0x8000_0000;
    pub const WS_CHILD: DWORD = 0x4000_0000;
    pub const WS_MINIMIZE: DWORD = 0x2000_0000;
    pub const WS_VISIBLE: DWORD = 0x1000_0000;
    pub const WS_DISABLED: DWORD = 0x0800_0000;
    pub const WS_CLIPSIBLINGS: DWORD = 0x0400_0000;
    pub const WS_CLIPCHILDREN: DWORD = 0x0200_0000;
    pub const WS_MAXIMIZE: DWORD = 0x0100_0000;
    pub const WS_CAPTION: DWORD = 0x00C0_0000;
    pub const WS_BORDER: DWORD = 0x0080_0000;
    pub const WS_DLGFRAME: DWORD = 0x0040_0000;
    pub const WS_VSCROLL: DWORD = 0x0020_0000;
    pub const WS_HSCROLL: DWORD = 0x0010_0000;
    pub const WS_SYSMENU: DWORD = 0x0008_0000;
    pub const WS_THICKFRAME: DWORD = 0x0004_0000;
    pub const WS_GROUP: DWORD = 0x0002_0000;
    pub const WS_TABSTOP: DWORD = 0x0001_0000;
    pub const WS_MINIMIZEBOX: DWORD = 0x0002_0000;
    pub const WS_MAXIMIZEBOX: DWORD = 0x0001_0000;

    // Extended window styles
    pub const WS_EX_DLGMODALFRAME: DWORD = 0x0000_0001;
    pub const WS_EX_TOPMOST: DWORD = 0x0000_0008;
    pub const WS_EX_TRANSPARENT: DWORD = 0x0000_0020;
    pub const WS_EX_TOOLWINDOW: DWORD = 0x0000_0080;
    pub const WS_EX_WINDOWEDGE: DWORD = 0x0000_0100;
    pub const WS_EX_CLIENTEDGE: DWORD = 0x0000_0200;
    pub const WS_EX_STATICEDGE: DWORD = 0x0002_0000;
    pub const WS_EX_APPWINDOW: DWORD = 0x0004_0000;

    // Edit styles & messages
    pub const ES_LEFT: DWORD = 0x0000;
    pub const ES_CENTER: DWORD = 0x0001;
    pub const ES_RIGHT: DWORD = 0x0002;
    pub const ES_MULTILINE: DWORD = 0x0004;
    pub const ES_UPPERCASE: DWORD = 0x0008;
    pub const ES_LOWERCASE: DWORD = 0x0010;
    pub const ES_PASSWORD: DWORD = 0x0020;
    pub const ES_AUTOVSCROLL: DWORD = 0x0040;
    pub const ES_AUTOHSCROLL: DWORD = 0x0080;
    pub const ES_NOHIDESEL: DWORD = 0x0100;
    pub const ES_READONLY: DWORD = 0x0800;
    pub const ES_WANTRETURN: DWORD = 0x1000;
    pub const ES_NUMBER: DWORD = 0x2000;

    pub const EM_GETSEL: UINT = 0x00B0;
    pub const EM_SETSEL: UINT = 0x00B1;
    pub const EM_REPLACESEL: UINT = 0x00C2;
    pub const EM_LIMITTEXT: UINT = 0x00C5;
    pub const EM_SETPASSWORDCHAR: UINT = 0x00CC;
    pub const EM_SETREADONLY: UINT = 0x00CF;
    pub const EM_GETPASSWORDCHAR: UINT = 0x00D2;
    pub const EM_SETCUEBANNER: UINT = 0x1501;

    pub const EN_SETFOCUS: u16 = 0x0100;
    pub const EN_KILLFOCUS: u16 = 0x0200;
    pub const EN_CHANGE: u16 = 0x0300;
    pub const EN_UPDATE: u16 = 0x0400;

    // Button styles & messages
    pub const BS_PUSHBUTTON: DWORD = 0x0000_0000;
    pub const BS_DEFPUSHBUTTON: DWORD = 0x0000_0001;
    pub const BS_TYPEMASK: DWORD = 0x0000_000F;
    pub const BS_ICON: DWORD = 0x0000_0040;
    pub const BS_BITMAP: DWORD = 0x0000_0080;
    pub const BS_LEFT: DWORD = 0x0000_0100;
    pub const BS_RIGHT: DWORD = 0x0000_0200;
    pub const BS_CENTER: DWORD = 0x0000_0300;
    pub const BS_TOP: DWORD = 0x0000_0400;
    pub const BS_BOTTOM: DWORD = 0x0000_0800;
    pub const BS_VCENTER: DWORD = 0x0000_0C00;
    pub const BS_MULTILINE: DWORD = 0x0000_2000;
    pub const BS_FLAT: DWORD = 0x0000_8000;
    pub const BM_SETSTYLE: UINT = 0x00F4;
    pub const BM_CLICK: UINT = 0x00F5;
    pub const BM_SETIMAGE: UINT = 0x00F7;
    pub const BN_CLICKED: u16 = 0;

    // UpDown (Spin) constants
    pub const UDS_WRAP: DWORD = 0x0001;
    pub const UDS_SETBUDDYINT: DWORD = 0x0002;
    pub const UDS_ALIGNRIGHT: DWORD = 0x0004;
    pub const UDS_ALIGNLEFT: DWORD = 0x0008;
    pub const UDS_AUTOBUDDY: DWORD = 0x0010;
    pub const UDS_ARROWKEYS: DWORD = 0x0020;
    pub const UDS_HORZ: DWORD = 0x0040;
    pub const UDS_NOTHOUSANDS: DWORD = 0x0080;
    pub const UDM_SETRANGE: UINT = 0x0400 + 101;
    pub const UDM_SETBUDDY: UINT = 0x0400 + 105;
    pub const UDM_SETRANGE32: UINT = 0x0400 + 111;
    pub const UDN_DELTAPOS: UINT = 0u32.wrapping_sub(722);

    // Common messages
    pub const WM_NULL: UINT = 0x0000;
    pub const WM_DESTROY: UINT = 0x0002;
    pub const WM_MOVE: UINT = 0x0003;
    pub const WM_SIZE: UINT = 0x0005;
    pub const WM_ACTIVATE: UINT = 0x0006;
    pub const WM_SETFOCUS: UINT = 0x0007;
    pub const WM_KILLFOCUS: UINT = 0x0008;
    pub const WM_PAINT: UINT = 0x000F;
    pub const WM_CLOSE: UINT = 0x0010;
    pub const WM_QUERYENDSESSION: UINT = 0x0011;
    pub const WM_ERASEBKGND: UINT = 0x0014;
    pub const WM_SHOWWINDOW: UINT = 0x0018;
    pub const WM_DRAWITEM: UINT = 0x002B;
    pub const WM_MEASUREITEM: UINT = 0x002C;
    pub const WM_DELETEITEM: UINT = 0x002D;
    pub const WM_SETFONT: UINT = 0x0030;
    pub const WM_COMPAREITEM: UINT = 0x0039;
    pub const WM_NOTIFY: UINT = 0x004E;
    pub const WM_CONTEXTMENU: UINT = 0x007B;
    pub const WM_SETICON: UINT = 0x0080;
    pub const WM_NCDESTROY: UINT = 0x0082;
    pub const WM_NCHITTEST: UINT = 0x0084;
    pub const WM_NCACTIVATE: UINT = 0x0086;
    pub const WM_KEYDOWN: UINT = 0x0100;
    pub const WM_KEYUP: UINT = 0x0101;
    pub const WM_CHAR: UINT = 0x0102;
    pub const WM_SYSKEYDOWN: UINT = 0x0104;
    pub const WM_SYSKEYUP: UINT = 0x0105;
    pub const WM_COMMAND: UINT = 0x0111;
    pub const WM_HSCROLL: UINT = 0x0114;
    pub const WM_VSCROLL: UINT = 0x0115;
    pub const WM_CTLCOLORMSGBOX: UINT = 0x0132;
    pub const WM_CTLCOLOREDIT: UINT = 0x0133;
    pub const WM_CTLCOLORLISTBOX: UINT = 0x0134;
    pub const WM_CTLCOLORBTN: UINT = 0x0135;
    pub const WM_CTLCOLORDLG: UINT = 0x0136;
    pub const WM_CTLCOLORSCROLLBAR: UINT = 0x0137;
    pub const WM_CTLCOLORSTATIC: UINT = 0x0138;
    pub const WM_MOUSEMOVE: UINT = 0x0200;
    pub const WM_LBUTTONDOWN: UINT = 0x0201;
    pub const WM_LBUTTONUP: UINT = 0x0202;
    pub const WM_LBUTTONDBLCLK: UINT = 0x0203;
    pub const WM_RBUTTONDOWN: UINT = 0x0204;
    pub const WM_RBUTTONUP: UINT = 0x0205;
    pub const WM_MOUSEWHEEL: UINT = 0x020A;
    pub const WM_PRINTCLIENT: UINT = 0x0318;
    pub const WM_APP: UINT = 0x8000;

    // Virtual keys
    pub const VK_BACK: WPARAM = 0x08;
    pub const VK_TAB: WPARAM = 0x09;
    pub const VK_RETURN: WPARAM = 0x0D;
    pub const VK_SHIFT: i32 = 0x10;
    pub const VK_CONTROL: i32 = 0x11;
    pub const VK_MENU: i32 = 0x12;
    pub const VK_ESCAPE: WPARAM = 0x1B;
    pub const VK_LEFT: WPARAM = 0x25;
    pub const VK_UP: WPARAM = 0x26;
    pub const VK_RIGHT: WPARAM = 0x27;
    pub const VK_DOWN: WPARAM = 0x28;
    pub const VK_DELETE: WPARAM = 0x2E;

    // Window Long indices
    pub const GWL_STYLE: i32 = -16;
    pub const GWL_EXSTYLE: i32 = -20;
    pub const GWLP_HWNDPARENT: i32 = -8;
    pub const GWLP_ID: i32 = -12;
    pub const GWLP_USERDATA: i32 = -21;

    // SWP / SW / HWND_*
    pub const SWP_NOSIZE: UINT = 0x0001;
    pub const SWP_NOMOVE: UINT = 0x0002;
    pub const SWP_NOZORDER: UINT = 0x0004;
    pub const SWP_NOREDRAW: UINT = 0x0008;
    pub const SWP_NOACTIVATE: UINT = 0x0010;
    pub const SWP_FRAMECHANGED: UINT = 0x0020;
    pub const SWP_DRAWFRAME: UINT = 0x0020;
    pub const SWP_SHOWWINDOW: UINT = 0x0040;
    pub const SWP_HIDEWINDOW: UINT = 0x0080;

    pub const SW_HIDE: i32 = 0;
    pub const SW_SHOWNORMAL: i32 = 1;
    pub const SW_SHOWMINIMIZED: i32 = 2;
    pub const SW_MAXIMIZE: i32 = 3;
    pub const SW_SHOWNOACTIVATE: i32 = 4;
    pub const SW_SHOW: i32 = 5;
    pub const SW_MINIMIZE: i32 = 6;
    pub const SW_SHOWNA: i32 = 8;
    pub const SW_RESTORE: i32 = 9;

    pub const HWND_TOP: HWND = 0isize as HWND;
    pub const HWND_BOTTOM: HWND = 1isize as HWND;
    pub const HWND_TOPMOST: HWND = (-1isize) as HWND;
    pub const HWND_NOTOPMOST: HWND = (-2isize) as HWND;
    pub const HWND_MESSAGE: HWND = (-3isize) as HWND;

    // Misc User32 constants
    pub const GA_ROOT: UINT = 2;
    pub const GW_HWNDNEXT: UINT = 2;
    pub const GW_OWNER: UINT = 4;
    pub const WA_INACTIVE: u16 = 0;
    pub const HTCLIENT: LRESULT = 1;
    pub const HTCAPTION: LRESULT = 2;
    pub const ICON_SMALL: WPARAM = 0;
    pub const ICON_BIG: WPARAM = 1;
    pub const IMAGE_BITMAP: UINT = 0;
    pub const IMAGE_ICON: UINT = 1;
    pub const LR_DEFAULTCOLOR: UINT = 0x0000;
    pub const SM_CXSCREEN: i32 = 0;
    pub const SM_CYSCREEN: i32 = 1;
    pub const SM_CXICON: i32 = 11;
    pub const SM_CXSMICON: i32 = 49;
    pub const SC_MOVE: UINT = 0xF010;
    pub const MF_BYCOMMAND: UINT = 0x0000;
    pub const TPM_RIGHTBUTTON: UINT = 0x0002;
    pub const TPM_RIGHTALIGN: UINT = 0x0008;
    pub const WHEEL_DELTA: i32 = 120;
    pub const ODT_MENU: UINT = 1;
    pub const COLOR_WINDOW: i32 = 5;
    pub const COLOR_WINDOWTEXT: i32 = 8;
    pub const COLOR_BTNFACE: i32 = 15;
    pub const COLOR_BTNTEXT: i32 = 18;
    pub const COLOR_GRAYTEXT: i32 = 17;

    // DrawText flags
    pub const DT_TOP: UINT = 0x0000_0000;
    pub const DT_LEFT: UINT = 0x0000_0000;
    pub const DT_CENTER: UINT = 0x0000_0001;
    pub const DT_RIGHT: UINT = 0x0000_0002;
    pub const DT_VCENTER: UINT = 0x0000_0004;
    pub const DT_BOTTOM: UINT = 0x0000_0008;
    pub const DT_WORDBREAK: UINT = 0x0000_0010;
    pub const DT_SINGLELINE: UINT = 0x0000_0020;
    pub const DT_EXPANDTABS: UINT = 0x0000_0040;
    pub const DT_CALCRECT: UINT = 0x0000_0400;
    pub const DT_NOPREFIX: UINT = 0x0000_0800;
    pub const DT_EDITCONTROL: UINT = 0x0000_2000;
    pub const DT_END_ELLIPSIS: UINT = 0x0000_8000;

    // GDI constants
    pub const NULL_BRUSH: i32 = 5;
    pub const DEFAULT_GUI_FONT: i32 = 17;
    pub const TRANSPARENT: i32 = 1;
    pub const OPAQUE: i32 = 2;
    pub const SRCCOPY: DWORD = 0x00CC_0020;
    pub const COLORONCOLOR: i32 = 3;
    pub const HALFTONE: i32 = 4;
    pub const BI_RGB: DWORD = 0;
    pub const DIB_RGB_COLORS: UINT = 0;
    pub const AC_SRC_OVER: u8 = 0x00;
    pub const AC_SRC_ALPHA: u8 = 0x01;
    pub const RGN_OR: i32 = 2;
    pub const RGN_DIFF: i32 = 4;
    pub const RGN_ERROR: i32 = 0;
    pub const RDH_RECTANGLES: DWORD = 1;
    pub const DEFAULT_CHARSET: u8 = 1;
    pub const OUT_DEFAULT_PRECIS: u8 = 0;
    pub const CLIP_DEFAULT_PRECIS: u8 = 0;
    pub const PROOF_QUALITY: u8 = 2;
    pub const DEFAULT_PITCH: u8 = 0;
    pub const BDR_RAISEDOUTER: UINT = 0x0001;
    pub const BDR_SUNKENOUTER: UINT = 0x0002;
    pub const BDR_RAISEDINNER: UINT = 0x0004;
    pub const BDR_SUNKENINNER: UINT = 0x0008;
    pub const EDGE_RAISED: UINT = BDR_RAISEDOUTER | BDR_RAISEDINNER;
    pub const EDGE_SUNKEN: UINT = BDR_SUNKENOUTER | BDR_SUNKENINNER;
    pub const EDGE_ETCHED: UINT = BDR_SUNKENOUTER | BDR_RAISEDINNER;
    pub const EDGE_BUMP: UINT = BDR_RAISEDOUTER | BDR_SUNKENINNER;
    pub const BF_RECT: UINT = 0x000F;

    // ICC flags
    pub const ICC_LISTVIEW_CLASSES: DWORD = 0x0000_0001;
    pub const ICC_TREEVIEW_CLASSES: DWORD = 0x0000_0002;
    pub const ICC_BAR_CLASSES: DWORD = 0x0000_0004;
    pub const ICC_TAB_CLASSES: DWORD = 0x0000_0008;
    pub const ICC_UPDOWN_CLASS: DWORD = 0x0000_0010;
    pub const ICC_PROGRESS_CLASS: DWORD = 0x0000_0020;
    pub const ICC_WIN95_CLASSES: DWORD = 0x0000_00FF;
    pub const ICC_DATE_CLASSES: DWORD = 0x0000_0100;
    pub const ICC_STANDARD_CLASSES: DWORD = 0x0000_4000;

    // Shell_NotifyIconW constants
    pub const NIM_ADD: DWORD = 0x0000_0000;
    pub const NIM_MODIFY: DWORD = 0x0000_0001;
    pub const NIM_DELETE: DWORD = 0x0000_0002;
    pub const NIF_MESSAGE: UINT = 0x0000_0001;
    pub const NIF_ICON: UINT = 0x0000_0002;
    pub const NIF_TIP: UINT = 0x0000_0004;

    pub const CP_UTF8: UINT = 65001;
    pub const MB_ERR_INVALID_CHARS: DWORD = 0x0000_0008;
    pub const RDW_INVALIDATE: UINT = 0x0001;
    pub const RDW_ERASE: UINT = 0x0004;
    pub const RDW_ALLCHILDREN: UINT = 0x0080;
    pub const RDW_UPDATENOW: UINT = 0x0100;
    pub const RDW_FRAME: UINT = 0x0400;

    #[repr(C)]
    #[derive(Copy, Clone, Debug, Default)]
    pub struct POINT {
        pub x: i32,
        pub y: i32,
    }

    #[repr(C)]
    #[derive(Copy, Clone, Debug, Default)]
    pub struct SIZE {
        pub cx: i32,
        pub cy: i32,
    }

    #[repr(C)]
    #[derive(Copy, Clone)]
    pub struct LOGFONTA {
        pub lfHeight: i32,
        pub lfWidth: i32,
        pub lfEscapement: i32,
        pub lfOrientation: i32,
        pub lfWeight: i32,
        pub lfItalic: u8,
        pub lfUnderline: u8,
        pub lfStrikeOut: u8,
        pub lfCharSet: u8,
        pub lfOutPrecision: u8,
        pub lfClipPrecision: u8,
        pub lfQuality: u8,
        pub lfPitchAndFamily: u8,
        pub lfFaceName: [u8; 32],
    }

    #[repr(C)]
    #[derive(Copy, Clone)]
    pub struct LOGFONTW {
        pub lfHeight: i32,
        pub lfWidth: i32,
        pub lfEscapement: i32,
        pub lfOrientation: i32,
        pub lfWeight: i32,
        pub lfItalic: u8,
        pub lfUnderline: u8,
        pub lfStrikeOut: u8,
        pub lfCharSet: u8,
        pub lfOutPrecision: u8,
        pub lfClipPrecision: u8,
        pub lfQuality: u8,
        pub lfPitchAndFamily: u8,
        pub lfFaceName: [u16; 32],
    }

    #[repr(C)]
    #[derive(Copy, Clone, Default)]
    pub struct BITMAPINFOHEADER {
        pub biSize: DWORD,
        pub biWidth: i32,
        pub biHeight: i32,
        pub biPlanes: u16,
        pub biBitCount: u16,
        pub biCompression: DWORD,
        pub biSizeImage: DWORD,
        pub biXPelsPerMeter: i32,
        pub biYPelsPerMeter: i32,
        pub biClrUsed: DWORD,
        pub biClrImportant: DWORD,
    }

    #[repr(C)]
    #[derive(Copy, Clone, Default)]
    pub struct RGBQUAD {
        pub rgbBlue: u8,
        pub rgbGreen: u8,
        pub rgbRed: u8,
        pub rgbReserved: u8,
    }

    #[repr(C)]
    #[derive(Copy, Clone, Default)]
    pub struct BITMAPINFO {
        pub bmiHeader: BITMAPINFOHEADER,
        pub bmiColors: [RGBQUAD; 1],
    }

    #[repr(C)]
    #[derive(Copy, Clone, Default)]
    pub struct BLENDFUNCTION {
        pub BlendOp: u8,
        pub BlendFlags: u8,
        pub SourceConstantAlpha: u8,
        pub AlphaFormat: u8,
    }

    #[repr(C)]
    #[derive(Copy, Clone)]
    pub struct ICONINFO {
        pub fIcon: BOOL,
        pub xHotspot: DWORD,
        pub yHotspot: DWORD,
        pub hbmMask: HBITMAP,
        pub hbmColor: HBITMAP,
    }

    #[repr(C)]
    #[derive(Copy, Clone, Default)]
    pub struct RGNDATAHEADER {
        pub dwSize: DWORD,
        pub iType: DWORD,
        pub nCount: DWORD,
        pub nRgnSize: DWORD,
        pub rcBound: RECT,
    }

    #[repr(C)]
    #[derive(Copy, Clone)]
    pub struct NMUPDOWN {
        pub hdr: NMHDR,
        pub iPos: i32,
        pub iDelta: i32,
    }

    #[repr(C)]
    #[derive(Copy, Clone)]
    pub struct NOTIFYICONDATAW {
        pub cbSize: DWORD,
        pub hWnd: HWND,
        pub uID: UINT,
        pub uFlags: UINT,
        pub uCallbackMessage: UINT,
        pub hIcon: HICON,
        pub szTip: [u16; 128],
        pub dwState: DWORD,
        pub dwStateMask: DWORD,
        pub szInfo: [u16; 256],
        pub uTimeoutOrVersion: UINT,
        pub szInfoTitle: [u16; 64],
        pub dwInfoFlags: DWORD,
        pub guidItem: [u8; 16],
        pub hBalloonIcon: HICON,
    }

    impl Default for NOTIFYICONDATAW {
        fn default() -> Self {
            Self {
                cbSize: core::mem::size_of::<Self>() as DWORD,
                hWnd: ptr::null_mut(),
                uID: 0,
                uFlags: 0,
                uCallbackMessage: 0,
                hIcon: ptr::null_mut(),
                szTip: [0u16; 128],
                dwState: 0,
                dwStateMask: 0,
                szInfo: [0u16; 256],
                uTimeoutOrVersion: 0,
                szInfoTitle: [0u16; 64],
                dwInfoFlags: 0,
                guidItem: [0u8; 16],
                hBalloonIcon: ptr::null_mut(),
            }
        }
    }

    pub type WNDENUMPROC = unsafe extern "system" fn(hwnd: HWND, lparam: LPARAM) -> BOOL;

    #[link(name = "kernel32")]
    extern "system" {
        pub fn LoadLibraryW(lpLibFileName: *const u16) -> HMODULE;
        pub fn GetProcAddress(hModule: HMODULE, lpProcName: *const u8) -> *mut c_void;
        pub fn MultiByteToWideChar(
            CodePage: UINT,
            dwFlags: DWORD,
            lpMultiByteStr: *const u8,
            cbMultiByte: i32,
            lpWideCharStr: *mut u16,
            cchWideChar: i32,
        ) -> i32;
        pub fn MulDiv(nNumber: i32, nNumerator: i32, nDenominator: i32) -> i32;
    }

    #[link(name = "user32")]
    extern "system" {
        pub fn PostMessageW(hwnd: HWND, msg: UINT, wparam: WPARAM, lparam: LPARAM) -> BOOL;
        pub fn MoveWindow(hwnd: HWND, x: i32, y: i32, w: i32, h: i32, repaint: BOOL) -> BOOL;
        pub fn SetWindowPos(
            hwnd: HWND,
            hwnd_insert_after: HWND,
            x: i32,
            y: i32,
            cx: i32,
            cy: i32,
            flags: UINT,
        ) -> BOOL;
        pub fn ShowWindow(hwnd: HWND, cmd_show: i32) -> BOOL;
        pub fn EnableWindow(hwnd: HWND, enable: BOOL) -> BOOL;
        pub fn IsWindowVisible(hwnd: HWND) -> BOOL;
        pub fn IsWindowEnabled(hwnd: HWND) -> BOOL;
        pub fn IsIconic(hwnd: HWND) -> BOOL;
        pub fn IsZoomed(hwnd: HWND) -> BOOL;
        pub fn IsChild(hwnd_parent: HWND, hwnd: HWND) -> BOOL;
        pub fn SetParent(hwnd_child: HWND, hwnd_new_parent: HWND) -> HWND;
        pub fn GetAncestor(hwnd: HWND, flags: UINT) -> HWND;
        pub fn GetWindow(hwnd: HWND, cmd: UINT) -> HWND;
        pub fn GetTopWindow(hwnd: HWND) -> HWND;
        pub fn EnumChildWindows(hwnd_parent: HWND, lp_enum_func: WNDENUMPROC, lparam: LPARAM) -> BOOL;
        pub fn GetClassNameW(hwnd: HWND, lp_class_name: *mut u16, max_count: i32) -> i32;
        pub fn GetNextDlgTabItem(hdlg: HWND, hctl: HWND, previous: BOOL) -> HWND;
        pub fn GetWindowRect(hwnd: HWND, rect: *mut RECT) -> BOOL;
        pub fn MapWindowPoints(hwnd_from: HWND, hwnd_to: HWND, lp_points: *mut POINT, c_points: UINT) -> i32;
        pub fn EqualRect(rc1: *const RECT, rc2: *const RECT) -> BOOL;
        pub fn IsRectEmpty(rc: *const RECT) -> BOOL;
        pub fn UnionRect(dst: *mut RECT, rc1: *const RECT, rc2: *const RECT) -> BOOL;
        pub fn AdjustWindowRectEx(rc: *mut RECT, style: DWORD, menu: BOOL, ex_style: DWORD) -> BOOL;
        pub fn GetSystemMetrics(index: i32) -> i32;
        pub fn GetSystemMenu(hwnd: HWND, revert: BOOL) -> HMENU;
        pub fn DeleteMenu(hmenu: HMENU, position: UINT, flags: UINT) -> BOOL;
        pub fn DestroyMenu(hmenu: HMENU) -> BOOL;
        pub fn GetMenu(hwnd: HWND) -> HMENU;
        pub fn GetMenuItemCount(hmenu: HMENU) -> i32;
        pub fn GetSubMenu(hmenu: HMENU, pos: i32) -> HMENU;
        pub fn IsMenu(hmenu: HMENU) -> BOOL;
        pub fn TrackPopupMenu(
            hmenu: HMENU,
            flags: UINT,
            x: i32,
            y: i32,
            reserved: i32,
            hwnd: HWND,
            prc_rect: *const RECT,
        ) -> BOOL;
        pub fn GetCursorPos(pt: *mut POINT) -> BOOL;
        pub fn GetKeyState(vkey: i32) -> i16;
        pub fn SetFocus(hwnd: HWND) -> HWND;
        pub fn GetFocus() -> HWND;
        pub fn SetActiveWindow(hwnd: HWND) -> HWND;
        pub fn SetForegroundWindow(hwnd: HWND) -> BOOL;
        pub fn LockWindowUpdate(hwnd_lock: HWND) -> BOOL;
        pub fn ValidateRect(hwnd: HWND, rect: *const RECT) -> BOOL;
        pub fn UpdateWindow(hwnd: HWND) -> BOOL;
        pub fn RedrawWindow(hwnd: HWND, rect: *const RECT, hrgn: HRGN, flags: UINT) -> BOOL;
        pub fn SetWindowRgn(hwnd: HWND, hrgn: HRGN, redraw: BOOL) -> i32;
        pub fn GetPropW(hwnd: HWND, prop_name: *const u16) -> *mut c_void;
        pub fn SetPropW(hwnd: HWND, prop_name: *const u16, data: *mut c_void) -> BOOL;
        pub fn RemovePropW(hwnd: HWND, prop_name: *const u16) -> *mut c_void;
        pub fn LoadIconW(hinstance: HINSTANCE, icon_name: *const u16) -> HICON;
        pub fn DestroyIcon(hicon: HICON) -> BOOL;
        pub fn CreateIconIndirect(piconinfo: *const ICONINFO) -> HICON;
        pub fn CreateIconFromResourceEx(
            presbits: *mut u8,
            dw_res_size: DWORD,
            f_icon: BOOL,
            dw_ver: DWORD,
            cx_desired: i32,
            cy_desired: i32,
            flags: UINT,
        ) -> HICON;
        pub fn GetDC(hwnd: HWND) -> HDC;
        pub fn ReleaseDC(hwnd: HWND, hdc: HDC) -> i32;
        pub fn WindowFromDC(hdc: HDC) -> HWND;
        pub fn DrawEdge(hdc: HDC, qrc: *mut RECT, edge: UINT, grf_flags: UINT) -> BOOL;
        pub fn FrameRect(hdc: HDC, lprc: *const RECT, hbr: HBRUSH) -> i32;
        #[cfg(target_pointer_width = "64")]
        pub fn GetWindowLongPtrW(hwnd: HWND, index: i32) -> isize;
        #[cfg(target_pointer_width = "64")]
        pub fn SetWindowLongPtrW(hwnd: HWND, index: i32, new_long: isize) -> isize;
        #[cfg(target_pointer_width = "32")]
        pub fn GetWindowLongW(hwnd: HWND, index: i32) -> i32;
        #[cfg(target_pointer_width = "32")]
        pub fn SetWindowLongW(hwnd: HWND, index: i32, new_long: i32) -> i32;
    }

    #[link(name = "gdi32")]
    extern "system" {
        pub fn CreateCompatibleDC(hdc: HDC) -> HDC;
        pub fn DeleteDC(hdc: HDC) -> BOOL;
        pub fn CreateDIBSection(
            hdc: HDC,
            pbmi: *const BITMAPINFO,
            usage: UINT,
            ppv_bits: *mut *mut c_void,
            h_section: *mut c_void,
            offset: DWORD,
        ) -> HBITMAP;
        pub fn CreateBitmap(
            width: i32,
            height: i32,
            planes: UINT,
            bit_count: UINT,
            bits: *const c_void,
        ) -> HBITMAP;
        pub fn CreateFontIndirectW(lplf: *const LOGFONTW) -> HFONT;
        pub fn GetStockObject(i: i32) -> HGDIOBJ;
        pub fn BitBlt(
            hdc_dest: HDC,
            x: i32,
            y: i32,
            cx: i32,
            cy: i32,
            hdc_src: HDC,
            x1: i32,
            y1: i32,
            rop: DWORD,
        ) -> BOOL;
        pub fn StretchBlt(
            hdc_dest: HDC,
            x_dest: i32,
            y_dest: i32,
            w_dest: i32,
            h_dest: i32,
            hdc_src: HDC,
            x_src: i32,
            y_src: i32,
            w_src: i32,
            h_src: i32,
            rop: DWORD,
        ) -> BOOL;
        pub fn SetStretchBltMode(hdc: HDC, mode: i32) -> i32;
        pub fn CreateRectRgn(x1: i32, y1: i32, x2: i32, y2: i32) -> HRGN;
        pub fn CreateRectRgnIndirect(lprect: *const RECT) -> HRGN;
        pub fn CreateEllipticRgn(x1: i32, y1: i32, x2: i32, y2: i32) -> HRGN;
        pub fn CreateRoundRectRgn(x1: i32, y1: i32, x2: i32, y2: i32, w: i32, h: i32) -> HRGN;
        pub fn CombineRgn(hrgn_dst: HRGN, hrgn_src1: HRGN, hrgn_src2: HRGN, mode: i32) -> i32;
        pub fn FillRgn(hdc: HDC, hrgn: HRGN, hbr: HBRUSH) -> BOOL;
        pub fn ExtCreateRegion(lpx: *const c_void, n_count: DWORD, lp_data: *const u8) -> HRGN;
        pub fn BeginPath(hdc: HDC) -> BOOL;
        pub fn EndPath(hdc: HDC) -> BOOL;
        pub fn MoveToEx(hdc: HDC, x: i32, y: i32, lppt: *mut POINT) -> BOOL;
        pub fn LineTo(hdc: HDC, x: i32, y: i32) -> BOOL;
        pub fn CloseFigure(hdc: HDC) -> BOOL;
        pub fn PathToRegion(hdc: HDC) -> HRGN;
        pub fn SetPixelV(hdc: HDC, x: i32, y: i32, color: COLORREF) -> BOOL;
        pub fn GetClipBox(hdc: HDC, lprect: *mut RECT) -> i32;
        pub fn SaveDC(hdc: HDC) -> i32;
        pub fn RestoreDC(hdc: HDC, n_saved_dc: i32) -> BOOL;
    }

    #[inline]
    pub unsafe fn get_window_long_ptr(hwnd: HWND, index: i32) -> isize {
        #[cfg(target_pointer_width = "64")]
        {
            GetWindowLongPtrW(hwnd, index)
        }
        #[cfg(target_pointer_width = "32")]
        {
            GetWindowLongW(hwnd, index) as isize
        }
    }

    #[inline]
    pub unsafe fn set_window_long_ptr(hwnd: HWND, index: i32, val: isize) -> isize {
        #[cfg(target_pointer_width = "64")]
        {
            SetWindowLongPtrW(hwnd, index, val)
        }
        #[cfg(target_pointer_width = "32")]
        {
            SetWindowLongW(hwnd, index, val as i32) as isize
        }
    }

    /// Dynamically invokes `gdi32.dll!GdiAlphaBlend` (zero `msimg32.dll` import).
    pub unsafe fn gdi_alpha_blend(
        dst: HDC,
        dx: i32,
        dy: i32,
        dw: i32,
        dh: i32,
        src: HDC,
        sx: i32,
        sy: i32,
        sw: i32,
        sh: i32,
        const_alpha: u8,
    ) -> bool {
        if dst.is_null() || src.is_null() || dw <= 0 || dh <= 0 || sw <= 0 || sh <= 0 {
            return false;
        }
        type GdiAlphaBlendFn = unsafe extern "system" fn(
            HDC,
            i32,
            i32,
            i32,
            i32,
            HDC,
            i32,
            i32,
            i32,
            i32,
            BLENDFUNCTION,
        ) -> BOOL;
        static FN_PTR: std::sync::OnceLock<Option<GdiAlphaBlendFn>> = std::sync::OnceLock::new();
        let func = *FN_PTR.get_or_init(|| {
            let name = edk::ui::to_wide_nul("gdi32.dll");
            let hmod = GetModuleHandleW(name.as_ptr());
            if hmod.is_null() {
                return None;
            }
            let p = GetProcAddress(hmod, b"GdiAlphaBlend\0".as_ptr());
            if p.is_null() {
                None
            } else {
                Some(core::mem::transmute::<*mut c_void, GdiAlphaBlendFn>(p))
            }
        });
        let Some(f) = func else {
            return false;
        };
        let bf = BLENDFUNCTION {
            BlendOp: AC_SRC_OVER,
            BlendFlags: 0,
            SourceConstantAlpha: const_alpha,
            AlphaFormat: AC_SRC_ALPHA,
        };
        f(dst, dx, dy, dw, dh, src, sx, sy, sw, sh, bf) != 0
    }

    /// Dynamically invokes `shell32.dll!Shell_NotifyIconW` (keeps static `.fne` imports minimal).
    pub unsafe fn shell_notify_icon(dw_message: DWORD, lp_data: *const NOTIFYICONDATAW) -> bool {
        type ShellNotifyIconFn = unsafe extern "system" fn(DWORD, *const NOTIFYICONDATAW) -> BOOL;
        static FN_PTR: std::sync::OnceLock<Option<ShellNotifyIconFn>> = std::sync::OnceLock::new();
        let func = *FN_PTR.get_or_init(|| {
            let name = edk::ui::to_wide_nul("shell32.dll");
            let mut hmod = GetModuleHandleW(name.as_ptr());
            if hmod.is_null() {
                hmod = LoadLibraryW(name.as_ptr());
            }
            if hmod.is_null() {
                return None;
            }
            let p = GetProcAddress(hmod, b"Shell_NotifyIconW\0".as_ptr());
            if p.is_null() {
                None
            } else {
                Some(core::mem::transmute::<*mut c_void, ShellNotifyIconFn>(p))
            }
        });
        match func {
            Some(f) => f(dw_message, lp_data) != 0,
            None => false,
        }
    }
}

// 5. RAII GDI/Icon Handle Guards

#[cfg(windows)]
macro_rules! define_scoped_gdi {
    ($name:ident, $free_fn:path) => {
        pub struct $name(pub Handle);
        unsafe impl Send for $name {}
        impl Default for $name {
            fn default() -> Self {
                Self(ptr::null_mut())
            }
        }
        impl $name {
            #[inline]
            pub const fn new(h: Handle) -> Self {
                Self(h)
            }
            #[inline]
            pub fn get(&self) -> Handle {
                self.0
            }
            #[inline]
            pub fn is_valid(&self) -> bool {
                !self.0.is_null()
            }
            #[inline]
            pub fn reset(&mut self, next: Handle) {
                if !self.0.is_null() {
                    unsafe {
                        let _ = $free_fn(self.0);
                    }
                }
                self.0 = next;
            }
            #[inline]
            pub fn release(&mut self) -> Handle {
                let h = self.0;
                self.0 = ptr::null_mut();
                h
            }
        }
        impl Drop for $name {
            fn drop(&mut self) {
                self.reset(ptr::null_mut());
            }
        }
    };
}

#[cfg(windows)]
define_scoped_gdi!(ScopedHBitmap, w32::DeleteObject);
#[cfg(windows)]
define_scoped_gdi!(ScopedHFont, w32::DeleteObject);
#[cfg(windows)]
define_scoped_gdi!(ScopedHBrush, w32::DeleteObject);
#[cfg(windows)]
define_scoped_gdi!(ScopedHPen, w32::DeleteObject);
#[cfg(windows)]
define_scoped_gdi!(ScopedHRgn, w32::DeleteObject);
#[cfg(windows)]
define_scoped_gdi!(ScopedHIcon, w32::DestroyIcon);
#[cfg(windows)]
define_scoped_gdi!(ScopedHDC, w32::DeleteDC);

// 6. EDK Fast-Path Container Reflection (`'EDKR'`, 0 Parent Subclasses!)

#[cfg(windows)]
struct ReflectFrame {
    target: usize,
    reflected_msg: u32,
    child_handled: bool,
    prev: *mut ReflectFrame,
}

#[cfg(windows)]
struct ForwardFrame {
    child: usize,
    msg: u32,
    prev: *mut ForwardFrame,
}

#[cfg(windows)]
thread_local! {
    static CURRENT_REFLECT_FRAME: Cell<*mut ReflectFrame> = const { Cell::new(ptr::null_mut()) };
    static CURRENT_FORWARD_FRAME: Cell<*mut ForwardFrame> = const { Cell::new(ptr::null_mut()) };
}

#[cfg(windows)]
fn is_forwarding_to_initial_parent(h_child: Handle, msg: u32) -> bool {
    let target = h_child as usize;
    CURRENT_FORWARD_FRAME.with(|cell| {
        let mut cur = cell.get();
        while !cur.is_null() {
            unsafe {
                if (*cur).child == target && (*cur).msg == msg {
                    return true;
                }
                cur = (*cur).prev;
            }
        }
        false
    })
}

/// Marks the currently executing reflected message on `hwnd` as explicitly handled by the child
/// (even if its returned `LRESULT` is `0`).
#[cfg(windows)]
pub fn mark_reflected_handled(hwnd: Handle, msg: u32) {
    CURRENT_REFLECT_FRAME.with(|cell| {
        let cur = cell.get();
        if !cur.is_null() {
            unsafe {
                if (*cur).target == (hwnd as usize) && (*cur).reflected_msg == msg {
                    (*cur).child_handled = true;
                }
            }
        }
    });
}

#[cfg(windows)]
unsafe fn resolve_reflect_target(
    h_container: Handle,
    msg: u32,
    _wparam: usize,
    lparam: isize,
) -> Handle {
    match msg {
        w32::WM_COMMAND => {
            if lparam != 0 {
                lparam as Handle
            } else {
                ptr::null_mut()
            }
        }
        w32::WM_NOTIFY => {
            if lparam == 0 {
                ptr::null_mut()
            } else {
                (*(lparam as *const w32::NMHDR)).hwnd_from
            }
        }
        w32::WM_CTLCOLORMSGBOX
        | w32::WM_CTLCOLOREDIT
        | w32::WM_CTLCOLORLISTBOX
        | w32::WM_CTLCOLORBTN
        | w32::WM_CTLCOLORDLG
        | w32::WM_CTLCOLORSCROLLBAR
        | w32::WM_CTLCOLORSTATIC => lparam as Handle,
        w32::WM_DRAWITEM => {
            if lparam == 0 {
                ptr::null_mut()
            } else {
                let dis = &*(lparam as *const w32::DRAWITEMSTRUCT);
                if dis.ctl_type == w32::ODT_MENU {
                    ptr::null_mut()
                } else {
                    dis.hwnd_item
                }
            }
        }
        w32::WM_MEASUREITEM => {
            if lparam == 0 {
                ptr::null_mut()
            } else {
                let mis = &*(lparam as *const w32::MEASUREITEMSTRUCT);
                if mis.ctl_type == w32::ODT_MENU {
                    ptr::null_mut()
                } else {
                    w32::GetDlgItem(h_container, mis.ctl_id as i32)
                }
            }
        }
        w32::WM_COMPAREITEM => {
            if lparam == 0 {
                ptr::null_mut()
            } else {
                (*(lparam as *const w32::COMPAREITEMSTRUCT)).hwnd_item
            }
        }
        w32::WM_DELETEITEM => {
            if lparam == 0 {
                ptr::null_mut()
            } else {
                (*(lparam as *const w32::DELETEITEMSTRUCT)).hwnd_item
            }
        }
        w32::WM_HSCROLL | w32::WM_VSCROLL => {
            if lparam != 0 {
                lparam as Handle
            } else {
                ptr::null_mut()
            }
        }
        _ => ptr::null_mut(),
    }
}

/// Fast-Path container reflection handler for `窗口` (and any future container control).
/// Answers `WM_EDK_QUERY_REFLECT` with `'EDKR'` (`EDK_REFLECT_MAGIC`) and reflects
/// `WM_COMMAND`, `WM_NOTIFY`, `WM_CTLCOLOR*`, `WM_DRAWITEM`, `WM_MEASUREITEM`, `WM_H/VSCROLL`
/// directly to the child control as `WM_EDK_REFLECT_BASE + msg`.
#[cfg(windows)]
pub unsafe fn handle_container_reflect(
    h_container: Handle,
    msg: u32,
    wparam: usize,
    lparam: isize,
) -> Option<isize> {
    if msg == WM_EDK_QUERY_REFLECT {
        return Some(EDK_REFLECT_MAGIC);
    }
    let h_child = resolve_reflect_target(h_container, msg, wparam, lparam);
    if h_child.is_null() || h_child == h_container || w32::IsWindow(h_child) == 0 {
        return None;
    }
    if is_forwarding_to_initial_parent(h_child, msg) {
        return None;
    }
    let rmsg = reflect_msg(msg);
    let mut frame = ReflectFrame {
        target: h_child as usize,
        reflected_msg: rmsg,
        child_handled: false,
        prev: ptr::null_mut(),
    };
    CURRENT_REFLECT_FRAME.with(|cell| {
        frame.prev = cell.get();
        cell.set(&mut frame as *mut ReflectFrame);
    });
    let lr = w32::SendMessageW(h_child, rmsg, wparam, lparam);
    CURRENT_REFLECT_FRAME.with(|cell| {
        cell.set(frame.prev);
    });
    let is_ctlcolor = msg >= w32::WM_CTLCOLORMSGBOX && msg <= w32::WM_CTLCOLORSTATIC;
    if is_ctlcolor {
        if lr != 0 {
            Some(lr)
        } else {
            None
        }
    } else if frame.child_handled || lr != 0 {
        Some(lr)
    } else {
        // Unified runtime SetParent fallback: if a child control (e.g. a classic Win32 or
        // third-party FNE that subclassed its creation parent without `rebind_parent`) was
        // reparented into this container after creation, forward unhandled child notifications
        // back to its recorded `initial_parent` so parent-subclass handlers still fire.
        let orig_parent = crate::runtime::ui_host::initial_parent_of_hwnd(h_child);
        if !orig_parent.is_null()
            && orig_parent != h_container
            && w32::IsWindow(orig_parent) != 0
        {
            struct ForwardGuard(*mut ForwardFrame);
            impl Drop for ForwardGuard {
                fn drop(&mut self) {
                    CURRENT_FORWARD_FRAME.with(|cell| cell.set(self.0));
                }
            }
            let mut fframe = ForwardFrame {
                child: h_child as usize,
                msg,
                prev: ptr::null_mut(),
            };
            let _guard = CURRENT_FORWARD_FRAME.with(|cell| {
                fframe.prev = cell.get();
                cell.set(&mut fframe as *mut ForwardFrame);
                ForwardGuard(fframe.prev)
            });
            let flr = w32::SendMessageW(orig_parent, msg, wparam, lparam);
            if flr != 0 {
                return Some(flr);
            }
        }
        None
    }
}

// 7. Pure-Win32 Window / Style / Font / Color / Image / Icon / Region Helpers

#[cfg(windows)]
pub fn current_hmodule() -> Handle {
    unsafe { edk::ui::win32::current_module_from_addr(current_hmodule as *const c_void) }
}

#[cfg(windows)]
pub fn ensure_common_controls() {
    let icex = w32::INITCOMMONCONTROLSEX {
        dw_size: size_of::<w32::INITCOMMONCONTROLSEX>() as u32,
        dw_icc: w32::ICC_WIN95_CLASSES
            | w32::ICC_STANDARD_CLASSES
            | w32::ICC_UPDOWN_CLASS
            | w32::ICC_DATE_CLASSES
            | w32::ICC_TAB_CLASSES
            | w32::ICC_PROGRESS_CLASS
            | w32::ICC_BAR_CLASSES
            | w32::ICC_LISTVIEW_CLASSES
            | w32::ICC_TREEVIEW_CLASSES,
    };
    unsafe {
        let _ = w32::InitCommonControlsEx(&icex);
    }
}

#[cfg(windows)]
fn registered_classes() -> &'static Mutex<HashSet<String>> {
    static SET: OnceLock<Mutex<HashSet<String>>> = OnceLock::new();
    SET.get_or_init(|| Mutex::new(HashSet::new()))
}

#[cfg(windows)]
pub fn ensure_window_class_registered(class_name: &str, style: u32, hbr_bg: Handle) -> bool {
    let mut set = registered_classes().lock().unwrap_or_else(|e| e.into_inner());
    if set.contains(class_name) {
        return true;
    }
    let wname = edk::ui::to_wide_nul(class_name);
    let hinst = current_hmodule();
    let wc = w32::WNDCLASSEXW {
        cb_size: size_of::<w32::WNDCLASSEXW>() as u32,
        style,
        lpfn_wnd_proc: Some(w32::DefWindowProcW),
        cb_cls_extra: 0,
        cb_wnd_extra: 0,
        h_instance: hinst,
        h_icon: ptr::null_mut(),
        h_cursor: unsafe { w32::LoadCursorW(ptr::null_mut(), edk::ui::win32::IDC_ARROW_ID as *const u16) },
        hbr_background: hbr_bg,
        lpsz_menu_name: ptr::null(),
        lpsz_class_name: wname.as_ptr(),
        h_icon_sm: ptr::null_mut(),
    };
    let atom = unsafe { w32::RegisterClassExW(&wc) };
    let ok = atom != 0 || unsafe { w32::GetLastError() } == edk::ui::win32::ERROR_CLASS_ALREADY_EXISTS;
    if ok {
        set.insert(class_name.to_owned());
    }
    ok
}

#[cfg(windows)]
#[allow(clippy::too_many_arguments)]
pub unsafe fn create_window_utf8(
    ex_style: u32,
    class_name: &str,
    title: &str,
    style: u32,
    x: i32,
    y: i32,
    cx: i32,
    cy: i32,
    parent: Handle,
    menu_or_id: Handle,
) -> Handle {
    let wcls = edk::ui::to_wide_nul(class_name);
    let wtitle = edk::ui::to_wide_nul(title);
    w32::CreateWindowExW(
        ex_style,
        wcls.as_ptr(),
        wtitle.as_ptr(),
        style,
        x,
        y,
        cx,
        cy,
        parent,
        menu_or_id,
        current_hmodule(),
        ptr::null_mut(),
    )
}

#[cfg(windows)]
#[inline]
pub unsafe fn get_window_style(hwnd: Handle) -> u32 {
    if hwnd.is_null() || w32::IsWindow(hwnd) == 0 {
        return 0;
    }
    w32::get_window_long_ptr(hwnd, w32::GWL_STYLE) as u32
}

#[cfg(windows)]
#[inline]
pub unsafe fn get_window_ex_style(hwnd: Handle) -> u32 {
    if hwnd.is_null() || w32::IsWindow(hwnd) == 0 {
        return 0;
    }
    w32::get_window_long_ptr(hwnd, w32::GWL_EXSTYLE) as u32
}

#[cfg(windows)]
pub unsafe fn modify_window_style(
    hwnd: Handle,
    gwl_index: i32,
    remove_bits: u32,
    add_bits: u32,
    swp_flags: u32,
) -> bool {
    if hwnd.is_null() || w32::IsWindow(hwnd) == 0 {
        return false;
    }
    let old_style = w32::get_window_long_ptr(hwnd, gwl_index) as u32;
    let new_style = (old_style & !remove_bits) | add_bits;
    if new_style == old_style {
        return false;
    }
    w32::set_window_long_ptr(hwnd, gwl_index, new_style as isize);
    if swp_flags != 0 {
        w32::SetWindowPos(
            hwnd,
            ptr::null_mut(),
            0,
            0,
            0,
            0,
            w32::SWP_NOSIZE | w32::SWP_NOMOVE | w32::SWP_NOZORDER | w32::SWP_NOACTIVATE | swp_flags,
        );
    }
    true
}

#[cfg(windows)]
#[inline]
pub unsafe fn modify_style(hwnd: Handle, remove_bits: u32, add_bits: u32, swp_flags: u32) -> bool {
    modify_window_style(hwnd, w32::GWL_STYLE, remove_bits, add_bits, swp_flags)
}

#[cfg(windows)]
#[inline]
pub unsafe fn modify_ex_style(
    hwnd: Handle,
    remove_bits: u32,
    add_bits: u32,
    swp_flags: u32,
) -> bool {
    modify_window_style(hwnd, w32::GWL_EXSTYLE, remove_bits, add_bits, swp_flags)
}

/// Applies standard Easy Language control border (`0=无, 1=凹入, 2=凸出, 3=浅凹入, 4=镜框, 5=单线`).
#[cfg(windows)]
pub unsafe fn apply_control_border(hwnd: Handle, border_type: i32) {
    if hwnd.is_null() || w32::IsWindow(hwnd) == 0 {
        return;
    }
    let (add_style, add_ex) = match border_type {
        1 => (0u32, w32::WS_EX_CLIENTEDGE),
        2 => (0u32, w32::WS_EX_DLGMODALFRAME),
        3 => (0u32, w32::WS_EX_STATICEDGE),
        4 => (0u32, w32::WS_EX_CLIENTEDGE | w32::WS_EX_DLGMODALFRAME),
        5 => (w32::WS_BORDER, 0u32),
        _ => (0u32, 0u32),
    };
    let flags = w32::SWP_FRAMECHANGED | w32::SWP_DRAWFRAME;
    modify_ex_style(
        hwnd,
        w32::WS_EX_STATICEDGE | w32::WS_EX_CLIENTEDGE | w32::WS_EX_DLGMODALFRAME,
        add_ex,
        flags,
    );
    modify_style(hwnd, w32::WS_BORDER, add_style, flags);
}

#[cfg(windows)]
#[inline]
pub fn resolve_back_color(clr: u32) -> u32 {
    if clr == CLR_DEFAULT {
        unsafe { w32::GetSysColor(w32::COLOR_BTNFACE) }
    } else {
        clr & 0x00FF_FFFF
    }
}

#[cfg(windows)]
#[inline]
pub fn resolve_color_or_sys(clr: u32, sys_color_index: i32) -> u32 {
    if clr == CLR_DEFAULT {
        unsafe { w32::GetSysColor(sys_color_index) }
    } else {
        clr & 0x00FF_FFFF
    }
}

/// Switch to the stock font before replacing the HFONT selected by the control.
#[cfg(windows)]
pub(crate) unsafe fn apply_control_font(hwnd: w32::HWND, font: &mut ScopedHFont, bytes: &[u8]) {
    if hwnd.is_null() || w32::IsWindow(hwnd) == 0 {
        return;
    }
    let stock = w32::GetStockObject(w32::DEFAULT_GUI_FONT);
    w32::SendMessageW(hwnd, w32::WM_SETFONT, stock as usize, 0);
    font.reset(create_font_from_bytes(bytes));
    if font.is_valid() {
        w32::SendMessageW(hwnd, w32::WM_SETFONT, font.get() as usize, 1);
    }
}

/// Converts a 60-byte wire `LOGFONTA` property payload into a pure-Win32 `HFONT` (`CreateFontIndirectW`).
#[cfg(windows)]
pub fn create_font_from_bytes(font_bytes: &[u8]) -> Handle {
    if font_bytes.len() != size_of::<w32::LOGFONTA>() {
        return ptr::null_mut();
    }
    let lfa: w32::LOGFONTA = unsafe { ptr::read_unaligned(font_bytes.as_ptr() as *const w32::LOGFONTA) };
    let face_len = lfa.lfFaceName.iter().position(|&b| b == 0).unwrap_or(32);
    if face_len == 0
        && lfa.lfHeight == 0
        && lfa.lfWidth == 0
        && lfa.lfWeight == 0
        && lfa.lfItalic == 0
        && lfa.lfUnderline == 0
        && lfa.lfStrikeOut == 0
    {
        return ptr::null_mut();
    }
    let mut lfw = w32::LOGFONTW {
        lfHeight: lfa.lfHeight,
        lfWidth: lfa.lfWidth,
        lfEscapement: lfa.lfEscapement,
        lfOrientation: lfa.lfOrientation,
        lfWeight: lfa.lfWeight,
        lfItalic: lfa.lfItalic,
        lfUnderline: lfa.lfUnderline,
        lfStrikeOut: lfa.lfStrikeOut,
        lfCharSet: w32::DEFAULT_CHARSET,
        lfOutPrecision: w32::OUT_DEFAULT_PRECIS,
        lfClipPrecision: w32::CLIP_DEFAULT_PRECIS,
        lfQuality: w32::PROOF_QUALITY,
        lfPitchAndFamily: w32::DEFAULT_PITCH,
        lfFaceName: [0u16; 32],
    };
    let face_str = decode_utf8_or_gbk(&lfa.lfFaceName[..face_len]);
    let wface: Vec<u16> = face_str.encode_utf16().collect();
    let copy_n = wface.len().min(31);
    lfw.lfFaceName[..copy_n].copy_from_slice(&wface[..copy_n]);
    lfw.lfFaceName[copy_n] = 0;
    unsafe { w32::CreateFontIndirectW(&lfw) }
}

/// Returns current keyboard modifier bitmask: Ctrl=1, Shift=2, Alt=4.
#[cfg(windows)]
#[inline]
pub fn current_key_modifiers() -> i32 {
    unsafe {
        let ctrl = if w32::GetKeyState(w32::VK_CONTROL) < 0 { 1 } else { 0 };
        let shift = if w32::GetKeyState(w32::VK_SHIFT) < 0 { 2 } else { 0 };
        let alt = if w32::GetKeyState(w32::VK_MENU) < 0 { 4 } else { 0 };
        ctrl | shift | alt
    }
}

/// Creates a 32-bit top-down premultiplied BGRA `HBITMAP` (`CreateDIBSection`) ready for `GdiAlphaBlend`.
#[cfg(windows)]
pub fn create_hbitmap_premul(img: &ImageRgba) -> Handle {
    if img.is_empty() {
        return ptr::null_mut();
    }
    let bmi = w32::BITMAPINFO {
        bmiHeader: w32::BITMAPINFOHEADER {
            biSize: size_of::<w32::BITMAPINFOHEADER>() as u32,
            biWidth: img.width as i32,
            biHeight: -(img.height as i32),
            biPlanes: 1,
            biBitCount: 32,
            biCompression: w32::BI_RGB,
            ..Default::default()
        },
        bmiColors: [w32::RGBQUAD::default()],
    };
    let mut bits: *mut c_void = ptr::null_mut();
    let hbmp = unsafe {
        w32::CreateDIBSection(
            ptr::null_mut(),
            &bmi,
            w32::DIB_RGB_COLORS,
            &mut bits,
            ptr::null_mut(),
            0,
        )
    };
    if hbmp.is_null() || bits.is_null() {
        if !hbmp.is_null() {
            unsafe { w32::DeleteObject(hbmp) };
        }
        return ptr::null_mut();
    }
    let total = (img.width as usize) * (img.height as usize) * 4;
    let dst = unsafe { core::slice::from_raw_parts_mut(bits as *mut u8, total) };
    image::rgba_to_bgra_premul(&img.rgba, dst);
    hbmp
}

/// Creates a 32-bit opaque flattened `HBITMAP` composited onto `bg_color` (`COLORREF`).
#[cfg(windows)]
pub fn create_hbitmap_flattened(img: &ImageRgba, bg_color: u32) -> Handle {
    let r = (bg_color & 0xFF) as u8;
    let g = ((bg_color >> 8) & 0xFF) as u8;
    let b = ((bg_color >> 16) & 0xFF) as u8;
    image::create_hbitmap_flattened(img, r, g, b)
}

/// Unified pure-GDI image painter supporting modes `0=TopLeft`, `1=Tile`, `2=CenterFit`, `3=Stretch`
/// and full per-pixel PNG alpha via dynamic `Gdi32.dll!GdiAlphaBlend`.
#[cfg(windows)]
#[allow(clippy::too_many_arguments)]
pub unsafe fn draw_image_mode(
    hdc: Handle,
    hbmp: Handle,
    img_w: i32,
    img_h: i32,
    has_alpha: bool,
    client: w32::RECT,
    dirty: Option<w32::RECT>,
    mode: i32,
    bg_color: u32,
    fill_background: bool,
) -> bool {
    if hdc.is_null() {
        return false;
    }
    let clip = dirty.unwrap_or(client);
    let cw = client.right - client.left;
    let ch = client.bottom - client.top;
    if cw <= 0 || ch <= 0 {
        return false;
    }

    let fill_rect_solid = |rc: w32::RECT| {
        if rc.right <= rc.left || rc.bottom <= rc.top {
            return;
        }
        let hbr = w32::CreateSolidBrush(bg_color);
        if !hbr.is_null() {
            w32::FillRect(hdc, &rc, hbr);
            w32::DeleteObject(hbr);
        }
    };

    if hbmp.is_null() || img_w <= 0 || img_h <= 0 {
        if fill_background {
            fill_rect_solid(clip);
        }
        return false;
    }

    let src_dc = w32::CreateCompatibleDC(hdc);
    if src_dc.is_null() {
        return false;
    }
    let old_bmp = w32::SelectObject(src_dc, hbmp);
    if old_bmp.is_null() || (old_bmp as isize) == -1 {
        w32::DeleteDC(src_dc);
        return false;
    }

    let prev_stretch = w32::SetStretchBltMode(hdc, w32::COLORONCOLOR);

    let blit = |dx: i32, dy: i32, dw: i32, dh: i32| {
        if dw <= 0 || dh <= 0 {
            return;
        }
        if has_alpha {
            if !w32::gdi_alpha_blend(hdc, dx, dy, dw, dh, src_dc, 0, 0, img_w, img_h, 255) {
                w32::StretchBlt(hdc, dx, dy, dw, dh, src_dc, 0, 0, img_w, img_h, w32::SRCCOPY);
            }
        } else if dw == img_w && dh == img_h {
            w32::BitBlt(hdc, dx, dy, dw, dh, src_dc, 0, 0, w32::SRCCOPY);
        } else {
            w32::StretchBlt(hdc, dx, dy, dw, dh, src_dc, 0, 0, img_w, img_h, w32::SRCCOPY);
        }
    };

    if fill_background && has_alpha {
        fill_rect_solid(clip);
    }

    let fill_outside = |dx: i32, dy: i32, dw: i32, dh: i32| {
        if !fill_background || has_alpha {
            return;
        }
        let bg_rgn = w32::CreateRectRgnIndirect(&clip);
        let img_rgn = w32::CreateRectRgn(dx, dy, dx + dw, dy + dh);
        if !bg_rgn.is_null() && !img_rgn.is_null() {
            w32::CombineRgn(bg_rgn, bg_rgn, img_rgn, w32::RGN_DIFF);
            let hbr = w32::CreateSolidBrush(bg_color);
            if !hbr.is_null() {
                w32::FillRgn(hdc, bg_rgn, hbr);
                w32::DeleteObject(hbr);
            }
        }
        if !img_rgn.is_null() {
            w32::DeleteObject(img_rgn);
        }
        if !bg_rgn.is_null() {
            w32::DeleteObject(bg_rgn);
        }
    };

    match mode {
        1 => {
            // Tile
            let start_x = client.left + (0.max(clip.left - client.left) / img_w) * img_w;
            let start_y = client.top + (0.max(clip.top - client.top) / img_h) * img_h;
            let end_x = client.right.min(clip.right);
            let end_y = client.bottom.min(clip.bottom);
            let mut y = start_y;
            while y < end_y {
                let mut x = start_x;
                while x < end_x {
                    blit(x, y, img_w, img_h);
                    x += img_w;
                }
                y += img_h;
            }
        }
        2 => {
            // CenterFit (aspect-preserving, no upscale)
            let sx = (cw as f64) / (img_w as f64);
            let sy = (ch as f64) / (img_h as f64);
            let scale = 1.0_f64.min(sx.min(sy));
            let dw = 1.max(((img_w as f64) * scale).floor() as i32);
            let dh = 1.max(((img_h as f64) * scale).floor() as i32);
            let dx = client.left + (cw - dw) / 2;
            let dy = client.top + (ch - dh) / 2;
            blit(dx, dy, dw, dh);
            fill_outside(dx, dy, dw, dh);
        }
        3 => {
            // Stretch
            blit(client.left, client.top, cw, ch);
        }
        _ => {
            // 0 = TopLeft
            blit(client.left, client.top, img_w, img_h);
            fill_outside(client.left, client.top, img_w, img_h);
        }
    }

    w32::SetStretchBltMode(hdc, prev_stretch);
    w32::SelectObject(src_dc, old_bmp);
    w32::DeleteDC(src_dc);
    true
}

/// Converts a decoded `ImageRgba` into a Win32 `HICON` (or `HCURSOR` when `as_cursor == true`).
#[cfg(windows)]
pub fn create_hicon_from_rgba(img: &ImageRgba, as_cursor: bool) -> Handle {
    if img.is_empty() || img.width > 1024 || img.height > 1024 {
        return ptr::null_mut();
    }
    let w = img.width as usize;
    let h = img.height as usize;

    let bmi = w32::BITMAPINFO {
        bmiHeader: w32::BITMAPINFOHEADER {
            biSize: size_of::<w32::BITMAPINFOHEADER>() as u32,
            biWidth: img.width as i32,
            biHeight: -(img.height as i32),
            biPlanes: 1,
            biBitCount: 32,
            biCompression: w32::BI_RGB,
            ..Default::default()
        },
        bmiColors: [w32::RGBQUAD::default()],
    };
    let mut color_bits: *mut c_void = ptr::null_mut();
    let h_color = unsafe {
        w32::CreateDIBSection(
            ptr::null_mut(),
            &bmi,
            w32::DIB_RGB_COLORS,
            &mut color_bits,
            ptr::null_mut(),
            0,
        )
    };
    if h_color.is_null() || color_bits.is_null() {
        if !h_color.is_null() {
            unsafe { w32::DeleteObject(h_color) };
        }
        return ptr::null_mut();
    }

    // CreateIconIndirect expects straight (un-premultiplied) BGRA.
    let dst = unsafe { core::slice::from_raw_parts_mut(color_bits as *mut u8, w * h * 4) };
    for (s, d) in img.rgba.chunks_exact(4).zip(dst.chunks_exact_mut(4)) {
        d[0] = s[2];
        d[1] = s[1];
        d[2] = s[0];
        d[3] = s[3];
    }

    let mask_stride = ((w + 15) / 16) * 2;
    let mut mask_bits = vec![0u8; mask_stride * h];
    for y in 0..h {
        let mrow = &mut mask_bits[y * mask_stride..(y + 1) * mask_stride];
        let srow = &img.rgba[y * w * 4..(y + 1) * w * 4];
        for x in 0..w {
            if srow[x * 4 + 3] == 0 {
                mrow[x >> 3] |= 0x80u8 >> (x & 7);
            }
        }
    }
    let h_mask = unsafe {
        w32::CreateBitmap(
            w as i32,
            h as i32,
            1,
            1,
            mask_bits.as_ptr() as *const c_void,
        )
    };
    if h_mask.is_null() {
        unsafe { w32::DeleteObject(h_color) };
        return ptr::null_mut();
    }

    let ii = w32::ICONINFO {
        fIcon: if as_cursor { 0 } else { 1 },
        xHotspot: if as_cursor { img.hotspot_x as u32 } else { 0 },
        yHotspot: if as_cursor { img.hotspot_y as u32 } else { 0 },
        hbmMask: h_mask,
        hbmColor: h_color,
    };
    let h_icon = unsafe { w32::CreateIconIndirect(&ii) };
    unsafe {
        w32::DeleteObject(h_mask);
        w32::DeleteObject(h_color);
    }
    h_icon
}

/// Decodes ICO/CUR (fast path via `CreateIconFromResourceEx`) or PNG/BMP/JPG/GIF/PCX into an `HICON`.
#[cfg(windows)]
pub fn create_hicon_from_bytes(data: &[u8], desired_size: i32) -> Handle {
    if data.is_empty() {
        return ptr::null_mut();
    }
    let fmt = image::sniff_format(data);
    if matches!(fmt, ImageFormat::Ico | ImageFormat::Cur) && data.len() >= 22 {
        let count = u16::from_le_bytes([data[4], data[5]]) as usize;
        if count > 0 && data.len() >= 6 + count * 16 {
            let target = if desired_size > 0 { desired_size } else { 32 };
            let mut best_idx: Option<usize> = None;
            let mut best_score = i32::MAX;
            for i in 0..count {
                let e = &data[6 + i * 16..6 + (i + 1) * 16];
                let bytes = u32::from_le_bytes([e[8], e[9], e[10], e[11]]) as usize;
                let off = u32::from_le_bytes([e[12], e[13], e[14], e[15]]) as usize;
                if bytes < 8 || off > data.len() || bytes > data.len() - off {
                    continue;
                }
                let ew = if e[0] == 0 { 256 } else { e[0] as i32 };
                let eh = if e[1] == 0 { 256 } else { e[1] as i32 };
                let score = (ew - target).abs() + (eh - target).abs();
                if score < best_score {
                    best_score = score;
                    best_idx = Some(i);
                }
            }
            if let Some(idx) = best_idx {
                let be = &data[6 + idx * 16..6 + (idx + 1) * 16];
                let bytes = u32::from_le_bytes([be[8], be[9], be[10], be[11]]);
                let off = u32::from_le_bytes([be[12], be[13], be[14], be[15]]) as usize;
                let h = unsafe {
                    w32::CreateIconFromResourceEx(
                        data.as_ptr().add(off) as *mut u8,
                        bytes,
                        1,
                        0x0003_0000,
                        target,
                        target,
                        w32::LR_DEFAULTCOLOR,
                    )
                };
                if !h.is_null() {
                    return h;
                }
            }
        }
    }
    if let Some(img) = image::decode(data, desired_size) {
        return create_hicon_from_rgba(&img, false);
    }
    ptr::null_mut()
}

/// Converts an `ImageRgba` into an `HRGN` using batched `ExtCreateRegion` (for `置外形图片`).
#[cfg(windows)]
pub fn create_region_from_image(img: &ImageRgba, transparent_key: u32) -> Handle {
    if img.is_empty() {
        return ptr::null_mut();
    }
    let w = img.width as i32;
    let h = img.height as i32;
    let use_key = transparent_key != CLR_INVALID && transparent_key != CLR_DEFAULT;
    let kr = (transparent_key & 0xFF) as u8;
    let kg = ((transparent_key >> 8) & 0xFF) as u8;
    let kb = ((transparent_key >> 16) & 0xFF) as u8;

    #[repr(C)]
    struct RgnBatch {
        hdr: w32::RGNDATAHEADER,
        runs: [w32::RECT; 2000],
    }

    let flush = |accum: &mut Handle, batch: &mut RgnBatch| -> bool {
        if batch.hdr.nCount == 0 {
            return true;
        }
        batch.hdr.nRgnSize = batch.hdr.nCount * (size_of::<w32::RECT>() as u32);
        let total = (size_of::<w32::RGNDATAHEADER>() as u32) + batch.hdr.nRgnSize;
        let part = unsafe {
            w32::ExtCreateRegion(
                ptr::null(),
                total,
                (batch as *const RgnBatch) as *const u8,
            )
        };
        batch.hdr.nCount = 0;
        if part.is_null() {
            return false;
        }
        if accum.is_null() {
            *accum = part;
            return true;
        }
        let res = unsafe { w32::CombineRgn(*accum, *accum, part, w32::RGN_OR) };
        unsafe { w32::DeleteObject(part) };
        res != w32::RGN_ERROR
    };

    let is_transparent = |px: &[u8]| -> bool {
        if px[3] == 0 {
            return true;
        }
        use_key && px[0] == kr && px[1] == kg && px[2] == kb
    };

    let mut batch = Box::new(RgnBatch {
        hdr: w32::RGNDATAHEADER {
            dwSize: size_of::<w32::RGNDATAHEADER>() as u32,
            iType: w32::RDH_RECTANGLES,
            nCount: 0,
            nRgnSize: 0,
            rcBound: w32::RECT::default(),
        },
        runs: [w32::RECT::default(); 2000],
    });
    let mut result: Handle = ptr::null_mut();

    for y in 0..h {
        let row = &img.rgba[(y as usize) * (w as usize) * 4..((y + 1) as usize) * (w as usize) * 4];
        let mut x = 0i32;
        while x < w {
            while x < w && is_transparent(&row[(x as usize) * 4..(x as usize) * 4 + 4]) {
                x += 1;
            }
            if x >= w {
                break;
            }
            let left = x;
            x += 1;
            while x < w && !is_transparent(&row[(x as usize) * 4..(x as usize) * 4 + 4]) {
                x += 1;
            }
            let run = w32::RECT {
                left,
                top: y,
                right: x,
                bottom: y + 1,
            };
            if batch.hdr.nCount == 0 {
                batch.hdr.rcBound = run;
            } else {
                unsafe {
                    let mut bound = batch.hdr.rcBound;
                    w32::UnionRect(&mut bound, &bound, &run);
                    batch.hdr.rcBound = bound;
                }
            }
            let idx = batch.hdr.nCount as usize;
            batch.runs[idx] = run;
            batch.hdr.nCount += 1;
            if batch.hdr.nCount == 2000 && !flush(&mut result, &mut batch) {
                if !result.is_null() {
                    unsafe { w32::DeleteObject(result) };
                }
                return ptr::null_mut();
            }
        }
    }

    if !flush(&mut result, &mut batch) {
        if !result.is_null() {
            unsafe { w32::DeleteObject(result) };
        }
        return ptr::null_mut();
    }
    if result.is_null() {
        unsafe { w32::CreateRectRgn(0, 0, 0, 0) }
    } else {
        result
    }
}

// 8. Hidden `_EL_HideOwner` Owner Window (`ShowInTaskBar == 0`)

#[cfg(windows)]
fn hide_owner_slot() -> &'static Mutex<usize> {
    static OWNER: OnceLock<Mutex<usize>> = OnceLock::new();
    OWNER.get_or_init(|| Mutex::new(0))
}

#[cfg(windows)]
pub fn ensure_hide_owner_window() -> Handle {
    let mut guard = hide_owner_slot().lock().unwrap_or_else(|e| e.into_inner());
    let cur = *guard as Handle;
    if !cur.is_null() && unsafe { w32::IsWindow(cur) } != 0 {
        return cur;
    }
    ensure_window_class_registered("_EL_HideOwner", 0, ptr::null_mut());
    let hwnd = unsafe {
        create_window_utf8(
            w32::WS_EX_TOOLWINDOW,
            "_EL_HideOwner",
            "",
            w32::WS_POPUP,
            0,
            0,
            0,
            0,
            ptr::null_mut(),
            ptr::null_mut(),
        )
    };
    *guard = hwnd as usize;
    hwnd
}

#[cfg(windows)]
pub fn destroy_hide_owner_window() {
    let hwnd = {
        let mut guard = hide_owner_slot().lock().unwrap_or_else(|e| e.into_inner());
        let h = *guard as Handle;
        *guard = 0;
        h
    };
    if !hwnd.is_null() && unsafe { w32::IsWindow(hwnd) } != 0 {
        unsafe { w32::DestroyWindow(hwnd) };
    }
}

/// Helper reading an integer/pointer Win32 message parameter from `MDataInf`.
pub fn read_msg_param(args: &[MDataInf], index: usize) -> usize {
    let Some(slot) = value::arg_at(args, index) else {
        return 0;
    };
    let val = slot.value;
    unsafe {
        match slot.dt_data_type {
            edk::abi::SDT_NULL => 0,
            edk::abi::SDT_PTR | edk::abi::SDT_INT_PTR => val.uintptr_val,
            edk::abi::SDT_INT64 | edk::abi::SDT_UINT64 => val.uint64_val as usize,
            _ => (value::read_i32(&slot) as isize) as usize,
        }
    }
}

/// Extracts `DataType` helper for `krnln` UI commands.
#[inline]
pub fn is_numeric_handle_type(dt: DataType) -> bool {
    matches!(
        dt,
        edk::abi::SDT_INT | edk::abi::SDT_INT_PTR | edk::abi::SDT_PTR | edk::abi::SDT_UINT32
    )
}

#[cfg(test)]
mod runtime_text_tests {
    use super::*;

    #[test]
    fn decode_runtime_text_keeps_utf8_regardless_of_process_acp() {
        assert_eq!(decode_runtime_text(b""), "");
        assert_eq!(decode_runtime_text("你好，世界😀".as_bytes()), "你好，世界😀");
        assert_eq!(decode_runtime_text("数独计算器 - 提示".as_bytes()), "数独计算器 - 提示");
        // Legacy invalid-UTF-8 GBK bytes still fall back cleanly instead of garbling.
        assert_eq!(decode_runtime_text(b"\xD6\xD0\xCE\xC4"), "中文");
    }

    #[cfg(windows)]
    #[test]
    fn create_font_from_bytes_rejects_all_zero_logfont_and_accepts_valid() {
        assert!(create_font_from_bytes(&[]).is_null());
        assert!(create_font_from_bytes(&[0u8; 60]).is_null());

        let mut lfa: w32::LOGFONTA = unsafe { core::mem::zeroed() };
        lfa.lfHeight = -12;
        lfa.lfWeight = 400;
        for (dst, &src) in lfa.lfFaceName.iter_mut().zip(b"SimSun".iter()) {
            *dst = src;
        }
        let raw = unsafe {
            core::slice::from_raw_parts(
                (&lfa as *const w32::LOGFONTA) as *const u8,
                size_of::<w32::LOGFONTA>(),
            )
        };
        let hf = create_font_from_bytes(raw);
        assert!(!hf.is_null());
        unsafe { w32::DeleteObject(hf) };
    }
}
