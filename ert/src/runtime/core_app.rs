//!   and x86/x64 dynamic (`EasyDynamicAppConfig`)
//!   modal windows, and pure Win32 `*W` message loop + idle callbacks

use core::ffi::{c_char, c_void, CStr};
use core::mem::size_of;
use core::ptr;
use std::ffi::CString;
use std::sync::atomic::{AtomicBool, AtomicI32, AtomicU32, Ordering};
use std::sync::{Mutex, OnceLock};

#[cfg_attr(feature = "ert", allow(unused_imports))]
use edk::abi::{
    get_data_type_kind, notify_ptr, notify_result, DataType, DataTypeKind, DataTypeState,
    EventArgValue, EventNotify, EventNotify2, HUnit, Handle,
    InterfaceId, Lang, LibDataTypeInfo, LibInfo, MDataInf, NasPathKind, NotifyLib, NotifyParam,
    NotifyRet, NotifySys, PfnCreateUnit, PfnGetAllPropertyData, PfnGetPropertyData,
    PfnNotifyPropertyChanged, PropertyKind, UnitProperty, UnitPropertyBinary, UnitPropertyValue,
    MAX_EVENT2_ARG_COUNT, SDT_BIN, SDT_BYTE, SDT_DOUBLE, SDT_FLOAT, SDT_INT,
    SDT_INT64, SDT_NULL, SDT_SHORT, SDT_TEXT, SDT_UINT16, SDT_UINT32, SDT_UINT64,
};

#[cfg(feature = "win32-provider")]
#[path = "../../../thirdrt/win32/src/provider.rs"]
pub(crate) mod provider;
#[cfg(not(feature = "ert"))]
use crate::runtime::form_archive::{
    self, FormStore, MENU_FLAG_CHECKED, MENU_FLAG_DISABLED,
    MENU_FLAG_HIDDEN, UNIT_FLAG_DISABLED, UNIT_FLAG_OWNER_DRAW_MENU, UNIT_FLAG_TABSTOP,
    UNIT_FLAG_VISIBLE,
};
#[cfg(all(test, not(feature = "ert")))]
use crate::runtime::form_archive::FORM_WINDOW_DATA_TYPE;
#[cfg(not(feature = "ert"))]
use crate::runtime::menu_runtime::{self, MenuItemQuery};
use crate::runtime::{async_rt, file_io, json};
#[cfg(not(feature = "ert"))]
use crate::runtime::{image, ui_common, ui_host};

#[cfg(windows)]
#[cfg(not(feature = "ert"))]
use crate::runtime::ui_common::w32;

// 1. C-ABI Configuration Structs (EAppInfo & EasyDynamicAppConfig)

/// x86 static runtime descriptor emitted by `easycl` as `@__eapp_info` (52 bytes on x86).
#[repr(C)]
#[derive(Copy, Clone)]
pub struct EAppInfo {
    pub run_mode: u32,
    pub is_dll: i32,
    pub initial_id: u32,
    pub code_base: *const c_void,
    pub const_data: *const c_void,
    pub const_data_size: u32,
    pub form_archive: *const u8,
    pub form_archive_size: u32,
    pub library_count: i32,
    pub libraries: *const *const LibInfo,
    pub dll_command_count: i32,
    pub dll_files: *const *const c_char,
    pub dll_commands: *const *const c_char,
}

/// Dynamic runtime configuration passed by `easy_dynamic_bootstrap.c` (`dynamic_runtime_abi.h`).
#[repr(C)]
#[derive(Copy, Clone)]
pub struct EasyDynamicAppConfig {
    pub struct_size: u32,
    pub run_mode: u32,
    pub is_dll: u32,
    pub initial_id: u32,
    pub forms_size: u32,
    pub library_count: u32,
    pub dll_command_count: u32,
    pub flags: u32,
    pub code_base: *const c_void,
    pub forms_data: *const c_void,
    pub libraries: *const *mut c_void,
    pub dll_files: *const *const c_char,
    pub dll_commands: *const *const c_char,
    pub app_dir: *const c_char,
}

pub const EASY_DYNAMIC_FLAG_DLL: u32 = 1 << 0;
pub const EASY_DYNAMIC_FLAG_CONSOLE: u32 = 1 << 1;
pub const EASY_DYNAMIC_FLAG_UTF8_RUNTIME: u32 = 1 << 2;
pub const EASY_DYNAMIC_FLAG_DEBUG: u32 = 1 << 3;
pub const EASY_DYNAMIC_FLAG_EPACKAGE: u32 = 1 << 4;

// 2. Runtime Error Messages (1..=11 原版错误，后续编号为扩展)

