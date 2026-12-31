//! OpenEasy EDK C-ABI definitions for MiniERT.
//!
//! Strictly aligned with `edk/rust/crates/edk-abi/src/lib.rs` and
//! `edk/include/edk/abi.hpp` so platform-agnostic EDK support libraries
//! (`.so` / `.dylib` / `.dll`) can bind seamlessly to MiniERT via
//! `NL_SYS_NOTIFY_FUNCTION` and `mini_ert_notify_sys`.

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
/// Notification callback return value (pointer-width: 4B on 32-bit, 8B on 64-bit).
pub type NotifyRet = usize;
/// Notification callback parameter (pointer-width: 4B on 32-bit, 8B on 64-bit).
pub type NotifyParam = usize;

// ============================================================================
// Version & Language Constants (aligned with edk-abi)
// ============================================================================

pub const LEGACY_LIB_FORMAT_VER: Dword = 2000_0101;
pub const LIB_FORMAT_VER: Dword = 2026_0101;
pub const OPENEASY_SYSTEM_MAJOR_VER: i32 = 6;
pub const OPENEASY_SYSTEM_MINOR_VER: i32 = 0;
pub const ERT_MAJOR_VER: i32 = 1;
pub const ERT_MINOR_VER: i32 = 0;
pub const MINIERT_VERSION_STR: &str = "0.1.0";

/// Library language IDs (`Lang`, 4 bytes).
pub const LANG_GBK: i32 = 1;
pub const LANG_ENGLISH: i32 = 2;
pub const LANG_BIG5: i32 = 3;
pub const LANG_SHIFT_JIS: i32 = 4;
pub const LANG_UTF8: i32 = 5;

/// Easy Language program execution modes (`ProgramType`, 4 bytes).
pub const PT_EDIT_VER: i32 = 1;
pub const PT_DEBUG_RUN_VER: i32 = 2;
pub const PT_RELEASE_RUN_VER: i32 = 3;

/// Target OS flags (`OsFlag`, 4 bytes).
pub const OS_WINDOWS: u32 = 0x8000_0000;
pub const OS_LINUX: u32 = 0x4000_0000;
pub const OS_UNIX: u32 = 0x2000_0000;
pub const OS_ANDROID: u32 = 0x1000_0000;
pub const OS_ALL: u32 = 0xF000_0000;

// ============================================================================
// System Data Types (`SDT_*`, aligned with edk-abi)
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

// ============================================================================
// Host-to-Library (`NotifyLib` / `NL_*`) & Library-to-Host (`NotifySys`)
// ============================================================================

/// Host-to-library notification codes (`NL_*`, 4 bytes).
#[repr(transparent)]
#[derive(Copy, Clone, Debug, Default, PartialEq, Eq, Hash)]
pub struct NotifyLib(pub i32);

impl NotifyLib {
    pub const SYS_NOTIFY_FUNCTION: Self = Self(1);
    pub const FREE_LIB_DATA: Self = Self(6);
    pub const GET_CMD_FUNC_NAMES: Self = Self(14);
    pub const GET_NOTIFY_LIB_FUNC_NAME: Self = Self(15);
    pub const GET_DEPENDENT_LIBS: Self = Self(16);

    #[inline]
    pub const fn raw(self) -> i32 {
        self.0
    }
}

pub const NL_SYS_NOTIFY_FUNCTION: i32 = NotifyLib::SYS_NOTIFY_FUNCTION.raw();
pub const NL_FREE_LIB_DATA: i32 = NotifyLib::FREE_LIB_DATA.raw();

/// Library-to-host notification codes (`NAS_*` / `NRS_*`, 4 bytes).
#[repr(transparent)]
#[derive(Copy, Clone, Debug, Default, PartialEq, Eq, Hash)]
pub struct NotifySys(pub i32);

impl NotifySys {
    pub const NAS_GET_LANG_ID: Self = Self(1004);
    pub const NAS_GET_VER: Self = Self(1005);
    pub const NAS_GET_PATH: Self = Self(1006);

    pub const NRS_FREE_ARY: Self = Self(2023);
    pub const NRS_MALLOC: Self = Self(2024);
    pub const NRS_MFREE: Self = Self(2025);
    pub const NRS_MREALLOC: Self = Self(2026);
    pub const NRS_RUNTIME_ERR: Self = Self(2027);
    pub const NRS_EXIT_PROGRAM: Self = Self(2028);
    pub const NRS_GET_DATA_TYPE_KIND: Self = Self(2029);
    pub const NRS_GET_PRG_TYPE: Self = Self(2030);

    #[inline]
    pub const fn raw(self) -> i32 {
        self.0
    }
}

pub const NAS_GET_LANG_ID: i32 = NotifySys::NAS_GET_LANG_ID.raw();
pub const NAS_GET_VER: i32 = NotifySys::NAS_GET_VER.raw();
pub const NAS_GET_PATH: i32 = NotifySys::NAS_GET_PATH.raw();

