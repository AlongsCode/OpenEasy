//! `ProcessNotifySys` 宿主通知分发入口、动态 DLL 命令解析与目录搜索。

use super::*;
use crate::runtime::ffi_guard::{guard_or, guard_void};

mod dll_dir;
mod nas;
mod nrs_runtime;
#[cfg(not(feature = "ert"))]
mod nrs_ui;

pub use dll_dir::{krnl_dir, krnl_find_close, resolve_dll_command};
#[cfg(target_os = "linux")]
pub(crate) use dll_dir::redirect_library;
#[cfg(not(feature = "win32-provider"))]
pub(crate) use dll_dir::set_dll_search_path;

pub(super) unsafe extern "system" fn process_mimalloc_notify(
    msg: NotifySys,
    p1: NotifyParam,
    p2: NotifyParam,
) -> NotifyRet {
    let bytes = match msg {
        NotifySys::NRS_MALLOC => p1 as u32,
        NotifySys::NRS_MREALLOC if p1 == 0 => p2 as u32,
        _ => return process_notify_sys(msg, p1, p2),
    };
    let p = notification_heap::alloc(bytes, true);
    if p.is_null() && (msg != NotifySys::NRS_MALLOC || p2 == 0) {
        guard_void(|| {
            report_error(&format!("分配 {bytes} 字节内存失败!"), 0, 0, 0);
        });
    }
    p as NotifyRet
}

/// ABI callback used by legacy support libraries and the default core.
pub unsafe extern "system" fn process_notify_sys(
    msg: NotifySys,
    p1: NotifyParam,
    p2: NotifyParam,
) -> NotifyRet {
    // 堆内存分配/释放热路径直接转发；内存不足分支的错误上报已在 heap 内部拦截 panic。
    match msg {
        NotifySys::NRS_MALLOC => {
            return if p2 != 0 {
                krnl_malloc_no_check(p1 as u32) as NotifyRet
            } else {
                krnl_malloc(p1 as u32) as NotifyRet
            };
        }
        NotifySys::NRS_MFREE => {
            krnl_free(p1 as *mut c_void);
            return 0;
        }
        NotifySys::NRS_MREALLOC => {
            return krnl_realloc(p1 as *mut c_void, p2 as u32) as NotifyRet;
        }
        _ => {}
    }

    guard_or(0, || {
        if let Some(ret) = nas::dispatch(msg, p1, p2) {
            return ret;
        }
        if let Some(ret) = nrs_runtime::dispatch(msg, p1, p2) {
            return ret;
        }
        #[cfg(not(feature = "ert"))]
        if let Some(ret) = nrs_ui::dispatch(msg, p1, p2) {
            return ret;
        }
        #[cfg(feature = "ert")]
        {
            window_service::notify_sys(msg, p1, p2)
        }
        #[cfg(not(feature = "ert"))]
        {
            0
        }
    })
}
