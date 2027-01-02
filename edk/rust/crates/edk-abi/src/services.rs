//! Runtime extension vtables and tables: shared async coroutine vtable (`1045`),
//! UI thread timer host (`1052`), extended target platform table (`1055`), and
//! ERT named service registry (`1056..1058`).

use core::ffi::{c_char, c_void};
use core::mem::size_of;

use crate::flags::OsFlag;
use crate::primitives::Bool;
use crate::types::MDataInf;

// ============================================================================
// 1. Shared Async Coroutine Runtime C-ABI (NotifyLib::NAS_GET_ASYNC_VTABLE = 1045)
// ============================================================================

pub const ASYNC_ABI_VERSION: u32 = 1;

pub type PfnCoroResume = unsafe extern "C" fn(coro_hdl: *mut c_void);
pub type PfnTaskCompleteCb = unsafe extern "C" fn(task_id: i64, ctx: *mut c_void);
pub type PfnBlockingThunk = unsafe extern "C" fn(env: *mut c_void, out_ret: *mut MDataInf);

/// Packed layout matching `%easy_record_00010035 = type <{ i32, ptr, ptr, ptr }>` (`错误信息`).
#[repr(C, packed)]
#[derive(Copy, Clone)]
pub struct ErrorInfoData {
    pub code: i32,
    pub msg: *mut c_char,
    pub source: *mut c_char,
    pub trace: *mut c_char,
}

impl ErrorInfoData {
    #[inline]
    pub const fn zeroed() -> Self {
        Self {
            code: 0,
            msg: core::ptr::null_mut(),
            source: core::ptr::null_mut(),
            trace: core::ptr::null_mut(),
        }
    }
}

pub type PfnBlockingFallibleThunk =
    unsafe extern "C" fn(env: *mut c_void, out_ret: *mut MDataInf, out_err: *mut ErrorInfoData);

#[repr(C)]
pub struct AsyncVTable {
    pub abi_version: u32,
    pub struct_size: u32,
    pub create_task: unsafe extern "C" fn() -> i64,
    pub retain_task: unsafe extern "C" fn(task_id: i64),
    pub release_task: unsafe extern "C" fn(task_id: i64),
    pub cancel_task: unsafe extern "C" fn(task_id: i64),
    pub is_done: unsafe extern "C" fn(task_id: i64) -> Bool,
    pub complete_mdata: unsafe extern "C" fn(task_id: i64, val: *const MDataInf),
    pub complete_text_utf8: unsafe extern "C" fn(task_id: i64, ptr: *const u8, len: usize),
    pub complete_bin: unsafe extern "C" fn(task_id: i64, ptr: *const u8, len: usize),
    pub complete_i64: unsafe extern "C" fn(task_id: i64, val: i64),
    pub try_poll_coro: unsafe extern "C" fn(
        awaited_task_id: i64,
        resume_fn: PfnCoroResume,
        coro_hdl: *mut c_void,
        out_val: *mut MDataInf,
    ) -> Bool,
    pub take_result: unsafe extern "C" fn(awaited_task_id: i64, out_val: *mut MDataInf) -> Bool,
    pub block_on: unsafe extern "C" fn(task_id: i64, out_val: *mut MDataInf) -> Bool,
    pub on_complete: unsafe extern "C" fn(
        task_id: i64,
        cb: PfnTaskCompleteCb,
        ctx: *mut c_void,
    ) -> Bool,
    pub spawn_coro: unsafe extern "C" fn(resume_fn: PfnCoroResume, coro_hdl: *mut c_void),
    pub spawn_blocking: unsafe extern "C" fn(run_fn: PfnBlockingThunk, env: *mut c_void) -> i64,
    pub sleep_ms: unsafe extern "C" fn(ms: i32) -> i64,
    pub join_all: unsafe extern "C" fn(task_ids: *const i64, count: i32) -> i64,
    pub complete_error: unsafe extern "C" fn(
        task_id: i64,
        code: i32,
        msg_ptr: *const u8,
        msg_len: usize,
        src_ptr: *const u8,
        src_len: usize,
    ),
    pub take_error: unsafe extern "C" fn(task_id: i64, out_err: *mut ErrorInfoData) -> Bool,
    pub join_all_timeout:
        unsafe extern "C" fn(task_ids: *const i64, count: i32, timeout_ms: i32) -> i64,
    pub spawn_blocking_fallible:
        unsafe extern "C" fn(run_fn: PfnBlockingFallibleThunk, env: *mut c_void) -> i64,
    pub complete_error_trace: unsafe extern "C" fn(
        task_id: i64,
        code: i32,
        msg_ptr: *const u8,
        msg_len: usize,
        src_ptr: *const u8,
        src_len: usize,
        trace_ptr: *const u8,
        trace_len: usize,
    ),
}

