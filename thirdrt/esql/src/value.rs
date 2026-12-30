//! SQL 参数值与结果行编解码（SQLite / MySQL / PostgreSQL 统一抽象）。

use base64::Engine as _;
use chrono::{DateTime, NaiveDate, NaiveDateTime, NaiveTime, Utc};
use serde_json::{Map, Number, Value};
use sqlx::mysql::{MySqlArguments, MySqlRow};
use sqlx::postgres::{PgArguments, PgRow};
use sqlx::query::Query;
use sqlx::sqlite::{SqliteArguments, SqliteRow};
use sqlx::{Column, MySql, Postgres, Row, Sqlite, TypeInfo, ValueRef};

/// 跨方言统一 SQL 标量/二进制值。
#[derive(Clone, Debug, PartialEq)]
pub enum SqlValue {
    Null,
    Bool(bool),
    Int(i64),
    UInt(u64),
    Float(f64),
    Text(String),
    Bytes(Vec<u8>),
}

impl SqlValue {
    pub fn to_json_value(&self) -> Value {
        match self {
            SqlValue::Null => Value::Null,
            SqlValue::Bool(b) => Value::Bool(*b),
            SqlValue::Int(i) => Value::Number(Number::from(*i)),
            SqlValue::UInt(u) => Value::Number(Number::from(*u)),
            SqlValue::Float(f) => Number::from_f64(*f)
                .map(Value::Number)
                .unwrap_or(Value::Null),
            SqlValue::Text(s) => Value::String(s.clone()),
            SqlValue::Bytes(b) => {
                Value::String(base64::engine::general_purpose::STANDARD.encode(b))
            }
        }
    }

    pub fn as_text(&self) -> Option<String> {
        match self {
            SqlValue::Null => None,
            SqlValue::Bool(b) => Some(if *b { "true" } else { "false" }.to_string()),
            SqlValue::Int(i) => Some(i.to_string()),
            SqlValue::UInt(u) => Some(u.to_string()),
            SqlValue::Float(f) => Some(f.to_string()),
            SqlValue::Text(s) => Some(s.clone()),
            SqlValue::Bytes(b) => Some(base64::engine::general_purpose::STANDARD.encode(b)),
        }
    }

    pub fn as_i64(&self) -> Option<i64> {
        match self {
            SqlValue::Null => None,
            SqlValue::Bool(b) => Some(if *b { 1 } else { 0 }),
            SqlValue::Int(i) => Some(*i),
            SqlValue::UInt(u) => Some(*u as i64),
            SqlValue::Float(f) => Some(*f as i64),
            SqlValue::Text(s) => s.trim().parse::<i64>().ok(),
            SqlValue::Bytes(_) => None,
        }
    }

    pub fn as_u64(&self) -> Option<u64> {
        match self {
            SqlValue::Null => None,
            SqlValue::Bool(b) => Some(if *b { 1 } else { 0 }),
            SqlValue::Int(i) => Some((*i).max(0) as u64),
            SqlValue::UInt(u) => Some(*u),
            SqlValue::Float(f) => Some((*f).max(0.0) as u64),
            SqlValue::Text(s) => s.trim().parse::<u64>().ok(),
            SqlValue::Bytes(_) => None,
        }
    }

    pub fn as_f64(&self) -> Option<f64> {
        match self {
            SqlValue::Null => None,
            SqlValue::Bool(b) => Some(if *b { 1.0 } else { 0.0 }),
            SqlValue::Int(i) => Some(*i as f64),
            SqlValue::UInt(u) => Some(*u as f64),
            SqlValue::Float(f) => Some(*f),
            SqlValue::Text(s) => s.trim().parse::<f64>().ok(),
            SqlValue::Bytes(_) => None,
        }
    }

    pub fn as_bool(&self) -> Option<bool> {
        match self {
            SqlValue::Null => None,
            SqlValue::Bool(b) => Some(*b),
            SqlValue::Int(i) => Some(*i != 0),
            SqlValue::UInt(u) => Some(*u != 0),
            SqlValue::Float(f) => Some(*f != 0.0),
            SqlValue::Text(s) => {
                let t = s.trim();
                if t.eq_ignore_ascii_case("true") || t == "1" || t == "真" {
                    Some(true)
                } else if t.eq_ignore_ascii_case("false") || t == "0" || t == "假" {
                    Some(false)
                } else {
                    None
                }
            }
            SqlValue::Bytes(b) => Some(b.iter().any(|&x| x != 0)),
        }
    }

