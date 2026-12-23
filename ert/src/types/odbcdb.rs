//! 数据类型 45「外部数据库」 (ODBCDB, `type_id = 45 / 0x0001002E`)
//! + Dynamic `odbc32.dll` `*W` Loader & Connection/Recordset Engine shared with `odbc_provider.rs`.
//! Preserves Stage 2.5 `edk::IntPtr` / `SDT_INT_PTR` `记录集句柄` on slots `545..554`.

use core::ffi::c_void;
use core::mem::transmute;
use core::ptr;
use std::collections::HashMap;
use std::sync::OnceLock;

use edk::abi::*;

use crate::runtime::datetime;
use crate::runtime::value;

#[cfg(windows)]
use crate::runtime::ui_common::{notify_unit_destroyed, w32, PropReader, PropWriter};
#[cfg(windows)]
use crate::runtime::ui_host;
#[cfg(windows)]
use crate::types::data_src::{self, ds_w32, KIND_ODBC_DB};

// 1. ODBC 3.x Constants, ABI Structs & Dynamic `odbc32.dll` Loader

pub(crate) const SQL_SUCCESS: i16 = 0;
pub(crate) const SQL_SUCCESS_WITH_INFO: i16 = 1;
pub(crate) const SQL_NO_DATA: i16 = 100;
#[allow(dead_code)]
pub(crate) const SQL_ERROR: i16 = -1;

pub(crate) const SQL_HANDLE_ENV: i16 = 1;
pub(crate) const SQL_HANDLE_DBC: i16 = 2;
pub(crate) const SQL_HANDLE_STMT: i16 = 3;

pub(crate) const SQL_ATTR_ODBC_VERSION: i32 = 200;
pub(crate) const SQL_OV_ODBC3: isize = 3;

pub(crate) const SQL_ATTR_ACCESS_MODE: i32 = 101;
pub(crate) const SQL_ATTR_AUTOCOMMIT: i32 = 102;
pub(crate) const SQL_MODE_READ_ONLY: usize = 1;
pub(crate) const SQL_AUTOCOMMIT_OFF: usize = 0;
pub(crate) const SQL_AUTOCOMMIT_ON: usize = 1;
pub(crate) const SQL_IS_UINTEGER: i32 = -5;

pub(crate) const SQL_DRIVER_NOPROMPT: u16 = 0;
pub(crate) const SQL_DRIVER_PROMPT: u16 = 2;
pub(crate) const SQL_DRIVER_COMPLETE_REQUIRED: u16 = 3;

pub(crate) const SQL_COMMIT: i16 = 0;
pub(crate) const SQL_ROLLBACK: i16 = 1;

pub(crate) const SQL_NTS: i32 = -3;
pub(crate) const SQL_NULL_DATA: isize = -1;
pub(crate) const SQL_NO_TOTAL: isize = -4;
pub(crate) const SQL_NO_NULLS: i16 = 0;
pub(crate) const SQL_NULLABLE_UNKNOWN: i16 = 2;
pub(crate) const SQL_PARAM_INPUT: i16 = 1;

// SQL data types
pub(crate) const SQL_BIT: i16 = -7;
pub(crate) const SQL_TINYINT: i16 = -6;
pub(crate) const SQL_SMALLINT: i16 = 5;
pub(crate) const SQL_INTEGER: i16 = 4;
pub(crate) const SQL_REAL: i16 = 7;
pub(crate) const SQL_FLOAT: i16 = 6;
pub(crate) const SQL_DOUBLE: i16 = 8;
pub(crate) const SQL_DATE: i16 = 9;
pub(crate) const SQL_TIME: i16 = 10;
pub(crate) const SQL_TIMESTAMP: i16 = 11;
pub(crate) const SQL_TYPE_DATE: i16 = 91;
pub(crate) const SQL_TYPE_TIME: i16 = 92;
pub(crate) const SQL_TYPE_TIMESTAMP: i16 = 93;
pub(crate) const SQL_BINARY: i16 = -2;
pub(crate) const SQL_VARBINARY: i16 = -3;
pub(crate) const SQL_LONGVARBINARY: i16 = -4;
pub(crate) const SQL_WLONGVARCHAR: i16 = -10;