unsafe impl Sync for AsyncVTable {}

// ============================================================================
// 2. UI Thread Timer Host Dispatch C-ABI (NotifySys::NAS_REGISTER_UI_TIMER_HOST = 1052)
// ============================================================================

pub type PfnUiTimerCallback = unsafe extern "C" fn(ctx: *mut c_void);

#[repr(C)]
#[derive(Copy, Clone)]
pub struct UiTimerHostVTable {
    pub abi_version: u32,
    pub struct_size: u32,
    pub post_ex: unsafe extern "C" fn(
        exec: PfnUiTimerCallback,
        release: PfnUiTimerCallback,
        ctx: *mut c_void,
    ) -> Bool,
    pub is_ui_thread: unsafe extern "C" fn() -> Bool,
}

unsafe impl Sync for UiTimerHostVTable {}

// ============================================================================
// 3. Extended Target Platform Support Table C-ABI (NotifyLib::NAS_GET_PLATFORM_TABLE = 1055)
// ============================================================================

pub const PLATFORM_TABLE_ABI_VERSION: u32 = 1;
pub const MAX_PLATFORM_OVERRIDES: u32 = 4096;

define_abi_flags! {
    /// 64-bit extended OS platform mask (`edk::platform::ExtOs`).
    pub struct ExtOs(u64);
    NONE = 0;
    WINDOWS = 1u64 << 0;
    LINUX = 1u64 << 1;
    UNIX = 1u64 << 2;
    ANDROID = 1u64 << 3;
    HARMONY_OS = 1u64 << 4;
    IOS = 1u64 << 5;
    MAC_OS = 1u64 << 6;
    LEGACY_ALL = (1u64 << 0) | (1u64 << 1) | (1u64 << 2) | (1u64 << 3);
    KNOWN_ALL = (1u64 << 0) | (1u64 << 1) | (1u64 << 2) | (1u64 << 3) | (1u64 << 4) | (1u64 << 5) | (1u64 << 6);
}

define_abi_enum! {
    /// Target entity kind in `PlatformOverride::kind`.
    pub struct PlatformEntryKind(u32);
    COMMAND = 0;
    DATA_TYPE = 1;
}

define_abi_enum! {
    /// Merge mode in `PlatformOverride::mode`.
    pub struct PlatformOverrideMode(u32);
    REPLACE = 0;
    EXCLUDE = 1;
    INCLUDE = 2;
}

define_abi_flags! {
    /// Policy flags in `PlatformSupportTable::table_flags`.
    pub struct PlatformTableFlags(u32);
    NONE = 0;
    DEFAULTS_REQUIRE_LEGACY_LINUX = 1u32 << 0;
    DEFAULTS_REQUIRE_LEGACY_ANDROID = 1u32 << 1;
}

/// Single command or data-type platform override (24 bytes on both x86 and x64).
#[repr(C)]
#[derive(Copy, Clone, Debug, PartialEq, Eq)]
pub struct PlatformOverride {
    pub kind: u32,
    pub index: u32,
    pub mode: u32,
    pub reserved: u32,
    pub os_mask: u64,
}

