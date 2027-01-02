#[cfg(not(windows))]
use core::ffi::CStr;
use core::ffi::c_void;
#[cfg(windows)]
use core::mem::transmute;
use core::ptr;
use crate::runtime::{core_app, value};
#[cfg(windows)]
use crate::runtime::{
    form_archive::{window_data_type, FORM_MENU_DATA_TYPE, FORM_WINDOW_DATA_TYPE},
    ui_common,
    ui_common::w32,
    ui_host,
};
use edk::abi::*;

#[cfg(windows)]
use super::find_units::resolve_type_names;

pub(crate) fn load_win_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_bool(ret, false);
    if args.is_empty() || edk::host::get_notify_sys().is_none() {
        return;
    }
    let form_id = unsafe { value::copy_slot(&args[0]).value.unit.form_id };
    let mut parent_wnd: *mut c_void = ptr::null_mut();
    if !value::is_empty_arg(args, 1) {
        let parent_form = unsafe { value::copy_slot(&args[1]).value.unit.form_id };
        let p = edk::host::notify(NotifySys::NRS_GET_UNIT_PTR, parent_form as usize, 0);
        if p == 0 {
            return;
        }
        parent_wnd = p as *mut c_void;
    }
    let modal = if value::arg_bool(args, 2, true) { 1i32 } else { 0i32 };
    #[repr(C)]
    struct LoadWinRequest {
        form_id: u32,
        parent: *mut c_void,
        mode: i32,
    }
    let req = LoadWinRequest {
        form_id,
        parent: parent_wnd,
        mode: modal,
    };
    let ok = edk::host::notify(
        NotifySys::NRS_LOAD_WINFORM,
        (&req as *const LoadWinRequest) as usize,
        0,
    ) == 0;
    value::write_bool(ret, ok);
}

pub(crate) fn is_created_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    if args.is_empty() || edk::host::get_notify_sys().is_none() {
        value::write_bool(ret, false);
        return;
    }
    let slot = value::copy_slot(&args[0]);
    let kind = edk::host::notify(NotifySys::NRS_GET_DATA_TYPE_KIND, slot.dt_data_type as usize, 0);
    if kind == 0 {
        value::write_bool(ret, false);
        return;
    }
    let unit = unsafe { slot.value.unit };
    let uid = if kind == 2 { 0usize } else { unit.unit_id as usize };
    let ok = edk::host::notify(NotifySys::NRS_GET_UNIT_PTR, unit.form_id as usize, uid) != 0;
    value::write_bool(ret, ok);
}

pub(crate) fn get_sub_adr_cmd(ret: *mut MDataInf, _args: &[MDataInf]) {
    value::write_intptr(ret, 0);
    edk::host::report_error("“取子程序地址”命令不被支持");
}

pub(crate) fn compress_bmp_cmd(ret: *mut MDataInf, _args: &[MDataInf]) {
    if !ret.is_null() {
        let mut out = MDataInf::zeroed();
        out.dt_data_type = SDT_BIN;
        unsafe { ptr::write_unaligned(ret, out) };
    }
}

pub(crate) fn get_event_unit_cmd(ret: *mut MDataInf, _args: &[MDataInf]) {
    let mut u = UnitRef {
        form_id: 0,
        unit_id: 0,
    };
    if edk::host::notify(
        NotifySys::NRS_GET_EVENT_SOURCE_ID,
        (&mut u as *mut UnitRef) as usize,
        0,
    ) != 0
    {
        let dt = edk::host::notify(
            NotifySys::NRS_GET_UNIT_DATA_TYPE,
            u.form_id as usize,
            u.unit_id as usize,
        ) as DataType;
        if dt != SDT_NULL {
            if !ret.is_null() {
                let mut val = MDataValue::zeroed();
                val.unit = u;
                let out = MDataInf {
                    value: val,
                    dt_data_type: dt,
                };
                unsafe { ptr::write_unaligned(ret, out) };
            }
            return;
        }
    }
    value::write_null(ret);
    edk::host::report_error("“取事件组件”命令只能在事件处理子程序中使用");
}

pub(crate) fn event_post_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    let ok = args.first().is_some_and(|source| {
        if source.dt_data_type == SDT_NULL {
            return false;
        }
        let target = args
            .get(1)
            .filter(|v| v.dt_data_type != SDT_NULL)
            .map(|v| unsafe { v.value.unit });
        core_app::forward_events(unsafe { source.value.unit }, target)
    });
    value::write_bool(ret, ok);
}