// C target types
pub(crate) const SQL_C_WCHAR: i16 = -8;
pub(crate) const SQL_C_BIT: i16 = -7;
pub(crate) const SQL_C_UTINYINT: i16 = -28;
pub(crate) const SQL_C_SSHORT: i16 = -15;
pub(crate) const SQL_C_SLONG: i16 = -16;
pub(crate) const SQL_C_FLOAT: i16 = 7;
pub(crate) const SQL_C_DOUBLE: i16 = 8;
pub(crate) const SQL_C_BINARY: i16 = -2;
pub(crate) const SQL_C_TYPE_TIMESTAMP: i16 = 93;

#[repr(C)]
#[derive(Copy, Clone, Default)]
pub(crate) struct SqlTimestampStruct {
    pub year: i16,
    pub month: u16,
    pub day: u16,
    pub hour: u16,
    pub minute: u16,
    pub second: u16,
    pub fraction: u32,
}

#[inline]
pub(crate) fn odbc_ok(rc: i16) -> bool {
    rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO
}

pub(crate) fn sql_type_to_sdt(sql_type: i16) -> DataType {
    match sql_type {
        SQL_BIT => SDT_BOOL,
        SQL_TINYINT => SDT_BYTE,
        SQL_SMALLINT => SDT_SHORT,
        SQL_INTEGER => SDT_INT,
        SQL_REAL => SDT_FLOAT,
        SQL_FLOAT | SQL_DOUBLE => SDT_DOUBLE,
        SQL_TYPE_DATE | SQL_TYPE_TIME | SQL_TYPE_TIMESTAMP | SQL_DATE | SQL_TIME | SQL_TIMESTAMP => {
            SDT_DATE_TIME
        }
        SQL_BINARY | SQL_VARBINARY | SQL_LONGVARBINARY => SDT_BIN,
        _ => SDT_TEXT,
    }
}

pub(crate) fn strip_odbc_prefix(s: &str) -> String {
    let t = s.trim_start_matches(|c| c == ' ' || c == '\t');
    if t.len() >= 5 && t.as_bytes()[..5].eq_ignore_ascii_case(b"ODBC;") {
        t[5..].to_owned()
    } else {
        t.to_owned()
    }
}

pub(crate) fn ensure_odbc_prefix(s: &str) -> String {
    if s.is_empty() {
        return String::new();
    }
    if s.len() >= 5 && s.as_bytes()[..5].eq_ignore_ascii_case(b"ODBC;") {
        s.to_owned()
    } else {
        format!("ODBC;{}", s)
    }
}

pub(crate) fn timestamp_to_ole_date(ts: &SqlTimestampStruct) -> f64 {
    if ts.year >= 100 && (1..=12).contains(&ts.month) && (1..=31).contains(&ts.day) {
        datetime::ymd_hms_to_date(
            ts.year as i32,
            ts.month as i32,
            ts.day as i32,
            ts.hour as i32,
            ts.minute as i32,
            ts.second as i32,
        )
    } else {
        datetime::MIN_OLE_DATE
    }
}

#[derive(Clone, Debug, Default)]
#[allow(dead_code)]
pub(crate) struct OdbcColumnMeta {
    pub name: String,
    pub sql_type: i16,
    pub col_size: usize,
    pub dec_digits: i16,
    pub nullable: bool,
}

#[derive(Clone, Debug)]
pub(crate) struct OdbcFieldData {
    pub sdt: DataType,
    pub is_null: bool,
    pub i64_val: i64,
    pub f64_val: f64,
    pub text: String,
    pub bin: Vec<u8>,
}

impl Default for OdbcFieldData {
    fn default() -> Self {
        Self {
            sdt: SDT_TEXT,
            is_null: true,
            i64_val: 0,
            f64_val: 0.0,
            text: String::new(),
            bin: Vec::new(),
        }
    }
}

