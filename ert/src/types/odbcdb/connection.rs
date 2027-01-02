//! ODBC 记录集与连接管理（`OdbcRecordset`、`SqlParam`、`OdbcConnection`）。

use core::ffi::c_void;
#[cfg(windows)]
use core::ptr;
use std::collections::HashMap;

use edk::abi::Handle;

#[cfg(windows)]
use crate::types::data_src::ds_w32;

use super::api::{OdbcColumnMeta, OdbcFieldData};
#[cfg(windows)]
use super::api::{
    ensure_odbc_prefix, odbc_api, odbc_ok, read_stmt_column, strip_odbc_prefix,
    SQL_ATTR_ACCESS_MODE, SQL_ATTR_AUTOCOMMIT, SQL_ATTR_ODBC_VERSION, SQL_AUTOCOMMIT_OFF,
    SQL_AUTOCOMMIT_ON, SQL_COMMIT, SQL_C_BINARY, SQL_C_WCHAR, SQL_DRIVER_COMPLETE_REQUIRED,
    SQL_DRIVER_NOPROMPT, SQL_DRIVER_PROMPT, SQL_HANDLE_DBC, SQL_HANDLE_ENV, SQL_HANDLE_STMT,
    SQL_IS_UINTEGER, SQL_LONGVARBINARY, SQL_MODE_READ_ONLY, SQL_NO_DATA, SQL_NO_NULLS, SQL_NTS,
    SQL_NULLABLE_UNKNOWN, SQL_OV_ODBC3, SQL_PARAM_INPUT, SQL_ROLLBACK, SQL_WLONGVARCHAR,
};

pub(crate) struct OdbcRecordset {
    hdbc: usize,
    sql: String,
    cols: Vec<OdbcColumnMeta>,
    rows: Vec<Vec<OdbcFieldData>>,
    cursor: i64,
    open: bool,
}

impl Default for OdbcRecordset {
    fn default() -> Self {
        Self::new()
    }
}

impl OdbcRecordset {
    pub fn new() -> Self {
        Self {
            hdbc: 0,
            sql: String::new(),
            cols: Vec::new(),
            rows: Vec::new(),
            cursor: 0,
            open: false,
        }
    }

    pub fn open(&mut self, hdbc: *mut c_void, sql_utf8: &str) -> bool {
        self.close();
        if hdbc.is_null() || sql_utf8.is_empty() {
            return false;
        }
        self.hdbc = hdbc as usize;
        self.sql = sql_utf8.to_owned();
        self.execute_and_init()
    }

    pub fn requery(&mut self) -> bool {
        if self.hdbc == 0 || self.sql.is_empty() {
            return false;
        }
        self.clear_rows();
        self.execute_and_init()
    }

    pub fn close(&mut self) {
        self.clear_rows();
        self.hdbc = 0;
        self.sql.clear();
    }

    fn clear_rows(&mut self) {
        self.cols.clear();
        self.rows.clear();
        self.cursor = 0;
        self.open = false;
    }

    #[cfg(windows)]
    fn execute_and_init(&mut self) -> bool {
        let Some(api) = odbc_api() else {
            return false;
        };
        unsafe {
            let mut hstmt: *mut c_void = ptr::null_mut();
            if !odbc_ok((api.SQLAllocHandle)(
                SQL_HANDLE_STMT,
                self.hdbc as *mut c_void,
                &mut hstmt,
            )) || hstmt.is_null()
            {
                return false;
            }

            let wsql = edk::ui::to_wide_nul(&self.sql);
            let rc = (api.SQLExecDirectW)(hstmt, wsql.as_ptr(), SQL_NTS);
            if !odbc_ok(rc) {
                (api.SQLFreeHandle)(SQL_HANDLE_STMT, hstmt);
                return false;
            }

            let mut num_cols: i16 = 0;
            if !odbc_ok((api.SQLNumResultCols)(hstmt, &mut num_cols)) || num_cols <= 0 {
                (api.SQLFreeHandle)(SQL_HANDLE_STMT, hstmt);
                return false;
            }

            self.cols.clear();
            self.cols.reserve(num_cols as usize);
            for c in 1..=num_cols {
                let mut name_buf = [0u16; 256];
                let mut name_len: i16 = 0;
                let mut sql_type: i16 = 0;
                let mut col_size: usize = 0;
                let mut dec_digits: i16 = 0;
                let mut nullable: i16 = SQL_NULLABLE_UNKNOWN;
                let _ = (api.SQLDescribeColW)(
                    hstmt,
                    c as u16,
                    name_buf.as_mut_ptr(),
                    name_buf.len() as i16,
                    &mut name_len,
                    &mut sql_type,
                    &mut col_size,
                    &mut dec_digits,
                    &mut nullable,
                );
                let n = if name_len > 0 && (name_len as usize) < name_buf.len() {
                    name_len as usize
                } else {
                    name_buf.iter().position(|&ch| ch == 0).unwrap_or(0)
                };
                self.cols.push(OdbcColumnMeta {
                    name: String::from_utf16_lossy(&name_buf[..n]),
                    sql_type,
                    col_size,
                    dec_digits,
                    nullable: nullable != SQL_NO_NULLS,
                });
            }

            while odbc_ok((api.SQLFetch)(hstmt)) {
                let mut row = Vec::with_capacity(num_cols as usize);
                for c in 1..=num_cols {
                    row.push(read_stmt_column(
                        api,
                        hstmt,
                        c as u16,
                        &self.cols[(c - 1) as usize],
                    ));
                }
                self.rows.push(row);
            }

            (api.SQLFreeHandle)(SQL_HANDLE_STMT, hstmt);
            self.cursor = 0;
            self.open = true;
            true
        }
    }

