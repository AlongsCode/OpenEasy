//! 外部数据库（ODBCDB）19 条成员命令实现（槽位 `539..555`, `573`, `574`）。

#[cfg(windows)]
use core::ffi::c_void;
#[cfg(windows)]
use core::ptr;

use edk::abi::*;

#[cfg(windows)]
use crate::runtime::datetime;
#[cfg(windows)]
use crate::runtime::ui_host;
use crate::runtime::value;
#[cfg(windows)]
use crate::types::data_src::KIND_ODBC_DB;

#[cfg(windows)]
use super::api::sql_type_to_sdt;
#[cfg(windows)]
use super::connection::{OdbcRecordset, SqlParam};
#[cfg(windows)]
use super::OdbcDbState;

pub(crate) fn odbc_open_db(
    unit: edk::UnitRef,
    conn_str: Option<&str>,
    read_only: Option<bool>,
    no_dialog: Option<bool>,
) -> bool {
    #[cfg(windows)]
    unsafe {
        ui_host::with_unit_state_by_id::<OdbcDbState, bool>(
            unit.form_id,
            unit.unit_id,
            KIND_ODBC_DB,
            |st| {
                st.conn.open(
                    conn_str.unwrap_or(""),
                    read_only.unwrap_or(false),
                    no_dialog.unwrap_or(false),
                    st.hwnd,
                )
            },
        )
        .unwrap_or(false)
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, conn_str, read_only, no_dialog);
        false
    }
}

pub(crate) fn odbc_close_db(unit: edk::UnitRef) {
    #[cfg(windows)]
    unsafe {
        let _ = ui_host::with_unit_state_by_id::<OdbcDbState, ()>(
            unit.form_id,
            unit.unit_id,
            KIND_ODBC_DB,
            |st| st.conn.close(),
        );
    }
    #[cfg(not(windows))]
    let _ = unit;
}

pub(crate) fn odbc_get_connect(unit: edk::UnitRef) -> String {
    #[cfg(windows)]
    unsafe {
        ui_host::with_unit_state_by_id::<OdbcDbState, String>(
            unit.form_id,
            unit.unit_id,
            KIND_ODBC_DB,
            |st| {
                if st.conn.is_open() {
                    st.conn.connect_string().to_owned()
                } else {
                    String::new()
                }
            },
        )
        .unwrap_or_default()
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
        String::new()
    }
}

pub(crate) fn odbc_begin_trans(unit: edk::UnitRef) -> bool {
    #[cfg(windows)]
    unsafe {
        ui_host::with_unit_state_by_id::<OdbcDbState, bool>(
            unit.form_id,
            unit.unit_id,
            KIND_ODBC_DB,
            |st| st.conn.begin_trans(),
        )
        .unwrap_or(false)
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
        false
    }
}

pub(crate) fn odbc_rollback_trans(unit: edk::UnitRef) {
    #[cfg(windows)]
    unsafe {
        let _ = ui_host::with_unit_state_by_id::<OdbcDbState, ()>(
            unit.form_id,
            unit.unit_id,
            KIND_ODBC_DB,
            |st| st.conn.rollback_trans(),
        );
    }
    #[cfg(not(windows))]
    let _ = unit;
}

pub(crate) fn odbc_commit_trans(unit: edk::UnitRef) {
    #[cfg(windows)]
    unsafe {
        let _ = ui_host::with_unit_state_by_id::<OdbcDbState, ()>(
            unit.form_id,
            unit.unit_id,
            KIND_ODBC_DB,
            |st| st.conn.commit_trans(),
        );
    }
    #[cfg(not(windows))]
    let _ = unit;
}

pub(crate) fn odbc_query(unit: edk::UnitRef, sql: &str) -> edk::IntPtr {
    #[cfg(windows)]
    unsafe {
        let h = ui_host::with_unit_state_by_id::<OdbcDbState, isize>(
            unit.form_id,
            unit.unit_id,
            KIND_ODBC_DB,
            |st| st.conn.query(sql),
        )
        .unwrap_or(0);
        edk::IntPtr(h)
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, sql);
        edk::IntPtr(0)
    }
}

pub(crate) fn odbc_requery(unit: edk::UnitRef, rs_handle: edk::IntPtr) -> bool {
    #[cfg(windows)]
    unsafe {
        ui_host::with_unit_state_by_id::<OdbcDbState, bool>(
            unit.form_id,
            unit.unit_id,
            KIND_ODBC_DB,
            |st| st.conn.find_recordset_mut(rs_handle.0).is_some_and(|rs| rs.requery()),
        )
        .unwrap_or(false)
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, rs_handle);
        false
    }
}

