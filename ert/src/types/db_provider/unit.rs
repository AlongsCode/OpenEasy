//! Non-visual `_EL_DBProvider` window, state management, and EDK `ITF_*` callbacks.

use core::ffi::{c_char, c_void};
use core::ptr;
use std::sync::{Arc, Mutex};

use edk::abi::*;

use crate::runtime::ui_common::{
    apply_lang_cnv_string, cstr_to_string, notify_unit_destroyed, w32, write_cstring_cache,
    PropWriter,
};
use crate::runtime::ui_host;
use crate::types::catch_ffi_panic;
use crate::types::data_src::{
    self, ds_w32, SharedProvider, KIND_DB_PROVIDER, WM_EL_SET_UNIT_NAME,
};

use super::props::DBProviderProps;
use super::provider::DbProviderBackend;

struct DBProviderState {
    form_id: u32,
    unit_id: u32,
    in_design: bool,
    props: DBProviderProps,
    backend: Arc<Mutex<DbProviderBackend>>,
    reg_id: usize,
    file_cache: Vec<u8>,
    pwd_cache: Vec<u8>,
}

impl Drop for DBProviderState {
    fn drop(&mut self) {
        if self.reg_id != 0 {
            data_src::reg_unregister_provider(self.reg_id);
            self.reg_id = 0;
        }
    }
}

impl DBProviderState {
    fn reopen(&self) {
        if !self.in_design {
            let _ = self
                .backend
                .lock()
                .unwrap_or_else(|e| e.into_inner())
                .open(&self.props.db_file, &self.props.password, self.props.bin_mode);
        }
    }
}

unsafe fn dbprovider_msg_handler(
    state_ptr: *mut c_void,
    hwnd: Handle,
    msg: u32,
    wparam: usize,
    _lparam: isize,
) -> Option<isize> {
    let st = &mut *(state_ptr as *mut DBProviderState);
    if msg == WM_EL_SET_UNIT_NAME {
        if wparam != 0 {
            let nm = cstr_to_string(wparam as *const c_char);
            if !nm.is_empty() {
                data_src::reg_set_provider_name(st.reg_id, &nm);
            }
        }
        return Some(0);
    }
    if st.in_design {
        match msg {
            ds_w32::WM_ERASEBKGND => return Some(1),
            ds_w32::WM_PAINT => {
                let mut ps = w32::PAINTSTRUCT::default();
                let hdc = w32::BeginPaint(hwnd, &mut ps);
                if !hdc.is_null() {
                    let mut rc = w32::RECT::default();
                    w32::GetClientRect(hwnd, &mut rc);
                    data_src::paint_centered_bmp_resource(hdc, &rc, 1146);
                }
                w32::EndPaint(hwnd, &ps);
                return Some(0);
            }
            ds_w32::WM_PRINTCLIENT => {
                if wparam != 0 {
                    let mut rc = w32::RECT::default();
                    w32::GetClientRect(hwnd, &mut rc);
                    data_src::paint_centered_bmp_resource(wparam as Handle, &rc, 1146);
                }
                return Some(0);
            }
            _ => {}
        }
    }
    None
}

unsafe fn dbprovider_on_nc_destroy(state_ptr: *mut c_void, _hwnd: Handle) {
    let st = &mut *(state_ptr as *mut DBProviderState);
    if st.reg_id != 0 {
        data_src::reg_unregister_provider(st.reg_id);
        st.reg_id = 0;
    }
    notify_unit_destroyed(st.form_id, st.unit_id);
}

