//! RAII value marshaling (`EdkHostArg` & `EdkHostResult`) around packed
//! OpenEasy `MDataInf` slots.
//!
//! - `EdkHostArg` owns host-side backing buffers (`CString` for `SDT_TEXT`,
//!   OpenEasy-headed `Vec<u8>` for `SDT_BIN`) and materializes `MDataInf`
//!   slots safely for the duration of an EDK command invocation.
//! - `EdkHostResult` owns any host-allocated `SDT_TEXT` or `SDT_BIN` return
//!   buffer produced by an EDK support library via `NRS_MALLOC` / `NRS_MREALLOC`
//!   and unconditionally releases it via `mini_ert_notify_sys(NRS_MFREE, ...)`
//!   on `Drop` — making leaks structurally impossible.

use core::ffi::{c_char, CStr};
use core::fmt;
use core::slice;
use std::ffi::CString;

use openeasy_miniert::abi::{
    DataType, MDataInf, MDataValue, NRS_MFREE, SDT_BIN, SDT_DOUBLE, SDT_INT, SDT_NULL, SDT_TEXT,
};
use openeasy_miniert::notify::mini_ert_notify_sys;

/// Standard OpenEasy `SDT_BIN` header magic (`[u32 header = 1][u32 byte_len][payload]`).
pub const EASY_BIN_HEADER_MAGIC: u32 = 1;
/// Byte length of the OpenEasy `SDT_BIN` header (`header_magic + byte_len`).
pub const EASY_BIN_HEADER_LEN: usize = 8;

/// Error returned when constructing an `EdkHostArg` from invalid input.
#[derive(Clone, Debug, PartialEq, Eq)]
pub enum ArgMarshalError {
    /// Input text contained an interior NUL (`\0`) byte incompatible with C-string `SDT_TEXT`.
    InteriorNul,
    /// Binary payload exceeds Easy Language's `i32::MAX` length limit.
    BinaryTooLarge(usize),
}

impl fmt::Display for ArgMarshalError {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Self::InteriorNul => write!(f, "SDT_TEXT argument cannot contain interior NUL bytes"),
            Self::BinaryTooLarge(len) => {
                write!(f, "SDT_BIN payload length {len} exceeds ABI i32::MAX limit")
            }
        }
    }
}

impl std::error::Error for ArgMarshalError {}

// ============================================================================
// `EdkHostArg` — Safe RAII Input Argument Wrapper
// ============================================================================

/// Owned, type-safe input argument marshaled to an EDK `MDataInf` slot.
#[derive(Clone, Debug, PartialEq)]
pub enum EdkHostArg {
    Null,
    Int(i32),
    Double(f64),
    Text(CString),
    /// Stores the full OpenEasy `SDT_BIN` wire representation:
    /// `[u32 header = 1][u32 byte_len][payload bytes...]`.
    Bin(Vec<u8>),
}

impl EdkHostArg {
    /// Creates an `SDT_NULL` argument slot.
    #[inline]
    pub const fn null() -> Self {
        Self::Null
    }

    /// Creates an `SDT_INT` argument slot.
    #[inline]
    pub const fn int(value: i32) -> Self {
        Self::Int(value)
    }

    /// Creates an `SDT_DOUBLE` argument slot.
    #[inline]
    pub const fn double(value: f64) -> Self {
        Self::Double(value)
    }

    /// Fallibly creates an `SDT_TEXT` argument from a UTF-8 string slice.
    pub fn try_text(s: &str) -> Result<Self, ArgMarshalError> {
        CString::new(s)
            .map(Self::Text)
            .map_err(|_| ArgMarshalError::InteriorNul)
    }

    /// Creates an `SDT_TEXT` argument from a UTF-8 string slice.
    ///
    /// # Panics
    /// Panics if `s` contains an interior NUL byte. Use [`Self::try_text`] for
    /// fallible construction.
    #[inline]
    pub fn text(s: &str) -> Self {
        Self::try_text(s).expect("EdkHostArg::text received interior NUL byte")
    }

    /// Fallibly creates an `SDT_BIN` argument carrying `payload` with the
    /// standard OpenEasy 8-byte binary header `[1u32][len as u32][payload]`.
    pub fn try_bin(payload: &[u8]) -> Result<Self, ArgMarshalError> {
        if payload.len() > i32::MAX as usize {
            return Err(ArgMarshalError::BinaryTooLarge(payload.len()));
        }
        let mut wire = Vec::with_capacity(EASY_BIN_HEADER_LEN + payload.len());
        wire.extend_from_slice(&EASY_BIN_HEADER_MAGIC.to_ne_bytes());
        wire.extend_from_slice(&(payload.len() as u32).to_ne_bytes());
        wire.extend_from_slice(payload);
        Ok(Self::Bin(wire))
    }