pub(crate) fn odbc_close_recordset(unit: edk::UnitRef, rs_handle: Option<edk::IntPtr>) {
    #[cfg(windows)]
    unsafe {
        let _ = ui_host::with_unit_state_by_id::<OdbcDbState, ()>(
            unit.form_id,
            unit.unit_id,
            KIND_ODBC_DB,
            |st| st.conn.close_recordset(rs_handle.map_or(0, |h| h.0)),
        );
    }
    #[cfg(not(windows))]
    let _ = (unit, rs_handle);
}

pub(crate) fn odbc_bof(unit: edk::UnitRef, rs_handle: edk::IntPtr) -> bool {
    #[cfg(windows)]
    unsafe {
        ui_host::with_unit_state_by_id::<OdbcDbState, bool>(
            unit.form_id,
            unit.unit_id,
            KIND_ODBC_DB,
            |st| st.conn.find_recordset(rs_handle.0).map_or(true, |rs| rs.is_bof()),
        )
        .unwrap_or(true)
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, rs_handle);
        true
    }
}

pub(crate) fn odbc_eof(unit: edk::UnitRef, rs_handle: edk::IntPtr) -> bool {
    #[cfg(windows)]
    unsafe {
        ui_host::with_unit_state_by_id::<OdbcDbState, bool>(
            unit.form_id,
            unit.unit_id,
            KIND_ODBC_DB,
            |st| st.conn.find_recordset(rs_handle.0).map_or(true, |rs| rs.is_eof()),
        )
        .unwrap_or(true)
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, rs_handle);
        true
    }
}

pub(crate) fn odbc_go_top(unit: edk::UnitRef, rs_handle: edk::IntPtr) {
    #[cfg(windows)]
    unsafe {
        let _ = ui_host::with_unit_state_by_id::<OdbcDbState, ()>(
            unit.form_id,
            unit.unit_id,
            KIND_ODBC_DB,
            |st| {
                if let Some(rs) = st.conn.find_recordset_mut(rs_handle.0) {
                    rs.move_first();
                }
            },
        );
    }
    #[cfg(not(windows))]
    let _ = (unit, rs_handle);
}

pub(crate) fn odbc_go_bottom(unit: edk::UnitRef, rs_handle: edk::IntPtr) {
    #[cfg(windows)]
    unsafe {
        let _ = ui_host::with_unit_state_by_id::<OdbcDbState, ()>(
            unit.form_id,
            unit.unit_id,
            KIND_ODBC_DB,
            |st| {
                if let Some(rs) = st.conn.find_recordset_mut(rs_handle.0) {
                    rs.move_last();
                }
            },
        );
    }
    #[cfg(not(windows))]
    let _ = (unit, rs_handle);
}

pub(crate) fn odbc_go_prev(unit: edk::UnitRef, rs_handle: edk::IntPtr) {
    #[cfg(windows)]
    unsafe {
        let _ = ui_host::with_unit_state_by_id::<OdbcDbState, ()>(
            unit.form_id,
            unit.unit_id,
            KIND_ODBC_DB,
            |st| {
                if let Some(rs) = st.conn.find_recordset_mut(rs_handle.0) {
                    rs.move_prev();
                }
            },
        );
    }
    #[cfg(not(windows))]
    let _ = (unit, rs_handle);
}

pub(crate) fn odbc_go_next(unit: edk::UnitRef, rs_handle: edk::IntPtr) {
    #[cfg(windows)]
    unsafe {
        let _ = ui_host::with_unit_state_by_id::<OdbcDbState, ()>(
            unit.form_id,
            unit.unit_id,
            KIND_ODBC_DB,
            |st| {
                if let Some(rs) = st.conn.find_recordset_mut(rs_handle.0) {
                    rs.move_next();
                }
            },
        );
    }
    #[cfg(not(windows))]
    let _ = (unit, rs_handle);
}

#[cfg(windows)]
fn read_rs_handle_arg(args: &[MDataInf], idx: usize) -> isize {
    let Some(slot) = value::arg_at(args, idx) else {
        return 0;
    };
    unsafe {
        match slot.dt_data_type {
            SDT_INT_PTR => slot.value.intptr_val,
            SDT_PTR => slot.value.uintptr_val as isize,
            SDT_INT64 => slot.value.int64_val as isize,
            SDT_UINT64 => slot.value.uint64_val as isize,
            SDT_UINT32 => slot.value.uint_val as isize,
            _ => value::read_i32(&slot) as isize,
        }
    }
}