#[allow(clippy::too_many_arguments)]
pub(super) unsafe extern "system" fn create_dbprovider(
    all_data: *mut Byte,
    all_data_size: i32,
    style: Dword,
    h_parent_raw: Handle,
    u_id: u32,
    _h_menu: Handle,
    x: i32,
    y: i32,
    cx: i32,
    cy: i32,
    win_form_id: Dword,
    unit_id: Dword,
    _h_design_wnd: Handle,
    bl_in_design_mode: Bool,
) -> HUnit {
    catch_ffi_panic(0, || {
        let mut props = DBProviderProps::default();
        if !props.load(all_data, all_data_size) {
            return 0;
        }
        let in_design = bl_in_design_mode != 0;
        let hwnd = data_src::create_non_visual_window(
            "_EL_DBProvider",
            style,
            x,
            y,
            cx,
            cy,
            h_parent_raw,
            u_id,
            in_design,
        );
        if hwnd.is_null() {
            return 0;
        }

        let backend = Arc::new(Mutex::new(DbProviderBackend::new()));
        let state = Box::new(DBProviderState {
            form_id: win_form_id,
            unit_id,
            in_design,
            props,
            backend: backend.clone(),
            reg_id: 0,
            file_cache: Vec::new(),
            pwd_cache: Vec::new(),
        });
        state.reopen();

        let hunit = ui_host::register_native_unit(
            hwnd,
            h_parent_raw,
            win_form_id,
            unit_id,
            in_design,
            KIND_DB_PROVIDER,
            state,
            Some(dbprovider_msg_handler),
            None,
            Some(dbprovider_on_nc_destroy),
        );
        if hunit == 0 {
            w32::DestroyWindow(hwnd);
            return 0;
        }
        let shared: SharedProvider = backend;
        let reg_id =
            data_src::reg_register_provider(win_form_id, unit_id, hunit, shared, "数据库提供者");
        let _ = ui_host::with_unit_state::<DBProviderState, ()>(hunit, KIND_DB_PROVIDER, |st| {
            st.reg_id = reg_id;
        });
        hunit
    })
}

pub(super) unsafe extern "system" fn get_property_data_dbprovider(
    h_unit: HUnit,
    index: i32,
    out: *mut UnitPropertyValue,
) -> Bool {
    catch_ffi_panic(0, || {
        if out.is_null() {
            return 0;
        }
        ui_host::with_unit_state::<DBProviderState, Bool>(h_unit, KIND_DB_PROVIDER, |st| {
            let o = &mut *out;
            match index {
                0 => {
                    o.file_name = write_cstring_cache(&mut st.file_cache, &st.props.db_file);
                    1
                }
                1 => {
                    o.int_val = st.props.bin_mode;
                    1
                }
                2 => {
                    o.text = write_cstring_cache(&mut st.pwd_cache, &st.props.password);
                    1
                }
                _ => 0,
            }
        })
        .unwrap_or(0)
    })
}

pub(super) unsafe extern "system" fn notify_property_changed_dbprovider(
    h_unit: HUnit,
    index: i32,
    value: *mut UnitPropertyValue,
    tip: *mut *mut c_char,
) -> Bool {
    catch_ffi_panic(0, || {
        if !tip.is_null() {
            *tip = ptr::null_mut();
        }
        if value.is_null() {
            return 0;
        }
        let val = &*value;
        let reg_id = ui_host::with_unit_state::<DBProviderState, Option<usize>>(
            h_unit,
            KIND_DB_PROVIDER,
            |st| {
                match index {
                    0 => {
                        st.props.db_file = cstr_to_string(val.file_name);
                        st.reopen();
                    }
                    1 => {
                        st.props.bin_mode = val.int_val.clamp(0, 2);
                        st.backend
                            .lock()
                            .unwrap_or_else(|e| e.into_inner())
                            .set_bin_mode(st.props.bin_mode);
                    }
                    2 => {
                        st.props.password = cstr_to_string(val.text);
                        st.reopen();
                    }
                    _ => return None,
                }
                Some(st.reg_id)
            },
        )
        .flatten();
        if let Some(id) = reg_id {
            data_src::reg_notify_provider_changed(id);
        }
        0
    })
}

pub(super) unsafe extern "system" fn get_all_property_data_dbprovider(h_unit: HUnit) -> Handle {
    catch_ffi_panic(ptr::null_mut(), || {
        ui_host::with_unit_state::<DBProviderState, Handle>(h_unit, KIND_DB_PROVIDER, |st| {
            let mut wr = PropWriter::new();
            st.props.save(&mut wr);
            wr.to_hglobal(None)
        })
        .unwrap_or(ptr::null_mut())
    })
}

pub(super) unsafe extern "system" fn lang_cnv_dbprovider(
    all_data: *mut Byte,
    all_data_size: *mut i32,
    fn_cnv: Option<PfnCnv>,
    param: isize,
) -> Handle {
    catch_ffi_panic(ptr::null_mut(), || {
        if all_data_size.is_null() || fn_cnv.is_none() {
            return ptr::null_mut();
        }
        let mut p = DBProviderProps::default();
        if !p.load(all_data, *all_data_size) {
            return ptr::null_mut();
        }
        apply_lang_cnv_string(&mut p.db_file, fn_cnv, param);
        apply_lang_cnv_string(&mut p.password, fn_cnv, param);
        let mut wr = PropWriter::new();
        p.save(&mut wr);
        wr.to_hglobal(Some(&mut *all_data_size))
    })
}