#[cfg(windows)]
#[allow(non_snake_case)]
struct OdbcApi {
    SQLAllocHandle: unsafe extern "system" fn(i16, *mut c_void, *mut *mut c_void) -> i16,
    SQLFreeHandle: unsafe extern "system" fn(i16, *mut c_void) -> i16,
    SQLSetEnvAttr: unsafe extern "system" fn(*mut c_void, i32, *mut c_void, i32) -> i16,
    SQLSetConnectAttrW: unsafe extern "system" fn(*mut c_void, i32, *mut c_void, i32) -> i16,
    SQLDriverConnectW: unsafe extern "system" fn(
        *mut c_void,
        *mut c_void,
        *const u16,
        i16,
        *mut u16,
        i16,
        *mut i16,
        u16,
    ) -> i16,
    SQLDisconnect: unsafe extern "system" fn(*mut c_void) -> i16,
    SQLEndTran: unsafe extern "system" fn(i16, *mut c_void, i16) -> i16,
    SQLExecDirectW: unsafe extern "system" fn(*mut c_void, *const u16, i32) -> i16,
    SQLPrepareW: unsafe extern "system" fn(*mut c_void, *const u16, i32) -> i16,
    SQLExecute: unsafe extern "system" fn(*mut c_void) -> i16,
    SQLBindParameter: unsafe extern "system" fn(
        *mut c_void,
        u16,
        i16,
        i16,
        i16,
        usize,
        i16,
        *mut c_void,
        isize,
        *mut isize,
    ) -> i16,
    SQLNumResultCols: unsafe extern "system" fn(*mut c_void, *mut i16) -> i16,
    SQLDescribeColW: unsafe extern "system" fn(
        *mut c_void,
        u16,
        *mut u16,
        i16,
        *mut i16,
        *mut i16,
        *mut usize,
        *mut i16,
        *mut i16,
    ) -> i16,
    SQLFetch: unsafe extern "system" fn(*mut c_void) -> i16,
    SQLGetData: unsafe extern "system" fn(
        *mut c_void,
        u16,
        i16,
        *mut c_void,
        isize,
        *mut isize,
    ) -> i16,
}

#[cfg(windows)]
fn odbc_api() -> Option<&'static OdbcApi> {
    static API: OnceLock<Option<OdbcApi>> = OnceLock::new();
    API.get_or_init(|| unsafe {
        let wname = edk::ui::to_wide_nul("odbc32.dll");
        let hmod = w32::LoadLibraryW(wname.as_ptr());
        if hmod.is_null() {
            return None;
        }
        macro_rules! load_fn {
            ($name:literal) => {{
                let p = w32::GetProcAddress(hmod, concat!($name, "\0").as_ptr());
                if p.is_null() {
                    return None;
                }
                transmute(p)
            }};
        }
        Some(OdbcApi {
            SQLAllocHandle: load_fn!("SQLAllocHandle"),
            SQLFreeHandle: load_fn!("SQLFreeHandle"),
            SQLSetEnvAttr: load_fn!("SQLSetEnvAttr"),
            SQLSetConnectAttrW: load_fn!("SQLSetConnectAttrW"),
            SQLDriverConnectW: load_fn!("SQLDriverConnectW"),
            SQLDisconnect: load_fn!("SQLDisconnect"),
            SQLEndTran: load_fn!("SQLEndTran"),
            SQLExecDirectW: load_fn!("SQLExecDirectW"),
            SQLPrepareW: load_fn!("SQLPrepareW"),
            SQLExecute: load_fn!("SQLExecute"),
            SQLBindParameter: load_fn!("SQLBindParameter"),
            SQLNumResultCols: load_fn!("SQLNumResultCols"),
            SQLDescribeColW: load_fn!("SQLDescribeColW"),
            SQLFetch: load_fn!("SQLFetch"),
            SQLGetData: load_fn!("SQLGetData"),
        })
    })
    .as_ref()
}