#[cfg(windows)]
fn resolve_lib_data_type_info(dt: DataType) -> Option<LibDataTypeInfo> {
    let raw = edk::host::notify(NotifySys::NAS_GET_LIB_DATA_TYPE_INFO, dt as usize, 0);
    if raw != 0 && raw != notify_result::ERR {
        return Some(unsafe { *(raw as *const LibDataTypeInfo) });
    }
    let lib_id = dt >> 16;
    let local_1based = (dt & 0xFFFF) as usize;
    if (lib_id == 0 || lib_id == 1) && local_1based >= 1 {
        let arr = unsafe { &*crate::types::TYPES.get() };
        return arr.get(local_1based - 1).copied();
    }
    None
}

pub(crate) fn copy_win_unit_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_bool(ret, false);
    #[cfg(windows)]
    unsafe {
        if args.len() < 2 {
            return;
        }
        let s0 = value::copy_slot(&args[0]);
        let s1 = value::copy_slot(&args[1]);

        let src_dt = s0.dt_data_type & !DT_IS_VAR;
        let dst_dt = s1.dt_data_type & !DT_IS_VAR;
        // RECEIVE_VAR always passes an address. Only RECEIVE_VAR_OR_OTHER needs DT_IS_VAR.
        if src_dt != dst_dt || s1.value.p_unit.is_null() {
            return;
        }
        if src_dt == window_data_type(FORM_WINDOW_DATA_TYPE)
            || src_dt == window_data_type(FORM_MENU_DATA_TYPE)
        {
            return;
        }

        let Some(info) = resolve_lib_data_type_info(src_dt) else {
            return;
        };
        let state = info.state.raw();
        if (state & DataTypeState::WINDOW_UNIT.raw()) == 0
            || (state & DataTypeState::TAB_UNIT.raw()) != 0
        {
            return;
        }
        let Some(get_iface) = info.get_interface else {
            return;
        };

        let src_unit = if (s0.dt_data_type & DT_IS_VAR) != 0 {
            if s0.value.p_unit.is_null() {
                return;
            }
            *s0.value.p_unit
        } else {
            s0.value.unit
        };
        if src_unit.unit_id == 0 {
            return;
        }

        let h_src_unit = ui_host::resolve_unit_handle(src_unit.form_id, src_unit.unit_id, true);
        let h_src_hwnd = ui_host::resolve_unit_hwnd(src_unit.form_id, src_unit.unit_id, true);
        if h_src_unit == 0 || h_src_hwnd.is_null() || w32::IsWindow(h_src_hwnd) == 0 {
            return;
        }

        let Some(create_raw) = get_iface(InterfaceId::CREATE_UNIT) else {
            return;
        };
        let create_fn: PfnCreateUnit = transmute(create_raw);

        let mut prop_bytes: Vec<u8> = Vec::new();
        if let Some(get_all_raw) = get_iface(InterfaceId::GET_ALL_PROPERTY_DATA) {
            let get_all_fn: PfnGetAllPropertyData = transmute(get_all_raw);
            let hg = get_all_fn(h_src_unit);
            if !hg.is_null() {
                let sz = w32::GlobalSize(hg);
                let p = w32::GlobalLock(hg);
                if !p.is_null() && sz > 0 {
                    prop_bytes.extend_from_slice(core::slice::from_raw_parts(p as *const u8, sz));
                }
                w32::GlobalUnlock(hg);
                w32::GlobalFree(hg);
            }
        }

        let h_parent = w32::GetParent(h_src_hwnd);
        let style = ui_common::get_window_style(h_src_hwnd) & !w32::WS_VISIBLE;
        let mut rc = w32::RECT::default();
        if w32::GetWindowRect(h_src_hwnd, &mut rc) == 0 {
            return;
        }
        if (style & w32::WS_CHILD) != 0 && !h_parent.is_null() {
            w32::MapWindowPoints(
                ptr::null_mut(),
                h_parent,
                (&mut rc as *mut w32::RECT) as *mut w32::POINT,
                2,
            );
        }

        let Some(new_unit_id) = crate::runtime::form_archive::allocate_copy_id() else {
            return;
        };
        let new_hunit = create_fn(
            if prop_bytes.is_empty() {
                ptr::null_mut()
            } else {
                prop_bytes.as_mut_ptr()
            },
            prop_bytes.len() as i32,
            style,
            h_parent,
            new_unit_id,
            ptr::null_mut(),
            rc.left,
            rc.top,
            rc.right - rc.left,
            rc.bottom - rc.top,
            src_unit.form_id,
            new_unit_id,
            ptr::null_mut(),
            0,
        );
        if new_hunit == 0 {
            return;
        }

        let new_hwnd = ui_host::get_hwnd_of_cwnd_object(new_hunit);
        if !new_hwnd.is_null() && w32::IsWindow(new_hwnd) != 0 {
            w32::SetWindowPos(
                new_hwnd,
                h_src_hwnd,
                0,
                0,
                0,
                0,
                w32::SWP_NOMOVE | w32::SWP_NOSIZE | w32::SWP_NOACTIVATE,
            );
        }

        if !core_app::register_live_copy(src_unit.form_id, src_unit.unit_id, new_unit_id, new_hunit)
        {
            if !new_hwnd.is_null() {
                w32::DestroyWindow(new_hwnd);
            }
            return;
        }
        s1.value.p_unit.write_unaligned(UnitRef {
            form_id: src_unit.form_id,
            unit_id: new_unit_id,
        });
        value::write_bool(ret, true);
    }
    #[cfg(not(windows))]
    {
        let _ = args;
    }
}

