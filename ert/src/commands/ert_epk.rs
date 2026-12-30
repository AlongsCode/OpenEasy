use core::ffi::{CStr, c_char, c_void};
use std::collections::HashMap;
use std::path::{Path, PathBuf};
use std::sync::{Mutex, OnceLock};
use std::sync::atomic::{AtomicU64, Ordering};
use super::OS_WL;

// Also hosts the thread-safe pure-UTF-8 Win32 `*W` EPK DLL runtime registry
// shared by commands `[658..=661]` (`载入易包文件`, `载入易包数据`, `卸载易包`, `易包是否被载入`)
// and `krnl_EpkResolve` / `EasyDynamicRuntimeApi::epk*`.
#[cfg(windows)]
type EpkHandle = *mut c_void;
#[cfg(not(windows))]
type EpkHandle = usize;

struct LoadedEpk {
    handle: usize,
    temp_path: Option<PathBuf>,
    /// Pointer addresses (`*mut *mut c_void as usize`) cleared when this EPK unloads.
    cache_slots: Vec<usize>,
}

fn registry() -> &'static Mutex<HashMap<String, LoadedEpk>> {
    static REG: OnceLock<Mutex<HashMap<String, LoadedEpk>>> = OnceLock::new();
    REG.get_or_init(|| {
        crate::runtime::core_app::register_early_teardown(unload_all);
        Mutex::new(HashMap::new())
    })
}

fn normalize_pkg_name(name: &str) -> String {
    name.trim().to_ascii_lowercase()
}

fn default_pkg_name_from_path(file_path: &str) -> String {
    Path::new(file_path)
        .file_stem()
        .map(|s| s.to_string_lossy().into_owned())
        .unwrap_or_default()
}

fn resolve_epk_path(raw: &str) -> PathBuf {
    let mut p = PathBuf::from(raw);
    if p.extension().is_none() {
        p.set_extension("epk");
    }
    if p.is_absolute() {
        return p;
    }
    if let Ok(exe) = std::env::current_exe() {
        if let Some(dir) = exe.parent() {
            let beside = dir.join(&p);
            if beside.exists() {
                return beside;
            }
            let in_epk = dir.join("epk").join(&p);
            if in_epk.exists() {
                return in_epk;
            }
        }
    }
    if p.exists() {
        if let Ok(abs) = std::fs::canonicalize(&p) {
            return abs;
        }
        return p;
    }
    if let Ok(exe) = std::env::current_exe() {
        if let Some(dir) = exe.parent() {
            return dir.join(&p);
        }
    }
    p
}

#[cfg(windows)]
fn load_library_w(path: &Path) -> Option<EpkHandle> {
    const LOAD_WITH_ALTERED_SEARCH_PATH: u32 = 0x0000_0008;
    extern "system" {
        fn LoadLibraryExW(
            lp_lib_file_name: *const u16,
            h_file: *mut c_void,
            dw_flags: u32,
        ) -> *mut c_void;
    }
    let path_str = path.to_string_lossy();
    let wide = edk::ui::to_wide_nul(&path_str);
    let h = unsafe {
        LoadLibraryExW(
            wide.as_ptr(),
            core::ptr::null_mut(),
            LOAD_WITH_ALTERED_SEARCH_PATH,
        )
    };
    if h.is_null() { None } else { Some(h) }
}

#[cfg(windows)]
fn free_library_w(handle: usize) {
    extern "system" {
        fn FreeLibrary(h_lib_module: *mut c_void) -> i32;
    }
    if handle != 0 {
        unsafe {
            let _ = FreeLibrary(handle as *mut c_void);
        }
    }
}

#[cfg(windows)]
fn get_proc_addr(handle: usize, sym_nul: &[u8]) -> *mut c_void {
    extern "system" {
        fn GetProcAddress(h_mod: *mut c_void, name: *const u8) -> *mut c_void;
    }
    if handle == 0 {
        return core::ptr::null_mut();
    }
    unsafe { GetProcAddress(handle as *mut c_void, sym_nul.as_ptr()) }
}