#[cfg(windows)]
unsafe fn read_stmt_column(
    api: &OdbcApi,
    hstmt: *mut c_void,
    col1: u16,
    meta: &OdbcColumnMeta,
) -> OdbcFieldData {
    let mut out = OdbcFieldData {
        sdt: sql_type_to_sdt(meta.sql_type),
        is_null: true,
        i64_val: 0,
        f64_val: 0.0,
        text: String::new(),
        bin: Vec::new(),
    };
    let mut ind: isize = 0;

    match out.sdt {
        SDT_BOOL => {
            let mut b: u8 = 0;
            if odbc_ok((api.SQLGetData)(
                hstmt,
                col1,
                SQL_C_BIT,
                (&mut b as *mut u8) as *mut c_void,
                1,
                &mut ind,
            )) && ind != SQL_NULL_DATA
            {
                out.is_null = false;
                out.i64_val = if b != 0 { 1 } else { 0 };
            }
        }
        SDT_BYTE => {
            let mut b: u8 = 0;
            if odbc_ok((api.SQLGetData)(
                hstmt,
                col1,
                SQL_C_UTINYINT,
                (&mut b as *mut u8) as *mut c_void,
                1,
                &mut ind,
            )) && ind != SQL_NULL_DATA
            {
                out.is_null = false;
                out.i64_val = b as i64;
            }
        }
        SDT_SHORT => {
            let mut v: i16 = 0;
            if odbc_ok((api.SQLGetData)(
                hstmt,
                col1,
                SQL_C_SSHORT,
                (&mut v as *mut i16) as *mut c_void,
                2,
                &mut ind,
            )) && ind != SQL_NULL_DATA
            {
                out.is_null = false;
                out.i64_val = v as i64;
            }
        }
        SDT_INT => {
            let mut v: i32 = 0;
            if odbc_ok((api.SQLGetData)(
                hstmt,
                col1,
                SQL_C_SLONG,
                (&mut v as *mut i32) as *mut c_void,
                4,
                &mut ind,
            )) && ind != SQL_NULL_DATA
            {
                out.is_null = false;
                out.i64_val = v as i64;
            }
        }
        SDT_FLOAT => {
            let mut v: f32 = 0.0;
            if odbc_ok((api.SQLGetData)(
                hstmt,
                col1,
                SQL_C_FLOAT,
                (&mut v as *mut f32) as *mut c_void,
                4,
                &mut ind,
            )) && ind != SQL_NULL_DATA
            {
                out.is_null = false;
                out.f64_val = v as f64;
            }
        }
        SDT_DOUBLE => {
            let mut v: f64 = 0.0;
            if odbc_ok((api.SQLGetData)(
                hstmt,
                col1,
                SQL_C_DOUBLE,
                (&mut v as *mut f64) as *mut c_void,
                8,
                &mut ind,
            )) && ind != SQL_NULL_DATA
            {
                out.is_null = false;
                out.f64_val = v;
            }
        }
        SDT_DATE_TIME => {
            let mut ts = SqlTimestampStruct::default();
            if odbc_ok((api.SQLGetData)(
                hstmt,
                col1,
                SQL_C_TYPE_TIMESTAMP,
                (&mut ts as *mut SqlTimestampStruct) as *mut c_void,
                core::mem::size_of::<SqlTimestampStruct>() as isize,
                &mut ind,
            )) && ind != SQL_NULL_DATA
            {
                out.is_null = false;
                out.f64_val = timestamp_to_ole_date(&ts);
            } else {
                out.f64_val = datetime::MIN_OLE_DATE;
            }
        }
        SDT_BIN => {
            let mut buf = Vec::new();
            let mut chunk = [0u8; 4096];
            loop {
                let rc = (api.SQLGetData)(
                    hstmt,
                    col1,
                    SQL_C_BINARY,
                    chunk.as_mut_ptr() as *mut c_void,
                    chunk.len() as isize,
                    &mut ind,
                );
                if !odbc_ok(rc) || ind == SQL_NULL_DATA {
                    break;
                }
                out.is_null = false;
                if rc == SQL_SUCCESS {
                    let got = if ind > 0 {
                        (ind as usize).min(chunk.len())
                    } else {
                        0
                    };
                    if got > 0 {
                        buf.extend_from_slice(&chunk[..got]);
                    }
                    break;
                }
                let got = if ind == SQL_NO_TOTAL || (ind as usize) > chunk.len() {
                    chunk.len()
                } else {
                    ind as usize
                };
                if got > 0 {
                    buf.extend_from_slice(&chunk[..got]);
                }
            }
            out.bin = buf;
        }
        _ => {
            let mut wbuf: Vec<u16> = Vec::new();
            let mut chunk = [0u16; 2048];
            let byte_cap = (chunk.len() * 2) as isize;
            let max_chars = chunk.len() - 1;
            loop {
                let rc = (api.SQLGetData)(
                    hstmt,
                    col1,
                    SQL_C_WCHAR,
                    chunk.as_mut_ptr() as *mut c_void,
                    byte_cap,
                    &mut ind,
                );
                if !odbc_ok(rc) || ind == SQL_NULL_DATA {
                    break;
                }
                out.is_null = false;
                if rc == SQL_SUCCESS {
                    let bytes = if ind > 0 { ind as usize } else { 0 };
                    let chars = (bytes / 2).min(max_chars);
                    wbuf.extend_from_slice(&chunk[..chars]);
                    break;
                }
                let chars = if ind == SQL_NO_TOTAL || ((ind as usize) / 2) > max_chars {
                    max_chars
                } else {
                    (ind as usize) / 2
                };
                wbuf.extend_from_slice(&chunk[..chars]);
            }
            if !out.is_null {
                out.text = String::from_utf16_lossy(&wbuf);
            }
        }
    }
    out
}

