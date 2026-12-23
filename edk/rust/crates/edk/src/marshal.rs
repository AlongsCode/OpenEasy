//! Safe marshaling traits (`FromArg`, `IntoRet`, `ArgMeta`, `RetMeta`) and
//! high-level ergonomic wrapper types (`Bytes`, `DateTime`, `IntPtr`, `UIntPtr`,
//! `ByRef`, `ArrayRef`, `Variadic`, `EdkError`).

use core::ffi::{c_char, c_void, CStr};
use core::fmt;
use core::marker::PhantomData;
use core::ops::{Deref, DerefMut};
use core::ptr;
use core::slice;

use edk_abi::{
    ArgState, Bool, Byte, CommandState, DataType, DateTime, MDataInf, MDataValue, UnitRef,
    SDT_BIN, SDT_BOOL, SDT_BYTE, SDT_DATE_TIME, SDT_DOUBLE, SDT_FLOAT, SDT_INT, SDT_INT64,
    SDT_INT_PTR, SDT_NULL, SDT_PTR, SDT_SHORT, SDT_TEXT, SDT_UINT16, SDT_UINT32, SDT_UINT64,
};

use crate::host;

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
unsafe fn read_slot(args: *mut MDataInf, argc: i32, idx: i32) -> Option<MDataInf> {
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

// ============================================================================
// 5. ByRef<'a, T> (Auto AS_RECEIVE_VAR)
// ============================================================================

/// Trait implemented by types that can be read and written through `ByRef<'a, T>`.
pub trait ByRefValue: ArgMeta + Sized {
    /// # Safety
    /// `slot` must point to a valid Easy Language by-reference `MDataInf` slot.
    unsafe fn read_byref(slot: *const MDataInf) -> Self;
    /// # Safety
    /// `slot` must point to a valid Easy Language by-reference `MDataInf` slot.
    unsafe fn write_byref(slot: *mut MDataInf, val: Self);
}

/// Safe wrapper over an Easy Language reference parameter (`AS_RECEIVE_VAR`).
pub struct ByRef<'a, T: ByRefValue> {
    slot: *mut MDataInf,
    _marker: PhantomData<&'a mut T>,
}

impl<'a, T: ByRefValue> ByRef<'a, T> {
    #[inline]
    pub fn get(&self) -> T {
        if self.slot.is_null() {
            unsafe { T::read_byref(ptr::null()) }
        } else {
            unsafe { T::read_byref(self.slot) }
        }
    }

    #[inline]
    pub fn set(&self, val: T) {
        if !self.slot.is_null() {
            unsafe { T::write_byref(self.slot, val) }
        }
    }

    #[inline]
    pub fn is_null(&self) -> bool {
        self.slot.is_null()
    }
}

impl<T: ByRefValue> ArgMeta for ByRef<'_, T> {
    const DATA_TYPE: DataType = T::DATA_TYPE;
    const ARG_STATE: ArgState = ArgState::RECEIVE_VAR;
}

impl<'a, T: ByRefValue> FromArg<'a> for ByRef<'a, T> {
    #[inline]
    unsafe fn from_arg(args: *mut MDataInf, argc: i32, idx: i32) -> Self {
        let slot = if !args.is_null() && idx >= 0 && idx < argc {
            args.add(idx as usize)
        } else {
            ptr::null_mut()
        };
        Self {
            slot,
            _marker: PhantomData,
        }
    }
}

macro_rules! impl_byref_scalar {
    ($ty:ty, $ptr_field:ident, $default:expr) => {
        impl ByRefValue for $ty {
            #[inline]
            unsafe fn read_byref(slot: *const MDataInf) -> Self {
                if slot.is_null() {
                    return $default;
                }
                let m = ptr::read_unaligned(slot);
                let p = m.value.$ptr_field;
                if p.is_null() {
                    $default
                } else {
                    *p
                }
            }
            #[inline]
            unsafe fn write_byref(slot: *mut MDataInf, val: Self) {
                if slot.is_null() {
                    return;
                }
                let m = ptr::read_unaligned(slot);
                let p = m.value.$ptr_field;
                if !p.is_null() {
                    *p = val;
                }
            }
        }
    };
}

impl_byref_scalar!(u8, p_byte, 0);
impl_byref_scalar!(i16, p_short, 0);
impl_byref_scalar!(u16, p_uint16, 0);
impl_byref_scalar!(i32, p_int, 0);
impl_byref_scalar!(u32, p_uint, 0);
impl_byref_scalar!(i64, p_int64, 0);
impl_byref_scalar!(u64, p_uint64, 0);
impl_byref_scalar!(f32, p_float, 0.0);
impl_byref_scalar!(f64, p_double, 0.0);