    #[cfg(not(windows))]
    fn execute_and_init(&mut self) -> bool {
        false
    }

    pub fn is_bof(&self) -> bool {
        !self.open || self.rows.is_empty() || self.cursor < 0
    }
    pub fn is_eof(&self) -> bool {
        !self.open || self.rows.is_empty() || self.cursor >= (self.rows.len() as i64)
    }
    pub fn row_count(&self) -> i32 {
        self.rows.len() as i32
    }
    #[allow(dead_code)]
    pub fn col_count(&self) -> i32 {
        self.cols.len() as i32
    }
    pub fn columns(&self) -> &[OdbcColumnMeta] {
        &self.cols
    }

    pub fn move_first(&mut self) {
        self.cursor = 0;
    }
    pub fn move_last(&mut self) {
        if !self.open || self.rows.is_empty() {
            self.cursor = 0;
        } else {
            self.cursor = (self.rows.len() as i64) - 1;
        }
    }
    pub fn move_prev(&mut self) {
        if !self.open || self.rows.is_empty() {
            self.cursor = -1;
            return;
        }
        if self.cursor >= 0 {
            self.cursor -= 1;
        }
    }
    pub fn move_next(&mut self) {
        if !self.open || self.rows.is_empty() {
            self.cursor = 0;
            return;
        }
        if self.cursor < (self.rows.len() as i64) {
            self.cursor += 1;
        }
    }

    pub fn find_column(&self, name: &str) -> Option<usize> {
        self.cols
            .iter()
            .position(|c| c.name.eq_ignore_ascii_case(name))
    }

    pub fn get_cell(&self, row0: i32, col0: i32) -> Option<&OdbcFieldData> {
        if row0 < 0 || col0 < 0 {
            return None;
        }
        self.rows.get(row0 as usize)?.get(col0 as usize)
    }

    pub fn read_current_field(&self, col0: i32) -> Option<&OdbcFieldData> {
        if self.is_bof() || self.is_eof() {
            return None;
        }
        self.get_cell(self.cursor as i32, col0)
    }
}

pub(crate) struct SqlParam {
    pub is_bin: bool,
    pub wtext: Vec<u16>,
    pub bin: Vec<u8>,
    pub len_ind: isize,
}

pub(crate) struct OdbcConnection {
    henv: usize,
    hdbc: usize,
    connect_str: String,
    connected: bool,
    #[allow(dead_code)]
    read_only: bool,
    in_trans: bool,
    next_rs_id: isize,
    recordsets: HashMap<isize, OdbcRecordset>,
}

impl Default for OdbcConnection {
    fn default() -> Self {
        Self::new()
    }
}

impl Drop for OdbcConnection {
    fn drop(&mut self) {
        self.close();
    }
}

impl OdbcConnection {
    pub fn new() -> Self {
        Self {
            henv: 0,
            hdbc: 0,
            connect_str: String::new(),
            connected: false,
            read_only: false,
            in_trans: false,
            next_rs_id: 1,
            recordsets: HashMap::new(),
        }
    }

