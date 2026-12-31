//! Dynamic EDK support library host (`dlopen` / `LoadLibraryA`) for MiniERT.
//!
//! Loads standalone OpenEasy EDK C-ABI shared libraries (`.so` / `.dylib` / `.dll`)
//! at runtime with zero external crate dependencies, resolves `GetNewInf` (with
//! fallback to `NotifyLib`), binds them to MiniERT via `miniert_bind_support_lib`
//! (`NL_SYS_NOTIFY_FUNCTION`), dispatches commands, immediately releases host-owned
//! `SDT_TEXT` / `SDT_BIN` buffers through `mini_ert_notify_sys(NRS_MFREE, ...)`,
//! and tracks before/after allocator deltas for zero-leak verification.

use core::ffi::{c_char, c_void, CStr};
use core::mem::{offset_of, size_of};
use core::ptr;
use core::slice;
use std::collections::HashMap;
use std::ffi::CString;
use std::sync::atomic::{AtomicU64, Ordering};
use std::sync::{Mutex, OnceLock};

use crate::abi::{
    DataType, Dword, MDataInf, PfnExecuteCmd, PfnNotifyLib, LIB_FORMAT_VER, NL_FREE_LIB_DATA,
    NRS_MFREE, NR_OK, SDT_BIN, SDT_DOUBLE, SDT_INT, SDT_NULL, SDT_TEXT,
};
use crate::allocator::alloc_stats;
use crate::notify::{mini_ert_notify_sys, miniert_bind_support_lib};

// ============================================================================
// EDK Descriptor C-ABI (byte-for-byte aligned with `edk-sample-fne/src/edk_abi.rs`)
// ============================================================================

/// Unlimited maximum argument sentinel for variadic commands (`EdkCmdDescriptor::max_args`).
pub const ARGS_VARIADIC: u16 = u16::MAX;

/// Standard OpenEasy `SDT_BIN` 8-byte header magic (`[u32 header = 1][u32 byte_len][payload...]`).
pub const SDT_BIN_HEADER_MAGIC: u32 = 1;
pub const SDT_BIN_HEADER_BYTES: usize = 8;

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
    pub func: Option<PfnExecuteCmd>,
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
    pub notify_lib: Option<PfnNotifyLib>,
    /// Number of entries in `cmds`.
    pub cmd_count: u32,
    /// Pointer to contiguous array of `cmd_count` command descriptors.
    pub cmds: *const EdkCmdDescriptor,
}

// SAFETY: `EdkLibDescriptor` points exclusively to immutable static metadata and
// `extern "C"` function pointers.
unsafe impl Sync for EdkLibDescriptor {}

/// Entry point signature for standard EDK `GetNewInf()`.
pub type PfnGetNewInf = unsafe extern "C" fn() -> *const EdkLibDescriptor;

// Compile-time layout verification matching `edk-sample-fne/src/edk_abi.rs`.
const _: () = {
    assert!(size_of::<Option<PfnExecuteCmd>>() == size_of::<PfnExecuteCmd>());
    assert!(size_of::<Option<PfnNotifyLib>>() == size_of::<PfnNotifyLib>());
    assert!(offset_of!(EdkCmdDescriptor, name) == 0);
    assert!(offset_of!(EdkLibDescriptor, format_ver) == 0);
};

// ============================================================================
// Minimal Zero-Dependency OS Dynamic Loader FFI
// ============================================================================

#[cfg(unix)]
mod sys {
    use core::ffi::{c_char, c_int, c_void, CStr};
    use std::ffi::CString;

    const RTLD_NOW: c_int = 2;

    extern "C" {
        fn dlopen(filename: *const c_char, flags: c_int) -> *mut c_void;
        fn dlsym(handle: *mut c_void, symbol: *const c_char) -> *mut c_void;
        fn dlclose(handle: *mut c_void) -> c_int;
        fn dlerror() -> *const c_char;
    }

    unsafe fn last_dlerror() -> String {
        let err = dlerror();
        if err.is_null() {
            "unknown dlopen error".to_owned()
        } else {
            CStr::from_ptr(err).to_string_lossy().into_owned()
        }
    }