// 2. OdbcRecordset & OdbcConnection (Send-safe wrappers around ODBC handles)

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
    pub wtext: Vec<u16>, // NUL-terminated UTF-16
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

// 3. OdbcDbState & Non-Visual Unit Lifecycle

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

// 4. 19 Member Command Implementations (slots 539..555, 573, 574)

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
                let cell = rs.read_current_field(col0 as i32);
                let has_val = cell.is_some_and(|c| !c.is_null);

                // Free the default empty text allocated above before writing typed output.
                if (*ret).dt_data_type == SDT_TEXT && !(*ret).value.text_ptr.is_null() {
                    edk::host::free((*ret).value.text_ptr as *mut c_void);
                    (*ret).value.text_ptr = ptr::null_mut();
                }
                (*ret).dt_data_type = mapped_dt;
                match mapped_dt {
                    SDT_BOOL => {
                        (*ret).value.bool_val =
                            if has_val && cell.unwrap().i64_val != 0 { 1 } else { 0 };
                    }
                    SDT_BYTE => {
                        (*ret).value.byte_val =
                            if has_val { cell.unwrap().i64_val as u8 } else { 0 };
                    }
                    SDT_SHORT => {
                        (*ret).value.short_val =
                            if has_val { cell.unwrap().i64_val as i16 } else { 0 };
                    }
                    SDT_INT => {
                        (*ret).value.int_val =
                            if has_val { cell.unwrap().i64_val as i32 } else { 0 };
                    }
                    SDT_FLOAT => {
                        (*ret).value.float_val =
                            if has_val { cell.unwrap().f64_val as f32 } else { 0.0 };
                    }
                    SDT_DOUBLE => {
                        (*ret).value.double_val =
                            if has_val { cell.unwrap().f64_val } else { 0.0 };
                    }
                    SDT_DATE_TIME => {
                        (*ret).value.date_val = if has_val {
                            cell.unwrap().f64_val
                        } else {
                            datetime::MIN_OLE_DATE
                        };
                    }
                    SDT_BIN => {
                        let bytes = if has_val { cell.unwrap().bin.as_slice() } else { &[] };
                        (*ret).value.bin_ptr = edk::host::clone_bin(bytes);
                    }
                    _ => {
                        (*ret).dt_data_type = SDT_TEXT;
                        let s = if has_val { cell.unwrap().text.as_str() } else { "" };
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

// 5. Unit Interface Export & TYPE_INFO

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
