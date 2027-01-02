//! Binary property archive (`PropReader`/`PropWriter`), text decoding, event dispatch,
//! and Win32 designer archive conversion (`win32_ConvertDesignProperties`).

use core::ffi::{c_char, CStr};
#[cfg(windows)]
use core::ptr;

#[cfg(windows)]
use edk::abi::Handle;
use edk::abi::{
    notify_ptr, DataType, EventNotify, MDataInf, NotifySys, PfnCnv, UnitPropertyValue, SDT_BIN,
    SDT_TEXT,
};

use crate::runtime::legacy_text::decode_legacy_gbk;
use crate::runtime::value;

#[cfg(windows)]
use super::w32;

// Only the Win32 designer's explicit archive conversion enters this scope.
// ITF_LANG_CNV owns the component's layout, including nested string arrays.
// Its in-place text callback cannot expand GBK to UTF-8, so convert at the
// reader/writer boundary where the correct byte lengths are known.
#[cfg(all(windows, feature = "win32-provider"))]
mod design_archive {
    use core::ffi::c_char;
    use core::ptr;
    use std::cell::Cell;

    use edk::abi::{Handle, InterfaceId, PfnLangCnv};

    use super::w32;

    #[derive(Clone, Copy, PartialEq)]
    pub(super) enum Mode {
        Native,
        ReadGbk,
        WriteGbk,
        Failed,
    }
    thread_local! {
        pub(super) static MODE: Cell<Mode> = const { Cell::new(Mode::Native) };
    }

    pub(super) fn encode(text: &str) -> Option<Vec<u8>> {
        extern "system" {
            fn WideCharToMultiByte(
                page: u32,
                flags: u32,
                input: *const u16,
                len: i32,
                output: *mut u8,
                cap: i32,
                default_char: *const u8,
                lossy: *mut i32,
            ) -> i32;
        }
        const WC_NO_BEST_FIT_CHARS: u32 = 0x400;
        let wide: Vec<_> = text.encode_utf16().collect();
        let len = i32::try_from(wide.len()).ok()?;
        let cap = len.checked_mul(2)?;
        let mut bytes = vec![0u8; cap as usize];
        let mut lossy = 0;
        let n = unsafe {
            WideCharToMultiByte(
                936,
                WC_NO_BEST_FIT_CHARS,
                wide.as_ptr(),
                len,
                bytes.as_mut_ptr(),
                cap,
                ptr::null(),
                &mut lossy,
            )
        };
        if n <= 0 || lossy != 0 {
            return None;
        }
        bytes.truncate(n as usize);
        Some(bytes)
    }

    unsafe extern "system" fn keep_text(_: *mut c_char, _: u32, _: isize) {}

    /// Convert the private archive of a Win32 component, returning an owned
    /// HGLOBAL and its logical byte count. No HWND or live instance is needed.
    #[no_mangle]
    pub unsafe extern "C" fn win32_ConvertDesignProperties(
        index: i32,
        data: *mut u8,
        size: *mut i32,
        to_gbk: i32,
    ) -> Handle {
        crate::runtime::ffi_guard::guard_or_else(
            || {
                if !size.is_null() {
                    *size = 0;
                }
                ptr::null_mut()
            },
            || {
                if size.is_null() || data.is_null() || *size <= 0 {
                    return ptr::null_mut();
                }
                let types = &*crate::types::TYPES.get();
                let Some(get) = types.get(index as usize).and_then(|t| t.get_interface) else {
                    return ptr::null_mut();
                };
                let Some(raw) = get(InterfaceId::LANG_CNV) else {
                    return ptr::null_mut();
                };
                let convert: PfnLangCnv = core::mem::transmute(raw);
                let previous = MODE.replace(if to_gbk != 0 {
                    Mode::WriteGbk
                } else {
                    Mode::ReadGbk
                });
                struct ModeRestore(Option<Mode>);
                impl Drop for ModeRestore {
                    fn drop(&mut self) {
                        if let Some(prev) = self.0.take() {
                            MODE.set(prev);
                        }
                    }
                }
                let mut restore = ModeRestore(Some(previous));
                let archive = convert(data, size, Some(keep_text), 0);
                let prev = restore.0.take().unwrap_or(Mode::Native);
                if MODE.replace(prev) == Mode::Failed {
                    if !archive.is_null() {
                        w32::GlobalFree(archive);
                    }
                    *size = 0;
                    return ptr::null_mut();
                }
                archive
            },
        )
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
            w32::MultiByteToWideChar(
                code_page,
                0,
                bytes.as_ptr(),
                bytes.len() as i32,
                ptr::null_mut(),
                0,
            )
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
        cnv(
            tmp.as_mut_ptr() as *mut c_char,
            edk::abi::LangCnvFlag::NONE.raw(),
            ctx,
        );
        let cstr = CStr::from_ptr(tmp.as_ptr() as *const c_char);
        *s = cstr.to_string_lossy().into_owned();
    }
}

pub fn apply_lang_cnv_font(font_bytes: &mut [u8], convert: Option<PfnCnv>, ctx: isize) {
    // LOGFONTA is an opaque binary property. Keep its original CP936 face and padding.
    #[cfg(all(windows, feature = "win32-provider"))]
    if design_archive::MODE.get() != design_archive::Mode::Native {
        return;
    }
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