    pub unsafe fn open_library(path: &CString) -> Result<*mut c_void, String> {
        let _ = dlerror();
        let handle = dlopen(path.as_ptr(), RTLD_NOW);
        if handle.is_null() {
            Err(format!("dlopen failed: {}", last_dlerror()))
        } else {
            Ok(handle)
        }
    }

    pub unsafe fn get_symbol(handle: *mut c_void, symbol: &str) -> Result<*mut c_void, String> {
        let sym = CString::new(symbol)
            .map_err(|_| format!("symbol name '{symbol}' contains interior NUL byte"))?;
        let _ = dlerror();
        let ptr = dlsym(handle, sym.as_ptr());
        if ptr.is_null() {
            Err(format!("dlsym('{symbol}') failed: {}", last_dlerror()))
        } else {
            Ok(ptr)
        }
    }

    pub unsafe fn close_library(handle: *mut c_void) -> Result<(), String> {
        if handle.is_null() {
            return Ok(());
        }
        let _ = dlerror();
        if dlclose(handle) == 0 {
            Ok(())
        } else {
            Err(format!("dlclose failed: {}", last_dlerror()))
        }
    }
}

#[cfg(windows)]
mod sys {
    use core::ffi::{c_char, c_void};
    use std::ffi::CString;

    #[link(name = "kernel32")]
    extern "system" {
        fn LoadLibraryA(name: *const c_char) -> *mut c_void;
        fn GetProcAddress(module: *mut c_void, proc_name: *const c_char) -> *mut c_void;
        fn FreeLibrary(module: *mut c_void) -> i32;
        fn GetLastError() -> u32;
    }

    pub unsafe fn open_library(path: &CString) -> Result<*mut c_void, String> {
        let handle = LoadLibraryA(path.as_ptr());
        if handle.is_null() {
            let code = GetLastError();
            Err(format!("LoadLibraryA failed (win32 error {code})"))
        } else {
            Ok(handle)
        }
    }

    pub unsafe fn get_symbol(handle: *mut c_void, symbol: &str) -> Result<*mut c_void, String> {
        let sym = CString::new(symbol)
            .map_err(|_| format!("symbol name '{symbol}' contains interior NUL byte"))?;
        let ptr = GetProcAddress(handle, sym.as_ptr());
        if ptr.is_null() {
            let code = GetLastError();
            Err(format!(
                "GetProcAddress('{symbol}') failed (win32 error {code})"
            ))
        } else {
            Ok(ptr)
        }
    }

    pub unsafe fn close_library(handle: *mut c_void) -> Result<(), String> {
        if handle.is_null() {
            return Ok(());
        }
        if FreeLibrary(handle) != 0 {
            Ok(())
        } else {
            let code = GetLastError();
            Err(format!("FreeLibrary failed (win32 error {code})"))
        }
    }
}

#[cfg(not(any(unix, windows)))]
mod sys {
    use core::ffi::c_void;
    use std::ffi::CString;

    pub unsafe fn open_library(_path: &CString) -> Result<*mut c_void, String> {
        Err("dynamic EDK library loading is unsupported on this target".to_owned())
    }

    pub unsafe fn get_symbol(_handle: *mut c_void, symbol: &str) -> Result<*mut c_void, String> {
        Err(format!(
            "cannot resolve symbol '{symbol}': dynamic loading unsupported on this target"
        ))
    }

    pub unsafe fn close_library(_handle: *mut c_void) -> Result<(), String> {
        Ok(())
    }
}

// ============================================================================
// Loaded Library Registry & Public Summary / Outcome Types
// ============================================================================

/// Summary metadata returned after dynamically loading and binding an EDK library.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct LoadedEdkSummary {
    pub handle: u64,
    pub name: String,
    pub guid: String,
    pub major_ver: u16,
    pub minor_ver: u16,
    pub commands: Vec<String>,
}

/// Structured outcome of invoking an EDK command through the dynamic loader.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct EdkInvokeOutcome {
    pub text: Option<String>,
    pub bin_hex: Option<String>,
    pub data_type: DataType,
    pub active_blocks_delta: i64,
    pub active_bytes_delta: i64,
}