    #[cfg(windows)]
    pub fn open(
        &mut self,
        conn_utf8: &str,
        read_only: bool,
        no_dialog: bool,
        owner_hwnd: Handle,
    ) -> bool {
        self.close();
        let Some(api) = odbc_api() else {
            return false;
        };
        unsafe {
            let mut henv: *mut c_void = ptr::null_mut();
            if !odbc_ok((api.SQLAllocHandle)(
                SQL_HANDLE_ENV,
                ptr::null_mut(),
                &mut henv,
            )) || henv.is_null()
            {
                return false;
            }
            self.henv = henv as usize;
            let _ = (api.SQLSetEnvAttr)(
                henv,
                SQL_ATTR_ODBC_VERSION,
                SQL_OV_ODBC3 as *mut c_void,
                0,
            );

            let mut hdbc: *mut c_void = ptr::null_mut();
            if !odbc_ok((api.SQLAllocHandle)(SQL_HANDLE_DBC, henv, &mut hdbc)) || hdbc.is_null() {
                self.close();
                return false;
            }
            self.hdbc = hdbc as usize;

            if read_only {
                let _ = (api.SQLSetConnectAttrW)(
                    hdbc,
                    SQL_ATTR_ACCESS_MODE,
                    SQL_MODE_READ_ONLY as *mut c_void,
                    SQL_IS_UINTEGER,
                );
            }

            let clean_conn = strip_odbc_prefix(conn_utf8);
            let wconn = edk::ui::to_wide_nul(&clean_conn);
            let in_len = (wconn.len().saturating_sub(1)) as i16;
            let mut out_buf = [0u16; 2048];
            let mut out_len: i16 = 0;

            let completion = if no_dialog {
                SQL_DRIVER_NOPROMPT
            } else if clean_conn.is_empty() {
                SQL_DRIVER_PROMPT
            } else {
                SQL_DRIVER_COMPLETE_REQUIRED
            };
            let hwnd = if completion == SQL_DRIVER_NOPROMPT {
                ptr::null_mut()
            } else if !owner_hwnd.is_null() {
                owner_hwnd
            } else {
                ds_w32::GetActiveWindow()
            };

            let rc = (api.SQLDriverConnectW)(
                hdbc,
                hwnd,
                wconn.as_ptr(),
                in_len,
                out_buf.as_mut_ptr(),
                out_buf.len() as i16,
                &mut out_len,
                completion,
            );
            if !odbc_ok(rc) {
                self.close();
                return false;
            }

            let actual_len = if out_len > 0 && (out_len as usize) < out_buf.len() {
                out_len as usize
            } else {
                out_buf.iter().position(|&c| c == 0).unwrap_or(0)
            };
            let completed = String::from_utf16_lossy(&out_buf[..actual_len]);
            self.connect_str = ensure_odbc_prefix(if completed.is_empty() {
                &clean_conn
            } else {
                &completed
            });
            self.connected = true;
            self.read_only = read_only;
            self.in_trans = false;
            true
        }
    }

    #[cfg(not(windows))]
    pub fn open(
        &mut self,
        _conn_utf8: &str,
        _read_only: bool,
        _no_dialog: bool,
        _owner_hwnd: Handle,
    ) -> bool {
        false
    }

    pub fn close(&mut self) {
        self.recordsets.clear();
        #[cfg(windows)]
        if let Some(api) = odbc_api() {
            unsafe {
                if self.hdbc != 0 {
                    let hdbc = self.hdbc as *mut c_void;
                    if self.connected {
                        if self.in_trans {
                            let _ = (api.SQLEndTran)(SQL_HANDLE_DBC, hdbc, SQL_ROLLBACK);
                        }
                        let _ = (api.SQLDisconnect)(hdbc);
                    }
                    let _ = (api.SQLFreeHandle)(SQL_HANDLE_DBC, hdbc);
                    self.hdbc = 0;
                }
                if self.henv != 0 {
                    let _ = (api.SQLFreeHandle)(SQL_HANDLE_ENV, self.henv as *mut c_void);
                    self.henv = 0;
                }
            }
        }
        self.hdbc = 0;
        self.henv = 0;
        self.connect_str.clear();
        self.connected = false;
        self.read_only = false;
        self.in_trans = false;
    }

    pub fn is_open(&self) -> bool {
        self.connected && self.hdbc != 0
    }
    pub fn hdbc(&self) -> *mut c_void {
        self.hdbc as *mut c_void
    }
    pub fn connect_string(&self) -> &str {
        &self.connect_str
    }

    pub fn begin_trans(&mut self) -> bool {
        if !self.is_open() {
            return false;
        }
        #[cfg(windows)]
        if let Some(api) = odbc_api() {
            let rc = unsafe {
                (api.SQLSetConnectAttrW)(
                    self.hdbc(),
                    SQL_ATTR_AUTOCOMMIT,
                    SQL_AUTOCOMMIT_OFF as *mut c_void,
                    SQL_IS_UINTEGER,
                )
            };
            if odbc_ok(rc) {
                self.in_trans = true;
                return true;
            }
        }
        false
    }

    pub fn rollback_trans(&mut self) {
        if !self.is_open() {
            return;
        }
        #[cfg(windows)]
        if let Some(api) = odbc_api() {
            unsafe {
                let _ = (api.SQLEndTran)(SQL_HANDLE_DBC, self.hdbc(), SQL_ROLLBACK);
                let _ = (api.SQLSetConnectAttrW)(
                    self.hdbc(),
                    SQL_ATTR_AUTOCOMMIT,
                    SQL_AUTOCOMMIT_ON as *mut c_void,
                    SQL_IS_UINTEGER,
                );
            }
        }
        self.in_trans = false;
    }