#[cfg(windows)]
fn invoke_optional_lifecycle(handle: usize, sym_nul: &[u8]) {
    let p = get_proc_addr(handle, sym_nul);
    if !p.is_null() {
        let f: extern "C" fn() = unsafe { core::mem::transmute(p) };
        f();
    }
}

#[cfg(unix)]
fn load_library_unix(path: &Path) -> Option<usize> {
    const RTLD_NOW: i32 = 2;
    const RTLD_LOCAL: i32 = 0;
    extern "C" {
        fn dlopen(filename: *const c_char, flags: i32) -> *mut c_void;
    }
    let path_str = path.to_string_lossy();
    let cpath = std::ffi::CString::new(path_str.as_bytes()).ok()?;
    let h = unsafe { dlopen(cpath.as_ptr(), RTLD_NOW | RTLD_LOCAL) };
    if h.is_null() { None } else { Some(h as usize) }
}

#[cfg(unix)]
fn free_library_unix(handle: usize) {
    extern "C" {
        fn dlclose(handle: *mut c_void) -> i32;
    }
    if handle != 0 {
        unsafe {
            let _ = dlclose(handle as *mut c_void);
        }
    }
}

#[cfg(unix)]
fn get_proc_addr_unix(handle: usize, sym_nul: &[u8]) -> *mut c_void {
    extern "C" {
        fn dlsym(handle: *mut c_void, symbol: *const c_char) -> *mut c_void;
    }
    if handle == 0 {
        return core::ptr::null_mut();
    }
    unsafe { dlsym(handle as *mut c_void, sym_nul.as_ptr() as *const c_char) }
}

#[cfg(unix)]
fn invoke_optional_lifecycle_unix(handle: usize, sym_nul: &[u8]) {
    let p = get_proc_addr_unix(handle, sym_nul);
    if !p.is_null() {
        let f: extern "C" fn() = unsafe { core::mem::transmute(p) };
        f();
    }
}

pub(crate) fn load_file(file_path: &str, pkg_name_opt: Option<&str>) -> bool {
    let trimmed = file_path.trim();
    if trimmed.is_empty() {
        return false;
    }
    let raw_name = match pkg_name_opt {
        Some(s) if !s.trim().is_empty() => s.to_string(),
        _ => default_pkg_name_from_path(trimmed),
    };
    let key = normalize_pkg_name(&raw_name);
    if key.is_empty() {
        return false;
    }

    {
        let map = registry().lock().unwrap_or_else(|e| e.into_inner());
        if map.contains_key(&key) {
            return true;
        }
    }

    let resolved = resolve_epk_path(trimmed);
    #[cfg(windows)]
    {
        let Some(handle) = load_library_w(&resolved) else {
            return false;
        };
        invoke_optional_lifecycle(handle as usize, b"EasyEpkEnsureStarted\0");
        let duplicate = {
            let mut map = registry().lock().unwrap_or_else(|e| e.into_inner());
            if map.contains_key(&key) {
                true
            } else {
                map.insert(
                    key,
                    LoadedEpk {
                        handle: handle as usize,
                        temp_path: None,
                        cache_slots: Vec::new(),
                    },
                );
                false
            }
        };
        if duplicate {
            invoke_optional_lifecycle(handle as usize, b"EasyEpkShutdown\0");
            free_library_w(handle as usize);
        }
        true
    }
    #[cfg(unix)]
    {
        let Some(handle) = load_library_unix(&resolved) else {
            return false;
        };
        invoke_optional_lifecycle_unix(handle, b"EasyEpkEnsureStarted\0");
        let duplicate = {
            let mut map = registry().lock().unwrap_or_else(|e| e.into_inner());
            if map.contains_key(&key) {
                true
            } else {
                map.insert(
                    key,
                    LoadedEpk {
                        handle,
                        temp_path: None,
                        cache_slots: Vec::new(),
                    },
                );
                false
            }
        };
        if duplicate {
            invoke_optional_lifecycle_unix(handle, b"EasyEpkShutdown\0");
            free_library_unix(handle);
        }
        true
    }
    #[cfg(not(any(windows, unix)))]
    {
        let _ = resolved;
        false
    }
}