impl ByRefValue for bool {
    #[inline]
    unsafe fn read_byref(slot: *const MDataInf) -> Self {
        if slot.is_null() {
            return false;
        }
        let m = ptr::read_unaligned(slot);
        let p = m.value.p_bool;
        !p.is_null() && *p != 0
    }
    #[inline]
    unsafe fn write_byref(slot: *mut MDataInf, val: Self) {
        if slot.is_null() {
            return;
        }
        let m = ptr::read_unaligned(slot);
        let p = m.value.p_bool;
        if !p.is_null() {
            *p = if val { 1 } else { 0 };
        }
    }
}

impl ByRefValue for DateTime {
    #[inline]
    unsafe fn read_byref(slot: *const MDataInf) -> Self {
        if slot.is_null() {
            return DateTime(0.0);
        }
        let m = ptr::read_unaligned(slot);
        let p = m.value.p_date;
        DateTime(if p.is_null() { 0.0 } else { *p })
    }
    #[inline]
    unsafe fn write_byref(slot: *mut MDataInf, val: Self) {
        if slot.is_null() {
            return;
        }
        let m = ptr::read_unaligned(slot);
        let p = m.value.p_date;
        if !p.is_null() {
            *p = val.0;
        }
    }
}

impl ByRefValue for IntPtr {
    #[inline]
    unsafe fn read_byref(slot: *const MDataInf) -> Self {
        if slot.is_null() {
            return IntPtr(0);
        }
        let m = ptr::read_unaligned(slot);
        let p = m.value.p_intptr;
        IntPtr(if p.is_null() { 0 } else { *p })
    }
    #[inline]
    unsafe fn write_byref(slot: *mut MDataInf, val: Self) {
        if slot.is_null() {
            return;
        }
        let m = ptr::read_unaligned(slot);
        let p = m.value.p_intptr;
        if !p.is_null() {
            *p = val.0;
        }
    }
}

impl ByRefValue for UIntPtr {
    #[inline]
    unsafe fn read_byref(slot: *const MDataInf) -> Self {
        if slot.is_null() {
            return UIntPtr(0);
        }
        let m = ptr::read_unaligned(slot);
        let p = m.value.p_uintptr;
        UIntPtr(if p.is_null() { 0 } else { *p })
    }
    #[inline]
    unsafe fn write_byref(slot: *mut MDataInf, val: Self) {
        if slot.is_null() {
            return;
        }
        let m = ptr::read_unaligned(slot);
        let p = m.value.p_uintptr;
        if !p.is_null() {
            *p = val.0;
        }
    }
}

impl ByRefValue for String {
    #[inline]
    unsafe fn read_byref(slot: *const MDataInf) -> Self {
        if slot.is_null() {
            return String::new();
        }
        let m = ptr::read_unaligned(slot);
        let pp = m.value.pp_text;
        if pp.is_null() || (*pp).is_null() {
            String::new()
        } else {
            CStr::from_ptr(*pp).to_string_lossy().into_owned()
        }
    }
    #[inline]
    unsafe fn write_byref(slot: *mut MDataInf, val: Self) {
        if slot.is_null() {
            return;
        }
        let m = ptr::read_unaligned(slot);
        let pp = m.value.pp_text;
        if !pp.is_null() {
            host::free(*pp as *mut c_void);
            *pp = host::clone_text(&val);
        }
    }
}

impl ByRefValue for Bytes {
    #[inline]
    unsafe fn read_byref(slot: *const MDataInf) -> Self {
        if slot.is_null() {
            return Bytes::new();
        }
        let m = ptr::read_unaligned(slot);
        let pp = m.value.pp_bin;
        if pp.is_null() || (*pp).is_null() {
            Bytes::new()
        } else {
            Bytes(bin_to_slice(*pp).to_vec())
        }
    }
    #[inline]
    unsafe fn write_byref(slot: *mut MDataInf, val: Self) {
        if slot.is_null() {
            return;
        }
        let m = ptr::read_unaligned(slot);
        let pp = m.value.pp_bin;
        if !pp.is_null() {
            host::free(*pp as *mut c_void);
            *pp = host::clone_bin(&val.0);
        }
    }
}

// ============================================================================
// 6. ArrayRef<'a, T> (Auto AS_RECEIVE_ARRAY_DATA) & Vec<T> Return (CT_RETURN_ARRAY)
// ============================================================================

/// Trait for element types supported inside Easy Language arrays (`ArrayRef` / `Vec<T>`).
pub trait ArrayElem<'a>: ArgMeta + Sized {
    /// # Safety
    /// `data` must point to an array of elements of this ABI type with at least `index + 1` elements.
    unsafe fn read_elem(data: *const u8, index: usize) -> Self;
    fn alloc_return_array(items: &[Self]) -> *mut c_void;
}

