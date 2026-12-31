//! Safe EDK support library host (`EdkLibraryHost`) backed by MiniERT.
//!
//! Responsibilities:
//! - Binds any C-ABI `EdkLibDescriptor` to MiniERT via `miniert_bind_support_lib`
//!   (`NL_SYS_NOTIFY_FUNCTION`).
//! - Dispatches commands by name or index, marshaling `EdkHostArg` inputs and
//!   wrapping return slots in RAII `EdkHostResult`.
//! - Captures before/after `AllocStats` snapshots to enforce strict zero-leak
//!   invariants across command calls.
//! - Cleanly sends `NL_FREE_LIB_DATA` to the support library on `Drop`.

use core::ffi::{c_char, CStr};
use core::fmt;
use core::mem::{align_of, offset_of, size_of};
use core::ptr;
use core::slice;

use openeasy_edk_sample_fne::edk_abi::{
    EdkLibDescriptor, MDataInf as FneMDataInf, PfnExecuteCmd, PfnNotifyLib,
};
use openeasy_miniert::abi::{
    DataType, MDataInf as MiniMDataInf, LIB_FORMAT_VER, NL_FREE_LIB_DATA, NR_OK,
};
use openeasy_miniert::allocator::{alloc_stats, AllocStats};
use openeasy_miniert::notify::miniert_bind_support_lib;

use crate::value::EdkHostArg;
use crate::value::EdkHostResult;

// ============================================================================
// Compile-Time Cross-Crate EDK C-ABI Layout Proof
// ============================================================================
// `openeasy-edk-sample-fne` has ZERO dependency on `openeasy-miniert`, yet both
// independently implement the OpenEasy EDK C-ABI. These assertions prove at
// compile time that their layouts and protocol codes are byte-identical.
const _: () = {
    assert!(size_of::<MiniMDataInf>() == size_of::<FneMDataInf>());
    assert!(align_of::<MiniMDataInf>() == align_of::<FneMDataInf>());
    assert!(offset_of!(MiniMDataInf, dt_data_type) == offset_of!(FneMDataInf, dt_data_type));
    assert!(openeasy_miniert::abi::LIB_FORMAT_VER == openeasy_edk_sample_fne::LIB_FORMAT_VER);
    assert!(openeasy_miniert::abi::LANG_UTF8 == openeasy_edk_sample_fne::LANG_UTF8);
    assert!(openeasy_miniert::abi::SDT_NULL == openeasy_edk_sample_fne::SDT_NULL);
    assert!(openeasy_miniert::abi::SDT_INT == openeasy_edk_sample_fne::SDT_INT);
    assert!(openeasy_miniert::abi::SDT_DOUBLE == openeasy_edk_sample_fne::SDT_DOUBLE);
    assert!(openeasy_miniert::abi::SDT_TEXT == openeasy_edk_sample_fne::SDT_TEXT);
    assert!(openeasy_miniert::abi::SDT_BIN == openeasy_edk_sample_fne::SDT_BIN);
    assert!(
        openeasy_miniert::abi::NL_SYS_NOTIFY_FUNCTION
            == openeasy_edk_sample_fne::NL_SYS_NOTIFY_FUNCTION
    );
    assert!(openeasy_miniert::abi::NL_FREE_LIB_DATA == openeasy_edk_sample_fne::NL_FREE_LIB_DATA);
    assert!(openeasy_miniert::abi::NAS_GET_LANG_ID == openeasy_edk_sample_fne::NAS_GET_LANG_ID);
    assert!(openeasy_miniert::abi::NRS_MALLOC == openeasy_edk_sample_fne::NRS_MALLOC);
    assert!(openeasy_miniert::abi::NRS_MFREE == openeasy_edk_sample_fne::NRS_MFREE);
    assert!(openeasy_miniert::abi::NRS_MREALLOC == openeasy_edk_sample_fne::NRS_MREALLOC);
    assert!(openeasy_miniert::abi::NRS_RUNTIME_ERR == openeasy_edk_sample_fne::NRS_RUNTIME_ERR);
};

// ============================================================================
// Host Errors & Allocator Snapshot Delta
// ============================================================================