pub(crate) fn load_data(pkg_name: &str, data: &[u8]) -> bool {
    let key = normalize_pkg_name(pkg_name);
    #[cfg(windows)]
    let valid_magic = data.len() >= 64 && data[0] == b'M' && data[1] == b'Z';
    #[cfg(unix)]
    let valid_magic = data.len() >= 64 && &data[0..4] == b"\x7fELF";
    #[cfg(not(any(windows, unix)))]
    let valid_magic = false;
    if key.is_empty() || !valid_magic {
        return false;
    }

    {
        let map = registry().lock().unwrap_or_else(|e| e.into_inner());
        if map.contains_key(&key) {
            return true;
        }
    }

    #[cfg(windows)]
    {
        static SEQ: AtomicU64 = AtomicU64::new(1);
        let seq = SEQ.fetch_add(1, Ordering::Relaxed);
        let pid = std::process::id();
        let temp_path = std::env::temp_dir().join(format!("oe_epk_{pid}_{seq}.epk"));
        if std::fs::write(&temp_path, data).is_err() {
            return false;
        }
        let Some(handle) = load_library_w(&temp_path) else {
            let _ = std::fs::remove_file(&temp_path);
            return false;
        };
        invoke_optional_lifecycle(handle as usize, b"EasyEpkEnsureStarted\0");
        let duplicate = {
            let mut map = registry().lock().unwrap_or_else(|e| e.into_inner());
            if map.contains_key(&key) {
                true
            } else {
                map.insert(
                    key,
                    LoadedEpk {
                        handle: handle as usize,
                        temp_path: Some(temp_path.clone()),
                        cache_slots: Vec::new(),
                    },
                );
                false
            }
        };
        if duplicate {
            invoke_optional_lifecycle(handle as usize, b"EasyEpkShutdown\0");
            free_library_w(handle as usize);
            let _ = std::fs::remove_file(&temp_path);
        }
        true
    }
    #[cfg(unix)]
    {
        static SEQ: AtomicU64 = AtomicU64::new(1);
        let seq = SEQ.fetch_add(1, Ordering::Relaxed);
        let pid = std::process::id();
        let temp_path = std::env::temp_dir().join(format!("oe_epk_{pid}_{seq}.epk"));
        if std::fs::write(&temp_path, data).is_err() {
            return false;
        }
        let Some(handle) = load_library_unix(&temp_path) else {
            let _ = std::fs::remove_file(&temp_path);
            return false;
        };
        invoke_optional_lifecycle_unix(handle, b"EasyEpkEnsureStarted\0");
        let duplicate = {
            let mut map = registry().lock().unwrap_or_else(|e| e.into_inner());
            if map.contains_key(&key) {
                true
            } else {
                map.insert(
                    key,
                    LoadedEpk {
                        handle,
                        temp_path: Some(temp_path.clone()),
                        cache_slots: Vec::new(),
                    },
                );
                false
            }
        };
        if duplicate {
            invoke_optional_lifecycle_unix(handle, b"EasyEpkShutdown\0");
            free_library_unix(handle);
            let _ = std::fs::remove_file(&temp_path);
        }
        true
    }
    #[cfg(not(any(windows, unix)))]
    {
        let _ = (AtomicU64::new(0), Ordering::Relaxed);
        false
    }
}

pub(crate) fn unload(pkg_name: &str) -> bool {
    let key = normalize_pkg_name(pkg_name);
    if key.is_empty() {
        return false;
    }
    let entry = {
        let mut map = registry().lock().unwrap_or_else(|e| e.into_inner());
        let removed = map.remove(&key);
        if let Some(ref epk) = removed {
            for &slot in &epk.cache_slots {
                if slot != 0 {
                    unsafe {
                        *(slot as *mut *mut c_void) = core::ptr::null_mut();
                    }
                }
            }
        }
        removed
    };
    match entry {
        Some(epk) => {
            #[cfg(windows)]
            {
                invoke_optional_lifecycle(epk.handle, b"EasyEpkShutdown\0");
                free_library_w(epk.handle);
            }
            #[cfg(unix)]
            {
                invoke_optional_lifecycle_unix(epk.handle, b"EasyEpkShutdown\0");
                free_library_unix(epk.handle);
            }
            #[cfg(not(any(windows, unix)))]
            let _ = epk.handle;
            if let Some(p) = epk.temp_path {
                let _ = std::fs::remove_file(p);
            }
            true
        }
        None => false,
    }
}

