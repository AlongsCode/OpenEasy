//! Self-contained OpenEasy EDK C-ABI definitions for `openeasy-edk-sample-fne`.
//!
//! Strictly aligned byte-for-byte with:
//! - `edk/include/edk/abi.hpp`
//! - `edk/rust/crates/edk-abi/src/lib.rs`
//! - `mobile_rt/miniert/src/abi.rs`
//!
//! This crate intentionally has ZERO dependency on `openeasy-miniert` or any
//! external crate, proving that a pure EDK C-ABI `.so` support library can bind
//! seamlessly to MiniERT via `NL_SYS_NOTIFY_FUNCTION` and `PfnNotifySys`.

use core::ffi::{c_char, c_void};
use core::mem::{offset_of, size_of};

// ============================================================================
// Primitive ABI Aliases
// ============================================================================

pub type DataType = u32;
pub type Dword = u32;
pub type Word = u16;
pub type Byte = u8;
/// Win32 / EDK `BOOL` (4-byte signed integer).
pub type Bool = i32;
/// Notification callback return value (4B on 32-bit, 8B on 64-bit).
pub type NotifyRet = usize;
/// Notification callback parameter (4B on 32-bit, 8B on 64-bit).
pub type NotifyParam = usize;

// ============================================================================
// Version, Language & OS Constants
// ============================================================================

pub const LIB_FORMAT_VER: Dword = 2026_0101;
pub const LANG_UTF8: i32 = 5;

pub const OS_WINDOWS: Dword = 0x8000_0000;
pub const OS_LINUX: Dword = 0x4000_0000;
pub const OS_UNIX: Dword = 0x2000_0000;
pub const OS_ANDROID: Dword = 0x1000_0000;
pub const OS_ALL: Dword = 0xF000_0000;

// ============================================================================
// System Data Types (`SDT_*`)
// ============================================================================

#[inline]
pub const fn make_sdt(lo: Byte, hi: Byte) -> DataType {
    (0x8000u32 << 16) | ((hi as u32) << 8) | (lo as u32)
}

pub const SDT_NULL: DataType = 0;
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

/// Standard OpenEasy `SDT_BIN` 8-byte header magic (`[u32 header = 1][u32 byte_len][payload...]`).
pub const SDT_BIN_HEADER_MAGIC: u32 = 1;
pub const SDT_BIN_HEADER_BYTES: usize = 8;

// ============================================================================
// Notification Codes (`NL_*`, `NAS_*`, `NRS_*`, `NR_*`)
// ============================================================================

/// Host -> library: inject `PfnNotifySys` in `param1`.
pub const NL_SYS_NOTIFY_FUNCTION: i32 = 1;
/// Host -> library: release library-held resources prior to unload.
pub const NL_FREE_LIB_DATA: i32 = 6;

/// Library -> host: query active string encoding (`LANG_UTF8 == 5`).
pub const NAS_GET_LANG_ID: i32 = 1004;
/// Library -> host: query runtime major version.
pub const NAS_GET_VER: i32 = 1005;

/// Library -> host: free an Easy Language array (`NRS_FREE_ARY`).
pub const NRS_FREE_ARY: i32 = 2023;
/// Library -> host: allocate zero-initialized host heap memory (`NRS_MALLOC`).
pub const NRS_MALLOC: i32 = 2024;
/// Library -> host: free host heap memory (`NRS_MFREE`).
pub const NRS_MFREE: i32 = 2025;
/// Library -> host: resize host heap memory with zeroed tail (`NRS_MREALLOC`).
pub const NRS_MREALLOC: i32 = 2026;
/// Library -> host: report a UTF-8 runtime error message (`NRS_RUNTIME_ERR`).
pub const NRS_RUNTIME_ERR: i32 = 2027;
/// Library -> host: query program execution mode (`NRS_GET_PRG_TYPE`).
pub const NRS_GET_PRG_TYPE: i32 = 2030;

/// Notification status codes (`NR_*`).
pub const NR_OK: NotifyRet = 0;
pub const NR_ERR: NotifyRet = !0usize;

// ============================================================================
// Function Pointer Typedefs
// ============================================================================

/// Host notification callback injected via `NL_SYS_NOTIFY_FUNCTION`.
pub type PfnNotifySys =
    unsafe extern "C" fn(msg: i32, param1: NotifyParam, param2: NotifyParam) -> NotifyRet;

