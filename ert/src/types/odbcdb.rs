//! 数据类型 45「外部数据库」(ODBCDB, `type_id = 45 / 0x0001002E`)
//! 提供动态加载 `odbc32.dll` 宽字符接口的连接与记录集实现，供外部数据库与外部数据提供者共用。

#[cfg(windows)]
use core::ffi::c_void;
#[cfg(windows)]
use core::mem::transmute;
#[cfg(windows)]
use core::ptr;

use edk::abi::*;

#[cfg(windows)]
use crate::runtime::ui_common::{notify_unit_destroyed, w32, PropReader, PropWriter};
#[cfg(windows)]
use crate::runtime::ui_host;
#[cfg(windows)]
use crate::types::data_src::{self, ds_w32, KIND_ODBC_DB};

mod api;
mod commands;
mod connection;

pub(crate) use api::*;
pub(crate) use commands::*;
pub(crate) use connection::*;

#[cfg(windows)]
struct OdbcDbState {
    hwnd: w32::HWND,
    form_id: u32,
    unit_id: u32,
    in_design: bool,
    conn: OdbcConnection,
}

#[cfg(windows)]
unsafe fn odbcdb_msg_handler(
    state_ptr: *mut c_void,
    hwnd: Handle,
    msg: u32,
    wparam: usize,
    _lparam: isize,
) -> Option<isize> {
    let st = &*(state_ptr as *const OdbcDbState);
    if st.in_design {
        match msg {
            ds_w32::WM_ERASEBKGND => return Some(1),
            ds_w32::WM_PAINT => {
                let mut ps = w32::PAINTSTRUCT::default();
                let hdc = w32::BeginPaint(hwnd, &mut ps);
                if !hdc.is_null() {
                    let mut rc = w32::RECT::default();
                    w32::GetClientRect(hwnd, &mut rc);
                    data_src::paint_centered_bmp_resource(hdc, &rc, 272);
                }
                w32::EndPaint(hwnd, &ps);
                return Some(0);
            }
            ds_w32::WM_PRINTCLIENT => {
                if wparam != 0 {
                    let mut rc = w32::RECT::default();
                    w32::GetClientRect(hwnd, &mut rc);
                    data_src::paint_centered_bmp_resource(wparam as Handle, &rc, 272);
                }
                return Some(0);
            }
            _ => {}
        }
    }
    None
}

#[cfg(windows)]
unsafe fn odbcdb_on_nc_destroy(state_ptr: *mut c_void, _hwnd: Handle) {
    let st = &mut *(state_ptr as *mut OdbcDbState);
    st.conn.close();
    notify_unit_destroyed(st.form_id, st.unit_id);
}

#[cfg(windows)]
unsafe extern "system" fn create_odbcdb(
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
    if !all_data.is_null() && all_data_size > 0 {
        let mut rd = PropReader::from_raw(all_data, all_data_size);
        match rd.read_u32() {
            Some(v) if v <= 1 => {}
            _ => return 0,
        }
    }
    let in_design = bl_in_design_mode != 0;
    let hwnd = data_src::create_non_visual_window(
        "_EL_ODBCDB",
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
    let state = Box::new(OdbcDbState {
        hwnd,
        form_id: win_form_id,
        unit_id,
        in_design,
        conn: OdbcConnection::new(),
    });
    let hunit = ui_host::register_native_unit(
        hwnd,
        h_parent_raw,
        win_form_id,
        unit_id,
        in_design,
        KIND_ODBC_DB,
        state,
        Some(odbcdb_msg_handler),
        None,
        Some(odbcdb_on_nc_destroy),
    );
    if hunit == 0 {
        w32::DestroyWindow(hwnd);
        return 0;
    }
    hunit
}

#[cfg(windows)]
unsafe extern "system" fn get_all_property_data_odbcdb(h_unit: HUnit) -> Handle {
    ui_host::with_unit_state::<OdbcDbState, Handle>(h_unit, KIND_ODBC_DB, |_| {
        let mut wr = PropWriter::new();
        wr.write_u32(1);
        wr.to_hglobal(None)
    })
    .unwrap_or(ptr::null_mut())
}

#[cfg(windows)]
unsafe extern "system" fn get_property_data_odbcdb(
    _h_unit: HUnit,
    _index: i32,
    _out: *mut UnitPropertyValue,
) -> Bool {
    0
}

#[cfg(windows)]
unsafe extern "system" fn notify_property_changed_odbcdb(
    _h_unit: HUnit,
    _index: i32,
    _value: *mut UnitPropertyValue,
    tip: *mut *mut core::ffi::c_char,
) -> Bool {
    if !tip.is_null() {
        *tip = ptr::null_mut();
    }
    0
}

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = ODBCDB,
    |id| {
        #[cfg(windows)]
        {
            match id {
                InterfaceId::CREATE_UNIT => {
                    Some(transmute::<PfnCreateUnit, PfnInterface>(create_odbcdb))
                }
                InterfaceId::NOTIFY_PROPERTY_CHANGED => {
                    Some(transmute::<PfnNotifyPropertyChanged, PfnInterface>(
                        notify_property_changed_odbcdb,
                    ))
                }
                InterfaceId::GET_ALL_PROPERTY_DATA => {
                    Some(transmute::<PfnGetAllPropertyData, PfnInterface>(
                        get_all_property_data_odbcdb,
                    ))
                }
                InterfaceId::GET_PROPERTY_DATA => {
                    Some(transmute::<PfnGetPropertyData, PfnInterface>(
                        get_property_data_odbcdb,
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

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(45);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("外部数据库"),
    eg_name: edk::cstr!("ODBCDB"),
    explain: edk::cstr!("本组件提供通过ODBC对外部数据库直接操作的方法"),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::FUNCTION_PROVIDER.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 272,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 0,
    property_begin: core::ptr::null(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
