//! Binary property stream serialization (`PropReader` & `PropWriter`) matching
//! Easy Language `.e` / `krnln_next` conventions, plus Win32 `HGLOBAL` and
//! `ITF_LANG_CNV` string-conversion helpers.

use core::ffi::c_char;
#[cfg(windows)]
use core::ptr;
use core::slice;

#[cfg(windows)]
use edk_abi::Handle;
use edk_abi::{Byte, PfnCnv};

/// Binary property reader matching `krnln_next::ui::PropReader`.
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

    /// Constructs a reader from a raw `CreateUnit` / `LangCnv` `(pAllData, nAllDataSize)` pair.
    ///
    /// # Safety
    /// If `ptr` is non-null and `size > 0`, `ptr` must be valid for `size as usize` bytes for `'a`.
    #[inline]
    pub unsafe fn from_raw(ptr: *const Byte, size: i32) -> Self {
        if ptr.is_null() || size <= 0 {
            Self::new(&[])
        } else {
            Self::new(slice::from_raw_parts(ptr, size as usize))
        }
    }

    #[inline]
    pub fn ok(&self) -> bool {
        self.ok
    }

    #[inline]
    pub fn remaining(&self) -> usize {
        self.data.len().saturating_sub(self.pos)
    }

    pub fn read_bytes(&mut self, len: usize) -> Option<&'a [u8]> {
        if !self.ok || self.remaining() < len {
            self.ok = false;
            return None;
        }
        let s = &self.data[self.pos..self.pos + len];
        self.pos += len;
        Some(s)
    }

    pub fn read_u8(&mut self) -> Option<u8> {
        let s = self.read_bytes(1)?;
        Some(s[0])
    }

    pub fn read_u16(&mut self) -> Option<u16> {
        let s = self.read_bytes(2)?;
        Some(u16::from_le_bytes([s[0], s[1]]))
    }

    pub fn read_i16(&mut self) -> Option<i16> {
        self.read_u16().map(|v| v as i16)
    }

    pub fn read_u32(&mut self) -> Option<u32> {
        let s = self.read_bytes(4)?;
        Some(u32::from_le_bytes([s[0], s[1], s[2], s[3]]))
    }

    pub fn read_i32(&mut self) -> Option<i32> {
        self.read_u32().map(|v| v as i32)
    }

    pub fn read_f64(&mut self) -> Option<f64> {
        let s = self.read_bytes(8)?;
        let mut arr = [0u8; 8];
        arr.copy_from_slice(s);
        Some(f64::from_le_bytes(arr))
    }

    /// Reads a length-prefixed binary blob (`u32 byte_len` + raw bytes).
    pub fn read_blob(&mut self) -> Option<&'a [u8]> {
        let len = self.read_u32()? as usize;
        self.read_bytes(len)
    }

    /// Reads an `i32` length-prefixed UTF-8 string (matching MFC `SerializeCString` / `krnln_next`).
    pub fn read_utf8_string(&mut self) -> Option<String> {
        let len = self.read_i32()?;
        if len < 0 {
            self.ok = false;
            return None;
        }
        let bytes = self.read_bytes(len as usize)?;
        Some(String::from_utf8_lossy(bytes).into_owned())
    }
}

/// Binary property writer matching `krnln_next::ui::PropWriter`.
#[derive(Clone, Debug, Default)]
pub struct PropWriter {
    buf: Vec<u8>,
}

impl PropWriter {
    #[inline]
    pub fn new() -> Self {
        Self { buf: Vec::new() }
    }

    #[inline]
    pub fn with_capacity(cap: usize) -> Self {
        Self {
            buf: Vec::with_capacity(cap),
        }
    }

    #[inline]
    pub fn write_u8(&mut self, v: u8) {
        self.buf.push(v);
    }

    #[inline]
    pub fn write_u16(&mut self, v: u16) {
        self.buf.extend_from_slice(&v.to_le_bytes());
    }

    #[inline]
    pub fn write_i16(&mut self, v: i16) {
        self.write_u16(v as u16);
    }

    #[inline]
    pub fn write_u32(&mut self, v: u32) {
        self.buf.extend_from_slice(&v.to_le_bytes());
    }

    #[inline]
    pub fn write_i32(&mut self, v: i32) {
        self.write_u32(v as u32);
    }

    #[inline]
    pub fn write_f64(&mut self, v: f64) {
        self.buf.extend_from_slice(&v.to_le_bytes());
    }

    #[inline]
    pub fn write_bytes(&mut self, bytes: &[u8]) {
        self.buf.extend_from_slice(bytes);
    }

    /// Writes a length-prefixed binary blob (`u32 byte_len` + raw bytes).
    #[inline]
    pub fn write_blob(&mut self, bytes: &[u8]) {
        self.write_u32(bytes.len() as u32);
        self.buf.extend_from_slice(bytes);
    }

    /// Writes an `i32` length-prefixed UTF-8 string.
    #[inline]
    pub fn write_utf8_string(&mut self, s: &str) {
        let bytes = s.as_bytes();
        self.write_i32(bytes.len() as i32);
        self.buf.extend_from_slice(bytes);
    }

    #[inline]
    pub fn as_slice(&self) -> &[u8] {
        &self.buf
    }

    #[inline]
    pub fn into_vec(self) -> Vec<u8> {
        self.buf
    }

    /// Allocates a `GMEM_MOVEABLE` Win32 `HGLOBAL` containing the serialized property bytes.
    /// The caller (IDE / runtime) takes ownership and frees it via `GlobalFree`.
    #[cfg(windows)]
    pub fn to_hglobal(&self) -> Handle {
        bytes_to_hglobal(&self.buf)
    }
}

/// Copies `data` into a freshly allocated Win32 `GMEM_MOVEABLE` `HGLOBAL`.
#[cfg(windows)]
pub fn bytes_to_hglobal(data: &[u8]) -> Handle {
    use crate::ui::win32;
    let alloc_len = data.len().max(1);
    unsafe {
        let h = win32::GlobalAlloc(win32::GMEM_MOVEABLE | win32::GMEM_ZEROINIT, alloc_len);
        if h.is_null() {
            return ptr::null_mut();
        }
        let locked = win32::GlobalLock(h) as *mut u8;
        if locked.is_null() {
            win32::GlobalFree(h);
            return ptr::null_mut();
        }
        if !data.is_empty() {
            ptr::copy_nonoverlapping(data.as_ptr(), locked, data.len());
        }
        win32::GlobalUnlock(h);
        h
    }
}

/// Applies an Easy Language `ITF_LANG_CNV` (`PFN_CNV`) callback in-place to a UTF-8 string.
///
/// The IDE's `fn_cnv` callback may rewrite `ps` in-place (potentially expanding it up to
/// 4× for encoding conversions), so we provide an ample NUL-terminated scratch buffer.
pub fn lang_cnv_string(s: &mut String, fn_cnv: Option<PfnCnv>, param: isize, flags: u32) {
    let Some(cb) = fn_cnv else {
        return;
    };
    let bytes = s.as_bytes();
    let cap = bytes.len().saturating_mul(4).saturating_add(256);
    let mut buf = vec![0u8; cap];
    buf[..bytes.len()].copy_from_slice(bytes);
    buf[bytes.len()] = 0;
    unsafe {
        cb(buf.as_mut_ptr() as *mut c_char, flags, param);
    }
    let nul_pos = buf.iter().position(|&b| b == 0).unwrap_or(buf.len());
    *s = String::from_utf8_lossy(&buf[..nul_pos]).into_owned();
}
