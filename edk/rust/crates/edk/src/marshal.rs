//! Safe marshaling traits (`FromArg`, `IntoRet`, `ArgMeta`, `RetMeta`) and
//! high-level ergonomic wrapper types (`Bytes`, `DateTime`, `IntPtr`, `UIntPtr`,
//! `ByRef`, `ArrayRef`, `Variadic`, `EdkError`).

use core::ffi::CStr;
use core::fmt;
use core::ops::{Deref, DerefMut};
use core::ptr;
use core::slice;

use edk_abi::{
    ArgState, Byte, CommandState, DataType, DateTime, MDataInf, MDataValue, UnitRef, SDT_BIN,
    SDT_BOOL, SDT_BYTE, SDT_DATE_TIME, SDT_DOUBLE, SDT_FLOAT, SDT_INT, SDT_INT64, SDT_INT_PTR,
    SDT_NULL, SDT_PTR, SDT_SHORT, SDT_TEXT, SDT_UINT16, SDT_UINT32, SDT_UINT64,
};

use crate::host;

mod collections;
pub use self::collections::*;

// ============================================================================
// 1. Ergonomic Wrapper Types
// ============================================================================

/// Owned Easy Language binary payload (`SDT_BIN`).
///
/// Distinct from `Vec<u8>` (which marshals as an `SDT_BYTE` 1D array when returned).
#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct Bytes(pub Vec<u8>);

impl Bytes {
    #[inline]
    pub fn new() -> Self {
        Self(Vec::new())
    }
    #[inline]
    pub fn into_vec(self) -> Vec<u8> {
        self.0
    }
}

impl From<Vec<u8>> for Bytes {
    #[inline]
    fn from(v: Vec<u8>) -> Self {
        Self(v)
    }
}

impl From<&[u8]> for Bytes {
    #[inline]
    fn from(s: &[u8]) -> Self {
        Self(s.to_vec())
    }
}

impl Deref for Bytes {
    type Target = [u8];
    #[inline]
    fn deref(&self) -> &[u8] {
        &self.0
    }
}

impl DerefMut for Bytes {
    #[inline]
    fn deref_mut(&mut self) -> &mut [u8] {
        &mut self.0
    }
}

impl AsRef<[u8]> for Bytes {
    #[inline]
    fn as_ref(&self) -> &[u8] {
        &self.0
    }
}

/// Explicit platform-width signed integer (`SDT_INT_PTR`, 4B on x86 / 8B on x64).
#[repr(transparent)]
#[derive(Copy, Clone, Debug, Default, PartialEq, Eq, PartialOrd, Ord, Hash)]
pub struct IntPtr(pub isize);

/// Explicit platform-width unsigned integer (`SDT_PTR`, 4B on x86 / 8B on x64).
#[repr(transparent)]
#[derive(Copy, Clone, Debug, Default, PartialEq, Eq, PartialOrd, Ord, Hash)]
pub struct UIntPtr(pub usize);

/// Simple error type convertible from strings for `Result<T, EdkError>` commands.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct EdkError(pub String);

impl EdkError {
    #[inline]
    pub fn new(msg: impl Into<String>) -> Self {
        Self(msg.into())
    }
}

impl fmt::Display for EdkError {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str(&self.0)
    }
}

impl std::error::Error for EdkError {}

impl From<&str> for EdkError {
    #[inline]
    fn from(s: &str) -> Self {
        Self(s.to_owned())
    }
}

impl From<String> for EdkError {
    #[inline]
    fn from(s: String) -> Self {
        Self(s)
    }
}

/// Reads the payload slice from an Easy Language binary header `[dims=1i32, len_i32, payload...]`.
///
/// # Safety
/// `raw` must either be null or point to a valid Easy Language `SDT_BIN` buffer valid for `'a`.
#[inline]
pub unsafe fn bin_to_slice<'a>(raw: *const Byte) -> &'a [u8] {
    if raw.is_null() {
        return &[];
    }
    let mut len_bytes = [0u8; 4];
    ptr::copy_nonoverlapping(raw.add(4), len_bytes.as_mut_ptr(), 4);
    let len = i32::from_ne_bytes(len_bytes);
    if len <= 0 {
        return &[];
    }
    slice::from_raw_parts(raw.add(8), len as usize)
}