    pub fn as_bytes(&self) -> Option<Vec<u8>> {
        match self {
            SqlValue::Null => None,
            SqlValue::Bytes(b) => Some(b.clone()),
            SqlValue::Text(s) => base64::engine::general_purpose::STANDARD
                .decode(s.as_bytes())
                .ok()
                .or_else(|| Some(s.as_bytes().to_vec())),
            _ => None,
        }
    }

    pub fn is_zero_int(&self) -> bool {
        match self {
            SqlValue::Int(0) | SqlValue::UInt(0) => true,
            _ => false,
        }
    }
}

/// 单行查询结果（保序存储列名与类型化值）。
#[derive(Clone, Debug)]
pub struct SqlRowData {
    pub columns: Vec<(String, SqlValue)>,
}

impl SqlRowData {
    pub fn to_json_value(&self) -> Value {
        let mut map = Map::with_capacity(self.columns.len());
        for (name, val) in &self.columns {
            map.insert(name.clone(), val.to_json_value());
        }
        Value::Object(map)
    }

    /// 按候选列名顺序查找列值：先精确匹配，再 ASCII 忽略大小写匹配。
    pub fn find_column(&self, candidates: &[&str]) -> Option<&SqlValue> {
        for &cand in candidates {
            if cand.is_empty() {
                continue;
            }
            if let Some((_, v)) = self.columns.iter().find(|(k, _)| k == cand) {
                return Some(v);
            }
        }
        for &cand in candidates {
            if cand.is_empty() {
                continue;
            }
            if let Some((_, v)) = self
                .columns
                .iter()
                .find(|(k, _)| k.eq_ignore_ascii_case(cand))
            {
                return Some(v);
            }
        }
        None
    }
}

pub fn rows_to_json_string(rows: &[SqlRowData]) -> String {
    let arr: Vec<Value> = rows.iter().map(SqlRowData::to_json_value).collect();
    serde_json::to_string(&Value::Array(arr)).unwrap_or_else(|_| "[]".to_string())
}

pub fn row_to_json_string(row: &SqlRowData) -> String {
    serde_json::to_string(&row.to_json_value()).unwrap_or_else(|_| "{}".to_string())
}

/// 将易语言传入的可选 `参数JSON` 文本解析为参数数组（留空或省略表示无参数）。
pub fn parse_params_json(raw: Option<&str>) -> Result<Vec<SqlValue>, String> {
    let Some(s) = raw else {
        return Ok(Vec::new());
    };
    let trimmed = s.trim();
    if trimmed.is_empty() {
        return Ok(Vec::new());
    }
    let parsed: Value = serde_json::from_str(trimmed)
        .map_err(|e| format!("参数JSON 解析失败: {e}"))?;
    let Value::Array(items) = parsed else {
        return Err("参数JSON 必须是 JSON 数组（例如 [\"Alice\", 20]）".to_string());
    };
    let mut out = Vec::with_capacity(items.len());
    for item in items {
        let v = match item {
            Value::Null => SqlValue::Null,
            Value::Bool(b) => SqlValue::Bool(b),
            Value::Number(n) => {
                if let Some(i) = n.as_i64() {
                    SqlValue::Int(i)
                } else if let Some(u) = n.as_u64() {
                    SqlValue::UInt(u)
                } else {
                    SqlValue::Float(n.as_f64().unwrap_or(0.0))
                }
            }
            Value::String(s) => SqlValue::Text(s),
            Value::Array(_) | Value::Object(_) => SqlValue::Text(item.to_string()),
        };
        out.push(v);
    }
    Ok(out)
}

// ============================================================================
// Parameter Binding per Backend
// ============================================================================

pub fn bind_sqlite<'q>(
    mut q: Query<'q, Sqlite, SqliteArguments<'q>>,
    params: &'q [SqlValue],
) -> Query<'q, Sqlite, SqliteArguments<'q>> {
    for p in params {
        q = match p {
            SqlValue::Null => q.bind(Option::<String>::None),
            SqlValue::Bool(b) => q.bind(*b),
            SqlValue::Int(i) => q.bind(*i),
            SqlValue::UInt(u) => {
                if *u <= i64::MAX as u64 {
                    q.bind(*u as i64)
                } else {
                    q.bind(u.to_string())
                }
            }
            SqlValue::Float(f) => q.bind(*f),
            SqlValue::Text(s) => q.bind(s.as_str()),
            SqlValue::Bytes(b) => q.bind(b.as_slice()),
        };
    }
    q
}

