//! Table DDL ABI structs (`FieldInfoAbi` / `TableAlterAbi`), field type mappings, and SQL builders.

use core::ffi::{c_char, CStr};
use core::ptr;

use edk::abi::Bool;

/// Exact packed Easy Language ABI layout of DataType 0 (`字段信息类型` / `field_info`).
/// Matches `easycl`'s 1-byte packed `<{ ... }>` struct ABI on both x86 (40B) and x64 (60B).
#[repr(C, packed)]
#[derive(Copy, Clone)]
pub struct FieldInfoAbi {
    pub kind: i32,
    pub field_name: *const c_char,
    pub field_type: i32,
    pub allow_null: Bool,
    pub field_default: *const c_char,
    pub increment: Bool,
    pub type_append: i32,
    pub content_append: *const c_char,
    pub primary_key: *const c_char,
    pub index: *const c_char,
}

/// Exact packed Easy Language ABI layout of DataType 1 (`表更改信息类型` / `table_alter`).
#[repr(C, packed)]
#[derive(Copy, Clone)]
pub struct TableAlterAbi {
    pub field_name: *const c_char,
    pub field_info: *const c_char,
    pub index: *const c_char,
    pub primary: *const c_char,
}

#[derive(Clone, Debug)]
pub struct FieldSpec {
    pub kind: i32,
    pub field_name: String,
    pub field_type: i32,
    pub allow_null: bool,
    pub field_default: String,
    pub increment: bool,
    pub type_append: i32,
    pub content_append: String,
    pub primary_key: String,
    pub index: String,
}

#[derive(Clone, Debug)]
pub struct TableAlterSpec {
    pub field_name: String,
    pub field_info: String,
    pub index: String,
    pub primary: String,
}

pub(super) unsafe fn cstr_to_string(p: *const c_char) -> String {
    if p.is_null() {
        String::new()
    } else {
        CStr::from_ptr(p).to_string_lossy().into_owned()
    }
}

pub(super) unsafe fn read_field_spec(ptr: *const FieldInfoAbi) -> Option<FieldSpec> {
    if ptr.is_null() {
        return None;
    }
    let raw = ptr::read_unaligned(ptr);
    Some(FieldSpec {
        kind: raw.kind,
        field_name: cstr_to_string(raw.field_name),
        field_type: raw.field_type,
        allow_null: raw.allow_null != 0,
        field_default: cstr_to_string(raw.field_default),
        increment: raw.increment != 0,
        type_append: raw.type_append,
        content_append: cstr_to_string(raw.content_append),
        primary_key: cstr_to_string(raw.primary_key),
        index: cstr_to_string(raw.index),
    })
}

pub(super) unsafe fn read_table_alter_spec(ptr: *const TableAlterAbi) -> Option<TableAlterSpec> {
    if ptr.is_null() {
        return None;
    }
    let raw = ptr::read_unaligned(ptr);
    Some(TableAlterSpec {
        field_name: cstr_to_string(raw.field_name),
        field_info: cstr_to_string(raw.field_info),
        index: cstr_to_string(raw.index),
        primary: cstr_to_string(raw.primary),
    })
}

/// Maps Easy Language MySQL field type constant to SQL type name (`field_type_text`).
pub fn field_type_text(code: i32) -> Option<&'static str> {
    match code {
        0 => Some("decimal"),
        101 => Some("tinyint"),
        102 => Some("bool"),
        2 => Some("smallint"),
        3 => Some("int"),
        4 => Some("float"),
        5 => Some("double"),
        7 => Some("timestamp"),
        8 => Some("bigint"),
        9 => Some("mediumint"),
        10 => Some("date"),
        11 => Some("time"),
        12 => Some("datetime"),
        13 => Some("year"),
        25201 => Some("tinyblob"),
        25202 => Some("tinytext"),
        25203 => Some("text"),
        25204 => Some("blob"),
        25205 => Some("mediumblob"),
        25206 => Some("mediumtext"),
        25207 => Some("longblob"),
        25208 => Some("longtext"),
        253 => Some("varchar"),
        25401 => Some("enum"),
        25402 => Some("set"),
        25403 => Some("char"),
        _ => None,
    }
}

/// Maps MySQL wire `enum_field_types` to Easy Language constant (`MysqlTypeToCustomType`).
pub fn mysql_type_to_custom_type(col_type: u8) -> i32 {
    match col_type {
        0 | 246 => 0,     // DECIMAL / NEWDECIMAL
        1 => 101,         // TINY
        2 => 2,           // SHORT
        3 => 3,           // LONG
        4 => 4,           // FLOAT
        5 => 5,           // DOUBLE
        7 | 17 => 7,      // TIMESTAMP / TIMESTAMP2
        8 => 8,           // LONGLONG
        9 => 9,           // INT24
        10 | 14 => 10,    // DATE / NEWDATE
        11 | 19 => 11,    // TIME / TIME2
        12 | 18 => 12,    // DATETIME / DATETIME2
        13 => 13,         // YEAR
        247 => 25401,     // ENUM
        248 => 25402,     // SET
        249 => 25201,     // TINY_BLOB
        250 => 25205,     // MEDIUM_BLOB
        251 => 25207,     // LONG_BLOB
        252 => 25204,     // BLOB
        253 | 15 => 253,  // VAR_STRING / VARCHAR
        254 => 25403,     // STRING
        _ => 6,
    }
}

