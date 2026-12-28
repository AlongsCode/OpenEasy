//! 数据类型 42「通用提供者」 (NProvider, `type_id = 42 / 0x0001002B`)
//! 10 properties (8 host + 2 custom), 0 events, 0 methods.

use core::ffi::{c_char, c_void};
use core::mem::transmute;
use core::ptr;
use std::sync::{Arc, Mutex};

use edk::abi::*;

use crate::types::data_src::{
    self, NormalProvider, SharedProvider, KIND_N_PROVIDER, WM_EL_SET_UNIT_NAME,
};

#[cfg(windows)]
use crate::runtime::ui_common::{
    cstr_to_string, notify_unit_destroyed, w32, PropReader, PropWriter,
};
#[cfg(not(windows))]
use crate::runtime::ui_common::{PropReader, PropWriter};
#[cfg(windows)]
use crate::runtime::ui_host;
#[cfg(windows)]
use crate::types::data_src::ds_w32;

static PROPERTIES: [UnitProperty; 10] = edk::edk_host_public_props![
    edk::edk_unit_prop!("初始行数", "Lines", PropertyKind::INT, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("初始列数", "Cols", PropertyKind::INT, PropertyState::OS_WINDOWS, ""),
];

// Exact CPIProvider v1 wire layout
#[derive(Clone, Debug, PartialEq, Eq)]
struct NProviderProps {
    rows: i32,
    cols: i32,
}

impl Default for NProviderProps {
    fn default() -> Self {
        Self { rows: 10, cols: 5 }
    }
}

impl NProviderProps {
    fn reset(&mut self) {
        *self = Self::default();
    }

    fn load(&mut self, data: *const u8, size: i32) -> bool {
        self.reset();
        if data.is_null() || size <= 0 {
            return true;
        }
        let mut rd = unsafe { PropReader::from_raw(data, size) };
        let Some(ver) = rd.read_u32() else {
            self.reset();
            return false;
        };
        if ver > 1 {
            self.reset();
            return false;
        }
        let Some(r) = rd.read_i32() else {
            self.reset();
            return false;
        };
        let Some(c) = rd.read_i32() else {
            self.reset();
            return false;
        };
        if !rd.is_ok() {
            self.reset();
            return false;
        }
        self.rows = r.max(0);
        self.cols = c.max(0);
        true
    }

    fn save(&self, wr: &mut PropWriter) {
        wr.write_u32(1);
        wr.write_i32(self.rows);
        wr.write_i32(self.cols);
    }
}

#[cfg(windows)]
struct NProviderState {
    form_id: u32,
    unit_id: u32,
    in_design: bool,
    props: NProviderProps,
    backend: SharedProvider,
    reg_id: usize,
}

#[cfg(windows)]
impl Drop for NProviderState {
    fn drop(&mut self) {
        if self.reg_id != 0 {
            data_src::reg_unregister_provider(self.reg_id);
            self.reg_id = 0;
        }
    }
}

#[cfg(windows)]
unsafe fn nprovider_msg_handler(
    state_ptr: *mut c_void,
    hwnd: Handle,
    msg: u32,
    wparam: usize,
    _lparam: isize,
) -> Option<isize> {
    let st = &mut *(state_ptr as *mut NProviderState);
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
                    data_src::paint_centered_bmp_resource(hdc, &rc, 1137);
                }
                w32::EndPaint(hwnd, &ps);
                return Some(0);
            }
            ds_w32::WM_PRINTCLIENT => {
                if wparam != 0 {
                    let mut rc = w32::RECT::default();
                    w32::GetClientRect(hwnd, &mut rc);
                    data_src::paint_centered_bmp_resource(wparam as Handle, &rc, 1137);
                }
                return Some(0);
            }
            _ => {}
        }
    }
    None
}

#[cfg(windows)]
unsafe fn nprovider_on_nc_destroy(state_ptr: *mut c_void, _hwnd: Handle) {
    let st = &mut *(state_ptr as *mut NProviderState);
    if st.reg_id != 0 {
        data_src::reg_unregister_provider(st.reg_id);
        st.reg_id = 0;
    }
    notify_unit_destroyed(st.form_id, st.unit_id);
}