pub fn bind_mysql<'q>(
    mut q: Query<'q, MySql, MySqlArguments>,
    params: &'q [SqlValue],
) -> Query<'q, MySql, MySqlArguments> {
    for p in params {
        q = match p {
            SqlValue::Null => q.bind(Option::<String>::None),
            SqlValue::Bool(b) => q.bind(*b),
            SqlValue::Int(i) => q.bind(*i),
            SqlValue::UInt(u) => q.bind(*u),
            SqlValue::Float(f) => q.bind(*f),
            SqlValue::Text(s) => q.bind(s.as_str()),
            SqlValue::Bytes(b) => q.bind(b.as_slice()),
        };
    }
    q
}

pub fn bind_postgres<'q>(
    mut q: Query<'q, Postgres, PgArguments>,
    params: &'q [SqlValue],
) -> Query<'q, Postgres, PgArguments> {
    for p in params {
        q = match p {
            SqlValue::Null => q.bind(Option::<String>::None),
            SqlValue::Bool(b) => q.bind(*b),
            SqlValue::Int(i) => q.bind(*i),
            SqlValue::UInt(u) => q.bind(*u as i64),
            SqlValue::Float(f) => q.bind(*f),
            SqlValue::Text(s) => q.bind(s.as_str()),
            SqlValue::Bytes(b) => q.bind(b.as_slice()),
        };
    }
    q
}

// ============================================================================
// Row Decoding per Backend
// ============================================================================

pub fn decode_sqlite_row(row: &SqliteRow) -> SqlRowData {
    let cols = row.columns();
    let mut out = Vec::with_capacity(cols.len());
    for (idx, col) in cols.iter().enumerate() {
        let name = col.name().to_string();
        let val = decode_sqlite_cell(row, idx, col.type_info().name());
        out.push((name, val));
    }
    SqlRowData { columns: out }
}

#[inline]
fn ascii_upper_stack<'a>(src: &str, buf: &'a mut [u8; 32]) -> Option<&'a str> {
    let bytes = src.as_bytes();
    if bytes.len() > buf.len() || !bytes.is_ascii() {
        return None;
    }
    for (dst, &b) in buf.iter_mut().zip(bytes.iter()) {
        *dst = b.to_ascii_uppercase();
    }
    core::str::from_utf8(&buf[..bytes.len()]).ok()
}

fn decode_sqlite_cell(row: &SqliteRow, idx: usize, declared_type: &str) -> SqlValue {
    let Ok(raw) = row.try_get_raw(idx) else {
        return SqlValue::Null;
    };
    if raw.is_null() {
        return SqlValue::Null;
    }
    let ti = raw.type_info();
    let runtime_type = ti.name();

    match runtime_type {
        "NULL" => SqlValue::Null,
        "BOOLEAN" => row
            .try_get::<bool, _>(idx)
            .map(SqlValue::Bool)
            .unwrap_or(SqlValue::Null),
        "INTEGER" | "INT" | "INT4" | "INT8" | "BIGINT" => {
            if let Ok(v) = row.try_get::<i64, _>(idx) {
                if declared_type.eq_ignore_ascii_case("BOOLEAN")
                    || declared_type.eq_ignore_ascii_case("BOOL")
                {
                    SqlValue::Bool(v != 0)
                } else {
                    SqlValue::Int(v)
                }
            } else {
                SqlValue::Null
            }
        }
        "REAL" | "DOUBLE" | "FLOAT" => row
            .try_get::<f64, _>(idx)
            .map(SqlValue::Float)
            .unwrap_or(SqlValue::Null),
        "TEXT" | "VARCHAR" | "CHAR" | "CLOB" => row
            .try_get::<String, _>(idx)
            .map(SqlValue::Text)
            .unwrap_or(SqlValue::Null),
        "BLOB" => row
            .try_get::<Vec<u8>, _>(idx)
            .map(SqlValue::Bytes)
            .unwrap_or(SqlValue::Null),
        _ => {
            if let Ok(s) = row.try_get::<String, _>(idx) {
                SqlValue::Text(s)
            } else if let Ok(i) = row.try_get::<i64, _>(idx) {
                SqlValue::Int(i)
            } else if let Ok(f) = row.try_get::<f64, _>(idx) {
                SqlValue::Float(f)
            } else if let Ok(b) = row.try_get::<Vec<u8>, _>(idx) {
                SqlValue::Bytes(b)
            } else {
                SqlValue::Null
            }
        }
    }
}