#[derive(Clone)]
struct LoadedEdkCmd {
    name: String,
    display_name: String,
    min_args: u16,
    max_args: u16,
    func: PfnExecuteCmd,
}

struct LoadedEdkLib {
    os_handle: *mut c_void,
    notify_lib: PfnNotifyLib,
    commands: Vec<LoadedEdkCmd>,
}

// SAFETY: OS dynamic library handles (`dlopen` / `HMODULE`) and stateless
// `extern "C"` function pointers are process-wide and safe to transfer across threads.
unsafe impl Send for LoadedEdkLib {}

static EDK_REGISTRY: OnceLock<Mutex<HashMap<u64, LoadedEdkLib>>> = OnceLock::new();
static NEXT_EDK_HANDLE: AtomicU64 = AtomicU64::new(1);

fn registry() -> &'static Mutex<HashMap<u64, LoadedEdkLib>> {
    EDK_REGISTRY.get_or_init(|| Mutex::new(HashMap::new()))
}

#[inline]
unsafe fn cstr_ptr_to_string(ptr: *const c_char) -> String {
    if ptr.is_null() {
        String::new()
    } else {
        CStr::from_ptr(ptr).to_string_lossy().into_owned()
    }
}

fn fallback_lib_name(path: &str) -> String {
    let trimmed = path.rsplit(['/', '\\']).next().unwrap_or(path);
    if trimmed.is_empty() {
        "edk_library".to_owned()
    } else {
        trimmed.to_owned()
    }
}

fn encode_hex_lower(bytes: &[u8]) -> String {
    const HEX: &[u8; 16] = b"0123456789abcdef";
    let mut out = String::with_capacity(bytes.len() * 2);
    for &b in bytes {
        out.push(HEX[(b >> 4) as usize] as char);
        out.push(HEX[(b & 0x0F) as usize] as char);
    }
    out
}

/// Decodes a command's `MDataInf` return value and IMMEDIATELY releases any
/// host-owned `SDT_TEXT` or `SDT_BIN` buffer via `mini_ert_notify_sys(NRS_MFREE, ...)`.
pub(crate) unsafe fn decode_and_free_return(
    ret: MDataInf,
) -> Result<(Option<String>, Option<String>, DataType), String> {
    let dt = { ret.dt_data_type };
    let val = { ret.value };

    match dt {
        SDT_TEXT => {
            let ptr = val.text_ptr;
            if ptr.is_null() {
                Ok((Some(String::new()), None, dt))
            } else {
                let text = CStr::from_ptr(ptr).to_string_lossy().into_owned();
                let _ = mini_ert_notify_sys(NRS_MFREE, ptr as usize, 0);
                Ok((Some(text), None, dt))
            }
        }
        SDT_BIN => {
            let ptr = val.bin_ptr;
            if ptr.is_null() {
                Ok((None, Some(String::new()), dt))
            } else {
                let hdr = slice::from_raw_parts(ptr, SDT_BIN_HEADER_BYTES);
                let magic = u32::from_ne_bytes([hdr[0], hdr[1], hdr[2], hdr[3]]);
                let byte_len = u32::from_ne_bytes([hdr[4], hdr[5], hdr[6], hdr[7]]);

                let result = if magic != SDT_BIN_HEADER_MAGIC {
                    Err(format!(
                        "invalid SDT_BIN header magic {magic:#x} (expected {SDT_BIN_HEADER_MAGIC:#x})"
                    ))
                } else if byte_len > i32::MAX as u32 {
                    Err(format!(
                        "SDT_BIN payload length {byte_len} exceeds ABI i32::MAX limit"
                    ))
                } else {
                    let payload =
                        slice::from_raw_parts(ptr.add(SDT_BIN_HEADER_BYTES), byte_len as usize);
                    Ok((None, Some(encode_hex_lower(payload)), dt))
                };

                // Always free host-owned SDT_BIN memory even if header validation failed.
                let _ = mini_ert_notify_sys(NRS_MFREE, ptr as usize, 0);
                result
            }
        }
        SDT_INT => {
            let v = val.int_val;
            Ok((Some(v.to_string()), None, dt))
        }
        SDT_DOUBLE => {
            let v = val.double_val;
            Ok((Some(v.to_string()), None, dt))
        }
        SDT_NULL => Ok((None, None, dt)),
        other => Ok((None, None, other)),
    }
}