    /// Creates an `SDT_BIN` argument carrying `payload`.
    #[inline]
    pub fn bin(payload: &[u8]) -> Self {
        Self::try_bin(payload).expect("EdkHostArg::bin payload exceeded ABI i32::MAX limit")
    }

    /// Returns the EDK `SDT_*` data type tag for this argument.
    #[inline]
    pub fn data_type(&self) -> DataType {
        match self {
            Self::Null => SDT_NULL,
            Self::Int(_) => SDT_INT,
            Self::Double(_) => SDT_DOUBLE,
            Self::Text(_) => SDT_TEXT,
            Self::Bin(_) => SDT_BIN,
        }
    }

    /// Materializes a packed `MDataInf` borrowing backing memory from `self`.
    ///
    /// The returned `MDataInf` is valid only while `self` remains alive and
    /// unmoved (e.g. borrowed inside an `&[EdkHostArg]` slice for a command call).
    #[inline]
    pub(crate) fn to_mdata_inf(&self) -> MDataInf {
        match self {
            Self::Null => MDataInf::zeroed(),
            Self::Int(v) => MDataInf::from_int(*v),
            Self::Double(v) => MDataInf::from_double(*v),
            Self::Text(cstr) => MDataInf::from_text(cstr.as_ptr() as *mut c_char),
            Self::Bin(wire) => MDataInf {
                value: MDataValue {
                    bin_ptr: wire.as_ptr() as *mut u8,
                },
                dt_data_type: SDT_BIN,
            },
        }
    }
}

impl From<i32> for EdkHostArg {
    #[inline]
    fn from(value: i32) -> Self {
        Self::int(value)
    }
}

impl From<f64> for EdkHostArg {
    #[inline]
    fn from(value: f64) -> Self {
        Self::double(value)
    }
}

impl From<&str> for EdkHostArg {
    #[inline]
    fn from(value: &str) -> Self {
        Self::text(value)
    }
}

impl From<String> for EdkHostArg {
    #[inline]
    fn from(value: String) -> Self {
        Self::text(&value)
    }
}

impl From<&[u8]> for EdkHostArg {
    #[inline]
    fn from(value: &[u8]) -> Self {
        Self::bin(value)
    }
}

impl From<Vec<u8>> for EdkHostArg {
    #[inline]
    fn from(value: Vec<u8>) -> Self {
        Self::bin(&value)
    }
}

// ============================================================================
// `EdkHostResult` — RAII Return Slot Wrapper (Auto-Free via `NRS_MFREE`)
// ============================================================================

/// RAII owner of a packed `MDataInf` returned by an EDK command.
///
/// Automatically frees MiniERT-allocated `SDT_TEXT` and `SDT_BIN` return buffers
/// through `mini_ert_notify_sys(NRS_MFREE, ptr, 0)` on `Drop`. Does not
/// implement `Copy` or `Clone` so double-free is prevented at compile time.
pub struct EdkHostResult {
    raw: MDataInf,
}

impl EdkHostResult {
    /// Takes RAII ownership of a raw `MDataInf` populated by an EDK command.
    ///
    /// # Safety
    /// If `raw.dt_data_type` is `SDT_TEXT` or `SDT_BIN` and its pointer is
    /// non-null, that pointer must have been allocated via MiniERT's
    /// `NRS_MALLOC` / `NRS_MREALLOC` and must not be aliased or freed elsewhere.
    #[inline]
    pub unsafe fn from_raw_owned(raw: MDataInf) -> Self {
        Self { raw }
    }

    /// Returns the EDK `SDT_*` data type tag of the returned slot.
    #[inline]
    pub fn data_type(&self) -> DataType {
        {
            self.raw.dt_data_type
        }
    }

    /// Returns `true` if the command returned `SDT_NULL`.
    #[inline]
    pub fn is_null(&self) -> bool {
        self.data_type() == SDT_NULL
    }

    /// Reads the `SDT_INT` value if this result holds an integer.
    #[inline]
    pub fn as_int(&self) -> Option<i32> {
        if self.data_type() != SDT_INT {
            return None;
        }
        let val = { self.raw.value };
        Some(unsafe { val.int_val })
    }

    /// Reads the `SDT_DOUBLE` value if this result holds a double.
    #[inline]
    pub fn as_double(&self) -> Option<f64> {
        if self.data_type() != SDT_DOUBLE {
            return None;
        }
        let val = { self.raw.value };
        Some(unsafe { val.double_val })
    }