#[cfg(windows)]
fn arg_to_col_index(rs: &OdbcRecordset, slot: &MDataInf) -> Option<usize> {
    let idx: i32 = unsafe {
        match slot.dt_data_type {
            SDT_TEXT => {
                let name = value::read_text(slot);
                return rs.find_column(&name);
            }
            SDT_BYTE => (slot.value.byte_val as i32) - 1,
            SDT_SHORT => (slot.value.short_val as i32) - 1,
            SDT_INT => slot.value.int_val - 1,
            SDT_INT64 => (slot.value.int64_val as i32) - 1,
            SDT_INT_PTR => (slot.value.intptr_val as i32) - 1,
            SDT_FLOAT => (slot.value.float_val as i32) - 1,
            SDT_DOUBLE => (slot.value.double_val as i32) - 1,
            _ => -1,
        }
    };
    if idx >= 0 && (idx as usize) < rs.columns().len() {
        Some(idx as usize)
    } else {
        None
    }
}

pub(crate) fn odbc_read_raw(ret: *mut MDataInf, args: &[MDataInf]) {
    if ret.is_null() {
        return;
    }
    value::write_text(ret, "");
    #[cfg(windows)]
    unsafe {
        if args.len() < 3 {
            return;
        }
        let u = args[0].value.unit;
        let rs_handle = read_rs_handle_arg(args, 1);
        let col_slot = value::copy_slot(&args[2]);
        let _ = ui_host::with_unit_state_by_id::<OdbcDbState, ()>(
            u.form_id,
            u.unit_id,
            KIND_ODBC_DB,
            |st| {
                let Some(rs) = st.conn.find_recordset(rs_handle) else {
                    return;
                };
                let Some(col0) = arg_to_col_index(rs, &col_slot) else {
                    return;
                };
                let mapped_dt = sql_type_to_sdt(rs.columns()[col0].sql_type);
                let cell = rs.read_current_field(col0 as i32).filter(|c| !c.is_null);

                // 释放前序默认分配的空文本，再按列类型写入返回值。
                if (*ret).dt_data_type == SDT_TEXT && !(*ret).value.text_ptr.is_null() {
                    edk::host::free((*ret).value.text_ptr as *mut c_void);
                    (*ret).value.text_ptr = ptr::null_mut();
                }
                (*ret).dt_data_type = mapped_dt;
                match mapped_dt {
                    SDT_BOOL => {
                        (*ret).value.bool_val =
                            if cell.is_some_and(|c| c.i64_val != 0) { 1 } else { 0 };
                    }
                    SDT_BYTE => {
                        (*ret).value.byte_val = cell.map_or(0, |c| c.i64_val as u8);
                    }
                    SDT_SHORT => {
                        (*ret).value.short_val = cell.map_or(0, |c| c.i64_val as i16);
                    }
                    SDT_INT => {
                        (*ret).value.int_val = cell.map_or(0, |c| c.i64_val as i32);
                    }
                    SDT_FLOAT => {
                        (*ret).value.float_val = cell.map_or(0.0, |c| c.f64_val as f32);
                    }
                    SDT_DOUBLE => {
                        (*ret).value.double_val = cell.map_or(0.0, |c| c.f64_val);
                    }
                    SDT_DATE_TIME => {
                        (*ret).value.date_val = cell.map_or(datetime::MIN_OLE_DATE, |c| c.f64_val);
                    }
                    SDT_BIN => {
                        let bytes = cell.map_or(&[][..], |c| c.bin.as_slice());
                        (*ret).value.bin_ptr = edk::host::clone_bin(bytes);
                    }
                    _ => {
                        (*ret).dt_data_type = SDT_TEXT;
                        let s = cell.map_or("", |c| c.text.as_str());
                        (*ret).value.text_ptr = edk::host::clone_text(s);
                    }
                }
            },
        );
    }
    #[cfg(not(windows))]
    let _ = args;
}