pub(crate) fn is_loaded(pkg_name: &str) -> bool {
    let key = normalize_pkg_name(pkg_name);
    if key.is_empty() {
        return false;
    }
    let map = registry().lock().unwrap_or_else(|e| e.into_inner());
    map.contains_key(&key)
}

/// Resolves an exported symbol from a loaded (or lazily loaded) `.epk` module (`krnl_EpkResolve`).
pub(crate) fn resolve_symbol(
    pkg_name_utf8: *const c_char,
    export_sym_ascii: *const c_char,
    cache_slot: *mut *mut c_void,
) -> *mut c_void {
    if !cache_slot.is_null() {
        let cached = unsafe { *cache_slot };
        if !cached.is_null() {
            return cached;
        }
    }
    if pkg_name_utf8.is_null() || export_sym_ascii.is_null() {
        return core::ptr::null_mut();
    }
    let pkg = unsafe { CStr::from_ptr(pkg_name_utf8).to_string_lossy().into_owned() };
    let sym_bytes = unsafe { CStr::from_ptr(export_sym_ascii).to_bytes_with_nul() };
    if pkg.trim().is_empty() || sym_bytes.len() <= 1 {
        return core::ptr::null_mut();
    }

    let key = normalize_pkg_name(&pkg);
    let mut handle = {
        let map = registry().lock().unwrap_or_else(|e| e.into_inner());
        map.get(&key).map(|e| e.handle).unwrap_or(0)
    };
    if handle == 0 && load_file(&pkg, Some(&pkg)) {
        let map = registry().lock().unwrap_or_else(|e| e.into_inner());
        handle = map.get(&key).map(|e| e.handle).unwrap_or(0);
    }

    #[cfg(any(windows, unix))]
    if handle != 0 {
        #[cfg(windows)]
        let proc = get_proc_addr(handle, sym_bytes);
        #[cfg(unix)]
        let proc = get_proc_addr_unix(handle, sym_bytes);
        if !proc.is_null() {
            if !cache_slot.is_null() {
                let mut map = registry().lock().unwrap_or_else(|e| e.into_inner());
                if let Some(entry) = map.get_mut(&key) {
                    let slot_addr = cache_slot as usize;
                    if !entry.cache_slots.contains(&slot_addr) {
                        entry.cache_slots.push(slot_addr);
                    }
                    unsafe { *cache_slot = proc };
                }
            }
            return proc;
        }
    }

    let sym_disp = unsafe { CStr::from_ptr(export_sym_ascii).to_string_lossy() };
    crate::runtime::core_app::report_error(
        &format!("无法载入易包“{pkg}”或找不到导出子程序({sym_disp})"),
        0,
        0,
        0,
    );
    core::ptr::null_mut()
}

/// Unloads all dynamically loaded EPK modules and deletes temporary EPK files.
/// Safe to invoke from `NL_FREE_LIB_DATA` and `shutdown_user_program`.
#[allow(dead_code)]
pub fn unload_all() {
    let entries: Vec<LoadedEpk> = {
        let mut map = registry().lock().unwrap_or_else(|e| e.into_inner());
        let mut list = Vec::with_capacity(map.len());
        for (_, epk) in map.drain() {
            for &slot in &epk.cache_slots {
                if slot != 0 {
                    unsafe {
                        *(slot as *mut *mut c_void) = core::ptr::null_mut();
                    }
                }
            }
            list.push(epk);
        }
        list
    };
    for epk in entries {
        #[cfg(windows)]
        {
            invoke_optional_lifecycle(epk.handle, b"EasyEpkShutdown\0");
            free_library_w(epk.handle);
        }
        #[cfg(unix)]
        {
            invoke_optional_lifecycle_unix(epk.handle, b"EasyEpkShutdown\0");
            free_library_unix(epk.handle);
        }
        #[cfg(not(any(windows, unix)))]
        let _ = epk.handle;
        if let Some(p) = epk.temp_path {
            let _ = std::fs::remove_file(p);
        }
    }
}

