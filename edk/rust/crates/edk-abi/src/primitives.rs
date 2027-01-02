//! Primitive C ABI aliases, system data type IDs (`SDT_*`), and format version constants.

use core::ffi::c_void;

// ============================================================================
// 0. Primitive ABI Aliases
// ============================================================================

pub type DataType = u32;
pub type Dword = u32;
pub type Word = u16;
pub type Byte = u8;
/// Win32 `BOOL` (4-byte signed integer).
pub type Bool = i32;
/// Platform-width opaque handle (`HWND` / `HMENU` / `HGLOBAL` / `HICON`).
pub type Handle = *mut c_void;
/// Component handle (`HUNIT`, x86 = 4B / x64 = 8B).
pub type HUnit = usize;
/// Notification callback return value (`x86 = 4B / x64 = 8B`).
pub type NotifyRet = usize;
/// Notification callback parameter (`x86 = 4B / x64 = 8B`).
pub type NotifyParam = usize;

/// Losslessly converts a pointer to a `NotifyRet` / `NotifyParam`.
#[inline]
pub fn notify_ptr<T>(ptr: *const T) -> NotifyRet {
    ptr as usize
}

// ============================================================================
// 1. System Data Types (`SDT_*`) & Data Type Classification
// ============================================================================

/// Constructs a system data type ID (`SDT_*`).
#[inline]
pub const fn make_sdt(lo: Byte, hi: Byte) -> DataType {
    (0x8000u32 << 16) | ((hi as u32) << 8) | (lo as u32)
}

pub const SDT_NULL: DataType = 0;
pub const SDT_NONE: DataType = 0;
pub const SDT_ALL: DataType = make_sdt(0, 0);
pub const SDT_BYTE: DataType = make_sdt(1, 1);
pub const SDT_SHORT: DataType = make_sdt(1, 2);
pub const SDT_INT: DataType = make_sdt(1, 3);
pub const SDT_INT64: DataType = make_sdt(1, 4);
pub const SDT_FLOAT: DataType = make_sdt(1, 5);
pub const SDT_DOUBLE: DataType = make_sdt(1, 6);
pub const SDT_UINT32: DataType = make_sdt(1, 7);
pub const SDT_UINT64: DataType = make_sdt(1, 8);
pub const SDT_UINT16: DataType = make_sdt(1, 9);
pub const SDT_INT_PTR: DataType = make_sdt(1, 10);
pub const SDT_PTR: DataType = make_sdt(1, 11);
pub const SDT_BOOL: DataType = make_sdt(2, 0);
pub const SDT_DATE_TIME: DataType = make_sdt(3, 0);
pub const SDT_TEXT: DataType = make_sdt(4, 0);
pub const SDT_BIN: DataType = make_sdt(5, 0);
pub const SDT_SUB_PTR: DataType = make_sdt(6, 0);
pub const SDT_STATEMENT: DataType = make_sdt(8, 0);

pub const DT_IS_ARY: DataType = 0x2000_0000;
pub const DT_IS_VAR: DataType = 0x2000_0000;

/// Encodes a library-local 0-based type index into an Easy Language `DATA_TYPE`.
#[inline]
pub const fn local_type(zero_based_index: u16) -> DataType {
    (zero_based_index as DataType) + 1
}

define_abi_enum! {
    /// Broad data type classification (`DTT_*`, 4 bytes).
    pub struct DataTypeKind(i32);
    NULL = 0;
    SYSTEM = 1;
    USER = 2;
    LIBRARY = 3;
}

#[inline]
pub const fn get_data_type_kind(dt: DataType) -> DataTypeKind {
    if dt == 0 {
        return DataTypeKind::NULL;
    }
    let hi = dt & 0xC000_0000;
    if hi == 0x8000_0000 {
        DataTypeKind::SYSTEM
    } else if hi == 0x4000_0000 {
        DataTypeKind::USER
    } else {
        DataTypeKind::LIBRARY
    }
}

// ============================================================================
// 2. Format Versions & Core Data Type Constants
// ============================================================================

pub const LEGACY_LIB_FORMAT_VER: Dword = 2000_0101;
pub const LIB_FORMAT_VER: Dword = 2026_0101;
pub const OPENEASY_SYSTEM_MAJOR_VER: i32 = 6;
pub const OPENEASY_SYSTEM_MINOR_VER: i32 = 0;
pub const ERT_MAJOR_VER: i32 = 1;
pub const ERT_MINOR_VER: i32 = 0;

#[inline]
pub const fn is_legacy_lib_format_ver(ver: Dword) -> bool {
    ver != 0 && ver <= LEGACY_LIB_FORMAT_VER
}

#[inline]
pub const fn is_supported_lib_format_ver(ver: Dword) -> bool {
    ver == LEGACY_LIB_FORMAT_VER || ver == LIB_FORMAT_VER
}

pub const FUNC_NAME_GET_LIB_INFO: &[u8] = b"GetNewInf\0";
pub const CORE_LIBRARY_GUID: &[u8] = b"d09f2340818511d396f6aaf844c7e325\0";
pub const HOST_DESIGN_PROPERTY_COUNT: i32 = 8;
pub const DATA_TYPE_SYSTEM_MASK: DataType = 0x8000_0000;
pub const FONT_DATA_TYPE: DataType = (1 << 16) | 4;
pub const JSON_DATA_TYPE: DataType = (1 << 16) | 52;
pub const K_JSON_DATA_TYPE: DataType = JSON_DATA_TYPE;
pub const ERROR_INFO_DATA_TYPE: DataType = (1 << 16) | 53;
pub const K_ERROR_INFO_DATA_TYPE: DataType = ERROR_INFO_DATA_TYPE;
pub const TIMER_DATA_TYPE: DataType = (1 << 16) | 54;
pub const K_TIMER_DATA_TYPE: DataType = TIMER_DATA_TYPE;
pub const UI_TIMER_HOST_ABI_VERSION: u32 = 1;
pub const LIB_BITMAP_CX: i32 = 16;
pub const LIB_BITMAP_CY: i32 = 13;
pub const MAX_EVENT2_ARG_COUNT: usize = 12;
pub const JSON_ABI_VERSION: u32 = 1;
pub const K_JSON_ABI_VERSION: u32 = JSON_ABI_VERSION;