/// Dynamically loads an EDK support library (`.so` / `.dylib` / `.dll`), resolves
/// `GetNewInf` (falling back to `NotifyLib`), binds it to MiniERT via
/// `miniert_bind_support_lib`, and registers an owned handle.
pub fn load_edk_library(path: &str) -> Result<LoadedEdkSummary, String> {
    struct OsLibGuard(*mut c_void);

    impl OsLibGuard {
        fn disarm(mut self) -> *mut c_void {
            let h = self.0;
            self.0 = ptr::null_mut();
            h
        }
    }

    impl Drop for OsLibGuard {
        fn drop(&mut self) {
            if !self.0.is_null() {
                unsafe {
                    let _ = sys::close_library(self.0);
                }
            }
        }
    }

    if path.trim().is_empty() {
        return Err("EDK library path cannot be empty".to_owned());
    }

    let c_path = CString::new(path)
        .map_err(|_| "EDK library path contains interior NUL byte".to_owned())?;

    // SAFETY: `c_path` is a valid NUL-terminated path passed to OS dynamic loader.
    let guard = OsLibGuard(unsafe { sys::open_library(&c_path)? });
    let os_handle = guard.0;

    let (notify_lib, commands, mut summary) = unsafe {
        match sys::get_symbol(os_handle, "GetNewInf") {
            Ok(sym_ptr) => {
                let get_new_inf: PfnGetNewInf = core::mem::transmute(sym_ptr);
                let desc_ptr = get_new_inf();
                if desc_ptr.is_null() {
                    return Err("GetNewInf() returned null descriptor".to_owned());
                }
                let desc = &*desc_ptr;
                if desc.format_ver != LIB_FORMAT_VER {
                    return Err(format!(
                        "unsupported EDK lib format version {} (expected {})",
                        desc.format_ver, LIB_FORMAT_VER
                    ));
                }
                if desc.cmd_count > 0 && desc.cmds.is_null() {
                    return Err(
                        "EDK descriptor has cmd_count > 0 but cmds pointer is null".to_owned()
                    );
                }

                let notify_lib = match desc.notify_lib {
                    Some(cb) => cb,
                    None => {
                        let nl_ptr = sys::get_symbol(os_handle, "NotifyLib").map_err(|e| {
                            format!(
                                "descriptor notify_lib is null and NotifyLib fallback failed: {e}"
                            )
                        })?;
                        core::mem::transmute::<*mut c_void, PfnNotifyLib>(nl_ptr)
                    }
                };

                let raw_cmds = if desc.cmd_count == 0 {
                    &[][..]
                } else {
                    slice::from_raw_parts(desc.cmds, desc.cmd_count as usize)
                };

                let mut commands = Vec::with_capacity(raw_cmds.len());
                let mut cmd_names = Vec::with_capacity(raw_cmds.len());
                for (idx, raw) in raw_cmds.iter().enumerate() {
                    let Some(func) = raw.func else {
                        return Err(format!(
                            "EDK command entry #{idx} has null function pointer"
                        ));
                    };
                    let cname = cstr_ptr_to_string(raw.name);
                    let dname = cstr_ptr_to_string(raw.display_name);
                    cmd_names.push(cname.clone());
                    commands.push(LoadedEdkCmd {
                        name: cname,
                        display_name: dname,
                        min_args: raw.min_args,
                        max_args: raw.max_args,
                        func,
                    });
                }

                let bind_ret = miniert_bind_support_lib(notify_lib);
                if bind_ret != NR_OK {
                    return Err(format!(
                        "miniert_bind_support_lib rejected library with code {bind_ret:#x}"
                    ));
                }

                let name = cstr_ptr_to_string(desc.name);
                let guid = cstr_ptr_to_string(desc.guid);
                let summary = LoadedEdkSummary {
                    handle: 0,
                    name: if name.is_empty() {
                        fallback_lib_name(path)
                    } else {
                        name
                    },
                    guid,
                    major_ver: desc.major_ver,
                    minor_ver: desc.minor_ver,
                    commands: cmd_names,
                };

                (notify_lib, commands, summary)
            }
            Err(get_new_inf_err) => {
                // Fallback: support libraries that export `NotifyLib` without `GetNewInf`.
                let nl_ptr = sys::get_symbol(os_handle, "NotifyLib").map_err(|notify_err| {
                    format!(
                        "library exports neither GetNewInf ({get_new_inf_err}) nor NotifyLib ({notify_err})"
                    )
                })?;
                let notify_lib: PfnNotifyLib = core::mem::transmute(nl_ptr);
                let bind_ret = miniert_bind_support_lib(notify_lib);
                if bind_ret != NR_OK {
                    return Err(format!(
                        "miniert_bind_support_lib failed on NotifyLib fallback with code {bind_ret:#x}"
                    ));
                }
                let summary = LoadedEdkSummary {
                    handle: 0,
                    name: fallback_lib_name(path),
                    guid: String::new(),
                    major_ver: 0,
                    minor_ver: 0,
                    commands: Vec::new(),
                };
                (notify_lib, Vec::new(), summary)
            }
        }
    };

    let handle = NEXT_EDK_HANDLE.fetch_add(1, Ordering::Relaxed);
    summary.handle = handle;

    let lib = LoadedEdkLib {
        os_handle: guard.disarm(),
        notify_lib,
        commands,
    };

    let mut map = registry().lock().unwrap_or_else(|e| e.into_inner());
    map.insert(handle, lib);

    Ok(summary)
}

