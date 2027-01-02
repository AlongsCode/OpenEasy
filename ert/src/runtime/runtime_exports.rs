//! C-ABI Runtime Exports for BOTH Dynamic (`.fne`) and Static (`_static.lib`) builds.
//!   Exports `EasyclGetDynamicRuntimeApi()` returning `&EasyDynamicRuntimeApi` (matching
//!   `easycl/include/easyc/rt/dynamic_runtime_abi.h` ABI v1 byte-for-byte on x86 & x64).
//!   Exports all `krnl_*` / `_krnl_*` / `_GetDllCmdAdr` / `ProcessNotifySys` symbols

use core::ffi::{c_char, c_void, CStr};

use crate::commands::fn_load_epk_file;
#[allow(unused_imports)]
use crate::runtime::core_app::{self, EAppInfo, EasyDynamicAppConfig};
use crate::runtime::ffi_guard::{guard_or, guard_or_else, guard_void};

// The split C ABI carries two 32-bit words on every architecture.
fn split_property_bits(low: u32, high: u32) -> u64 {
    u64::from(low) | (u64::from(high) << 32)
}

// The native ABI carries an entire pointer or scalar in the first argument on x64.
fn native_property_bits(value: usize, high: usize) -> u64 {
    if usize::BITS == 32 {
        split_property_bits(value as u32, high as u32)
    } else {
        value as u64
    }
}

pub const EASY_DYNAMIC_RUNTIME_ABI_VERSION: u32 = 1;

pub type EasyDynamicFreeFn = Option<extern "C" fn()>;
pub type EasyDynamicEntryFn = Option<extern "C" fn() -> i32>;
pub type EasyDynamicCmdFn = unsafe extern "C" fn(*mut c_void, i32, *mut c_void);

#[repr(C)]
pub struct EasyDynamicRuntimeApi {
    pub abi_version: u32,
    pub struct_size: u32,

    pub configure_app: extern "C" fn(*const EasyDynamicAppConfig) -> i32,
    pub run_with_module_state: extern "C" fn(EasyDynamicEntryFn) -> i32,
    pub init_user_program: extern "C" fn(),
    pub shutdown_user_program: extern "C" fn(),
    pub get_lib_command_table: extern "C" fn(*const c_void, *mut u32) -> *const EasyDynamicCmdFn,

    pub malloc_mem: extern "C" fn(u32) -> *mut c_void,
    pub realloc_mem: extern "C" fn(*mut c_void, u32) -> *mut c_void,
    pub free_mem: extern "C" fn(*mut c_void),

    pub load_begin_win: extern "C" fn(u32),
    pub message_loop: extern "C" fn(),
    pub notify_free_func: extern "C" fn(EasyDynamicFreeFn),
    pub report_error: extern "C" fn(i32, u32, u32),
    pub exit_process: extern "C" fn(i32),

    pub read_property: extern "C" fn(u32, u32, i32, i32) -> i64,
    pub write_property: extern "C" fn(u32, u32, i32, i32, u32, u32),
    pub write_property_native: extern "C" fn(u32, u32, i32, i32, usize, usize),

    pub resolve_dll_command: extern "C" fn(u32) -> *mut c_void,
    pub dir: extern "C" fn(*mut c_char, i32, i32, *mut *mut c_void) -> *mut c_char,
    pub find_close: extern "C" fn(*mut c_void),

    pub is_app_configured: extern "C" fn() -> i32,
    pub epk_load_file: extern "C" fn(*const c_char, *const c_char) -> i32,
    pub epk_load_data: extern "C" fn(*const c_char, *const c_void, u32) -> i32,
    pub epk_unload: extern "C" fn(*const c_char) -> i32,
    pub epk_is_loaded: extern "C" fn(*const c_char) -> i32,
    pub epk_resolve: extern "C" fn(*const c_char, *const c_char, *mut *mut c_void) -> *mut c_void,
}

unsafe impl Sync for EasyDynamicRuntimeApi {}

fn cstr_opt<'a>(p: *const c_char) -> Option<&'a str> {
    if p.is_null() {
        return None;
    }
    let bytes = unsafe { CStr::from_ptr(p).to_bytes() };
    if bytes.is_empty() {
        return None;
    }
    core::str::from_utf8(bytes).ok()
}

fn cstr_lossy(p: *const c_char) -> String {
    if p.is_null() {
        return String::new();
    }
    unsafe { CStr::from_ptr(p).to_string_lossy().into_owned() }
}