fn check_field_type_flag(type_name: &str, flag: i32) -> bool {
    const NUMERIC: &[&str] = &[
        "tinyint",
        "smallint",
        "mediumint",
        "int",
        "bigint",
        "real",
        "double",
        "float",
        "decimal",
        "numeric",
    ];
    match flag {
        16 => type_name.eq_ignore_ascii_case("enum") || type_name.eq_ignore_ascii_case("set"),
        8 => type_name.eq_ignore_ascii_case("char") || type_name.eq_ignore_ascii_case("varchar"),
        1 => {
            NUMERIC.iter().any(|t| type_name.eq_ignore_ascii_case(t))
                || type_name.eq_ignore_ascii_case("char")
                || type_name.eq_ignore_ascii_case("varchar")
        }
        2 | 4 => NUMERIC.iter().any(|t| type_name.eq_ignore_ascii_case(t)),
        _ => false,
    }
}

pub fn build_table_fields_sql(specs: &[FieldSpec]) -> Option<String> {
    let mut clauses: Vec<String> = Vec::new();
    let mut has_auto_inc = false;

    for spec in specs {
        if spec.kind == 2 {
            // #字段附加类型
            if !spec.primary_key.is_empty() {
                clauses.push(format!("PRIMARY KEY ({})", spec.primary_key));
            }
            if !spec.index.is_empty() {
                if spec.content_append.is_empty() {
                    clauses.push(format!("INDEX ({})", spec.index));
                } else {
                    clauses.push(format!("INDEX {} ({})", spec.content_append, spec.index));
                }
            }
        } else {
            // #字段基本类型 (1)
            let type_name = field_type_text(spec.field_type)?;
            let mut col = format!("{} {}", spec.field_name, type_name);

            if check_field_type_flag(type_name, 16) {
                col.push('(');
                col.push_str(&spec.content_append);
                col.push(')');
            } else if check_field_type_flag(type_name, 1)
                && (spec.type_append & 1) != 0
                && !spec.content_append.is_empty()
            {
                col.push('(');
                col.push_str(&spec.content_append);
                col.push(')');
            }

            if check_field_type_flag(type_name, 2) && (spec.type_append & 2) != 0 {
                col.push_str(" UNSIGNED");
            }
            if check_field_type_flag(type_name, 4) && (spec.type_append & 4) != 0 {
                col.push_str(" ZEROFILL");
            }
            if check_field_type_flag(type_name, 8) && (spec.type_append & 8) != 0 {
                col.push_str(" BINARY");
            }
            if !spec.allow_null {
                col.push_str(" NOT NULL");
            }
            if !has_auto_inc && spec.increment && !check_field_type_flag(type_name, 16) {
                col.push_str(" AUTO_INCREMENT");
                has_auto_inc = true;
            }
            if !spec.field_default.is_empty() {
                col.push_str(&format!(" DEFAULT '{}'", spec.field_default));
            }
            clauses.push(col);
        }
    }

    Some(clauses.join(", "))
}

pub fn build_change_table_sql(
    table: &str,
    alter: &TableAlterSpec,
    field: Option<&FieldSpec>,
    alter_type: i32,
) -> Option<String> {
    match alter_type {
        1 => {
            // #增加字段
            let mut f = field?.clone();
            f.kind = 1;
            let col_def = build_table_fields_sql(&[f])?;
            Some(format!("ALTER TABLE {table} ADD {col_def}"))
        }
        2 => {
            // #修改字段
            let mut f = field?.clone();
            f.kind = 1;
            let col_def = build_table_fields_sql(&[f])?;
            Some(format!(
                "ALTER TABLE {table} CHANGE {} {col_def}",
                alter.field_name
            ))
        }
        3 => Some(format!("ALTER TABLE {table} DROP {}", alter.field_name)),
        4 => Some(format!(
            "ALTER TABLE {table} ADD INDEX {} ({})",
            alter.index, alter.field_info
        )),
        5 => Some(format!("ALTER TABLE {table} DROP INDEX {}", alter.index)),
        6 => {
            if alter.primary.is_empty() {
                None
            } else {
                Some(format!(
                    "ALTER TABLE {table} ADD PRIMARY KEY ({})",
                    alter.primary
                ))
            }
        }
        7 => Some(format!("ALTER TABLE {table} DROP PRIMARY KEY")),
        _ => None,
    }
}