/// Invokes a text-argument EDK command by name on a loaded library handle.
///
/// Marshals each `String` argument into a NUL-terminated `SDT_TEXT` slot,
/// executes `cmd_fn(&mut ret, argc, argv)`, decodes the return value
/// (`SDT_TEXT`, `SDT_BIN`, `SDT_INT`, `SDT_DOUBLE`), immediately releases
/// host-owned `SDT_TEXT` / `SDT_BIN` memory via `NRS_MFREE`, and reports
/// before/after allocator deltas.
pub fn invoke_edk_text_command(
    handle: u64,
    cmd_name: &str,
    text_args: &[String],
) -> Result<EdkInvokeOutcome, String> {
    if handle == 0 {
        return Err("invalid EDK library handle: 0".to_owned());
    }
    if cmd_name.is_empty() {
        return Err("EDK command name cannot be empty".to_owned());
    }
    if text_args.len() > i32::MAX as usize {
        return Err(format!("too many EDK arguments: {}", text_args.len()));
    }

    let mut c_args = Vec::with_capacity(text_args.len());
    for (idx, arg) in text_args.iter().enumerate() {
        let cstr = CString::new(arg.as_str()).map_err(|_| {
            format!("EDK text argument #{idx} contains interior NUL byte")
        })?;
        c_args.push(cstr);
    }

    let mut raw_args: Vec<MDataInf> = c_args
        .iter()
        .map(|c| MDataInf::from_text(c.as_ptr() as *mut c_char))
        .collect();

    let map = registry().lock().unwrap_or_else(|e| e.into_inner());
    let Some(lib) = map.get(&handle) else {
        return Err(format!("invalid EDK library handle: {handle}"));
    };

    let cmd = lib
        .commands
        .iter()
        .find(|c| c.name == cmd_name)
        .or_else(|| lib.commands.iter().find(|c| c.display_name == cmd_name))
        .or_else(|| {
            cmd_name
                .strip_prefix("edk_cmd_")
                .and_then(|stripped| lib.commands.iter().find(|c| c.name == stripped))
        })
        .ok_or_else(|| format!("EDK command not found: '{cmd_name}'"))?;

    let argc_usize = raw_args.len();
    if argc_usize < cmd.min_args as usize {
        return Err(format!(
            "EDK command '{}' requires at least {} argument(s), got {}",
            cmd.name, cmd.min_args, argc_usize
        ));
    }
    if cmd.max_args != ARGS_VARIADIC && argc_usize > cmd.max_args as usize {
        return Err(format!(
            "EDK command '{}' accepts at most {} argument(s), got {}",
            cmd.name, cmd.max_args, argc_usize
        ));
    }

    let cmd_fn = cmd.func;
    let before = alloc_stats();

    let mut ret = MDataInf::zeroed();
    let argv_ptr = if raw_args.is_empty() {
        ptr::null_mut()
    } else {
        raw_args.as_mut_ptr()
    };

    // SAFETY:
    // - `lib` stays loaded while `map` mutex guard is held, preventing concurrent unload.
    // - `c_args` and `raw_args` remain alive and unmoved across `cmd_fn`.
    // - `decode_and_free_return` immediately frees any host-owned SDT_TEXT/SDT_BIN buffer.
    let decoded = unsafe {
        cmd_fn(&mut ret, raw_args.len() as i32, argv_ptr);
        decode_and_free_return(ret)
    };

    let after = alloc_stats();
    let active_blocks_delta = after.active_blocks.wrapping_sub(before.active_blocks) as i64;
    let active_bytes_delta = after.active_bytes.wrapping_sub(before.active_bytes) as i64;

    let (text, bin_hex, data_type) = decoded?;

    Ok(EdkInvokeOutcome {
        text,
        bin_hex,
        data_type,
        active_blocks_delta,
        active_bytes_delta,
    })
}