#[cfg(any(test, not(feature = "static-lib")))]
mod dyn_api {
    use super::*;

    extern "C" fn dyn_configure_app(cfg: *const EasyDynamicAppConfig) -> i32 {
        guard_or(0, || core_app::configure_dynamic_app(cfg))
    }

    extern "C" fn dyn_run_with_module_state(entry: EasyDynamicEntryFn) -> i32 {
        guard_or(0, || match entry {
            Some(f) => f(),
            None => 0,
        })
    }

    extern "C" fn dyn_init_user_program() {
        guard_void(core_app::init_user_program);
    }

    extern "C" fn dyn_shutdown_user_program() {
        guard_void(core_app::shutdown_user_program);
    }

    extern "C" fn dyn_get_lib_command_table(
        lib_info: *const c_void,
        count_out: *mut u32,
    ) -> *const EasyDynamicCmdFn {
        guard_or(core::ptr::null(), || {
            if !count_out.is_null() {
                unsafe { *count_out = 0 };
            }
            if lib_info.is_null() {
                return core::ptr::null();
            }
            let info = unsafe { &*(lib_info as *const edk::abi::LibInfo) };
            if info.cmds_func.is_null() || info.cmd_count <= 0 {
                return core::ptr::null();
            }
            if !count_out.is_null() {
                unsafe { *count_out = info.cmd_count as u32 };
            }
            info.cmds_func as *const EasyDynamicCmdFn
        })
    }

    // 分配器热路径保持直接调用；内存不足分支的错误上报已在 core_app::heap 内部拦截 panic。
    extern "C" fn dyn_malloc(size: u32) -> *mut c_void {
        core_app::krnl_malloc(size)
    }

    extern "C" fn dyn_realloc(ptr: *mut c_void, size: u32) -> *mut c_void {
        core_app::krnl_realloc(ptr, size)
    }

    extern "C" fn dyn_free(ptr: *mut c_void) {
        core_app::krnl_free(ptr);
    }

    extern "C" fn dyn_load_begin_win(form_id: u32) {
        guard_void(|| core_app::load_begin_win(form_id));
    }

    extern "C" fn dyn_message_loop() {
        guard_void(|| core_app::message_loop(false));
    }

    extern "C" fn dyn_notify_free_func(callback: EasyDynamicFreeFn) {
        guard_void(|| core_app::register_free_func(callback));
    }

    extern "C" fn dyn_report_error(err_idx: i32, method_id: u32, offset: u32) {
        guard_void(|| core_app::report_error_index(err_idx, method_id, offset));
    }

    extern "C" fn dyn_exit_process(exit_code: i32) {
        guard_or_else(
            || std::process::exit(exit_code),
            || core_app::exit_process(exit_code),
        )
    }

    extern "C" fn dyn_read_property(form_id: u32, unit_id: u32, prop_index: i32, arg: i32) -> i64 {
        guard_or(0, || core_app::read_property(form_id, unit_id, prop_index, arg))
    }

    extern "C" fn dyn_write_property(
        form_id: u32,
        unit_id: u32,
        prop_index: i32,
        arg: i32,
        val1: u32,
        val2: u32,
    ) {
        guard_void(|| {
            core_app::write_property(
                form_id,
                unit_id,
                prop_index,
                arg,
                split_property_bits(val1, val2),
            );
        });
    }

    extern "C" fn dyn_write_property_native(
        form_id: u32,
        unit_id: u32,
        prop_index: i32,
        arg: i32,
        val1: usize,
        val2: usize,
    ) {
        guard_void(|| {
            core_app::write_property(
                form_id,
                unit_id,
                prop_index,
                arg,
                native_property_bits(val1, val2),
            );
        });
    }

    extern "C" fn dyn_resolve_dll_command(index: u32) -> *mut c_void {
        guard_or(core::ptr::null_mut(), || core_app::resolve_dll_command(index))
    }

    extern "C" fn dyn_dir(
        pattern: *mut c_char,
        attr: i32,
        kind: i32,
        handle_out: *mut *mut c_void,
    ) -> *mut c_char {
        guard_or(core::ptr::null_mut(), || {
            core_app::krnl_dir(pattern, attr, kind, handle_out)
        })
    }

    extern "C" fn dyn_find_close(handle: *mut c_void) {
        guard_void(|| core_app::krnl_find_close(handle));
    }