/// Support library notification entry point (`NotifyLib`).
pub type PfnNotifyLib =
    unsafe extern "C" fn(msg: i32, param1: NotifyParam, param2: NotifyParam) -> NotifyRet;

/// Standard EDK command execution callback signature.
pub type PfnExecuteCmd =
    unsafe extern "C" fn(ret_data: *mut MDataInf, arg_count: i32, arg_inf: *mut MDataInf);

// ============================================================================
// Packed `MDataInf` Layout (byte-identical to `edk/include/edk/abi.hpp`)
// ============================================================================

/// Component identifier pair (`MUNIT`, 8 bytes).
#[repr(C)]
#[derive(Copy, Clone, Debug, Default, PartialEq, Eq)]
pub struct UnitRef {
    pub form_id: Dword,
    pub unit_id: Dword,
}

/// Statement callback descriptor (`STATMENT_CALL_DATA`, 8B on 32-bit / 16B on 64-bit).
#[repr(C)]
#[derive(Copy, Clone, Debug, Default, PartialEq, Eq)]
pub struct StatementCallData {
    pub sub_code_adr: usize,
    pub sub_ebp: usize,
}

/// Value union inside `MDataInf` (8B on 32-bit / 16B on 64-bit).
#[repr(C)]
#[derive(Copy, Clone)]
pub union MDataValue {
    pub byte_val: Byte,
    pub short_val: i16,
    pub int_val: i32,
    pub uint_val: u32,
    pub int64_val: i64,
    pub uint16_val: u16,
    pub uint64_val: u64,
    pub intptr_val: isize,
    pub uintptr_val: usize,
    pub float_val: f32,
    pub double_val: f64,
    pub date_val: f64,
    pub bool_val: Bool,
    pub text_ptr: *mut c_char,
    pub bin_ptr: *mut Byte,
    pub sub_code_adr: usize,
    pub statement: StatementCallData,
    pub unit: UnitRef,
    pub compound_data: *mut c_void,
    pub ary_data: *mut c_void,
}

impl Default for MDataValue {
    #[inline]
    fn default() -> Self {
        Self::zeroed()
    }
}

impl MDataValue {
    #[inline]
    pub const fn zeroed() -> Self {
        Self {
            statement: StatementCallData {
                sub_code_adr: 0,
                sub_ebp: 0,
            },
        }
    }
}

/// Easy Language runtime parameter / return value slot (`MDATA_INF`).
///
/// Packed to 1-byte alignment to match `#pragma pack(push, 1)` in `edk/include/edk/abi.hpp`:
/// - 32-bit: 12 bytes (`dt_data_type` at `+8`)
/// - 64-bit: 20 bytes (`dt_data_type` at `+16`)
#[repr(C, packed(1))]
#[derive(Copy, Clone)]
pub struct MDataInf {
    pub value: MDataValue,
    pub dt_data_type: DataType,
}

impl Default for MDataInf {
    #[inline]
    fn default() -> Self {
        Self::zeroed()
    }
}

impl MDataInf {
    #[inline]
    pub const fn zeroed() -> Self {
        Self {
            value: MDataValue::zeroed(),
            dt_data_type: SDT_NULL,
        }
    }

    #[inline]
    pub const fn from_text(ptr: *mut c_char) -> Self {
        Self {
            value: MDataValue { text_ptr: ptr },
            dt_data_type: SDT_TEXT,
        }
    }

    #[inline]
    pub const fn from_bin(ptr: *mut Byte) -> Self {
        Self {
            value: MDataValue { bin_ptr: ptr },
            dt_data_type: SDT_BIN,
        }
    }

    #[inline]
    pub const fn from_int(v: i32) -> Self {
        Self {
            value: MDataValue { int_val: v },
            dt_data_type: SDT_INT,
        }
    }

    #[inline]
    pub const fn from_double(v: f64) -> Self {
        Self {
            value: MDataValue { double_val: v },
            dt_data_type: SDT_DOUBLE,
        }
    }
}

// ============================================================================
// Compact C-ABI Library & Command Descriptor (`GetNewInf`)
// ============================================================================