/// Read-only view over an Easy Language array argument (`AS_RECEIVE_ARRAY_DATA`).
pub struct ArrayRef<'a, T> {
    data: *const u8,
    count: usize,
    _marker: PhantomData<&'a T>,
}

impl<'a, T: ArrayElem<'a>> ArrayRef<'a, T> {
    #[inline]
    pub fn len(&self) -> usize {
        self.count
    }

    #[inline]
    pub fn is_empty(&self) -> bool {
        self.count == 0
    }

    #[inline]
    pub fn get(&self, index: usize) -> Option<T> {
        if index < self.count && !self.data.is_null() {
            Some(unsafe { T::read_elem(self.data, index) })
        } else {
            None
        }
    }

    #[inline]
    pub fn iter(&self) -> ArrayRefIter<'_, 'a, T> {
        ArrayRefIter {
            array: self,
            index: 0,
        }
    }

    pub fn to_vec(&self) -> Vec<T> {
        self.iter().collect()
    }
}

pub struct ArrayRefIter<'b, 'a, T> {
    array: &'b ArrayRef<'a, T>,
    index: usize,
}

impl<'b, 'a, T: ArrayElem<'a>> Iterator for ArrayRefIter<'b, 'a, T> {
    type Item = T;
    #[inline]
    fn next(&mut self) -> Option<T> {
        let item = self.array.get(self.index)?;
        self.index += 1;
        Some(item)
    }
    #[inline]
    fn size_hint(&self) -> (usize, Option<usize>) {
        let rem = self.array.count.saturating_sub(self.index);
        (rem, Some(rem))
    }
}

impl<'b, 'a, T: ArrayElem<'a>> ExactSizeIterator for ArrayRefIter<'b, 'a, T> {}

impl<T: ArgMeta> ArgMeta for ArrayRef<'_, T> {
    const DATA_TYPE: DataType = T::DATA_TYPE;
    const ARG_STATE: ArgState = ArgState::RECEIVE_ARRAY_DATA;
}

impl<'a, T: ArrayElem<'a>> FromArg<'a> for ArrayRef<'a, T> {
    unsafe fn from_arg(args: *mut MDataInf, argc: i32, idx: i32) -> Self {
        let Some(slot) = read_slot(args, argc, idx) else {
            return Self {
                data: ptr::null(),
                count: 0,
                _marker: PhantomData,
            };
        };
        let raw = slot.value.ary_data as *const i32;
        if raw.is_null() {
            return Self {
                data: ptr::null(),
                count: 0,
                _marker: PhantomData,
            };
        }
        let dims = ptr::read_unaligned(raw);
        if dims <= 0 || dims > 16 {
            return Self {
                data: ptr::null(),
                count: 0,
                _marker: PhantomData,
            };
        }
        let mut total: usize = 1;
        for d in 0..(dims as usize) {
            let dim_len = ptr::read_unaligned(raw.add(1 + d));
            if dim_len <= 0 {
                total = 0;
                break;
            }
            total = total.saturating_mul(dim_len as usize);
        }
        Self {
            data: raw.add(1 + dims as usize) as *const u8,
            count: total,
            _marker: PhantomData,
        }
    }
}

macro_rules! impl_pod_array_elem {
    ($ty:ty) => {
        impl<'a> ArrayElem<'a> for $ty {
            #[inline]
            unsafe fn read_elem(data: *const u8, index: usize) -> Self {
                ptr::read_unaligned((data as *const $ty).add(index))
            }
            #[inline]
            fn alloc_return_array(items: &[Self]) -> *mut c_void {
                host::clone_array(items)
            }
        }
    };
}

impl_pod_array_elem!(u8);
impl_pod_array_elem!(i16);
impl_pod_array_elem!(u16);
impl_pod_array_elem!(i32);
impl_pod_array_elem!(u32);
impl_pod_array_elem!(i64);
impl_pod_array_elem!(u64);
impl_pod_array_elem!(f32);
impl_pod_array_elem!(f64);
impl_pod_array_elem!(DateTime);
impl_pod_array_elem!(IntPtr);
impl_pod_array_elem!(UIntPtr);

impl<'a> ArrayElem<'a> for bool {
    #[inline]
    unsafe fn read_elem(data: *const u8, index: usize) -> Self {
        ptr::read_unaligned((data as *const Bool).add(index)) != 0
    }
    #[inline]
    fn alloc_return_array(items: &[Self]) -> *mut c_void {
        host::clone_bool_array(items)
    }
}

impl<'a> ArrayElem<'a> for &'a str {
    #[inline]
    unsafe fn read_elem(data: *const u8, index: usize) -> Self {
        let p = ptr::read_unaligned((data as *const *const c_char).add(index));
        if p.is_null() {
            ""
        } else {
            CStr::from_ptr(p).to_str().unwrap_or("")
        }
    }
    #[inline]
    fn alloc_return_array(items: &[Self]) -> *mut c_void {
        host::clone_text_array(items)
    }
}