#[inline]
pub(self) unsafe fn read_slot(args: *mut MDataInf, argc: i32, idx: i32) -> Option<MDataInf> {
    if args.is_null() || idx < 0 || idx >= argc {
        return None;
    }
    Some(ptr::read_unaligned(args.add(idx as usize)))
}

// ============================================================================
// 2. Metadata & Marshaling Traits
// ============================================================================

/// Compile-time metadata describing how a Rust parameter maps to `ARG_INFO`.
pub trait ArgMeta {
    const DATA_TYPE: DataType;
    const ARG_STATE: ArgState = ArgState::NONE;
    const IS_VARIADIC: bool = false;
}

/// Compile-time metadata describing how a Rust return type maps to `CMD_INFO`.
pub trait RetMeta {
    const RET_TYPE: DataType;
    const CMD_FLAGS: CommandState = CommandState::NONE;
}

/// Decodes an argument from an Easy Language `MDATA_INF` slice.
pub trait FromArg<'a>: Sized {
    /// # Safety
    /// `args` must be null or point to `argc` valid `MDataInf` slots valid for `'a`.
    unsafe fn from_arg(args: *mut MDataInf, argc: i32, idx: i32) -> Self;
}

/// Encodes a Rust return value into an Easy Language `MDATA_INF` output slot.
pub trait IntoRet {
    /// # Safety
    /// `out` must point to a valid writable `MDataInf` slot.
    unsafe fn into_ret(self, out: &mut MDataInf);
}

// ============================================================================
// 3. Scalar & Text/Binary Impls
// ============================================================================

impl RetMeta for () {
    const RET_TYPE: DataType = SDT_NULL;
}
impl IntoRet for () {
    #[inline]
    unsafe fn into_ret(self, _out: &mut MDataInf) {}
}

macro_rules! impl_scalar {
    ($ty:ty, $sdt:expr, $field:ident, $default:expr) => {
        impl ArgMeta for $ty {
            const DATA_TYPE: DataType = $sdt;
        }
        impl RetMeta for $ty {
            const RET_TYPE: DataType = $sdt;
        }
        impl<'a> FromArg<'a> for $ty {
            #[inline]
            unsafe fn from_arg(args: *mut MDataInf, argc: i32, idx: i32) -> Self {
                match read_slot(args, argc, idx) {
                    Some(slot) => slot.value.$field,
                    None => $default,
                }
            }
        }
        impl IntoRet for $ty {
            #[inline]
            unsafe fn into_ret(self, out: &mut MDataInf) {
                let mut val = out.value;
                val.$field = self;
                out.value = val;
            }
        }
    };
}

impl_scalar!(u8, SDT_BYTE, byte_val, 0);
impl_scalar!(i16, SDT_SHORT, short_val, 0);
impl_scalar!(u16, SDT_UINT16, uint16_val, 0);
impl_scalar!(i32, SDT_INT, int_val, 0);
impl_scalar!(u32, SDT_UINT32, uint_val, 0);
impl_scalar!(i64, SDT_INT64, int64_val, 0);
impl_scalar!(u64, SDT_UINT64, uint64_val, 0);
impl_scalar!(f32, SDT_FLOAT, float_val, 0.0);
impl_scalar!(f64, SDT_DOUBLE, double_val, 0.0);

impl ArgMeta for bool {
    const DATA_TYPE: DataType = SDT_BOOL;
}
impl RetMeta for bool {
    const RET_TYPE: DataType = SDT_BOOL;
}
impl<'a> FromArg<'a> for bool {
    #[inline]
    unsafe fn from_arg(args: *mut MDataInf, argc: i32, idx: i32) -> Self {
        match read_slot(args, argc, idx) {
            Some(slot) => slot.value.bool_val != 0,
            None => false,
        }
    }
}
impl IntoRet for bool {
    #[inline]
    unsafe fn into_ret(self, out: &mut MDataInf) {
        let mut val = out.value;
        val.bool_val = if self { 1 } else { 0 };
        out.value = val;
    }
}

impl ArgMeta for DateTime {
    const DATA_TYPE: DataType = SDT_DATE_TIME;
}
impl RetMeta for DateTime {
    const RET_TYPE: DataType = SDT_DATE_TIME;
}
impl<'a> FromArg<'a> for DateTime {
    #[inline]
    unsafe fn from_arg(args: *mut MDataInf, argc: i32, idx: i32) -> Self {
        match read_slot(args, argc, idx) {
            Some(slot) => DateTime(slot.value.date_val),
            None => DateTime(0.0),
        }
    }
}
impl IntoRet for DateTime {
    #[inline]
    unsafe fn into_ret(self, out: &mut MDataInf) {
        let mut val = out.value;
        val.date_val = self.0;
        out.value = val;
    }
}