/// Unloads a previously loaded EDK library handle: removes it from the registry,
/// sends `NL_FREE_LIB_DATA`, and invokes `dlclose` / `FreeLibrary`.
pub fn unload_edk_library(handle: u64) -> Result<(), String> {
    if handle == 0 {
        return Err("invalid EDK library handle: 0".to_owned());
    }
    let removed = {
        let mut map = registry().lock().unwrap_or_else(|e| e.into_inner());
        map.remove(&handle)
    };
    let Some(lib) = removed else {
        return Err(format!("invalid EDK library handle: {handle}"));
    };

    unsafe {
        let _ = (lib.notify_lib)(NL_FREE_LIB_DATA, 0, 0);
        sys::close_library(lib.os_handle)
    }
}

/// Returns the number of currently loaded EDK support libraries.
pub fn loaded_edk_count() -> usize {
    registry().lock().unwrap_or_else(|e| e.into_inner()).len()
}

// ============================================================================
// Pure-Rust JSON Escaping, Formatting & String-Array Parsing (Zero Deps)
// ============================================================================

/// Escapes a UTF-8 string for embedding inside a JSON double-quoted string literal.
pub fn json_escape(s: &str) -> String {
    let mut out = String::with_capacity(s.len() + 8);
    for ch in s.chars() {
        match ch {
            '"' => out.push_str("\\\""),
            '\\' => out.push_str("\\\\"),
            '\u{08}' => out.push_str("\\b"),
            '\u{0C}' => out.push_str("\\f"),
            '\n' => out.push_str("\\n"),
            '\r' => out.push_str("\\r"),
            '\t' => out.push_str("\\t"),
            c if (c as u32) < 0x20 => {
                use core::fmt::Write as _;
                let _ = write!(&mut out, "\\u{:04x}", c as u32);
            }
            c => out.push(c),
        }
    }
    out
}

/// Formats a compact JSON error envelope `{"ok":false,"error":"..."}`.
pub fn format_error_json(err: &str) -> String {
    format!("{{\"ok\":false,\"error\":\"{}\"}}", json_escape(err))
}

