//! By-reference (`ByRef`), array (`ArrayRef` / `Vec<T>`), and variadic (`Variadic`) marshaling.

use core::ffi::{c_char, c_void, CStr};
use core::marker::PhantomData;
use core::ptr;

use edk_abi::{ArgState, Bool, Byte, CommandState, DataType, DateTime, MDataInf};

use crate::host;

use super::{
    bin_to_slice, read_slot, ArgMeta, Bytes, FromArg, IntPtr, IntoRet, RetMeta, UIntPtr,
};

// ============================================================================
// 1. ByRef<'a, T> (Auto AS_RECEIVE_VAR)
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
// 2. ArrayRef<'a, T> (Auto AS_RECEIVE_ARRAY_DATA) & Vec<T> Return (CT_RETURN_ARRAY)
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
// 3. Variadic<'a, T> (Auto CT_ALLOW_APPEND_NEW_ARG)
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