pub fn decode_mysql_row(row: &MySqlRow) -> SqlRowData {
    let cols = row.columns();
    let mut out = Vec::with_capacity(cols.len());
    for (idx, col) in cols.iter().enumerate() {
        let name = col.name().to_string();
        let val = decode_mysql_cell(row, idx, col.type_info().name());
        out.push((name, val));
    }
    SqlRowData { columns: out }
}

fn decode_mysql_cell(row: &MySqlRow, idx: usize, type_name: &str) -> SqlValue {
    let Ok(raw) = row.try_get_raw(idx) else {
        return SqlValue::Null;
    };
    if raw.is_null() {
        return SqlValue::Null;
    }
    let mut stack_buf = [0u8; 32];
    let owned_upper;
    let upper = match ascii_upper_stack(type_name, &mut stack_buf) {
        Some(s) => s,
        None => {
            owned_upper = type_name.to_ascii_uppercase();
            owned_upper.as_str()
        }
    };
    match upper {
        "BOOLEAN" | "BOOL" => row
            .try_get::<bool, _>(idx)
            .map(SqlValue::Bool)
            .unwrap_or(SqlValue::Null),
        "TINYINT" | "SMALLINT" | "MEDIUMINT" | "INT" | "INTEGER" | "BIGINT" => row
            .try_get::<i64, _>(idx)
            .map(SqlValue::Int)
            .unwrap_or(SqlValue::Null),
        "TINYINT UNSIGNED"
        | "SMALLINT UNSIGNED"
        | "MEDIUMINT UNSIGNED"
        | "INT UNSIGNED"
        | "BIGINT UNSIGNED" => row
            .try_get::<u64, _>(idx)
            .map(SqlValue::UInt)
            .unwrap_or(SqlValue::Null),
        "FLOAT" => row
            .try_get::<f32, _>(idx)
            .map(|v| SqlValue::Float(v as f64))
            .unwrap_or(SqlValue::Null),
        "DOUBLE" | "REAL" => row
            .try_get::<f64, _>(idx)
            .map(SqlValue::Float)
            .unwrap_or(SqlValue::Null),
        "DATE" => row
            .try_get::<NaiveDate, _>(idx)
            .map(|d| SqlValue::Text(d.to_string()))
            .unwrap_or(SqlValue::Null),
        "TIME" => row
            .try_get::<NaiveTime, _>(idx)
            .map(|t| SqlValue::Text(t.to_string()))
            .unwrap_or(SqlValue::Null),
        "DATETIME" => row
            .try_get::<NaiveDateTime, _>(idx)
            .map(|dt| SqlValue::Text(dt.format("%Y-%m-%d %H:%M:%S").to_string()))
            .unwrap_or(SqlValue::Null),
        "TIMESTAMP" => row
            .try_get::<DateTime<Utc>, _>(idx)
            .map(|dt| SqlValue::Text(dt.to_rfc3339()))
            .unwrap_or(SqlValue::Null),
        "JSON" => row
            .try_get::<Value, _>(idx)
            .map(|v| SqlValue::Text(v.to_string()))
            .unwrap_or(SqlValue::Null),
        "BINARY" | "VARBINARY" | "TINYBLOB" | "BLOB" | "MEDIUMBLOB" | "LONGBLOB" | "BIT" => row
            .try_get::<Vec<u8>, _>(idx)
            .map(SqlValue::Bytes)
            .unwrap_or(SqlValue::Null),
        "CHAR" | "VARCHAR" | "TINYTEXT" | "TEXT" | "MEDIUMTEXT" | "LONGTEXT" | "ENUM" | "SET" => {
            row.try_get::<String, _>(idx)
                .map(SqlValue::Text)
                .unwrap_or(SqlValue::Null)
        }
        _ => {
            if let Ok(s) = row.try_get::<String, _>(idx) {
                SqlValue::Text(s)
            } else if let Ok(i) = row.try_get::<i64, _>(idx) {
                SqlValue::Int(i)
            } else if let Ok(f) = row.try_get::<f64, _>(idx) {
                SqlValue::Float(f)
            } else if let Ok(b) = row.try_get::<Vec<u8>, _>(idx) {
                SqlValue::Bytes(b)
            } else {
                SqlValue::Null
            }
        }
    }
}