impl LoadedEdkSummary {
    /// Serializes this loaded library summary into a compact JSON string.
    pub fn to_json(&self) -> String {
        let mut cmds = String::new();
        for (i, c) in self.commands.iter().enumerate() {
            if i > 0 {
                cmds.push(',');
            }
            cmds.push('"');
            cmds.push_str(&json_escape(c));
            cmds.push('"');
        }
        format!(
            "{{\"ok\":true,\"handle\":{},\"name\":\"{}\",\"guid\":\"{}\",\"major_ver\":{},\"minor_ver\":{},\"commands\":[{}]}}",
            self.handle,
            json_escape(&self.name),
            json_escape(&self.guid),
            self.major_ver,
            self.minor_ver,
            cmds
        )
    }
}

impl EdkInvokeOutcome {
    /// Serializes this invocation outcome into a compact JSON string.
    pub fn to_json(&self) -> String {
        let text_json = match &self.text {
            Some(s) => format!("\"{}\"", json_escape(s)),
            None => "null".to_owned(),
        };
        let bin_json = match &self.bin_hex {
            Some(h) => format!("\"{}\"", json_escape(h)),
            None => "null".to_owned(),
        };
        format!(
            "{{\"ok\":true,\"text\":{},\"bin_hex\":{},\"data_type\":{},\"active_blocks_delta\":{},\"active_bytes_delta\":{}}}",
            text_json,
            bin_json,
            self.data_type,
            self.active_blocks_delta,
            self.active_bytes_delta
        )
    }
}

/// Loads an EDK library and formats the result as compact JSON.
pub fn load_edk_library_json(path: &str) -> String {
    match load_edk_library(path) {
        Ok(summary) => summary.to_json(),
        Err(err) => format!(
            "{{\"ok\":false,\"handle\":0,\"error\":\"{}\"}}",
            json_escape(&err)
        ),
    }
}

/// Invokes a text-argument EDK command and formats the result as compact JSON.
pub fn invoke_edk_text_command_json(handle: u64, cmd_name: &str, text_args: &[String]) -> String {
    match invoke_edk_text_command(handle, cmd_name, text_args) {
        Ok(outcome) => outcome.to_json(),
        Err(err) => format_error_json(&err),
    }
}