impl PlatformOverride {
    #[inline]
    pub const fn new(
        kind: PlatformEntryKind,
        index: u32,
        mode: PlatformOverrideMode,
        os: ExtOs,
    ) -> Self {
        Self {
            kind: kind.raw(),
            index,
            mode: mode.raw(),
            reserved: 0,
            os_mask: os.raw(),
        }
    }

    #[inline]
    pub const fn exclude_cmd(index: u32, os: ExtOs) -> Self {
        Self::new(
            PlatformEntryKind::COMMAND,
            index,
            PlatformOverrideMode::EXCLUDE,
            os,
        )
    }

    #[inline]
    pub const fn include_cmd(index: u32, os: ExtOs) -> Self {
        Self::new(
            PlatformEntryKind::COMMAND,
            index,
            PlatformOverrideMode::INCLUDE,
            os,
        )
    }

    #[inline]
    pub const fn replace_cmd(index: u32, os: ExtOs) -> Self {
        Self::new(
            PlatformEntryKind::COMMAND,
            index,
            PlatformOverrideMode::REPLACE,
            os,
        )
    }

    #[inline]
    pub const fn exclude_type(index: u32, os: ExtOs) -> Self {
        Self::new(
            PlatformEntryKind::DATA_TYPE,
            index,
            PlatformOverrideMode::EXCLUDE,
            os,
        )
    }

    #[inline]
    pub const fn include_type(index: u32, os: ExtOs) -> Self {
        Self::new(
            PlatformEntryKind::DATA_TYPE,
            index,
            PlatformOverrideMode::INCLUDE,
            os,
        )
    }
}

/// C-ABI platform support declaration returned by `NotifyLib::NAS_GET_PLATFORM_TABLE (1055)`.
#[repr(C)]
#[derive(Copy, Clone, Debug)]
pub struct PlatformSupportTable {
    pub abi_version: u32,
    pub struct_size: u32,
    pub lib_os: u64,
    pub default_cmd_os: u64,
    pub default_type_os: u64,
    pub override_count: u32,
    pub table_flags: u32,
    pub overrides: *const PlatformOverride,
}

unsafe impl Sync for PlatformSupportTable {}

impl PlatformSupportTable {
    #[inline]
    pub const fn new(
        lib_os: ExtOs,
        default_cmd_os: ExtOs,
        default_type_os: ExtOs,
        table_flags: PlatformTableFlags,
        overrides: &'static [PlatformOverride],
    ) -> Self {
        Self {
            abi_version: PLATFORM_TABLE_ABI_VERSION,
            struct_size: size_of::<Self>() as u32,
            lib_os: lib_os.raw(),
            default_cmd_os: default_cmd_os.raw(),
            default_type_os: default_type_os.raw(),
            override_count: overrides.len() as u32,
            table_flags: table_flags.raw(),
            overrides: if overrides.is_empty() {
                core::ptr::null()
            } else {
                overrides.as_ptr()
            },
        }
    }

    #[inline]
    pub const fn simple(os: ExtOs) -> Self {
        Self::new(os, os, os, PlatformTableFlags::NONE, &[])
    }
}

#[inline]
pub const fn from_legacy_os_bits(legacy32: u32) -> u64 {
    let mut out = 0u64;
    if (legacy32 & OsFlag::WINDOWS.raw()) != 0 {
        out |= ExtOs::WINDOWS.raw();
    }
    if (legacy32 & OsFlag::LINUX.raw()) != 0 {
        out |= ExtOs::LINUX.raw();
    }
    if (legacy32 & OsFlag::UNIX.raw()) != 0 {
        out |= ExtOs::UNIX.raw();
    }
    if (legacy32 & OsFlag::ANDROID.raw()) != 0 {
        out |= ExtOs::ANDROID.raw();
    }
    out
}