pub const NRS_FREE_ARY: i32 = NotifySys::NRS_FREE_ARY.raw();
pub const NRS_MALLOC: i32 = NotifySys::NRS_MALLOC.raw();
pub const NRS_MFREE: i32 = NotifySys::NRS_MFREE.raw();
pub const NRS_MREALLOC: i32 = NotifySys::NRS_MREALLOC.raw();
pub const NRS_RUNTIME_ERR: i32 = NotifySys::NRS_RUNTIME_ERR.raw();
pub const NRS_EXIT_PROGRAM: i32 = NotifySys::NRS_EXIT_PROGRAM.raw();
pub const NRS_GET_DATA_TYPE_KIND: i32 = NotifySys::NRS_GET_DATA_TYPE_KIND.raw();
pub const NRS_GET_PRG_TYPE: i32 = NotifySys::NRS_GET_PRG_TYPE.raw();

/// Notification result codes (`NR_*`, pointer-width).
pub const NR_OK: NotifyRet = 0;
pub const NR_ERR: NotifyRet = !0usize;
pub const NR_DELAY_FREE: NotifyRet = 2015;

// ============================================================================
// Function Pointer Typedefs
// ============================================================================

/// Runtime notification callback passed to EDK support libraries.
pub type PfnNotifySys =
    unsafe extern "C" fn(msg: i32, param1: NotifyParam, param2: NotifyParam) -> NotifyRet;

/// Support library notification entry point invoked by the runtime host.
pub type PfnNotifyLib =
    unsafe extern "C" fn(msg: i32, param1: NotifyParam, param2: NotifyParam) -> NotifyRet;

/// EDK command execution callback signature.
pub type PfnExecuteCmd =
    unsafe extern "C" fn(ret_data: *mut MDataInf, arg_count: i32, arg_inf: *mut MDataInf);

// ============================================================================
// Minimal `MDataInf` C-ABI Layout (byte-identical to edk-abi)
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

    #[inline]
    pub const fn from_text(ptr: *mut c_char) -> Self {
        Self {
            value: MDataValue { text_ptr: ptr },
            dt_data_type: SDT_TEXT,
        }
    }
}

// ============================================================================
// MiniERT Platform Descriptor
// ============================================================================

/// Platform and ABI metadata exported by MiniERT.
#[repr(C)]
#[derive(Copy, Clone, Debug, PartialEq, Eq)]
pub struct MiniErtPlatformInfo {
    pub lib_format_ver: u32,
    pub ert_major: i32,
    pub ert_minor: i32,
    pub lang_id: i32,
    pub prg_type: i32,
    pub pointer_bits: u32,
    pub mdata_inf_size: u32,
    pub mdata_inf_dt_offset: u32,
    pub os_flag: u32,
}

impl MiniErtPlatformInfo {
    #[inline]
    pub const fn current() -> Self {
        let os_flag = if cfg!(target_os = "android") {
            OS_ANDROID
        } else if cfg!(target_os = "windows") {
            OS_WINDOWS
        } else if cfg!(target_os = "linux") {
            OS_LINUX
        } else {
            OS_UNIX
        };

        Self {
            lib_format_ver: LIB_FORMAT_VER,
            ert_major: ERT_MAJOR_VER,
            ert_minor: ERT_MINOR_VER,
            lang_id: LANG_UTF8,
            prg_type: PT_RELEASE_RUN_VER,
            pointer_bits: (size_of::<usize>() * 8) as u32,
            mdata_inf_size: size_of::<MDataInf>() as u32,
            mdata_inf_dt_offset: offset_of!(MDataInf, dt_data_type) as u32,
            os_flag,
        }
    }
}

#[inline]
pub const fn target_os_name() -> &'static str {
    if cfg!(target_os = "android") {
        "android"
    } else if cfg!(target_os = "windows") {
        "windows"
    } else if cfg!(target_os = "linux") {
        "linux"
    } else if cfg!(target_os = "ios") {
        "ios"
    } else if cfg!(target_os = "macos") {
        "macos"
    } else {
        "unknown"
    }
}

#[inline]
pub const fn target_arch_name() -> &'static str {
    if cfg!(target_arch = "aarch64") {
        "arm64-v8a"
    } else if cfg!(target_arch = "x86_64") {
        "x86_64"
    } else if cfg!(target_arch = "arm") {
        "armeabi-v7a"
    } else if cfg!(target_arch = "x86") {
        "x86"
    } else {
        "unknown"
    }
}

// ============================================================================
// Compile-Time ABI Layout Assertions (matching edk-abi)
// ============================================================================

const _: () = {
    assert!(size_of::<NotifySys>() == 4);
    assert!(size_of::<NotifyLib>() == 4);
    assert!(size_of::<NotifyRet>() == size_of::<*const c_void>());
    assert!(size_of::<NotifyParam>() == size_of::<*const c_void>());
    assert!(size_of::<UnitRef>() == 8);
    assert!(NRS_FREE_ARY == 2023);
    assert!(NRS_MALLOC == 2024);
    assert!(NRS_MFREE == 2025);
    assert!(NRS_MREALLOC == 2026);
    assert!(NRS_RUNTIME_ERR == 2027);
    assert!(NRS_GET_PRG_TYPE == 2030);
    assert!(NAS_GET_LANG_ID == 1004);
    assert!(NAS_GET_VER == 1005);
    assert!(NL_SYS_NOTIFY_FUNCTION == 1);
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