pub fn decode_postgres_row(row: &PgRow) -> SqlRowData {
    let cols = row.columns();
    let mut out = Vec::with_capacity(cols.len());
    for (idx, col) in cols.iter().enumerate() {
        let name = col.name().to_string();
        let val = decode_postgres_cell(row, idx, col.type_info().name());
        out.push((name, val));
    }
    SqlRowData { columns: out }
}

fn decode_postgres_cell(row: &PgRow, idx: usize, type_name: &str) -> SqlValue {
    let Ok(raw) = row.try_get_raw(idx) else {
        return SqlValue::Null;
    };
    if raw.is_null() {
        return SqlValue::Null;
    }
    let mut stack_buf = [0u8; 32];
    let owned_upper;
    let upper = match ascii_upper_stack(type_name, &mut stack_buf) {
        Some(s) => s,
        None => {
            owned_upper = type_name.to_ascii_uppercase();
            owned_upper.as_str()
        }
    };
    match upper {
        "BOOL" => row
            .try_get::<bool, _>(idx)
            .map(SqlValue::Bool)
            .unwrap_or(SqlValue::Null),
        "INT2" => row
            .try_get::<i16, _>(idx)
            .map(|v| SqlValue::Int(v as i64))
            .unwrap_or(SqlValue::Null),
        "INT4" => row
            .try_get::<i32, _>(idx)
            .map(|v| SqlValue::Int(v as i64))
            .unwrap_or(SqlValue::Null),
        "INT8" => row
            .try_get::<i64, _>(idx)
            .map(SqlValue::Int)
            .unwrap_or(SqlValue::Null),
        "FLOAT4" => row
            .try_get::<f32, _>(idx)
            .map(|v| SqlValue::Float(v as f64))
            .unwrap_or(SqlValue::Null),
        "FLOAT8" => row
            .try_get::<f64, _>(idx)
            .map(SqlValue::Float)
            .unwrap_or(SqlValue::Null),
        "BYTEA" => row
            .try_get::<Vec<u8>, _>(idx)
            .map(SqlValue::Bytes)
            .unwrap_or(SqlValue::Null),
        "JSON" | "JSONB" => row
            .try_get::<Value, _>(idx)
            .map(|v| SqlValue::Text(v.to_string()))
            .unwrap_or(SqlValue::Null),
        "DATE" => row
            .try_get::<NaiveDate, _>(idx)
            .map(|d| SqlValue::Text(d.to_string()))
            .unwrap_or(SqlValue::Null),
        "TIME" => row
            .try_get::<NaiveTime, _>(idx)
            .map(|t| SqlValue::Text(t.to_string()))
            .unwrap_or(SqlValue::Null),
        "TIMESTAMP" => row
            .try_get::<NaiveDateTime, _>(idx)
            .map(|dt| SqlValue::Text(dt.format("%Y-%m-%d %H:%M:%S").to_string()))
            .unwrap_or(SqlValue::Null),
        "TIMESTAMPTZ" => row
            .try_get::<DateTime<Utc>, _>(idx)
            .map(|dt| SqlValue::Text(dt.to_rfc3339()))
            .unwrap_or(SqlValue::Null),
        "TEXT" | "VARCHAR" | "CHAR" | "BPCHAR" | "NAME" | "CITEXT" | "UNKNOWN" => row
            .try_get::<String, _>(idx)
            .map(SqlValue::Text)
            .unwrap_or(SqlValue::Null),
        _ => {
            if let Ok(s) = row.try_get::<String, _>(idx) {
                SqlValue::Text(s)
            } else if let Ok(i) = row.try_get::<i64, _>(idx) {
                SqlValue::Int(i)
            } else if let Ok(f) = row.try_get::<f64, _>(idx) {
                SqlValue::Float(f)
            } else if let Ok(b) = row.try_get::<Vec<u8>, _>(idx) {
                SqlValue::Bytes(b)
            } else {
                SqlValue::Null
            }
        }
    }
}