/// Error returned by `EdkLibraryHost` operations.
#[derive(Clone, Debug, PartialEq, Eq)]
pub enum HostError {
    /// `GetNewInf()` returned a null descriptor pointer.
    NullDescriptor,
    /// Descriptor format version does not match `LIB_FORMAT_VER (2026_0101)`.
    UnsupportedFormatVersion { got: u32, expected: u32 },
    /// Descriptor declared `cmd_count > 0` with a null command table pointer.
    NullCommandTable,
    /// Support library rejected `NL_SYS_NOTIFY_FUNCTION` during binding.
    BindFailed { notify_ret: usize },
    /// No command with the given name exists in this library.
    CommandNotFound(String),
    /// Command index is out of bounds.
    CommandIndexOutOfBounds { index: usize, count: usize },
    /// Active heap blocks or bytes did not return to baseline after dropping `EdkHostResult`.
    MemoryLeakDetected {
        before: AllocStats,
        after: AllocStats,
    },
}

impl fmt::Display for HostError {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Self::NullDescriptor => write!(f, "EDK library descriptor pointer is null"),
            Self::UnsupportedFormatVersion { got, expected } => {
                write!(
                    f,
                    "unsupported EDK lib format version {got} (expected {expected})"
                )
            }
            Self::NullCommandTable => {
                write!(f, "EDK library descriptor has cmd_count > 0 but cmds is null")
            }
            Self::BindFailed { notify_ret } => {
                write!(
                    f,
                    "support library rejected NL_SYS_NOTIFY_FUNCTION with code {notify_ret:#x}"
                )
            }
            Self::CommandNotFound(name) => write!(f, "EDK command not found: '{name}'"),
            Self::CommandIndexOutOfBounds { index, count } => {
                write!(
                    f,
                    "EDK command index {index} out of bounds (count = {count})"
                )
            }
            Self::MemoryLeakDetected { before, after } => write!(
                f,
                "MiniERT memory leak detected: active_blocks {} -> {}, active_bytes {} -> {}",
                before.active_blocks, after.active_blocks, before.active_bytes, after.active_bytes
            ),
        }
    }
}

impl std::error::Error for HostError {}

/// Before/after MiniERT allocator telemetry captured around an EDK call.
#[derive(Copy, Clone, Debug, PartialEq, Eq)]
pub struct AllocDelta {
    pub before: AllocStats,
    pub after: AllocStats,
}

impl AllocDelta {
    /// Returns `true` when active blocks and active bytes match baseline exactly.
    #[inline]
    pub const fn is_zero_leak(&self) -> bool {
        self.after.active_blocks == self.before.active_blocks
            && self.after.active_bytes == self.before.active_bytes
    }

    /// Number of `NRS_MALLOC` calls recorded during the measured window.
    #[inline]
    pub const fn allocs(&self) -> u64 {
        self.after.total_allocs.saturating_sub(self.before.total_allocs)
    }

    /// Number of `NRS_MFREE` calls recorded during the measured window.
    #[inline]
    pub const fn frees(&self) -> u64 {
        self.after.total_frees.saturating_sub(self.before.total_frees)
    }

    /// Number of `NRS_MREALLOC` calls recorded during the measured window.
    #[inline]
    pub const fn reallocs(&self) -> u64 {
        self.after
            .total_reallocs
            .saturating_sub(self.before.total_reallocs)
    }
}

/// Result of a tracked EDK call that captures live allocator metrics both before
/// and immediately after execution (while `result` is still live).
pub struct TrackedCall {
    pub result: EdkHostResult,
    pub before: AllocStats,
    pub while_live: AllocStats,
}

impl TrackedCall {
    /// Drops `result` (releasing any `SDT_TEXT` / `SDT_BIN` buffer via `NRS_MFREE`)
    /// and verifies that MiniERT's `active_blocks` and `active_bytes` return
    /// identically to `before`.
    pub fn release_and_verify_zero_leak(self) -> Result<AllocDelta, HostError> {
        let before = self.before;
        drop(self.result);
        let after = alloc_stats();
        let delta = AllocDelta { before, after };
        if !delta.is_zero_leak() {
            return Err(HostError::MemoryLeakDetected { before, after });
        }
        Ok(delta)
    }
}