pub(crate) fn odbc_execute_sql_raw(ret: *mut MDataInf, args: &[MDataInf]) {
    if ret.is_null() {
        return;
    }
    value::write_bool(ret, false);
    #[cfg(windows)]
    unsafe {
        if args.len() < 2 {
            return;
        }
        let u = args[0].value.unit;
        let sql = value::arg_text(args, 1);
        if sql.is_empty() {
            return;
        }
        let mut params = Vec::new();
        for i in 2..args.len() {
            let slot = value::copy_slot(&args[i]);
            if slot.dt_data_type == SDT_NULL {
                continue;
            }
            if slot.dt_data_type == SDT_BIN {
                let bytes = value::read_bytes(&slot).to_vec();
                params.push(SqlParam {
                    is_bin: true,
                    wtext: Vec::new(),
                    bin: bytes,
                    len_ind: 0,
                });
            } else if slot.dt_data_type == SDT_TEXT {
                let s = value::read_text(&slot);
                params.push(SqlParam {
                    is_bin: false,
                    wtext: edk::ui::to_wide_nul(&s),
                    bin: Vec::new(),
                    len_ind: 0,
                });
            } else {
                return;
            }
        }
        let ok = ui_host::with_unit_state_by_id::<OdbcDbState, bool>(
            u.form_id,
            u.unit_id,
            KIND_ODBC_DB,
            |st| st.conn.execute_sql(&sql, &mut params),
        )
        .unwrap_or(false);
        value::write_bool(ret, ok);
    }
    #[cfg(not(windows))]
    let _ = args;
}

pub(crate) fn odbc_open_mdb(
    unit: edk::UnitRef,
    file: &str,
    user: Option<&str>,
    pwd: Option<&str>,
    read_only: Option<bool>,
    no_dialog: Option<bool>,
) -> bool {
    if file.is_empty() {
        return false;
    }
    #[cfg(windows)]
    unsafe {
        let u = user.unwrap_or("");
        let p = pwd.unwrap_or("");
        let ro = read_only.unwrap_or(false);
        let nd = no_dialog.unwrap_or(false);
        let make_conn = |driver: &str| {
            let mut s = format!("DRIVER={};DBQ={};", driver, file);
            if !u.is_empty() {
                s.push_str("UID=");
                s.push_str(u);
                s.push(';');
            }
            if !p.is_empty() {
                s.push_str("PWD=");
                s.push_str(p);
                s.push(';');
            }
            s
        };
        ui_host::with_unit_state_by_id::<OdbcDbState, bool>(
            unit.form_id,
            unit.unit_id,
            KIND_ODBC_DB,
            |st| {
                if st.conn.open(
                    &make_conn("{Microsoft Access Driver (*.mdb)}"),
                    ro,
                    true,
                    st.hwnd,
                ) {
                    return true;
                }
                st.conn.open(
                    &make_conn("{Microsoft Access Driver (*.mdb, *.accdb)}"),
                    ro,
                    nd,
                    st.hwnd,
                )
            },
        )
        .unwrap_or(false)
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, user, pwd, read_only, no_dialog);
        false
    }
}

pub(crate) fn odbc_open_sql_server_db(
    unit: edk::UnitRef,
    server: &str,
    user: Option<&str>,
    pwd: Option<&str>,
    db: Option<&str>,
    read_only: Option<bool>,
    no_dialog: Option<bool>,
) -> bool {
    if server.is_empty() {
        return false;
    }
    #[cfg(windows)]
    unsafe {
        let u = user.unwrap_or("");
        let p = pwd.unwrap_or("");
        let d = db.unwrap_or("");
        let ro = read_only.unwrap_or(false);
        let nd = no_dialog.unwrap_or(false);
        let mut conn = format!("DRIVER={{SQL Server}};SERVER={};", server);
        if !u.is_empty() {
            conn.push_str("UID=");
            conn.push_str(u);
            conn.push(';');
        }
        if !p.is_empty() {
            conn.push_str("PWD=");
            conn.push_str(p);
            conn.push(';');
        }
        if !d.is_empty() {
            conn.push_str("DATABASE=");
            conn.push_str(d);
            conn.push(';');
        }
        if u.is_empty() && p.is_empty() {
            conn.push_str("Trusted_Connection=Yes;");
        }
        ui_host::with_unit_state_by_id::<OdbcDbState, bool>(
            unit.form_id,
            unit.unit_id,
            KIND_ODBC_DB,
            |st| st.conn.open(&conn, ro, nd, st.hwnd),
        )
        .unwrap_or(false)
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, user, pwd, db, read_only, no_dialog);
        false
    }
}