#[cfg(windows)]
unsafe extern "system" fn create_nprovider(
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
    let mut props = NProviderProps::default();
    if !props.load(all_data, all_data_size) {
        return 0;
    }
    let in_design = bl_in_design_mode != 0;
    let hwnd = data_src::create_non_visual_window(
        "_EL_NProvider",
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

    let backend: SharedProvider = Arc::new(Mutex::new(NormalProvider::new(props.rows, props.cols)));
    let state = Box::new(NProviderState {
        form_id: win_form_id,
        unit_id,
        in_design,
        props,
        backend: backend.clone(),
        reg_id: 0,
    });
    let hunit = ui_host::register_native_unit(
        hwnd,
        h_parent_raw,
        win_form_id,
        unit_id,
        in_design,
        KIND_N_PROVIDER,
        state,
        Some(nprovider_msg_handler),
        None,
        Some(nprovider_on_nc_destroy),
    );
    if hunit == 0 {
        w32::DestroyWindow(hwnd);
        return 0;
    }
    let reg_id = data_src::reg_register_provider(win_form_id, unit_id, hunit, backend, "通用提供者");
    let _ = ui_host::with_unit_state::<NProviderState, ()>(hunit, KIND_N_PROVIDER, |st| {
        st.reg_id = reg_id;
    });
    hunit
}

#[cfg(windows)]
unsafe extern "system" fn get_property_data_nprovider(
    h_unit: HUnit,
    index: i32,
    out: *mut UnitPropertyValue,
) -> Bool {
    if out.is_null() {
        return 0;
    }
    ui_host::with_unit_state::<NProviderState, Bool>(h_unit, KIND_N_PROVIDER, |st| {
        let o = &mut *out;
        match index {
            0 => {
                o.int_val = st.props.rows;
                1
            }
            1 => {
                o.int_val = st.props.cols;
                1
            }
            _ => 0,
        }
    })
    .unwrap_or(0)
}

#[cfg(windows)]
unsafe extern "system" fn notify_property_changed_nprovider(
    h_unit: HUnit,
    index: i32,
    value: *mut UnitPropertyValue,
    tip: *mut *mut c_char,
) -> Bool {
    if !tip.is_null() {
        *tip = ptr::null_mut();
    }
    if value.is_null() {
        return 0;
    }
    let val = &*value;
    let reg_id = ui_host::with_unit_state::<NProviderState, Option<usize>>(
        h_unit,
        KIND_N_PROVIDER,
        |st| {
            match index {
                0 => {
                    st.props.rows = val.int_val.max(0);
                    let _ = st
                        .backend
                        .lock()
                        .unwrap_or_else(|e| e.into_inner())
                        .init_size(st.props.rows, st.props.cols);
                }
                1 => {
                    st.props.cols = val.int_val.max(0);
                    let _ = st
                        .backend
                        .lock()
                        .unwrap_or_else(|e| e.into_inner())
                        .init_size(st.props.rows, st.props.cols);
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
}

#[cfg(windows)]
unsafe extern "system" fn get_all_property_data_nprovider(h_unit: HUnit) -> Handle {
    ui_host::with_unit_state::<NProviderState, Handle>(h_unit, KIND_N_PROVIDER, |st| {
        let mut wr = PropWriter::new();
        st.props.save(&mut wr);
        wr.to_hglobal(None)
    })
    .unwrap_or(ptr::null_mut())
}

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = NProvider,
    |id| {
        #[cfg(windows)]
        {
            match id {
                InterfaceId::CREATE_UNIT => {
                    Some(transmute::<PfnCreateUnit, PfnInterface>(create_nprovider))
                }
                InterfaceId::NOTIFY_PROPERTY_CHANGED => {
                    Some(transmute::<PfnNotifyPropertyChanged, PfnInterface>(
                        notify_property_changed_nprovider,
                    ))
                }
                InterfaceId::GET_ALL_PROPERTY_DATA => {
                    Some(transmute::<PfnGetAllPropertyData, PfnInterface>(
                        get_all_property_data_nprovider,
                    ))
                }
                InterfaceId::GET_PROPERTY_DATA => {
                    Some(transmute::<PfnGetPropertyData, PfnInterface>(
                        get_property_data_nprovider,
                    ))
                }
                _ => None,
            }
        }
        #[cfg(not(windows))]
        {
            let _ = id;
            None
        }
    }
}

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(42);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("通用提供者"),
    eg_name: edk::cstr!("NProvider"),
    explain: edk::cstr!("通用提供者用作为数据源提供对数据的通常存取操作。使用内存作为数据的存储仓库，全面支持所有数据操作接口。因此必要时可以将其它类型数据提供者内的数据转移到此类型中，以全面发挥数据源对数据的操纵能力"),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::FUNCTION_PROVIDER.raw() | DataTypeState::OS_WIN.raw() | 0x40000u32),
    unit_bmp_id: 1137,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 10,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