// ============================================================================
// Command Metadata & `EdkLibraryHost`
// ============================================================================

/// Read-only metadata for a command exported by a bound EDK library.
#[derive(Clone, Debug)]
pub struct BoundCommandInfo {
    pub index: usize,
    pub name: String,
    pub display_name: String,
    pub explain: String,
    pub ret_type: DataType,
    pub min_args: u16,
    pub max_args: u16,
    func: PfnExecuteCmd,
}

#[inline]
unsafe fn cstr_to_string(ptr: *const c_char) -> String {
    if ptr.is_null() {
        String::new()
    } else {
        CStr::from_ptr(ptr).to_string_lossy().into_owned()
    }
}

/// Safe RAII host binding an EDK support library to MiniERT.
///
/// On construction (`bind`), injects `mini_ert_notify_sys` into the support
/// library via `miniert_bind_support_lib` (`NL_SYS_NOTIFY_FUNCTION`).
/// On `Drop`, sends `NL_FREE_LIB_DATA` so the library releases host bindings cleanly.
pub struct EdkLibraryHost {
    name: String,
    guid: String,
    major_ver: u16,
    minor_ver: u16,
    lang_id: i32,
    notify_lib: PfnNotifyLib,
    commands: Vec<BoundCommandInfo>,
}

impl EdkLibraryHost {
    /// Binds any C-ABI `EdkLibDescriptor` to MiniERT via `miniert_bind_support_lib`.
    ///
    /// # Safety
    /// `desc_ptr` must be null or point to a valid static `EdkLibDescriptor`
    /// whose `notify_lib` and `cmds[..cmd_count]` pointers follow the EDK C-ABI.
    pub unsafe fn bind(desc_ptr: *const EdkLibDescriptor) -> Result<Self, HostError> {
        if desc_ptr.is_null() {
            return Err(HostError::NullDescriptor);
        }

        let desc = &*desc_ptr;
        if desc.format_ver != LIB_FORMAT_VER {
            return Err(HostError::UnsupportedFormatVersion {
                got: desc.format_ver,
                expected: LIB_FORMAT_VER,
            });
        }
        if desc.cmd_count > 0 && desc.cmds.is_null() {
            return Err(HostError::NullCommandTable);
        }

        let bind_ret = miniert_bind_support_lib(desc.notify_lib);
        if bind_ret != NR_OK {
            return Err(HostError::BindFailed {
                notify_ret: bind_ret,
            });
        }

        let raw_cmds = if desc.cmd_count == 0 {
            &[][..]
        } else {
            slice::from_raw_parts(desc.cmds, desc.cmd_count as usize)
        };

        let mut commands = Vec::with_capacity(raw_cmds.len());
        for (index, raw) in raw_cmds.iter().enumerate() {
            commands.push(BoundCommandInfo {
                index,
                name: cstr_to_string(raw.name),
                display_name: cstr_to_string(raw.display_name),
                explain: cstr_to_string(raw.explain),
                ret_type: raw.ret_type,
                min_args: raw.min_args,
                max_args: raw.max_args,
                func: raw.func,
            });
        }

        Ok(Self {
            name: cstr_to_string(desc.name),
            guid: cstr_to_string(desc.guid),
            major_ver: desc.major_ver,
            minor_ver: desc.minor_ver,
            lang_id: desc.lang_id,
            notify_lib: desc.notify_lib,
            commands,
        })
    }

    /// Safe convenience constructor that binds the bundled `openeasy-edk-sample-fne`
    /// library via its C-ABI `GetNewInf()` entry point.
    pub fn bind_sample_lib() -> Result<Self, HostError> {
        // SAFETY: `openeasy_edk_sample_fne::GetNewInf()` returns a valid static
        // `EdkLibDescriptor` pointer.
        unsafe { Self::bind(openeasy_edk_sample_fne::GetNewInf()) }
    }

    #[inline]
    pub fn name(&self) -> &str {
        &self.name
    }

    #[inline]
    pub fn guid(&self) -> &str {
        &self.guid
    }

    #[inline]
    pub fn version(&self) -> (u16, u16) {
        (self.major_ver, self.minor_ver)
    }