impl ArgMeta for IntPtr {
    const DATA_TYPE: DataType = SDT_INT_PTR;
}
impl RetMeta for IntPtr {
    const RET_TYPE: DataType = SDT_INT_PTR;
}
impl<'a> FromArg<'a> for IntPtr {
    #[inline]
    unsafe fn from_arg(args: *mut MDataInf, argc: i32, idx: i32) -> Self {
        match read_slot(args, argc, idx) {
            Some(slot) => match slot.dt_data_type {
                SDT_INT => IntPtr(slot.value.int_val as isize),
                SDT_INT64 => IntPtr(slot.value.int64_val as isize),
                SDT_UINT32 => IntPtr(slot.value.uint_val as usize as isize),
                SDT_UINT64 => IntPtr(slot.value.uint64_val as usize as isize),
                SDT_INT_PTR => IntPtr(slot.value.intptr_val),
                SDT_PTR => IntPtr(slot.value.uintptr_val as isize),
                SDT_SHORT => IntPtr(slot.value.short_val as isize),
                SDT_UINT16 => IntPtr(slot.value.uint16_val as usize as isize),
                SDT_BYTE => IntPtr(slot.value.byte_val as usize as isize),
                _ => IntPtr(slot.value.intptr_val),
            },
            None => IntPtr(0),
        }
    }
}
impl IntoRet for IntPtr {
    #[inline]
    unsafe fn into_ret(self, out: &mut MDataInf) {
        let mut val = MDataValue::zeroed();
        val.intptr_val = self.0;
        out.value = val;
        out.dt_data_type = SDT_INT_PTR;
    }
}

impl ArgMeta for UIntPtr {
    const DATA_TYPE: DataType = SDT_PTR;
}
impl RetMeta for UIntPtr {
    const RET_TYPE: DataType = SDT_PTR;
}
impl<'a> FromArg<'a> for UIntPtr {
    #[inline]
    unsafe fn from_arg(args: *mut MDataInf, argc: i32, idx: i32) -> Self {
        match read_slot(args, argc, idx) {
            Some(slot) => match slot.dt_data_type {
                SDT_INT => UIntPtr((slot.value.int_val as u32) as usize),
                SDT_INT64 => UIntPtr(slot.value.int64_val as usize),
                SDT_UINT32 => UIntPtr(slot.value.uint_val as usize),
                SDT_UINT64 => UIntPtr(slot.value.uint64_val as usize),
                SDT_INT_PTR => UIntPtr(slot.value.intptr_val as usize),
                SDT_PTR => UIntPtr(slot.value.uintptr_val),
                SDT_SHORT => UIntPtr((slot.value.short_val as u16) as usize),
                SDT_UINT16 => UIntPtr(slot.value.uint16_val as usize),
                SDT_BYTE => UIntPtr(slot.value.byte_val as usize),
                _ => UIntPtr(slot.value.uintptr_val),
            },
            None => UIntPtr(0),
        }
    }
}
impl IntoRet for UIntPtr {
    #[inline]
    unsafe fn into_ret(self, out: &mut MDataInf) {
        let mut val = MDataValue::zeroed();
        val.uintptr_val = self.0;
        out.value = val;
        out.dt_data_type = SDT_PTR;
    }
}

impl ArgMeta for UnitRef {
    const DATA_TYPE: DataType = SDT_NULL;
}
impl<'a> FromArg<'a> for UnitRef {
    #[inline]
    unsafe fn from_arg(args: *mut MDataInf, argc: i32, idx: i32) -> Self {
        match read_slot(args, argc, idx) {
            Some(slot) => slot.value.unit,
            None => UnitRef::default(),
        }
    }
}

impl ArgMeta for &str {
    const DATA_TYPE: DataType = SDT_TEXT;
}
impl RetMeta for &str {
    const RET_TYPE: DataType = SDT_TEXT;
}
impl<'a> FromArg<'a> for &'a str {
    #[inline]
    unsafe fn from_arg(args: *mut MDataInf, argc: i32, idx: i32) -> Self {
        match read_slot(args, argc, idx) {
            Some(slot) => {
                let p = slot.value.text_ptr;
                if p.is_null() {
                    ""
                } else {
                    CStr::from_ptr(p).to_str().unwrap_or("")
                }
            }
            None => "",
        }
    }
}
impl IntoRet for &str {
    #[inline]
    unsafe fn into_ret(self, out: &mut MDataInf) {
        let mut val = out.value;
        val.text_ptr = host::clone_text(self);
        out.value = val;
    }
}