pub(crate) fn do_events() {
    if edk::host::get_notify_sys().is_some() {
        let _ = edk::host::notify(NotifySys::NRS_DO_EVENTS, 0, 0);
        return;
    }
    #[cfg(windows)]
    {
        #[repr(C)]
        struct Msg {
            hwnd: *mut c_void,
            message: u32,
            wparam: usize,
            lparam: isize,
            time: u32,
            pt_x: i32,
            pt_y: i32,
        }
        #[link(name = "user32")]
        extern "system" {
            fn PeekMessageW(
                lpMsg: *mut Msg,
                hWnd: *mut c_void,
                wMsgFilterMin: u32,
                wMsgFilterMax: u32,
                wRemoveMsg: u32,
            ) -> i32;
            fn TranslateMessage(lpMsg: *const Msg) -> i32;
            fn DispatchMessageW(lpMsg: *const Msg) -> isize;
            fn PostQuitMessage(nExitCode: i32);
        }
        const PM_REMOVE: u32 = 0x0001;
        const WM_QUIT: u32 = 0x0012;
        let mut msg = Msg {
            hwnd: ptr::null_mut(),
            message: 0,
            wparam: 0,
            lparam: 0,
            time: 0,
            pt_x: 0,
            pt_y: 0,
        };
        unsafe {
            while PeekMessageW(&mut msg, ptr::null_mut(), 0, 0, PM_REMOVE) != 0 {
                if msg.message == WM_QUIT {
                    PostQuitMessage(msg.wparam as i32);
                    break;
                }
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }
    }
}

pub(crate) fn get_unit_name_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    #[cfg(windows)]
    {
        if let Some(s0) = value::arg_at(args, 0) {
            let dt = s0.dt_data_type;
            if dt != 0 && (dt & 0xC000_0000) == 0 {
                let uref = unsafe { s0.value.unit };
                if uref.form_id != 0 {
                    if let Some(name) = core_app::unit_name(uref.form_id, uref.unit_id) {
                        value::write_text(ret, &name);
                        return;
                    }
                }
            }
        }
    }
    #[cfg(not(windows))]
    let _ = args;
    value::write_text(ret, "");
}

pub(crate) fn get_object_type_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    if let Some(first) = args.first() {
        let dt = value::arg_type(first);
        if dt != 0 && (dt & 0xC000_0000) == 0 {
            #[cfg(windows)]
            {
                let (cn, _) = resolve_type_names(dt);
                if !cn.is_empty() {
                    value::write_text(ret, &cn);
                    return;
                }
            }
            #[cfg(not(windows))]
            {
                let p = edk::host::notify(NotifySys::NAS_GET_LIB_DATA_TYPE_INFO, dt as usize, 0)
                    as *const LibDataTypeInfo;
                if !p.is_null() && p as usize != usize::MAX {
                    let name_ptr = unsafe { (*p).name };
                    if !name_ptr.is_null() {
                        let s = unsafe { CStr::from_ptr(name_ptr).to_string_lossy() };
                        value::write_text(ret, &s);
                        return;
                    }
                }
            }
        }
    }
    value::write_text(ret, "");
}