    extern "C" fn dyn_is_app_configured() -> i32 {
        guard_or(0, || if core_app::is_app_configured() { 1 } else { 0 })
    }

    pub(super) static DYNAMIC_RUNTIME_API: EasyDynamicRuntimeApi = EasyDynamicRuntimeApi {
        abi_version: EASY_DYNAMIC_RUNTIME_ABI_VERSION,
        struct_size: core::mem::size_of::<EasyDynamicRuntimeApi>() as u32,
        configure_app: dyn_configure_app,
        run_with_module_state: dyn_run_with_module_state,
        init_user_program: dyn_init_user_program,
        shutdown_user_program: dyn_shutdown_user_program,
        get_lib_command_table: dyn_get_lib_command_table,
        malloc_mem: dyn_malloc,
        realloc_mem: dyn_realloc,
        free_mem: dyn_free,
        load_begin_win: dyn_load_begin_win,
        message_loop: dyn_message_loop,
        notify_free_func: dyn_notify_free_func,
        report_error: dyn_report_error,
        exit_process: dyn_exit_process,
        read_property: dyn_read_property,
        write_property: dyn_write_property,
        write_property_native: dyn_write_property_native,
        resolve_dll_command: dyn_resolve_dll_command,
        dir: dyn_dir,
        find_close: dyn_find_close,
        is_app_configured: dyn_is_app_configured,
        epk_load_file: dyn_epk_load_file,
        epk_load_data: dyn_epk_load_data,
        epk_unload: dyn_epk_unload,
        epk_is_loaded: dyn_epk_is_loaded,
        epk_resolve: dyn_epk_resolve,
    };
}

extern "C" fn dyn_epk_load_file(file_path: *const c_char, pkg_name_opt: *const c_char) -> i32 {
    guard_or(0, || {
        let path = cstr_lossy(file_path);
        if path.is_empty() {
            return 0;
        }
        let pkg = cstr_opt(pkg_name_opt);
        if fn_load_epk_file::load_file(&path, pkg) { 1 } else { 0 }
    })
}

extern "C" fn dyn_epk_load_data(pkg_name: *const c_char, data: *const c_void, size: u32) -> i32 {
    guard_or(0, || {
        let name = cstr_lossy(pkg_name);
        if name.is_empty() || data.is_null() || size == 0 {
            return 0;
        }
        let slice = unsafe { core::slice::from_raw_parts(data as *const u8, size as usize) };
        if fn_load_epk_file::load_data(&name, slice) { 1 } else { 0 }
    })
}

extern "C" fn dyn_epk_unload(pkg_name: *const c_char) -> i32 {
    guard_or(0, || {
        let name = cstr_lossy(pkg_name);
        if fn_load_epk_file::unload(&name) { 1 } else { 0 }
    })
}

extern "C" fn dyn_epk_is_loaded(pkg_name: *const c_char) -> i32 {
    guard_or(0, || {
        let name = cstr_lossy(pkg_name);
        if fn_load_epk_file::is_loaded(&name) { 1 } else { 0 }
    })
}

extern "C" fn dyn_epk_resolve(
    pkg_name_utf8: *const c_char,
    export_sym_ascii: *const c_char,
    cache_slot: *mut *mut c_void,
) -> *mut c_void {
    guard_or(core::ptr::null_mut(), || {
        fn_load_epk_file::resolve_symbol(pkg_name_utf8, export_sym_ascii, cache_slot)
    })
}

/// Dynamic `.fne` entry point queried by `easy_dynamic_bootstrap.c` via `GetProcAddress`.
#[cfg(not(feature = "static-lib"))]
#[no_mangle]
pub extern "C" fn EasyclGetDynamicRuntimeApi() -> *const EasyDynamicRuntimeApi {
    &dyn_api::DYNAMIC_RUNTIME_API
}

/// Dynamic `.fne` safe-free entry point queried by `easy_dynamic_bootstrap.c` via
/// `GetProcAddress(hCore, "krnl_MFreeSafe")` without altering `EasyDynamicRuntimeApi` ABI.
#[cfg(not(feature = "static-lib"))]
#[no_mangle]
pub extern "C" fn krnl_MFreeSafe(ptr: *mut c_void) -> i32 {
    guard_or(0, || i32::from(core_app::krnl_free_safe(ptr)))
}

// ERT Named Service Registry C-ABI Exports (Shared by Dynamic .fne & Static .lib)