/// Strictly parses a JSON array of strings (e.g. `["a", "b"]`) with zero external crates.
///
/// Supports full UTF-8, standard JSON escapes (`\"`, `\\`, `\/`, `\b`, `\f`,
/// `\n`, `\r`, `\t`), and `\uXXXX` escapes including UTF-16 surrogate pairs.
pub fn parse_json_string_array(input: &str) -> Result<Vec<String>, String> {
    let bytes = input.as_bytes();
    let len = bytes.len();
    let mut pos = 0usize;

    let skip_ws = |p: &mut usize| {
        while *p < len && matches!(bytes[*p], b' ' | b'\t' | b'\r' | b'\n') {
            *p += 1;
        }
    };

    let parse_hex4 = |p: &mut usize| -> Result<u16, String> {
        if *p + 4 > len {
            return Err("truncated \\uXXXX unicode escape in JSON string".to_owned());
        }
        let mut val: u16 = 0;
        for _ in 0..4 {
            let b = bytes[*p];
            *p += 1;
            let digit = match b {
                b'0'..=b'9' => (b - b'0') as u16,
                b'a'..=b'f' => (b - b'a' + 10) as u16,
                b'A'..=b'F' => (b - b'A' + 10) as u16,
                _ => return Err("invalid hex digit in \\uXXXX unicode escape".to_owned()),
            };
            val = (val << 4) | digit;
        }
        Ok(val)
    };

    skip_ws(&mut pos);
    if pos >= len || bytes[pos] != b'[' {
        return Err("expected '[' at start of JSON string array".to_owned());
    }
    pos += 1;
    skip_ws(&mut pos);

    let mut out = Vec::new();
    if pos < len && bytes[pos] == b']' {
        pos += 1;
        skip_ws(&mut pos);
        if pos != len {
            return Err("unexpected trailing characters after JSON array".to_owned());
        }
        return Ok(out);
    }

    loop {
        skip_ws(&mut pos);
        if pos >= len || bytes[pos] != b'"' {
            return Err(format!(
                "expected '\"' starting string element at byte offset {pos}"
            ));
        }
        pos += 1;

        let mut elem = String::new();
        let mut closed = false;
        while pos < len {
            let b = bytes[pos];
            match b {
                b'"' => {
                    pos += 1;
                    closed = true;
                    break;
                }
                b'\\' => {
                    pos += 1;
                    if pos >= len {
                        return Err("unterminated escape sequence in JSON string".to_owned());
                    }
                    let esc = bytes[pos];
                    pos += 1;
                    match esc {
                        b'"' => elem.push('"'),
                        b'\\' => elem.push('\\'),
                        b'/' => elem.push('/'),
                        b'b' => elem.push('\u{08}'),
                        b'f' => elem.push('\u{0C}'),
                        b'n' => elem.push('\n'),
                        b'r' => elem.push('\r'),
                        b't' => elem.push('\t'),
                        b'u' => {
                            let code = parse_hex4(&mut pos)?;
                            if (0xD800..=0xDBFF).contains(&code) {
                                if pos + 2 > len || bytes[pos] != b'\\' || bytes[pos + 1] != b'u' {
                                    return Err(
                                        "unpaired UTF-16 high surrogate in JSON string".to_owned()
                                    );
                                }
                                pos += 2;
                                let low = parse_hex4(&mut pos)?;
                                if !(0xDC00..=0xDFFF).contains(&low) {
                                    return Err(
                                        "invalid UTF-16 low surrogate in JSON string".to_owned()
                                    );
                                }
                                let cp = 0x10000
                                    + (((code as u32 - 0xD800) << 10) | (low as u32 - 0xDC00));
                                let ch = char::from_u32(cp)
                                    .ok_or_else(|| "invalid unicode scalar value".to_owned())?;
                                elem.push(ch);
                            } else if (0xDC00..=0xDFFF).contains(&code) {
                                return Err(
                                    "unexpected UTF-16 low surrogate in JSON string".to_owned()
                                );
                            } else {
                                let ch = char::from_u32(code as u32)
                                    .ok_or_else(|| "invalid unicode scalar value".to_owned())?;
                                elem.push(ch);
                            }
                        }
                        other => {
                            return Err(format!(
                                "invalid escape sequence '\\{}' in JSON string",
                                other as char
                            ));
                        }
                    }
                }
                0x00..=0x1F => {
                    return Err(format!(
                        "unescaped control character 0x{b:02X} inside JSON string"
                    ));
                }
                _ => {
                    // Advance one full UTF-8 character safely (since `input` is valid `&str`).
                    let rest = &input[pos..];
                    let ch = rest
                        .chars()
                        .next()
                        .ok_or_else(|| "unexpected end of UTF-8 string".to_owned())?;
                    elem.push(ch);
                    pos += ch.len_utf8();
                }
            }
        }

        if !closed {
            return Err("unterminated JSON string literal".to_owned());
        }
        out.push(elem);

        skip_ws(&mut pos);
        if pos >= len {
            return Err("unterminated JSON array (expected ',' or ']')".to_owned());
        }
        match bytes[pos] {
            b',' => {
                pos += 1;
            }
            b']' => {
                pos += 1;
                break;
            }
            other => {
                return Err(format!(
                    "expected ',' or ']' after JSON string element, found '{}'",
                    other as char
                ));
            }
        }
    }

    skip_ws(&mut pos);
    if pos != len {
        return Err("unexpected trailing characters after JSON array".to_owned());
    }
    Ok(out)
}

/// Parses an argument specification string accepted by JNI / C-ABI bridges.
///
/// Accepts:
/// - Empty string `""` -> zero arguments (`vec![]`)
/// - JSON string array (leading `'['`, e.g. `["a", "b"]`) -> strictly parsed via
///   [`parse_json_string_array`]
/// - Unit-separator delimited string (`'\u{001F}'`) -> split into arguments
pub fn parse_edk_args_spec(input: &str) -> Result<Vec<String>, String> {
    if input.is_empty() {
        return Ok(Vec::new());
    }
    let trimmed = input.trim_start();
    if trimmed.starts_with('[') {
        parse_json_string_array(trimmed)
    } else {
        Ok(input.split('\u{001F}').map(str::to_owned).collect())
    }
}