#[inline]
pub const fn to_legacy_os_bits(ext_mask: u64) -> u32 {
    let mut out = 0u32;
    if (ext_mask & ExtOs::WINDOWS.raw()) != 0 {
        out |= OsFlag::WINDOWS.raw();
    }
    if (ext_mask & ExtOs::LINUX.raw()) != 0 {
        out |= OsFlag::LINUX.raw();
    }
    if (ext_mask & ExtOs::UNIX.raw()) != 0 {
        out |= OsFlag::UNIX.raw();
    }
    if (ext_mask & ExtOs::ANDROID.raw()) != 0 {
        out |= OsFlag::ANDROID.raw();
    }
    out
}

// ============================================================================
// 4. ERT Named Service Registry C-ABI (mirrors edk/include/edk/service_registry.hpp)
// ============================================================================

pub const SERVICE_ABI_VERSION: u32 = 1;
pub const SERVICE_FLAG_NONE: u32 = 0;
pub const SERVICE_FLAG_THREAD_CONFINED: u32 = 1u32 << 0;

pub const SERVICE_NAME_JSON: &str = "ert.json";
pub const SERVICE_NAME_ASYNC: &str = "ert.async";
pub const SERVICE_NAME_WINDOW: &str = "ert.window";
pub const SERVICE_NAME_PRINTER: &str = "ert.printer";
pub const SERVICE_NAME_GUI: &str = "ert.gui";
pub const SERVICE_NAME_UI_TIMER_HOST: &str = "ert.ui_timer_host";

pub const SERVICE_NAME_JSON_CSTR: &[u8] = b"ert.json\0";
pub const SERVICE_NAME_ASYNC_CSTR: &[u8] = b"ert.async\0";
pub const SERVICE_NAME_WINDOW_CSTR: &[u8] = b"ert.window\0";
pub const SERVICE_NAME_PRINTER_CSTR: &[u8] = b"ert.printer\0";
pub const SERVICE_NAME_GUI_CSTR: &[u8] = b"ert.gui\0";
pub const SERVICE_NAME_UI_TIMER_HOST_CSTR: &[u8] = b"ert.ui_timer_host\0";

/// Optional teardown callback invoked when a registered service is unregistered or shut down.
pub type PfnServiceShutdown = unsafe extern "C" fn(vtable: *mut c_void, user_data: *mut c_void);

/// C-ABI service registration descriptor (`NotifySys::NAS_REGISTER_SERVICE = 1056`).
#[repr(C)]
#[derive(Copy, Clone, Debug)]
pub struct ServiceDesc {
    pub struct_size: u32,
    pub version: u32,
    pub flags: u32,
    pub reserved: u32,
    pub name: *const c_char,
    pub vtable: *const c_void,
    pub shutdown: Option<PfnServiceShutdown>,
    pub user_data: *mut c_void,
}

unsafe impl Sync for ServiceDesc {}

impl ServiceDesc {
    #[inline]
    pub const fn new(
        name: *const c_char,
        version: u32,
        flags: u32,
        vtable: *const c_void,
        shutdown: Option<PfnServiceShutdown>,
        user_data: *mut c_void,
    ) -> Self {
        Self {
            struct_size: size_of::<Self>() as u32,
            version,
            flags,
            reserved: 0,
            name,
            vtable,
            shutdown,
            user_data,
        }
    }
}

/// C-ABI service query descriptor (`NotifySys::NAS_QUERY_SERVICE = 1058`).
#[repr(C)]
#[derive(Copy, Clone, Debug)]
pub struct ServiceQuery {
    pub struct_size: u32,
    pub min_version: u32,
    pub name: *const c_char,
    pub out_version: u32,
    pub out_flags: u32,
    pub out_vtable: *const c_void,
}

impl ServiceQuery {
    #[inline]
    pub const fn new(name: *const c_char, min_version: u32) -> Self {
        Self {
            struct_size: size_of::<Self>() as u32,
            min_version,
            name,
            out_version: 0,
            out_flags: 0,
            out_vtable: core::ptr::null(),
        }
    }
}