    /// Borrows the UTF-8 string payload if this result holds `SDT_TEXT`.
    pub fn as_text(&self) -> Option<&str> {
        if self.data_type() != SDT_TEXT {
            return None;
        }
        let val = { self.raw.value };
        let ptr = unsafe { val.text_ptr };
        if ptr.is_null() {
            return Some("");
        }
        // SAFETY: `ptr` is an owned NUL-terminated buffer allocated via `NRS_MALLOC`
        // that remains valid for the lifetime of `&self`.
        unsafe { CStr::from_ptr(ptr).to_str().ok() }
    }

    /// Inspects the raw 8-byte OpenEasy `SDT_BIN` header `(header_magic, byte_len)`.
    pub fn raw_bin_header(&self) -> Option<(u32, u32)> {
        if self.data_type() != SDT_BIN {
            return None;
        }
        let val = { self.raw.value };
        let ptr = unsafe { val.bin_ptr };
        if ptr.is_null() {
            return None;
        }
        // SAFETY: Every valid non-null `SDT_BIN` buffer starts with an 8-byte header
        // `[u32 header = 1][u32 byte_len]`.
        unsafe {
            let hdr = slice::from_raw_parts(ptr, EASY_BIN_HEADER_LEN);
            let magic = u32::from_ne_bytes([hdr[0], hdr[1], hdr[2], hdr[3]]);
            let byte_len = u32::from_ne_bytes([hdr[4], hdr[5], hdr[6], hdr[7]]);
            Some((magic, byte_len))
        }
    }

    /// Borrows the binary payload bytes (after the 8-byte OpenEasy header) if
    /// this result holds a valid `SDT_BIN`.
    pub fn as_bin(&self) -> Option<&[u8]> {
        if self.data_type() != SDT_BIN {
            return None;
        }
        let val = { self.raw.value };
        let ptr = unsafe { val.bin_ptr };
        if ptr.is_null() {
            return Some(&[]);
        }
        let (magic, byte_len) = self.raw_bin_header()?;
        if magic != EASY_BIN_HEADER_MAGIC || byte_len > i32::MAX as u32 {
            return None;
        }
        // SAFETY: `ptr` points to `[u32 header = 1][u32 byte_len][byte_len payload bytes]`
        // owned by `self` and valid for `&self`.
        unsafe { Some(slice::from_raw_parts(ptr.add(EASY_BIN_HEADER_LEN), byte_len as usize)) }
    }

    /// Copies the `SDT_TEXT` value into an owned Rust `String` and immediately
    /// releases the underlying MiniERT buffer via `NRS_MFREE`.
    pub fn into_string(self) -> Option<String> {
        self.as_text().map(str::to_owned)
    }

    /// Copies the `SDT_BIN` payload into an owned Rust `Vec<u8>` and immediately
    /// releases the underlying MiniERT buffer via `NRS_MFREE`.
    pub fn into_bytes(self) -> Option<Vec<u8>> {
        self.as_bin().map(<[u8]>::to_vec)
    }
}

impl fmt::Debug for EdkHostResult {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self.data_type() {
            SDT_NULL => f.write_str("EdkHostResult::Null"),
            SDT_INT => f.debug_tuple("EdkHostResult::Int").field(&self.as_int()).finish(),
            SDT_DOUBLE => f
                .debug_tuple("EdkHostResult::Double")
                .field(&self.as_double())
                .finish(),
            SDT_TEXT => f
                .debug_tuple("EdkHostResult::Text")
                .field(&self.as_text())
                .finish(),
            SDT_BIN => f
                .debug_tuple("EdkHostResult::Bin")
                .field(&self.as_bin().map(|b| b.len()))
                .finish(),
            other => f
                .debug_struct("EdkHostResult::Other")
                .field("dt_data_type", &other)
                .finish(),
        }
    }
}

impl Drop for EdkHostResult {
    fn drop(&mut self) {
        let dt = { self.raw.dt_data_type };
        let val = { self.raw.value };
        // SAFETY: `EdkHostResult` uniquely owns any non-null `SDT_TEXT` / `SDT_BIN`
        // buffer returned by the EDK support library via MiniERT's `NRS_MALLOC`.
        unsafe {
            match dt {
                SDT_TEXT => {
                    if !val.text_ptr.is_null() {
                        let _ = mini_ert_notify_sys(NRS_MFREE, val.text_ptr as usize, 0);
                    }
                }
                SDT_BIN => {
                    if !val.bin_ptr.is_null() {
                        let _ = mini_ert_notify_sys(NRS_MFREE, val.bin_ptr as usize, 0);
                    }
                }
                _ => {}
            }
        }
    }
}