    pub fn commit_trans(&mut self) {
        if !self.is_open() {
            return;
        }
        #[cfg(windows)]
        if let Some(api) = odbc_api() {
            unsafe {
                let _ = (api.SQLEndTran)(SQL_HANDLE_DBC, self.hdbc(), SQL_COMMIT);
                let _ = (api.SQLSetConnectAttrW)(
                    self.hdbc(),
                    SQL_ATTR_AUTOCOMMIT,
                    SQL_AUTOCOMMIT_ON as *mut c_void,
                    SQL_IS_UINTEGER,
                );
            }
        }
        self.in_trans = false;
    }

    pub fn query(&mut self, sql_utf8: &str) -> isize {
        if !self.is_open() || sql_utf8.is_empty() {
            return 0;
        }
        let mut rs = OdbcRecordset::new();
        if !rs.open(self.hdbc(), sql_utf8) {
            return 0;
        }
        let handle = self.next_rs_id;
        self.next_rs_id = self.next_rs_id.wrapping_add(1);
        if self.next_rs_id <= 0 {
            self.next_rs_id = 1;
        }
        self.recordsets.insert(handle, rs);
        handle
    }

    pub fn find_recordset_mut(&mut self, handle: isize) -> Option<&mut OdbcRecordset> {
        if handle <= 0 {
            return None;
        }
        self.recordsets.get_mut(&handle)
    }

    pub fn find_recordset(&self, handle: isize) -> Option<&OdbcRecordset> {
        if handle <= 0 {
            return None;
        }
        self.recordsets.get(&handle)
    }

    pub fn close_recordset(&mut self, handle: isize) {
        if handle == 0 {
            self.recordsets.clear();
        } else {
            self.recordsets.remove(&handle);
        }
    }

    #[cfg(windows)]
    pub fn execute_sql(&mut self, sql_utf8: &str, params: &mut [SqlParam]) -> bool {
        if !self.is_open() || sql_utf8.is_empty() {
            return false;
        }
        let Some(api) = odbc_api() else {
            return false;
        };
        unsafe {
            let mut hstmt: *mut c_void = ptr::null_mut();
            if !odbc_ok((api.SQLAllocHandle)(
                SQL_HANDLE_STMT,
                self.hdbc(),
                &mut hstmt,
            )) || hstmt.is_null()
            {
                return false;
            }
            let wsql = edk::ui::to_wide_nul(sql_utf8);
            let mut rc: i16;
            if params.is_empty() {
                rc = (api.SQLExecDirectW)(hstmt, wsql.as_ptr(), SQL_NTS);
            } else {
                rc = (api.SQLPrepareW)(hstmt, wsql.as_ptr(), SQL_NTS);
                if odbc_ok(rc) {
                    let mut empty_byte: u8 = 0;
                    for (i, p) in params.iter_mut().enumerate() {
                        let idx = (i + 1) as u16;
                        if p.is_bin {
                            p.len_ind = p.bin.len() as isize;
                            let ptr_val = if p.bin.is_empty() {
                                (&mut empty_byte as *mut u8) as *mut c_void
                            } else {
                                p.bin.as_mut_ptr() as *mut c_void
                            };
                            let col_sz = p.bin.len().max(1);
                            rc = (api.SQLBindParameter)(
                                hstmt,
                                idx,
                                SQL_PARAM_INPUT,
                                SQL_C_BINARY,
                                SQL_LONGVARBINARY,
                                col_sz,
                                0,
                                ptr_val,
                                p.bin.len() as isize,
                                &mut p.len_ind,
                            );
                        } else {
                            let chars = p.wtext.len().saturating_sub(1);
                            let byte_len = (chars * 2) as isize;
                            p.len_ind = byte_len;
                            let col_sz = chars.max(1);
                            rc = (api.SQLBindParameter)(
                                hstmt,
                                idx,
                                SQL_PARAM_INPUT,
                                SQL_C_WCHAR,
                                SQL_WLONGVARCHAR,
                                col_sz,
                                0,
                                p.wtext.as_mut_ptr() as *mut c_void,
                                byte_len + 2,
                                &mut p.len_ind,
                            );
                        }
                        if !odbc_ok(rc) {
                            break;
                        }
                    }
                }
                if odbc_ok(rc) {
                    rc = (api.SQLExecute)(hstmt);
                }
            }
            let _ = (api.SQLFreeHandle)(SQL_HANDLE_STMT, hstmt);
            odbc_ok(rc) || rc == SQL_NO_DATA
        }
    }

    #[cfg(not(windows))]
    pub fn execute_sql(&mut self, _sql_utf8: &str, _params: &mut [SqlParam]) -> bool {
        false
    }
}