const RUNTIME_ERR_TEXTS: &[&str] = &[
    "数组成员引用下标超出定义范围",
    "未得到所需要的数值型数据",
    "引用数组成员时维数不为1且不等于该数组目前所具有的维数",
    "数组成员引用下标必须大于等于1",
    "数据或数组类型不匹配",
    "调用DLL命令后发现堆栈错误",
    "子语句参数未返回数据或者返回了非系统基本类型或数组型数据",
    "被比较数据只能使用等于或不等于命令比较",
    "\"多项选择\"命令的索引值参数小于零或超出了所提供参数表范围",
    "\"重定义数组\"命令的数组维定义参数值必须大于零或单维时大于等于零",
    "所提供参数的数据类型不符合要求",
    "“仅执行分支”命令的索引值小于 1 或超出分支数",
];

// 3. Process-Wide CoreApp State

#[cfg(not(feature = "ert"))]
struct IdleEntry {
    hwnd: usize,
    callback: extern "C" fn(*mut c_void),
    arg: usize,
}

// 程序上下文中的路径在进程内保持稳定。通知可直接借用 C 字符串，
// 普通命令交给 EDK 按文本返回值的所有权约定复制一次。
struct ProgramPaths {
    exe_dir: CString,
    exe_name: CString,
    debug_dir: OnceLock<CString>,
}

impl ProgramPaths {
    fn new(exe: &std::path::Path) -> Self {
        let text = |s: &std::ffi::OsStr| CString::new(s.to_string_lossy().as_bytes()).unwrap_or_default();
        Self {
            exe_dir: text(exe.parent().map(|dir| dir.as_os_str()).unwrap_or_default()),
            exe_name: text(exe.file_name().unwrap_or_default()),
            debug_dir: OnceLock::new(),
        }
    }

    #[cfg(windows)]
    fn init_debug_source(&self) {
        const KEY: &str = "EASY_IDE_DEBUG_SOURCE";
        let Some(source) = std::env::var_os(KEY) else { return };
        // 只在 Windows 调试进程初始化时消费一次，不把源码路径传给子进程。
        std::env::remove_var(KEY);
        let source = std::path::Path::new(&source);
        if source.is_absolute() && source.file_name().is_some() {
            if let Some(dir) = source.parent() {
                if let Ok(text) = CString::new(dir.to_string_lossy().as_bytes()) {
                    let _ = self.debug_dir.set(text);
                }
            }
        }
    }

    fn run_dir(&self) -> &CStr {
        self.debug_dir.get().unwrap_or(&self.exe_dir)
    }

    fn nas_path(&self, kind: usize, out: &mut [u8; 260]) {
        let (text, is_dir) = if kind == NasPathKind::USER_EXE_DIR.raw() {
            (self.run_dir(), true)
        } else if kind == NasPathKind::USER_EXE_NAME.raw() {
            (self.exe_name.as_c_str(), false)
        } else if kind == NasPathKind::SYSTEM_DIR.raw() {
            (self.exe_dir.as_c_str(), true)
        } else {
            out[0] = 0;
            return;
        };
        let text = text.to_str().unwrap_or_default();
        let mut n = text.len().min(out.len() - 1);
        while !text.is_char_boundary(n) {
            n -= 1;
        }
        out[..n].copy_from_slice(&text.as_bytes()[..n]);
        if is_dir && n > 0 && n == text.len() && n + 1 < out.len()
            && !text.ends_with(std::path::is_separator)
        {
            out[n] = std::path::MAIN_SEPARATOR as u8;
            n += 1;
        }
        out[n] = 0;
    }
}

// 从可变的 CoreAppState 中分离一次初始化的路径，避免每次读路径都锁住整个运行时。
// 在独立调用命令、尚未执行 krnl_InitUserProgram 时，也能按真实 EXE 取值。
fn program_paths() -> &'static ProgramPaths {
    static PATHS: OnceLock<ProgramPaths> = OnceLock::new();
    PATHS.get_or_init(|| ProgramPaths::new(&std::env::current_exe().unwrap_or_default()))
}

#[cfg_attr(feature = "win32-provider", allow(dead_code))]
pub(crate) fn run_directory() -> &'static str {
    program_paths().run_dir().to_str().unwrap_or_default()
}

#[cfg_attr(feature = "win32-provider", allow(dead_code))]
pub(crate) fn executable_name() -> &'static str {
    program_paths().exe_name.to_str().unwrap_or_default()
}