impl ArgMeta for String {
    const DATA_TYPE: DataType = SDT_TEXT;
}
impl RetMeta for String {
    const RET_TYPE: DataType = SDT_TEXT;
}
impl<'a> FromArg<'a> for String {
    #[inline]
    unsafe fn from_arg(args: *mut MDataInf, argc: i32, idx: i32) -> Self {
        match read_slot(args, argc, idx) {
            Some(slot) => {
                let p = slot.value.text_ptr;
                if p.is_null() {
                    String::new()
                } else {
                    CStr::from_ptr(p).to_string_lossy().into_owned()
                }
            }
            None => String::new(),
        }
    }
}
impl IntoRet for String {
    #[inline]
    unsafe fn into_ret(self, out: &mut MDataInf) {
        let mut val = out.value;
        val.text_ptr = host::clone_text(&self);
        out.value = val;
    }
}

impl ArgMeta for &[u8] {
    const DATA_TYPE: DataType = SDT_BIN;
}
impl RetMeta for &[u8] {
    const RET_TYPE: DataType = SDT_BIN;
}
impl<'a> FromArg<'a> for &'a [u8] {
    #[inline]
    unsafe fn from_arg(args: *mut MDataInf, argc: i32, idx: i32) -> Self {
        match read_slot(args, argc, idx) {
            Some(slot) => bin_to_slice(slot.value.bin_ptr),
            None => &[],
        }
    }
}
impl IntoRet for &[u8] {
    #[inline]
    unsafe fn into_ret(self, out: &mut MDataInf) {
        let mut val = out.value;
        val.bin_ptr = host::clone_bin(self);
        out.value = val;
    }
}

impl ArgMeta for Bytes {
    const DATA_TYPE: DataType = SDT_BIN;
}
impl RetMeta for Bytes {
    const RET_TYPE: DataType = SDT_BIN;
}
impl<'a> FromArg<'a> for Bytes {
    #[inline]
    unsafe fn from_arg(args: *mut MDataInf, argc: i32, idx: i32) -> Self {
        match read_slot(args, argc, idx) {
            Some(slot) => Bytes(bin_to_slice(slot.value.bin_ptr).to_vec()),
            None => Bytes::new(),
        }
    }
}
impl IntoRet for Bytes {
    #[inline]
    unsafe fn into_ret(self, out: &mut MDataInf) {
        let mut val = out.value;
        val.bin_ptr = host::clone_bin(&self.0);
        out.value = val;
    }
}

// ============================================================================
// 4. Option<T> (Auto AS_DEFAULT_VALUE_IS_EMPTY) & Result<T, E>
// ============================================================================

impl<T: ArgMeta> ArgMeta for Option<T> {
    const DATA_TYPE: DataType = T::DATA_TYPE;
    const ARG_STATE: ArgState =
        ArgState(T::ARG_STATE.raw() | ArgState::DEFAULT_VALUE_EMPTY.raw());
    const IS_VARIADIC: bool = false;
}

impl<'a, T: FromArg<'a>> FromArg<'a> for Option<T> {
    #[inline]
    unsafe fn from_arg(args: *mut MDataInf, argc: i32, idx: i32) -> Self {
        let slot = read_slot(args, argc, idx)?;
        let dt = slot.dt_data_type;
        if dt == SDT_NULL {
            None
        } else {
            Some(T::from_arg(args, argc, idx))
        }
    }
}

impl<T: RetMeta, E> RetMeta for Result<T, E> {
    const RET_TYPE: DataType = T::RET_TYPE;
    const CMD_FLAGS: CommandState = T::CMD_FLAGS;
}

impl<T: IntoRet, E: fmt::Display> IntoRet for Result<T, E> {
    #[inline]
    unsafe fn into_ret(self, out: &mut MDataInf) {
        match self {
            Ok(v) => v.into_ret(out),
            Err(e) => {
                host::report_error(&e.to_string());
                *out = MDataInf::zeroed();
            }
        }
    }
}
