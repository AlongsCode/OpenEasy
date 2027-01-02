//! ODBC 3.x 常量、字段元数据与 `odbc32.dll` 宽字符接口动态加载。

#[cfg(windows)]
use core::ffi::c_void;
#[cfg(windows)]
use core::mem::transmute;
#[cfg(windows)]
use std::sync::OnceLock;

use edk::abi::*;

use crate::runtime::datetime;
#[cfg(windows)]
use crate::runtime::ui_common::w32;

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

// SQL 数据类型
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

// C 目标类型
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
pub(super) struct OdbcApi {
    pub SQLAllocHandle: unsafe extern "system" fn(i16, *mut c_void, *mut *mut c_void) -> i16,
    pub SQLFreeHandle: unsafe extern "system" fn(i16, *mut c_void) -> i16,
    pub SQLSetEnvAttr: unsafe extern "system" fn(*mut c_void, i32, *mut c_void, i32) -> i16,
    pub SQLSetConnectAttrW: unsafe extern "system" fn(*mut c_void, i32, *mut c_void, i32) -> i16,
    pub SQLDriverConnectW: unsafe extern "system" fn(
        *mut c_void,
        *mut c_void,
        *const u16,
        i16,
        *mut u16,
        i16,
        *mut i16,
        u16,
    ) -> i16,
    pub SQLDisconnect: unsafe extern "system" fn(*mut c_void) -> i16,
    pub SQLEndTran: unsafe extern "system" fn(i16, *mut c_void, i16) -> i16,
    pub SQLExecDirectW: unsafe extern "system" fn(*mut c_void, *const u16, i32) -> i16,
    pub SQLPrepareW: unsafe extern "system" fn(*mut c_void, *const u16, i32) -> i16,
    pub SQLExecute: unsafe extern "system" fn(*mut c_void) -> i16,
    pub SQLBindParameter: unsafe extern "system" fn(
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
    pub SQLNumResultCols: unsafe extern "system" fn(*mut c_void, *mut i16) -> i16,
    pub SQLDescribeColW: unsafe extern "system" fn(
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
    pub SQLFetch: unsafe extern "system" fn(*mut c_void) -> i16,
    pub SQLGetData: unsafe extern "system" fn(
        *mut c_void,
        u16,
        i16,
        *mut c_void,
        isize,
        *mut isize,
    ) -> i16,
}

#[cfg(windows)]
pub(super) fn odbc_api() -> Option<&'static OdbcApi> {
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
pub(super) unsafe fn read_stmt_column(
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
