//! `NAS_*`（编辑环境与运行时共享服务）宿主通知处理。

use crate::runtime::core_app::*;

pub(super) unsafe fn dispatch(
    msg: NotifySys,
    p1: NotifyParam,
    p2: NotifyParam,
) -> Option<NotifyRet> {
    let ret = match msg {
        #[cfg(not(feature = "ert"))]
        NotifySys::NAS_GET_APP_ICON => {
            #[cfg(windows)]
            if p1 != 0 {
                #[repr(C)]
                struct AppIcon {
                    big: Handle,
                    small: Handle,
                }
                let out = &mut *(p1 as *mut AppIcon);
                let hinst = ui_common::current_hmodule();
                let mut ico = win_sys::LoadIconW(hinst, 1usize as *const u16);
                if ico.is_null() {
                    ico = win_sys::LoadIconW(ptr::null_mut(), 32512usize as *const u16);
                }
                out.big = ico;
                out.small = ico;
            }
            0
        }
        NotifySys::NAS_GET_LIB_DATA_TYPE_INFO => {
            get_lib_data_type_info(p1 as DataType, None) as NotifyRet
        }
        #[cfg(not(feature = "ert"))]
        NotifySys::NAS_GET_HBITMAP => image::try_dispatch_notify_image(
            NotifyLib::NAS_GET_HBITMAP,
            p1,
            p2,
        )
        .unwrap_or(0),
        NotifySys::NAS_GET_LANG_ID => Lang::UTF8.raw() as NotifyRet,
        NotifySys::NAS_GET_VER => if cfg!(feature = "ert") { 1 } else { 0x0007_0005 },
        NotifySys::NAS_GET_PATH => {
            if p2 != 0 {
                // 旧 NAS 接口规定调用方提供 MAX_PATH 字节。
                program_paths().nas_path(p1, &mut *(p2 as *mut [u8; 260]));
            }
            0
        }
        #[cfg(not(feature = "ert"))]
        NotifySys::NAS_CREATE_CWND_OBJECT_FROM_HWND => {
            ui_host::try_dispatch_notify_lib(NotifyLib::NAS_CREATE_CWND_OBJECT_FROM_HWND, p1, p2)
                .unwrap_or(0)
        }
        #[cfg(not(feature = "ert"))]
        NotifySys::NAS_DELETE_CWND_OBJECT => {
            ui_host::try_dispatch_notify_lib(NotifyLib::NAS_DELETE_CWND_OBJECT, p1, p2)
                .unwrap_or(notify_result::ERR)
        }
        #[cfg(not(feature = "ert"))]
        NotifySys::NAS_DETACH_CWND_OBJECT => {
            ui_host::try_dispatch_notify_lib(NotifyLib::NAS_DETACH_CWND_OBJECT, p1, p2).unwrap_or(0)
        }
        #[cfg(not(feature = "ert"))]
        NotifySys::NAS_GET_HWND_OF_CWND_OBJECT => {
            ui_host::try_dispatch_notify_lib(NotifyLib::NAS_GET_HWND_OF_CWND_OBJECT, p1, p2)
                .unwrap_or(0)
        }
        #[cfg(not(feature = "ert"))]
        NotifySys::NAS_ATTACH_CWND_OBJECT => {
            ui_host::try_dispatch_notify_lib(NotifyLib::NAS_ATTACH_CWND_OBJECT, p1, p2).unwrap_or(0)
        }
        #[cfg(not(feature = "ert"))]
        NotifySys::NAS_REGISTER_IDLE_CALLBACK => {
            if p1 != 0 {
                #[repr(C)]
                struct Req {
                    hwnd: Handle,
                    cb: Option<extern "C" fn(*mut c_void)>,
                    arg: *mut c_void,
                }
                let r = &*(p1 as *const Req);
                register_idle_callback(r.hwnd, r.cb, r.arg);
            }
            0
        }
        #[cfg(not(feature = "ert"))]
        NotifySys::NAS_UNREGISTER_IDLE_CALLBACK => {
            unregister_idle_callback(p1 as Handle);
            0
        }
        #[cfg(not(feature = "ert"))]
        NotifySys::NAS_IS_EWIN => {
            let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
            if g.forms.is_e_win(p1 as Handle) { 1 } else { 0 }
        }
        #[cfg(not(feature = "ert"))]
        NotifySys::NAS_GET_PIC_DATA_TYPE => {
            image::try_dispatch_notify_image(NotifyLib::NAS_GET_PIC_DATA_TYPE, p1, p2).unwrap_or(0)
        }
        #[cfg(not(feature = "ert"))]
        NotifySys::NAS_DECODE_IMAGE_RGBA => {
            image::try_dispatch_notify_image(NotifyLib::NAS_DECODE_IMAGE_RGBA, p1, p2).unwrap_or(0)
        }
        #[cfg(not(feature = "ert"))]
        NotifySys::NAS_FREE_DECODED_IMAGE => {
            image::try_dispatch_notify_image(NotifyLib::NAS_FREE_DECODED_IMAGE, p1, p2).unwrap_or(0)
        }
        #[cfg(not(feature = "ert"))]
        NotifySys::NAS_GET_GUI_VTABLE => crate::runtime::gui::query(),
        NotifySys::NAS_GET_JSON_VTABLE => notify_ptr(json::vtable()),
        NotifySys::NAS_GET_ASYNC_VTABLE => notify_ptr(async_rt::vtable()),
        NotifySys::NAS_REGISTER_SERVICE => {
            service_registry::register_service_raw(p1 as *const edk::abi::ServiceDesc) as NotifyRet
        }
        NotifySys::NAS_UNREGISTER_SERVICE => {
            service_registry::unregister_service_raw(p1 as *const c_char) as NotifyRet
        }
        NotifySys::NAS_QUERY_SERVICE => {
            service_registry::query_service_raw(p1 as *mut edk::abi::ServiceQuery) as NotifyRet
        }
        NotifySys::NAS_BROADCAST_UNIVERSAL_WIDGETS => {
            if p1 == 0 {
                return Some(0);
            }
            let libs: Vec<usize> = {
                let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
                g.libraries.clone()
            };
            #[cfg(feature = "static-lib")]
            let core_lib = libs.first().copied().unwrap_or(0);
            #[cfg(not(feature = "static-lib"))]
            let core_lib = crate::edk_lib_info() as usize;
            let mut total: usize = 0;
            for &lib_addr in &libs {
                if lib_addr == 0 || lib_addr == core_lib {
                    continue;
                }
                let lib = &*(lib_addr as *const LibInfo);
                if !lib.guid.is_null() {
                    if let Ok(g) = CStr::from_ptr(lib.guid).to_str() {
                        if g.eq_ignore_ascii_case("3b5158792b1848d5ac8e6c358753ddd6") {
                            continue;
                        }
                    }
                }
                if let Some(notify_fn) = lib.notify {
                    let r = notify_fn(NotifyLib::REGISTER_UNIVERSAL_WIDGETS, p1, p2);
                    if r != notify_result::ERR {
                        total = total.saturating_add(r);
                    }
                }
            }
            total as NotifyRet
        }
        NotifySys::NAS_REGISTER_UI_TIMER_HOST => {
            if crate::runtime::timer_rt::set_ui_timer_host(p1 as *const edk::abi::UiTimerHostVTable) {
                1
            } else {
                0
            }
        }
        _ => return None,
    };
    Some(ret)
}