/// Registers a named service descriptor (`edk::services::ServiceDesc`).
///
/// # Safety
/// `desc` must be null or point to a valid C-ABI `ServiceDesc`.
#[no_mangle]
pub unsafe extern "C" fn ert_register_service(desc: *const edk::abi::ServiceDesc) -> i32 {
    guard_or(0, || core_app::service_registry::register_service_raw(desc))
}

/// Unregisters a named service by UTF-8 NUL-terminated name.
///
/// # Safety
/// `name_utf8` must be null or point to a valid NUL-terminated UTF-8 C string.
#[no_mangle]
pub unsafe extern "C" fn ert_unregister_service(name_utf8: *const c_char) -> i32 {
    guard_or(0, || core_app::service_registry::unregister_service_raw(name_utf8))
}

/// Queries a registered service via a C-ABI `ServiceQuery` packet.
///
/// # Safety
/// `query` must be null or point to a writable `ServiceQuery`.
#[no_mangle]
pub unsafe extern "C" fn ert_query_service(query: *mut edk::abi::ServiceQuery) -> *const c_void {
    guard_or(core::ptr::null(), || core_app::service_registry::query_service_raw(query))
}

// Static Library (`krnln_static.lib`) Link Symbols (x86 & x64, Zero MFC)

#[cfg(feature = "static-lib")]
mod static_exports {
    use super::*;
    use edk::abi::{NotifyParam, NotifyRet, NotifySys};

    #[no_mangle]
    pub extern "C" fn krnl_RunStaticExe(startup: EasyDynamicEntryFn) -> i32 {
        guard_or(0, || core_app::run_static_exe(startup))
    }

    #[no_mangle]
    pub extern "C" fn krnl_ShutdownUserProgram() {
        guard_void(core_app::shutdown_user_program);
    }

    #[no_mangle]
    pub extern "C" fn krnl_SetStaticEAppInfo(info: *const EAppInfo) {
        guard_void(|| core_app::set_static_eapp_info(info));
    }

    #[no_mangle]
    pub extern "C" fn krnl_SetStaticProgramInfo(
        code: *const c_void,
        forms: *const u8,
        form_size: u32,
        initial_id: u32,
        is_dll: i32,
    ) {
        guard_void(|| {
            core_app::set_static_program_info(code, forms, form_size, initial_id, is_dll);
        });
    }

    #[no_mangle]
    pub extern "C" fn krnl_SetStaticDllCommands(
        count: u32,
        files: *const *const c_char,
        commands: *const *const c_char,
    ) {
        guard_void(|| core_app::set_static_dll_commands(count, files, commands));
    }

    #[no_mangle]
    pub extern "C" fn krnl_InitUserProgram() {
        guard_void(core_app::init_user_program);
    }

    #[no_mangle]
    pub extern "C" fn _krnl_MANotifyFreeFunc(callback: EasyDynamicFreeFn) {
        guard_void(|| core_app::register_free_func(callback));
    }

    // 分配器热路径保持直接调用；内存不足分支的错误上报已在 core_app::heap 内部拦截 panic。
    #[no_mangle]
    pub extern "C" fn krnl_MMalloc(size: u32) -> *mut c_void {
        core_app::krnl_malloc(size)
    }

    #[no_mangle]
    pub extern "C" fn _krnl_MMalloc(size: u32) -> *mut c_void {
        core_app::krnl_malloc(size)
    }

    #[no_mangle]
    pub extern "C" fn krnl_MMallocNoCheck(size: u32) -> *mut c_void {
        core_app::krnl_malloc_no_check(size)
    }

    #[no_mangle]
    pub extern "C" fn _krnl_MMallocNoCheck(size: u32) -> *mut c_void {
        core_app::krnl_malloc_no_check(size)
    }

    #[no_mangle]
    pub extern "C" fn krnl_MRealloc(ptr: *mut c_void, size: u32) -> *mut c_void {
        core_app::krnl_realloc(ptr, size)
    }

    #[no_mangle]
    pub extern "C" fn _krnl_MRealloc(ptr: *mut c_void, size: u32) -> *mut c_void {
        core_app::krnl_realloc(ptr, size)
    }

    #[no_mangle]
    pub extern "C" fn krnl_MFree(ptr: *mut c_void) {
        core_app::krnl_free(ptr);
    }

    #[no_mangle]
    pub extern "C" fn _krnl_MFree(ptr: *mut c_void) {
        core_app::krnl_free(ptr);
    }