struct CoreAppState {
    configured: bool,
    initialized: bool,
    program_data_applied: bool,
    run_mode: u32,
    is_dll: bool,
    is_console: bool,
    code_base: usize,
    const_begin: usize,
    const_end: usize,
    forms_ptr: usize,
    forms_size: usize,
    dll_search_path: String,
    libraries: Vec<usize>, // *const LibInfo as usize
    dll_files: Vec<usize>, // *const c_char as usize
    dll_commands: Vec<usize>,
    dll_modules: Vec<usize>, // HMODULE as usize
    dll_addrs: Vec<usize>,   // FARPROC as usize
    next_dll_lib: usize,
    next_dll_name: String,
    #[cfg(target_os = "linux")]
    redirected_modules: std::collections::HashSet<usize>,
    free_funcs: Vec<usize>, // extern "C" fn() as usize
    #[cfg(not(feature = "ert"))]
    forms: FormStore,
    #[cfg(not(feature = "ert"))]
    event_form_id: u32,
    #[cfg(not(feature = "ert"))]
    event_unit_id: u32,
    #[cfg(not(feature = "ert"))]
    idle_callbacks: Vec<IdleEntry>,
    open_files: Vec<(usize, u8)>,
    #[cfg(not(feature = "ert"))]
    back_pic_caches: Vec<(usize, bool)>,
    ole_inited: bool,
    /// Optional custom error handler (`extern "C" fn(code: i32, msg: *const c_char) -> i32`).
    error_handler: usize,
}

impl Default for CoreAppState {
    fn default() -> Self {
        Self {
            configured: false,
            initialized: false,
            program_data_applied: false,
            run_mode: 1,
            is_dll: false,
            is_console: false,
            code_base: 0,
            const_begin: 0,
            const_end: 0,
            forms_ptr: 0,
            forms_size: 0,
            dll_search_path: String::new(),
            libraries: Vec::new(),
            dll_files: Vec::new(),
            dll_commands: Vec::new(),
            dll_modules: Vec::new(),
            dll_addrs: Vec::new(),
            next_dll_lib: 0,
            next_dll_name: String::new(),
            #[cfg(target_os = "linux")]
            redirected_modules: std::collections::HashSet::new(),
            free_funcs: Vec::new(),
            #[cfg(not(feature = "ert"))]
            forms: FormStore::default(),
            #[cfg(not(feature = "ert"))]
            event_form_id: 0,
            #[cfg(not(feature = "ert"))]
            event_unit_id: 0,
            #[cfg(not(feature = "ert"))]
            idle_callbacks: Vec::new(),
            open_files: Vec::new(),
            #[cfg(not(feature = "ert"))]
            back_pic_caches: Vec::new(),
            ole_inited: false,
            error_handler: 0,
        }
    }
}

fn app_state() -> &'static Mutex<CoreAppState> {
    static STATE: OnceLock<Mutex<CoreAppState>> = OnceLock::new();
    STATE.get_or_init(|| Mutex::new(CoreAppState::default()))
}

static ID_COUNTER: AtomicU32 = AtomicU32::new(1);
static NO_EVENT_DEPTH: AtomicI32 = AtomicI32::new(0);
#[cfg(not(feature = "ert"))]
static SKIP_UNIT_DESTROYED: AtomicBool = AtomicBool::new(false);
#[cfg(not(feature = "ert"))]
static MODAL_FORM_ID: AtomicU32 = AtomicU32::new(0);
#[cfg(not(feature = "ert"))]
static MSG_LOOP_ACTIVE: AtomicBool = AtomicBool::new(false);
static CLEANUP_STARTED: AtomicBool = AtomicBool::new(false);
// Dynamic programs have no registered constant-data range. Their frees do not
// need to contend on the lock protecting forms and other application state.
static HAS_CONST_RANGE: AtomicBool = AtomicBool::new(false);
static ERROR_REPORTING: AtomicBool = AtomicBool::new(false);

pub fn alloc_id() -> u32 {
    ID_COUNTER.fetch_add(1, Ordering::Relaxed).wrapping_add(1)
}

pub fn is_app_configured() -> bool {
    let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
    g.configured
}

#[cfg(windows)]
pub(super) mod win_sys;
// Retain process-heap blocks so foreign Win32 support libraries can still resize or free them.
#[cfg(windows)]
mod small_blocks;
mod notification_heap;
mod heap;
#[cfg(all(feature = "ert", any(test, target_os = "android")))]
mod host_call;
mod lifecycle;
pub mod service_registry;
#[cfg(feature = "ert")]
pub mod window_service;
#[cfg(feature = "ert")]
pub use window_service::{load_begin_win, message_loop, read_property, write_property};
#[cfg(not(feature = "ert"))]
mod window;
#[cfg(not(feature = "ert"))]
mod properties;
mod notify_sys;
#[cfg(all(test, not(feature = "ert")))]
mod tests;

pub use heap::*;
pub use lifecycle::*;
#[cfg(not(feature = "ert"))]
pub use window::*;
#[cfg(not(feature = "ert"))]
pub use properties::*;
pub use notify_sys::*;