    #[inline]
    pub fn lang_id(&self) -> i32 {
        self.lang_id
    }

    #[inline]
    pub fn commands(&self) -> &[BoundCommandInfo] {
        &self.commands
    }

    #[inline]
    pub fn find_command_index(&self, name: &str) -> Option<usize> {
        self.commands.iter().position(|c| c.name == name)
    }

    /// Captures the current global MiniERT allocator statistics snapshot.
    #[inline]
    pub fn alloc_stats(&self) -> AllocStats {
        alloc_stats()
    }

    /// Dispatches a bound EDK command by zero-based table index.
    pub fn call_by_index(
        &self,
        index: usize,
        args: &[EdkHostArg],
    ) -> Result<EdkHostResult, HostError> {
        let Some(cmd) = self.commands.get(index) else {
            return Err(HostError::CommandIndexOutOfBounds {
                index,
                count: self.commands.len(),
            });
        };

        let mut raw_args: Vec<MiniMDataInf> = args.iter().map(EdkHostArg::to_mdata_inf).collect();
        let mut raw_ret = MiniMDataInf::zeroed();

        let arg_ptr = if raw_args.is_empty() {
            ptr::null_mut()
        } else {
            raw_args.as_mut_ptr().cast::<FneMDataInf>()
        };

        // SAFETY:
        // - Compile-time assertions above guarantee `MiniMDataInf` and `FneMDataInf`
        //   are byte-identical packed C-ABI structs.
        // - `raw_args` borrows pointers from `args`, which stay valid for the entire
        //   duration of `(cmd.func)(...)`.
        // - Ownership of any `SDT_TEXT` / `SDT_BIN` return buffer written to `raw_ret`
        //   transfers directly into the RAII `EdkHostResult`.
        unsafe {
            (cmd.func)(
                (&mut raw_ret as *mut MiniMDataInf).cast::<FneMDataInf>(),
                raw_args.len() as i32,
                arg_ptr,
            );
            Ok(EdkHostResult::from_raw_owned(raw_ret))
        }
    }

    /// Dispatches a bound EDK command by canonical name.
    pub fn call_by_name(
        &self,
        name: &str,
        args: &[EdkHostArg],
    ) -> Result<EdkHostResult, HostError> {
        let index = self
            .find_command_index(name)
            .ok_or_else(|| HostError::CommandNotFound(name.to_owned()))?;
        self.call_by_index(index, args)
    }

    /// Invokes a command while recording before/after allocator snapshots so the
    /// caller can inspect the live allocation and enforce zero leaks on release.
    pub fn call_tracked(
        &self,
        name: &str,
        args: &[EdkHostArg],
    ) -> Result<TrackedCall, HostError> {
        let before = alloc_stats();
        let result = self.call_by_name(name, args)?;
        let while_live = alloc_stats();
        Ok(TrackedCall {
            result,
            before,
            while_live,
        })
    }

    /// Invokes a command by name, passes `&EdkHostResult` to `inspect`, drops the
    /// RAII return value (triggering `NRS_MFREE`), and enforces that MiniERT's
    /// active blocks & bytes return identically to the pre-call snapshot.
    pub fn call_checked<R, F>(
        &self,
        name: &str,
        args: &[EdkHostArg],
        inspect: F,
    ) -> Result<(R, AllocDelta), HostError>
    where
        F: FnOnce(&EdkHostResult) -> R,
    {
        let before = alloc_stats();
        let result = self.call_by_name(name, args)?;
        let output = inspect(&result);
        drop(result);
        let after = alloc_stats();
        let delta = AllocDelta { before, after };
        if !delta.is_zero_leak() {
            return Err(HostError::MemoryLeakDetected { before, after });
        }
        Ok((output, delta))
    }
}

impl Drop for EdkLibraryHost {
    fn drop(&mut self) {
        // SAFETY: `self.notify_lib` is a valid EDK `PfnNotifyLib` previously bound
        // during `EdkLibraryHost::bind`.
        unsafe {
            let _ = (self.notify_lib)(NL_FREE_LIB_DATA, 0, 0);
        }
    }
}