    #[no_mangle]
    pub extern "C" fn krnl_MFreeSafe(ptr: *mut c_void) -> i32 {
        guard_or(0, || i32::from(core_app::krnl_free_safe(ptr)))
    }

    #[no_mangle]
    pub extern "C" fn _krnl_MFreeSafe(ptr: *mut c_void) -> i32 {
        guard_or(0, || i32::from(core_app::krnl_free_safe(ptr)))
    }

    #[no_mangle]
    pub extern "C" fn krnl_MLoadBeginWin(form_id: u32) {
        guard_void(|| core_app::load_begin_win(form_id));
    }

    #[no_mangle]
    pub extern "C" fn _krnl_MLoadBeginWin(form_id: u32) {
        guard_void(|| core_app::load_begin_win(form_id));
    }

    #[no_mangle]
    pub extern "C" fn krnl_MMessageLoop() {
        guard_void(|| core_app::message_loop(false));
    }

    #[no_mangle]
    pub extern "C" fn _krnl_MMessageLoop() {
        guard_void(|| core_app::message_loop(false));
    }

    #[no_mangle]
    pub extern "C" fn krnl_MExitProcess(exit_code: i32) -> ! {
        guard_or_else(
            || std::process::exit(exit_code),
            || core_app::exit_process(exit_code),
        )
    }

    #[no_mangle]
    pub extern "C" fn _krnl_MExitProcess(exit_code: i32) -> ! {
        guard_or_else(
            || std::process::exit(exit_code),
            || core_app::exit_process(exit_code),
        )
    }

    #[no_mangle]
    pub extern "C" fn krnl_MReportError(err_idx: i32, method_id: u32, offset: u32) {
        guard_void(|| core_app::report_error_index(err_idx, method_id, offset));
    }

    #[no_mangle]
    pub extern "C" fn _krnl_MReportError(err_idx: i32, method_id: u32, offset: u32) {
        guard_void(|| core_app::report_error_index(err_idx, method_id, offset));
    }

    #[no_mangle]
    pub extern "C" fn krnl_MReadProperty(
        form_id: u32,
        unit_id: u32,
        prop_index: i32,
        arg: i32,
    ) -> i64 {
        guard_or(0, || core_app::read_property(form_id, unit_id, prop_index, arg))
    }

    #[no_mangle]
    pub extern "C" fn _krnl_MReadProperty(
        form_id: u32,
        unit_id: u32,
        prop_index: i32,
        arg: i32,
    ) -> i64 {
        guard_or(0, || core_app::read_property(form_id, unit_id, prop_index, arg))
    }

    #[no_mangle]
    pub extern "C" fn krnl_MWriteProperty(
        form_id: u32,
        unit_id: u32,
        prop_index: i32,
        arg: i32,
        val1: u32,
        val2: u32,
    ) {
        guard_void(|| {
            core_app::write_property(
                form_id,
                unit_id,
                prop_index,
                arg,
                split_property_bits(val1, val2),
            );
        });
    }

    #[no_mangle]
    pub extern "C" fn _krnl_MWriteProperty(
        form_id: u32,
        unit_id: u32,
        prop_index: i32,
        arg: i32,
        val1: u32,
        val2: u32,
    ) {
        guard_void(|| {
            core_app::write_property(
                form_id,
                unit_id,
                prop_index,
                arg,
                split_property_bits(val1, val2),
            );
        });
    }

    #[no_mangle]
    pub extern "C" fn krnl_WritePropertyNative(
        form_id: u32,
        unit_id: u32,
        prop_index: i32,
        arg: i32,
        val1: usize,
        val2: usize,
    ) {
        guard_void(|| {
            core_app::write_property(
                form_id,
                unit_id,
                prop_index,
                arg,
                native_property_bits(val1, val2),
            );
        });
    }

    #[no_mangle]
    pub extern "C" fn _GetDllCmdAdr(index: u32) -> *mut c_void {
        guard_or(core::ptr::null_mut(), || core_app::resolve_dll_command(index))
    }

    #[no_mangle]
    pub extern "C" fn krnl_ResolveDllCommand(index: u32) -> *mut c_void {
        guard_or(core::ptr::null_mut(), || core_app::resolve_dll_command(index))
    }

    #[no_mangle]
    pub extern "C" fn _krnl_MADir(
        pattern: *mut c_char,
        attr: i32,
        kind: i32,
        handle_out: *mut *mut c_void,
    ) -> *mut c_char {
        guard_or(core::ptr::null_mut(), || {
            core_app::krnl_dir(pattern, attr, kind, handle_out)
        })
    }