/// Unlimited maximum argument sentinel for variadic commands (`EdkCmdDescriptor::max_args`).
pub const ARGS_VARIADIC: u16 = u16::MAX;

/// Compact C-ABI descriptor for an exported EDK command.
#[repr(C)]
#[derive(Copy, Clone)]
pub struct EdkCmdDescriptor {
    /// NUL-terminated UTF-8 canonical command name.
    pub name: *const c_char,
    /// NUL-terminated UTF-8 localized / Chinese alias.
    pub display_name: *const c_char,
    /// NUL-terminated UTF-8 summary description.
    pub explain: *const c_char,
    /// Return value `SDT_*` type code.
    pub ret_type: DataType,
    /// Minimum accepted argument count.
    pub min_args: u16,
    /// Maximum accepted argument count (`ARGS_VARIADIC` for unbounded).
    pub max_args: u16,
    /// Command entry point (`PfnExecuteCmd`).
    pub func: PfnExecuteCmd,
}

// SAFETY: `EdkCmdDescriptor` contains only static NUL-terminated C string pointers
// and stateless `extern "C"` function pointers.
unsafe impl Sync for EdkCmdDescriptor {}

/// Compact C-ABI support library descriptor returned by `GetNewInf()`.
#[repr(C)]
#[derive(Copy, Clone)]
pub struct EdkLibDescriptor {
    /// OpenEasy support library format version (`LIB_FORMAT_VER == 2026_0101`).
    pub format_ver: Dword,
    /// NUL-terminated ASCII library name (e.g. `"edk_sample_mobile"`).
    pub name: *const c_char,
    /// NUL-terminated 32-hex library GUID.
    pub guid: *const c_char,
    /// Major library version.
    pub major_ver: u16,
    /// Minor library version.
    pub minor_ver: u16,
    /// Supported OS bitmask (`OS_*`).
    pub os_flags: Dword,
    /// Declared string encoding (`LANG_UTF8 == 5`).
    pub lang_id: i32,
    /// Library notification callback (`NotifyLib`).
    pub notify_lib: PfnNotifyLib,
    /// Number of entries in `cmds`.
    pub cmd_count: u32,
    /// Pointer to contiguous array of `cmd_count` command descriptors.
    pub cmds: *const EdkCmdDescriptor,
}

// SAFETY: `EdkLibDescriptor` points exclusively to immutable static metadata and
// `extern "C"` function pointers.
unsafe impl Sync for EdkLibDescriptor {}

// ============================================================================
// Compile-Time ABI Layout Assertions
// ============================================================================

const _: () = {
    assert!(size_of::<NotifyRet>() == size_of::<*const c_void>());
    assert!(size_of::<NotifyParam>() == size_of::<*const c_void>());
    assert!(size_of::<UnitRef>() == 8);
    assert!(NL_SYS_NOTIFY_FUNCTION == 1);
    assert!(NL_FREE_LIB_DATA == 6);
    assert!(NAS_GET_LANG_ID == 1004);
    assert!(NAS_GET_VER == 1005);
    assert!(NRS_FREE_ARY == 2023);
    assert!(NRS_MALLOC == 2024);
    assert!(NRS_MFREE == 2025);
    assert!(NRS_MREALLOC == 2026);
    assert!(NRS_RUNTIME_ERR == 2027);
    assert!(NRS_GET_PRG_TYPE == 2030);
    assert!(LANG_UTF8 == 5);
    assert!(LIB_FORMAT_VER == 2026_0101);
    assert!(SDT_INT == 0x8000_0301);
    assert!(SDT_DOUBLE == 0x8000_0601);
    assert!(SDT_TEXT == 0x8000_0004);
    assert!(SDT_BIN == 0x8000_0005);
};

#[cfg(target_pointer_width = "32")]
const _: () = {
    assert!(size_of::<StatementCallData>() == 8);
    assert!(size_of::<MDataValue>() == 8);
    assert!(size_of::<MDataInf>() == 12);
    assert!(offset_of!(MDataInf, dt_data_type) == 8);
};

#[cfg(target_pointer_width = "64")]
const _: () = {
    assert!(size_of::<StatementCallData>() == 16);
    assert!(size_of::<MDataValue>() == 16);
    assert!(size_of::<MDataInf>() == 20);
    assert!(offset_of!(MDataInf, dt_data_type) == 16);
};