#[edk::edk_cmd(
    name = "载入易包文件", eg = "LoadEPKFile", category = 23, state = OS_WL, level = high, symbol = "krnln_fnLoadEPKFile", const_name = FN_LOAD_EPK_FILE,
    explain = "预先载入所指定的易包文件(如果文件名未提供后缀则默认为\".epk\"),防止系统以后在程序中调用到该易包内公开子程序时采用默认方法自动载入.成功返回真,失败返回假.所载入易包不需要刻意去释放,在程序退出时会自动被释放.本命令支持 Windows 与 Linux(glibc) 运行时动态载入,注意本命令不会对所提交易包数据进行过多校验,用户必须保证该数据的正确性."
)]
pub fn fn_load_epk_file(
    #[arg(name = "易包文件名", explain = "指定所欲载入易包的文件名(易镜编译器所编译生成的易包数据文件)")] arg1: &str,
    #[arg(name = "易包名称", explain = "指定所欲载入易包的名称,如果被省略,则默认为易包文件名去除后缀和路径后的部分")] arg2: Option<&str>,
) -> bool {
    load_file(arg1, arg2)
}

#[edk::edk_cmd(
    name = "载入易包数据", eg = "LoadEPKData", category = 23, state = OS_WL, level = high, symbol = "krnln_fnLoadEPKData", const_name = FN_LOAD_EPK_DATA,
    explain = "预先载入所指定易包的数据,防止系统以后在程序中调用到该易包内公开子程序时采用默认方法自动载入.成功返回真,失败返回假.所载入易包不需要刻意去释放,在程序退出时会自动被释放.注意本命令不会对所提交易包数据进行过多校验,用户必须保证该数据的正确性."
)]
pub fn fn_load_epk_data(
    #[arg(name = "易包名称", explain = "指定欲操作易包的名称")] arg1: &str,
    #[arg(name = "易包数据", explain = "指定所欲载入易包的数据(易镜编译器所编译生成的易包数据)")] arg2: &[u8],
) -> bool {
    load_data(arg1, arg2)
}

#[edk::edk_cmd(
    name = "卸载易包", eg = "UnloadEPK", category = 23, state = OS_WL, level = high, symbol = "krnln_fnUnloadEPK", const_name = FN_UNLOAD_EPK,
    explain = "卸载所指定的已经载入的易包.成功返回真,失败返回假.执行本命令前,必须确保以下几点,否则后果无法预测:\r\n  1. 在当前子程序执行堆栈中不存在所指定易包内的任何子程序;\r\n  2. 所指定易包符合可卸载规范: 任何使用文本/字节集/数组直接常量数据对易包公开子程序以显式或隐式参考方式传递进来的参数进行赋值时,都必须使用\"复制常量\"方法将该数据脱离常量状态,避免本易包被动态卸载后,外部调用程序引用该常量数据出错.\r\n另外,最好所指定易包内加载的所有窗口均已经被关闭."
)]
pub fn fn_unload_epk(
    #[arg(name = "易包名称", explain = "指定欲操作易包的名称")] arg1: &str,
) -> bool {
    unload(arg1)
}

#[edk::edk_cmd(
    name = "易包是否被载入", eg = "IsEPKLoaded", category = 23, state = OS_WL, level = high, symbol = "krnln_fnIsEPKLoaded", const_name = FN_IS_EPK_LOADED,
    explain = "返回所指定名称的易包是否已经被载入."
)]
pub fn fn_is_epk_loaded(
    #[arg(name = "易包名称", explain = "指定欲操作易包的名称")] arg1: &str,
) -> bool {
    is_loaded(arg1)
}