    #[no_mangle]
    pub extern "C" fn _krnl_MAFindClose(handle: *mut c_void) {
        guard_void(|| core_app::krnl_find_close(handle));
    }

    #[no_mangle]
    pub extern "C" fn _krnl_MACopyConstAry(elem_size: i32, pp_ary: *mut *mut c_void) {
        guard_void(|| core_app::copy_const_ary(elem_size, pp_ary));
    }

    #[no_mangle]
    pub extern "C" fn krnl_EpkLoadFile(file_path: *const c_char, pkg_name_opt: *const c_char) -> i32 {
        dyn_epk_load_file(file_path, pkg_name_opt)
    }

    #[no_mangle]
    pub extern "C" fn krnl_EpkLoadData(pkg_name: *const c_char, data: *const c_void, size: u32) -> i32 {
        dyn_epk_load_data(pkg_name, data, size)
    }

    #[no_mangle]
    pub extern "C" fn krnl_EpkUnload(pkg_name: *const c_char) -> i32 {
        dyn_epk_unload(pkg_name)
    }

    #[no_mangle]
    pub extern "C" fn krnl_EpkIsLoaded(pkg_name: *const c_char) -> i32 {
        dyn_epk_is_loaded(pkg_name)
    }

    #[no_mangle]
    pub extern "C" fn krnl_EpkResolve(
        pkg_name_utf8: *const c_char,
        export_sym_ascii: *const c_char,
        cache_slot: *mut *mut c_void,
    ) -> *mut c_void {
        dyn_epk_resolve(pkg_name_utf8, export_sym_ascii, cache_slot)
    }

    #[no_mangle]
    pub extern "C" fn krnl_EpkShutdownAll() {
        guard_void(fn_load_epk_file::unload_all);
    }

    #[no_mangle]
    pub unsafe extern "system" fn ProcessNotifySys(
        msg: NotifySys,
        p1: NotifyParam,
        p2: NotifyParam,
    ) -> NotifyRet {
        core_app::process_notify_sys(msg, p1, p2)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn dynamic_runtime_abi_layout_matches_c_header() {
        #[cfg(target_pointer_width = "32")]
        {
            assert_eq!(core::mem::size_of::<EasyDynamicAppConfig>(), 56);
            assert_eq!(core::mem::size_of::<EasyDynamicRuntimeApi>(), 108);
            assert_eq!(core::mem::size_of::<EAppInfo>(), 52);
        }
        #[cfg(target_pointer_width = "64")]
        {
            assert_eq!(core::mem::size_of::<EasyDynamicAppConfig>(), 80);
            assert_eq!(core::mem::size_of::<EasyDynamicRuntimeApi>(), 208);
        }
        assert_eq!(dyn_api::DYNAMIC_RUNTIME_API.abi_version, EASY_DYNAMIC_RUNTIME_ABI_VERSION);
        assert_eq!(
            dyn_api::DYNAMIC_RUNTIME_API.struct_size as usize,
            core::mem::size_of::<EasyDynamicRuntimeApi>()
        );
    }

    #[test]
    fn c_export_service_registry_roundtrip() {
        let _guard = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
        let mut q = edk::abi::ServiceQuery::new(edk::abi::SERVICE_NAME_JSON_CSTR.as_ptr().cast(), 1);
        let p = unsafe { ert_query_service(&mut q) };
        assert!(!p.is_null());
        assert_eq!(q.out_version, edk::abi::JSON_ABI_VERSION);

        let vtable: u32 = 0x55AA_1234;
        let desc = edk::abi::ServiceDesc::new(
            b"ert.c_export.basic_test\0".as_ptr().cast(),
            3,
            edk::abi::SERVICE_FLAG_NONE,
            (&vtable as *const u32).cast(),
            None,
            core::ptr::null_mut(),
        );
        assert_eq!(unsafe { ert_register_service(&desc) }, 1);
        let mut q2 = edk::abi::ServiceQuery::new(b"ert.c_export.basic_test\0".as_ptr().cast(), 2);
        assert_eq!(unsafe { ert_query_service(&mut q2) }, (&vtable as *const u32).cast());
        assert_eq!(q2.out_version, 3);
        assert_eq!(unsafe { ert_unregister_service(b"ert.c_export.basic_test\0".as_ptr().cast()) }, 1);
        assert!(unsafe { ert_query_service(&mut q2) }.is_null());
    }
}