impl<'a> ArrayElem<'a> for String {
    #[inline]
    unsafe fn read_elem(data: *const u8, index: usize) -> Self {
        let p = ptr::read_unaligned((data as *const *const c_char).add(index));
        if p.is_null() {
            String::new()
        } else {
            CStr::from_ptr(p).to_string_lossy().into_owned()
        }
    }
    #[inline]
    fn alloc_return_array(items: &[Self]) -> *mut c_void {
        host::clone_text_array(items)
    }
}

impl<'a> ArrayElem<'a> for &'a [u8] {
    #[inline]
    unsafe fn read_elem(data: *const u8, index: usize) -> Self {
        let p = ptr::read_unaligned((data as *const *const Byte).add(index));
        bin_to_slice(p)
    }
    #[inline]
    fn alloc_return_array(items: &[Self]) -> *mut c_void {
        host::clone_bin_array(items)
    }
}

impl<'a> ArrayElem<'a> for Bytes {
    #[inline]
    unsafe fn read_elem(data: *const u8, index: usize) -> Self {
        let p = ptr::read_unaligned((data as *const *const Byte).add(index));
        Bytes(bin_to_slice(p).to_vec())
    }
    #[inline]
    fn alloc_return_array(items: &[Self]) -> *mut c_void {
        host::clone_bin_array(items)
    }
}

impl<T: ArgMeta> RetMeta for Vec<T> {
    const RET_TYPE: DataType = T::DATA_TYPE;
    const CMD_FLAGS: CommandState = CommandState::RETURN_ARRAY;
}

impl<T: for<'a> ArrayElem<'a>> IntoRet for Vec<T> {
    #[inline]
    unsafe fn into_ret(self, out: &mut MDataInf) {
        let mut val = out.value;
        val.ary_data = T::alloc_return_array(&self);
        out.value = val;
    }
}

// ============================================================================
// 7. Variadic<'a, T> (Auto CT_ALLOW_APPEND_NEW_ARG)
// ============================================================================

/// Trailing variadic argument wrapper. Automatically sets `CT_ALLOW_APPEND_NEW_ARG`
/// in `#[edk_cmd]`.
pub struct Variadic<'a, T> {
    begin: *mut MDataInf,
    count: usize,
    _marker: PhantomData<&'a T>,
}

impl<'a, T: FromArg<'a>> Variadic<'a, T> {
    #[inline]
    pub fn len(&self) -> usize {
        self.count
    }

    #[inline]
    pub fn is_empty(&self) -> bool {
        self.count == 0
    }

    #[inline]
    pub fn get(&self, index: usize) -> Option<T> {
        if index < self.count && !self.begin.is_null() {
            Some(unsafe { T::from_arg(self.begin, self.count as i32, index as i32) })
        } else {
            None
        }
    }

    #[inline]
    pub fn iter(&self) -> VariadicIter<'_, 'a, T> {
        VariadicIter {
            variadic: self,
            index: 0,
        }
    }
}

pub struct VariadicIter<'b, 'a, T> {
    variadic: &'b Variadic<'a, T>,
    index: usize,
}

impl<'b, 'a, T: FromArg<'a>> Iterator for VariadicIter<'b, 'a, T> {
    type Item = T;
    #[inline]
    fn next(&mut self) -> Option<T> {
        let item = self.variadic.get(self.index)?;
        self.index += 1;
        Some(item)
    }
    #[inline]
    fn size_hint(&self) -> (usize, Option<usize>) {
        let rem = self.variadic.count.saturating_sub(self.index);
        (rem, Some(rem))
    }
}

impl<'b, 'a, T: FromArg<'a>> ExactSizeIterator for VariadicIter<'b, 'a, T> {}

impl<T: ArgMeta> ArgMeta for Variadic<'_, T> {
    const DATA_TYPE: DataType = T::DATA_TYPE;
    const ARG_STATE: ArgState = T::ARG_STATE;
    const IS_VARIADIC: bool = true;
}

impl<'a, T: FromArg<'a>> FromArg<'a> for Variadic<'a, T> {
    #[inline]
    unsafe fn from_arg(args: *mut MDataInf, argc: i32, idx: i32) -> Self {
        if args.is_null() || idx < 0 || idx >= argc {
            Self {
                begin: ptr::null_mut(),
                count: 0,
                _marker: PhantomData,
            }
        } else {
            Self {
                begin: args.add(idx as usize),
                count: (argc - idx) as usize,
                _marker: PhantomData,
            }
        }
    }
}
