//! 静态反射（`ReflectStructDesc` / `ReflectStructArg`）与 `@数据表` 声明式 ORM 映射引擎：
//! - 启动期 `_数据库实体注册` 收集全部 `@数据表` 结构体元数据，驱动 `自动迁移()`
//! - 按方言（SQLite / MySQL / PostgreSQL）生成 `CREATE TABLE IF NOT EXISTS ...` DDL
//! - 零样板 `插入结构`（跳过为 0 的 `@自增` 列并回填新 ID）、`更新结构`（强制 `@主键` WHERE 防全表误更新）、
//!   `查询到结构`、`查询到结构数组`（自动分配一维结构体数组并用 `desc.new_fn()` 构造每行）。

use core::ffi::{c_char, c_void, CStr};
use core::mem::size_of;
use core::ptr;
use std::sync::{OnceLock, RwLock};

use edk::abi::{reflect_type, Bool};
use edk::reflect::{AttrHookRegRef, FieldDescRef, StructArgRef, StructDescRef};

use crate::dialect::{quote_ident, Dialect};
use crate::pool::SqlPoolInner;
use crate::value::{parse_params_json, SqlRowData, SqlValue};

/// 实体列元数据快照。
#[derive(Clone, Debug)]
pub struct ColumnSchema {
    pub field_name: String,
    pub json_name: String,
    pub col_name: String,
    pub type_kind: u8,
    pub offset: usize,
    pub elem_size: usize,
    pub is_pk: bool,
    pub is_autoinc: bool,
    pub is_notnull: bool,
    pub is_unique: bool,
    pub is_ignored: bool,
    pub is_array: bool,
}

impl ColumnSchema {
    #[inline]
    pub fn is_mapped(&self) -> bool {
        !self.is_ignored
            && !self.is_array
            && self.type_kind != reflect_type::VOID
            && self.type_kind != reflect_type::STRUCT
    }
}

/// 实体数据表元数据快照（由 `ReflectStructDesc` 提取，线程安全且无悬垂指针风险）。
#[derive(Clone, Debug)]
pub struct EntitySchema {
    pub type_id: u32,
    pub struct_name: String,
    pub table_name: String,
    pub columns: Vec<ColumnSchema>,
}

static ENTITY_REGISTRY: OnceLock<RwLock<Vec<EntitySchema>>> = OnceLock::new();

fn registry() -> &'static RwLock<Vec<EntitySchema>> {
    ENTITY_REGISTRY.get_or_init(|| RwLock::new(Vec::new()))
}

/// 测试辅助：清空全局实体注册表。
#[cfg(test)]
pub fn clear_entity_registry_for_test() {
    if let Ok(mut g) = registry().write() {
        g.clear();
    }
}

/// 获取当前已通过 `_数据库实体注册` 注册的全部数据表实体快照。
pub fn registered_entities() -> Vec<EntitySchema> {
    registry()
        .read()
        .map(|g| g.clone())
        .unwrap_or_default()
}

fn field_attr_bool(f: &FieldDescRef<'_>, cn: &str, alias: &str) -> bool {
    f.attr_bool(cn)
        .or_else(|| f.attr_bool(alias))
        .unwrap_or(false)
}

fn field_attr_str<'a>(f: &FieldDescRef<'a>, cn: &str, alias: &str) -> Option<&'a str> {
    f.attr(cn)
        .filter(|s| !s.trim().is_empty())
        .or_else(|| f.attr(alias).filter(|s| !s.trim().is_empty()))
}

/// 从 `ReflectStructDesc` 提取表名与列元数据。
pub fn extract_entity_schema(
    desc: StructDescRef<'_>,
    table_override: Option<&str>,
) -> Result<EntitySchema, String> {
    let struct_name = desc.name().trim().to_string();
    let table_name = table_override
        .map(str::trim)
        .filter(|s| !s.is_empty())
        .or_else(|| desc.attr("数据表").map(str::trim).filter(|s| !s.is_empty()))
        .or_else(|| {
            desc.attr("sql_table")
                .map(str::trim)
                .filter(|s| !s.is_empty())
        })
        .or_else(|| {
            if struct_name.is_empty() {
                None
            } else {
                Some(struct_name.as_str())
            }
        })
        .ok_or_else(|| "无法确定结构体对应的数据表名".to_string())?
        .to_string();

    let mut columns = Vec::with_capacity(desc.field_count());
    for f in desc.fields() {
        let field_name = f.name().trim().to_string();
        let json_name = f.json_name().trim().to_string();
        let col_name = field_attr_str(&f, "列名", "sql_column")
            .map(str::trim)
            .filter(|s| !s.is_empty())
            .unwrap_or(&field_name)
            .to_string();

        let is_autoinc = field_attr_bool(&f, "自增", "sql_autoinc");
        let is_pk = field_attr_bool(&f, "主键", "sql_pk");
        let is_notnull = field_attr_bool(&f, "非空", "sql_notnull");
        let is_unique = field_attr_bool(&f, "唯一", "sql_unique");
        let is_ignored = field_attr_bool(&f, "忽略列", "sql_ignore");

        columns.push(ColumnSchema {
            field_name,
            json_name,
            col_name,
            type_kind: f.type_kind(),
            offset: f.offset(),
            elem_size: f.elem_size(),
            is_pk,
            is_autoinc,
            is_notnull,
            is_unique,
            is_ignored,
            is_array: f.is_array(),
        });
    }

    Ok(EntitySchema {
        type_id: desc.type_id(),
        struct_name,
        table_name,
        columns,
    })
}

/// 由隐藏命令 `_数据库实体注册`（槽位 34）在程序启动期调用，登记 `@数据表` 实体。
pub fn register_entity_from_hook(reg: AttrHookRegRef<'_>) -> bool {
    let Some(desc) = reg.target_struct() else {
        return false;
    };
    let explicit_table = {
        let v = reg.attr_value().trim();
        if v.is_empty() {
            None
        } else {
            Some(v)
        }
    };
    let Ok(entity) = extract_entity_schema(desc, explicit_table) else {
        return false;
    };
    if let Ok(mut list) = registry().write() {
        if let Some(existing) = list.iter_mut().find(|e| {
            (entity.type_id != 0 && e.type_id == entity.type_id)
                || e.table_name.eq_ignore_ascii_case(&entity.table_name)
        }) {
            *existing = entity;
        } else {
            list.push(entity);
        }
        true
    } else {
        false
    }
}

/// 生成按方言适配的 `CREATE TABLE IF NOT EXISTS ...` 建表 DDL。
pub fn build_create_table_ddl(entity: &EntitySchema, dialect: Dialect) -> Result<String, String> {
    let mapped: Vec<&ColumnSchema> = entity.columns.iter().filter(|c| c.is_mapped()).collect();
    if mapped.is_empty() {
        return Err(format!(
            "数据表 \"{}\" 的结构体没有任何可映射列",
            entity.table_name
        ));
    }

    let tbl = quote_ident(dialect, &entity.table_name)?;

    // 收集主键列：若显式标注 @主键 则取全部 @主键；否则若有 @自增 则以其作为主键。
    let mut pk_cols: Vec<&ColumnSchema> = mapped.iter().copied().filter(|c| c.is_pk).collect();
    if pk_cols.is_empty() {
        pk_cols = mapped.iter().copied().filter(|c| c.is_autoinc).collect();
    }
    let composite_pk = pk_cols.len() > 1;

    let mut defs = Vec::with_capacity(mapped.len() + 1);
    for col in &mapped {
        let qcol = quote_ident(dialect, &col.col_name)?;
        let is_single_pk = !composite_pk && pk_cols.len() == 1 && pk_cols[0].col_name == col.col_name;

        let mut parts: Vec<String> = Vec::new();
        parts.push(qcol);

        match dialect {
            Dialect::Sqlite => {
                if col.is_autoinc && is_integer_type(col.type_kind) && !composite_pk {
                    parts.push("INTEGER PRIMARY KEY AUTOINCREMENT".to_string());
                } else {
                    parts.push(sqlite_col_type(col.type_kind).to_string());
                    if is_single_pk {
                        parts.push("PRIMARY KEY".to_string());
                    }
                }
                if col.is_notnull && !(col.is_autoinc && !composite_pk) {
                    parts.push("NOT NULL".to_string());
                }
                if col.is_unique && !is_single_pk {
                    parts.push("UNIQUE".to_string());
                }
            }
            Dialect::MySql => {
                parts.push(mysql_col_type(col).to_string());
                if col.is_notnull || is_single_pk || col.is_autoinc {
                    parts.push("NOT NULL".to_string());
                }
                if col.is_autoinc && is_integer_type(col.type_kind) {
                    parts.push("AUTO_INCREMENT".to_string());
                }
                if is_single_pk {
                    parts.push("PRIMARY KEY".to_string());
                } else if col.is_unique {
                    parts.push("UNIQUE".to_string());
                }
            }
            Dialect::Postgres => {
                if col.is_autoinc && is_integer_type(col.type_kind) {
                    let serial = match col.type_kind {
                        reflect_type::INT64
                        | reflect_type::UINT64
                        | reflect_type::INT_PTR
                        | reflect_type::UINT_PTR => "BIGSERIAL",
                        _ => "SERIAL",
                    };
                    parts.push(serial.to_string());
                } else {
                    parts.push(postgres_col_type(col.type_kind).to_string());
                }
                if is_single_pk {
                    parts.push("PRIMARY KEY".to_string());
                }
                if col.is_notnull && !is_single_pk {
                    parts.push("NOT NULL".to_string());
                }
                if col.is_unique && !is_single_pk {
                    parts.push("UNIQUE".to_string());
                }
            }
        }
        defs.push(parts.join(" "));
    }

    if composite_pk {
        let pk_list: Result<Vec<String>, String> = pk_cols
            .iter()
            .map(|c| quote_ident(dialect, &c.col_name))
            .collect();
        defs.push(format!("PRIMARY KEY ({})", pk_list?.join(", ")));
    }

    let suffix = match dialect {
        Dialect::MySql => " ENGINE=InnoDB DEFAULT CHARSET=utf8mb4",
        Dialect::Sqlite | Dialect::Postgres => "",
    };

    Ok(format!(
        "CREATE TABLE IF NOT EXISTS {tbl} ({}){suffix}",
        defs.join(", ")
    ))
}

fn is_integer_type(kind: u8) -> bool {
    matches!(
        kind,
        reflect_type::BYTE
            | reflect_type::SHORT
            | reflect_type::UINT16
            | reflect_type::INT
            | reflect_type::UINT32
            | reflect_type::INT64
            | reflect_type::UINT64
            | reflect_type::INT_PTR
            | reflect_type::UINT_PTR
    )
}

fn sqlite_col_type(kind: u8) -> &'static str {
    match kind {
        reflect_type::BYTE
        | reflect_type::SHORT
        | reflect_type::UINT16
        | reflect_type::INT
        | reflect_type::UINT32
        | reflect_type::INT64
        | reflect_type::UINT64
        | reflect_type::INT_PTR
        | reflect_type::UINT_PTR => "INTEGER",
        reflect_type::FLOAT | reflect_type::DOUBLE | reflect_type::DATE_TIME => "REAL",
        reflect_type::BOOL => "BOOLEAN",
        reflect_type::BIN => "BLOB",
        _ => "TEXT",
    }
}

fn mysql_col_type(col: &ColumnSchema) -> &'static str {
    match col.type_kind {
        reflect_type::BYTE => "TINYINT UNSIGNED",
        reflect_type::SHORT => "SMALLINT",
        reflect_type::UINT16 => "SMALLINT UNSIGNED",
        reflect_type::INT => "INT",
        reflect_type::UINT32 => "INT UNSIGNED",
        reflect_type::INT64 | reflect_type::INT_PTR => "BIGINT",
        reflect_type::UINT64 | reflect_type::UINT_PTR => "BIGINT UNSIGNED",
        reflect_type::FLOAT => "FLOAT",
        reflect_type::DOUBLE | reflect_type::DATE_TIME => "DOUBLE",
        reflect_type::BOOL => "BOOLEAN",
        reflect_type::BIN => "LONGBLOB",
        reflect_type::JSON => "JSON",
        _ => {
            if col.is_pk || col.is_unique {
                "VARCHAR(255)"
            } else {
                "TEXT"
            }
        }
    }
}

fn postgres_col_type(kind: u8) -> &'static str {
    match kind {
        reflect_type::BYTE | reflect_type::SHORT => "SMALLINT",
        reflect_type::UINT16 | reflect_type::INT => "INTEGER",
        reflect_type::UINT32
        | reflect_type::INT64
        | reflect_type::UINT64
        | reflect_type::INT_PTR
        | reflect_type::UINT_PTR => "BIGINT",
        reflect_type::FLOAT => "REAL",
        reflect_type::DOUBLE | reflect_type::DATE_TIME => "DOUBLE PRECISION",
        reflect_type::BOOL => "BOOLEAN",
        reflect_type::BIN => "BYTEA",
        reflect_type::JSON => "JSONB",
        _ => "TEXT",
    }
}

// ============================================================================
// Low-Level Struct Memory Read / Write (Aligned with easycl packed layout)
// ============================================================================

/// 读取结构体中单个标量/文本/字节集字段的值。
///
/// # Safety
/// `base` 必须指向符合 `ReflectStructDesc` 布局的有效结构体内存。
unsafe fn read_field_value(base: *const u8, col: &ColumnSchema) -> SqlValue {
    let fp = base.add(col.offset);
    match col.type_kind {
        reflect_type::BYTE => {
            let v = if col.elem_size == 1 {
                *fp
            } else {
                (ptr::read_unaligned(fp as *const u32) & 0xFF) as u8
            };
            SqlValue::Int(v as i64)
        }
        reflect_type::SHORT => {
            let v = if col.elem_size == 2 {
                ptr::read_unaligned(fp as *const i16)
            } else {
                ptr::read_unaligned(fp as *const i32) as i16
            };
            SqlValue::Int(v as i64)
        }
        reflect_type::UINT16 => {
            let v = if col.elem_size == 2 {
                ptr::read_unaligned(fp as *const u16)
            } else {
                (ptr::read_unaligned(fp as *const u32) & 0xFFFF) as u16
            };
            SqlValue::UInt(v as u64)
        }
        reflect_type::INT => SqlValue::Int(ptr::read_unaligned(fp as *const i32) as i64),
        reflect_type::UINT32 => SqlValue::UInt(ptr::read_unaligned(fp as *const u32) as u64),
        reflect_type::INT64 => SqlValue::Int(ptr::read_unaligned(fp as *const i64)),
        reflect_type::UINT64 => SqlValue::UInt(ptr::read_unaligned(fp as *const u64)),
        reflect_type::INT_PTR => SqlValue::Int(ptr::read_unaligned(fp as *const isize) as i64),
        reflect_type::UINT_PTR => SqlValue::UInt(ptr::read_unaligned(fp as *const usize) as u64),
        reflect_type::FLOAT => SqlValue::Float(ptr::read_unaligned(fp as *const f32) as f64),
        reflect_type::DOUBLE | reflect_type::DATE_TIME => {
            SqlValue::Float(ptr::read_unaligned(fp as *const f64))
        }
        reflect_type::BOOL => SqlValue::Bool(ptr::read_unaligned(fp as *const Bool) != 0),
        reflect_type::TEXT => {
            let tp = ptr::read_unaligned(fp as *const *const c_char);
            if tp.is_null() {
                SqlValue::Text(String::new())
            } else {
                SqlValue::Text(CStr::from_ptr(tp).to_string_lossy().into_owned())
            }
        }
        reflect_type::BIN => {
            let bp = ptr::read_unaligned(fp as *const *const u8);
            let slice = edk::marshal::bin_to_slice(bp);
            SqlValue::Bytes(slice.to_vec())
        }
        reflect_type::JSON => {
            let box_ptr = ptr::read_unaligned(fp as *const *const c_void);
            if !box_ptr.is_null() {
                if let Some(jvt) = edk::host::json_vtable().as_ref() {
                    let h = ptr::read_unaligned(box_ptr as *const *const edk::abi::JsonHandle);
                    if !h.is_null() {
                        let mut buf = Vec::<u8>::new();
                        unsafe extern "C" fn sink(
                            data: *const c_char,
                            len: usize,
                            user: *mut c_void,
                        ) {
                            if !data.is_null() && !user.is_null() && len > 0 {
                                let out = &mut *(user as *mut Vec<u8>);
                                out.extend_from_slice(core::slice::from_raw_parts(
                                    data as *const u8,
                                    len,
                                ));
                            }
                        }
                        (jvt.stringify)(h, 0, Some(sink), &mut buf as *mut Vec<u8> as *mut c_void);
                        return SqlValue::Text(String::from_utf8_lossy(&buf).into_owned());
                    }
                }
            }
            SqlValue::Null
        }
        _ => SqlValue::Null,
    }
}

/// 将 `SqlValue` 写入结构体对应字段（自动释放旧文本/字节集宿主内存，避免泄漏）。
///
/// # Safety
/// `base` 必须指向符合 `ReflectStructDesc` 布局的可写结构体内存。
unsafe fn write_field_value(base: *mut u8, col: &ColumnSchema, val: &SqlValue) {
    let fp = base.add(col.offset);
    if matches!(val, SqlValue::Null) {
        match col.type_kind {
            reflect_type::BYTE => {
                if col.elem_size == 1 {
                    *fp = 0;
                } else {
                    ptr::write_unaligned(fp as *mut u32, 0);
                }
            }
            reflect_type::SHORT => {
                if col.elem_size == 2 {
                    ptr::write_unaligned(fp as *mut i16, 0);
                } else {
                    ptr::write_unaligned(fp as *mut i32, 0);
                }
            }
            reflect_type::UINT16 => {
                if col.elem_size == 2 {
                    ptr::write_unaligned(fp as *mut u16, 0);
                } else {
                    ptr::write_unaligned(fp as *mut u32, 0);
                }
            }
            reflect_type::INT | reflect_type::UINT32 | reflect_type::BOOL => {
                ptr::write_unaligned(fp as *mut i32, 0);
            }
            reflect_type::INT64 | reflect_type::UINT64 => {
                ptr::write_unaligned(fp as *mut i64, 0);
            }
            reflect_type::INT_PTR | reflect_type::UINT_PTR => {
                ptr::write_unaligned(fp as *mut usize, 0);
            }
            reflect_type::FLOAT => ptr::write_unaligned(fp as *mut f32, 0.0),
            reflect_type::DOUBLE | reflect_type::DATE_TIME => {
                ptr::write_unaligned(fp as *mut f64, 0.0);
            }
            reflect_type::TEXT | reflect_type::BIN => {
                let old = ptr::read_unaligned(fp as *const *mut c_void);
                if !old.is_null() {
                    edk::host::free(old);
                }
                ptr::write_unaligned(fp as *mut *mut c_void, ptr::null_mut());
            }
            _ => {}
        }
        return;
    }

    match col.type_kind {
        reflect_type::BYTE => {
            if let Some(v) = val.as_i64() {
                if col.elem_size == 1 {
                    *fp = v as u8;
                } else {
                    ptr::write_unaligned(fp as *mut u32, (v as u8) as u32);
                }
            }
        }
        reflect_type::SHORT => {
            if let Some(v) = val.as_i64() {
                if col.elem_size == 2 {
                    ptr::write_unaligned(fp as *mut i16, v as i16);
                } else {
                    ptr::write_unaligned(fp as *mut i32, (v as i16) as i32);
                }
            }
        }
        reflect_type::UINT16 => {
            if let Some(v) = val.as_u64() {
                if col.elem_size == 2 {
                    ptr::write_unaligned(fp as *mut u16, v as u16);
                } else {
                    ptr::write_unaligned(fp as *mut u32, (v as u16) as u32);
                }
            }
        }
        reflect_type::INT => {
            if let Some(v) = val.as_i64() {
                ptr::write_unaligned(fp as *mut i32, v as i32);
            }
        }
        reflect_type::UINT32 => {
            if let Some(v) = val.as_u64() {
                ptr::write_unaligned(fp as *mut u32, v as u32);
            }
        }
        reflect_type::INT64 => {
            if let Some(v) = val.as_i64() {
                ptr::write_unaligned(fp as *mut i64, v);
            }
        }
        reflect_type::UINT64 => {
            if let Some(v) = val.as_u64() {
                ptr::write_unaligned(fp as *mut u64, v);
            }
        }
        reflect_type::INT_PTR => {
            if let Some(v) = val.as_i64() {
                ptr::write_unaligned(fp as *mut isize, v as isize);
            }
        }
        reflect_type::UINT_PTR => {
            if let Some(v) = val.as_u64() {
                ptr::write_unaligned(fp as *mut usize, v as usize);
            }
        }
        reflect_type::FLOAT => {
            if let Some(v) = val.as_f64() {
                ptr::write_unaligned(fp as *mut f32, v as f32);
            }
        }
        reflect_type::DOUBLE | reflect_type::DATE_TIME => {
            if let Some(v) = val.as_f64() {
                ptr::write_unaligned(fp as *mut f64, v);
            }
        }
        reflect_type::BOOL => {
            if let Some(v) = val.as_bool() {
                ptr::write_unaligned(fp as *mut Bool, if v { 1 } else { 0 });
            }
        }
        reflect_type::TEXT => {
            let old = ptr::read_unaligned(fp as *const *mut c_void);
            if !old.is_null() {
                edk::host::free(old);
            }
            let s = val.as_text().unwrap_or_default();
            let new_p = edk::host::clone_text(&s);
            ptr::write_unaligned(fp as *mut *mut c_char, new_p);
        }
        reflect_type::BIN => {
            let old = ptr::read_unaligned(fp as *const *mut c_void);
            if !old.is_null() {
                edk::host::free(old);
            }
            let bytes = val.as_bytes().unwrap_or_default();
            let new_p = if bytes.is_empty() {
                ptr::null_mut()
            } else {
                edk::host::clone_bin(&bytes)
            };
            ptr::write_unaligned(fp as *mut *mut u8, new_p);
        }
        reflect_type::JSON => {
            if let Some(jvt) = edk::host::json_vtable().as_ref() {
                let mut box_ptr = ptr::read_unaligned(fp as *const *mut *mut edk::abi::JsonHandle);
                if box_ptr.is_null() {
                    box_ptr = edk::host::alloc(size_of::<*mut edk::abi::JsonHandle>())
                        as *mut *mut edk::abi::JsonHandle;
                    if !box_ptr.is_null() {
                        *box_ptr = ptr::null_mut();
                        ptr::write_unaligned(fp as *mut *mut *mut edk::abi::JsonHandle, box_ptr);
                    }
                }
                if !box_ptr.is_null() {
                    let s = val.as_text().unwrap_or_else(|| "null".to_string());
                    let _ = (jvt.parse)(
                        box_ptr,
                        s.as_ptr() as *const c_char,
                        s.len(),
                        None,
                        ptr::null_mut(),
                    );
                }
            }
        }
        _ => {}
    }
}

/// 将单行查询结果填充到目标结构体内存。
unsafe fn populate_struct_from_row(base: *mut u8, entity: &EntitySchema, row: &SqlRowData) {
    for col in &entity.columns {
        if !col.is_mapped() {
            continue;
        }
        let candidates = [
            col.col_name.as_str(),
            col.field_name.as_str(),
            col.json_name.as_str(),
        ];
        if let Some(val) = row.find_column(&candidates) {
            write_field_value(base, col, val);
        }
    }
}

/// 分配单个结构体实例并写入 `slot`。
unsafe fn alloc_struct_instance(desc: StructDescRef<'_>, slot: *mut *mut c_void) -> *mut c_void {
    if let Some(new_fn) = desc.new_fn() {
        new_fn(slot);
        return ptr::read_unaligned(slot);
    }
    let sz = (desc.byte_size() as usize).max(4);
    let mem = edk::host::alloc(sz);
    if !mem.is_null() {
        ptr::write_bytes(mem as *mut u8, 0, sz);
    }
    ptr::write_unaligned(slot, mem);
    mem
}

/// 释放已有的一维/多维结构体数组变量（逐个调用 `desc.release_fn()` 或宿主释放）。
unsafe fn release_struct_array(desc: StructDescRef<'_>, arr_ptr: *mut u8) {
    if arr_ptr.is_null() {
        return;
    }
    let dims = ptr::read_unaligned(arr_ptr as *const i32);
    if (1..=16).contains(&dims) {
        let mut total = 1usize;
        for d in 0..(dims as usize) {
            let bound = ptr::read_unaligned(arr_ptr.add(4 + d * 4) as *const i32);
            if bound <= 0 {
                total = 0;
                break;
            }
            total = total.saturating_mul(bound as usize);
        }
        let elem_base = arr_ptr.add(4 + (dims as usize) * 4);
        let stride = size_of::<*mut c_void>();
        for i in 0..total {
            let eslot = elem_base.add(i * stride) as *mut *mut c_void;
            if let Some(rel) = desc.release_fn() {
                rel(eslot);
            } else {
                let p = ptr::read_unaligned(eslot);
                if !p.is_null() {
                    edk::host::free(p);
                    ptr::write_unaligned(eslot, ptr::null_mut());
                }
            }
        }
    }
    edk::host::free(arr_ptr as *mut c_void);
}

// ============================================================================
// High-Level ORM Operations Invoked by Pool Commands
// ============================================================================

/// 遍历全部通过 `_数据库实体注册` 注册的 `@数据表` 实体，执行 `CREATE TABLE IF NOT EXISTS`。
pub fn auto_migrate(pool: &SqlPoolInner) -> i32 {
    let Some(dialect) = pool.dialect() else {
        pool.set_last_error("数据库连接池尚未连接，无法执行自动迁移");
        return -1;
    };
    let entities = registered_entities();
    let mut migrated = 0i32;
    for entity in &entities {
        let ddl = match build_create_table_ddl(entity, dialect) {
            Ok(sql) => sql,
            Err(e) => {
                pool.set_last_error(&e);
                return -1;
            }
        };
        if let Err(e) = pool.execute_typed_sync(&ddl, &[]) {
            pool.set_last_error(&format!("自动迁移数据表 \"{}\" 失败: {e}", entity.table_name));
            return -1;
        }
        migrated += 1;
    }
    pool.clear_last_error();
    migrated
}

/// 针对单个结构体显式执行 `CREATE TABLE IF NOT EXISTS`。
pub fn create_table_struct(
    pool: &SqlPoolInner,
    sarg: StructArgRef<'_>,
    table_override: Option<&str>,
) -> bool {
    let Some(dialect) = pool.dialect() else {
        pool.set_last_error("数据库连接池尚未连接，无法建表");
        return false;
    };
    let entity = match extract_entity_schema(sarg.desc(), table_override) {
        Ok(e) => e,
        Err(e) => {
            pool.set_last_error(&e);
            return false;
        }
    };
    let ddl = match build_create_table_ddl(&entity, dialect) {
        Ok(sql) => sql,
        Err(e) => {
            pool.set_last_error(&e);
            return false;
        }
    };
    match pool.execute_typed_sync(&ddl, &[]) {
        Ok(_) => {
            pool.clear_last_error();
            true
        }
        Err(e) => {
            pool.set_last_error(&e);
            false
        }
    }
}

/// 将结构体以参数化 INSERT 插入数据库：跳过 `@忽略列` 与值为 0 的 `@自增` 列，并回填新 ID。
pub fn insert_struct(
    pool: &SqlPoolInner,
    sarg: StructArgRef<'_>,
    table_override: Option<&str>,
) -> i64 {
    if sarg.is_array() {
        pool.set_last_error("插入结构不接受结构体数组，请传入单个结构体");
        return -1;
    }
    let data_ptr = sarg.data_ptr();
    if data_ptr.is_null() {
        pool.set_last_error("插入结构的目标结构体指针为空");
        return -1;
    }
    let Some(dialect) = pool.dialect() else {
        pool.set_last_error("数据库连接池尚未连接");
        return -1;
    };
    let entity = match extract_entity_schema(sarg.desc(), table_override) {
        Ok(e) => e,
        Err(e) => {
            pool.set_last_error(&e);
            return -1;
        }
    };
    let qtbl = match quote_ident(dialect, &entity.table_name) {
        Ok(t) => t,
        Err(e) => {
            pool.set_last_error(&e);
            return -1;
        }
    };

    let base = data_ptr as *mut u8;
    let mut col_names = Vec::new();
    let mut placeholders = Vec::new();
    let mut values = Vec::new();
    let mut skipped_autoinc: Option<&ColumnSchema> = None;

    for col in &entity.columns {
        if !col.is_mapped() {
            continue;
        }
        let val = unsafe { read_field_value(base, col) };
        if col.is_autoinc && val.is_zero_int() {
            skipped_autoinc = Some(col);
            continue;
        }
        let qcol = match quote_ident(dialect, &col.col_name) {
            Ok(c) => c,
            Err(e) => {
                pool.set_last_error(&e);
                return -1;
            }
        };
        col_names.push(qcol);
        placeholders.push("?");
        values.push(val);
    }

    let mut sql = if col_names.is_empty() {
        match dialect {
            Dialect::MySql => format!("INSERT INTO {qtbl} () VALUES ()"),
            Dialect::Sqlite | Dialect::Postgres => format!("INSERT INTO {qtbl} DEFAULT VALUES"),
        }
    } else {
        format!(
            "INSERT INTO {qtbl} ({}) VALUES ({})",
            col_names.join(", "),
            placeholders.join(", ")
        )
    };

    // PostgreSQL 通过 RETURNING 取回自增主键 ID
    if dialect == Dialect::Postgres {
        if let Some(ac) = skipped_autoinc {
            if let Ok(qpk) = quote_ident(dialect, &ac.col_name) {
                sql.push_str(&format!(" RETURNING {qpk}"));
                return match pool.query_one_typed_sync(&sql, &values) {
                    Ok(Some(row)) => {
                        let new_id = row
                            .columns
                            .first()
                            .and_then(|(_, v)| v.as_i64())
                            .unwrap_or(0);
                        if new_id > 0 {
                            pool.set_last_insert_id(new_id);
                            unsafe { write_field_value(base, ac, &SqlValue::Int(new_id)) };
                            new_id
                        } else {
                            1
                        }
                    }
                    Ok(None) => 1,
                    Err(e) => {
                        pool.set_last_error(&e);
                        -1
                    }
                };
            }
        }
    }

    match pool.execute_typed_sync(&sql, &values) {
        Ok((affected, insert_id)) => {
            if let Some(ac) = skipped_autoinc {
                if insert_id > 0 {
                    unsafe { write_field_value(base, ac, &SqlValue::Int(insert_id)) };
                }
            }
            if insert_id > 0 {
                insert_id
            } else {
                affected
            }
        }
        Err(e) => {
            pool.set_last_error(&e);
            -1
        }
    }
}

/// 按 `@主键` 生成 `WHERE pk = ?` 参数化 UPDATE，严禁无主键全表误更新。
pub fn update_struct(
    pool: &SqlPoolInner,
    sarg: StructArgRef<'_>,
    table_override: Option<&str>,
) -> i64 {
    if sarg.is_array() {
        pool.set_last_error("更新结构不接受结构体数组，请传入单个结构体");
        return -1;
    }
    let data_ptr = sarg.data_ptr();
    if data_ptr.is_null() {
        pool.set_last_error("更新结构的目标结构体指针为空");
        return -1;
    }
    let Some(dialect) = pool.dialect() else {
        pool.set_last_error("数据库连接池尚未连接");
        return -1;
    };
    let entity = match extract_entity_schema(sarg.desc(), table_override) {
        Ok(e) => e,
        Err(e) => {
            pool.set_last_error(&e);
            return -1;
        }
    };

    let mut pk_cols: Vec<&ColumnSchema> = entity
        .columns
        .iter()
        .filter(|c| c.is_mapped() && c.is_pk)
        .collect();
    if pk_cols.is_empty() {
        pk_cols = entity
            .columns
            .iter()
            .filter(|c| c.is_mapped() && c.is_autoinc)
            .collect();
    }
    if pk_cols.is_empty() {
        pool.set_last_error("更新结构要求结构体至少包含一个 @主键 成员，防止全表误更新");
        return -1;
    }

    let qtbl = match quote_ident(dialect, &entity.table_name) {
        Ok(t) => t,
        Err(e) => {
            pool.set_last_error(&e);
            return -1;
        }
    };

    let base = data_ptr as *const u8;
    let mut set_clauses = Vec::new();
    let mut set_values = Vec::new();
    for col in &entity.columns {
        if !col.is_mapped() || pk_cols.iter().any(|p| p.offset == col.offset) {
            continue;
        }
        let qcol = match quote_ident(dialect, &col.col_name) {
            Ok(c) => c,
            Err(e) => {
                pool.set_last_error(&e);
                return -1;
            }
        };
        set_clauses.push(format!("{qcol} = ?"));
        set_values.push(unsafe { read_field_value(base, col) });
    }
    if set_clauses.is_empty() {
        pool.set_last_error("更新结构没有可更新的非主键列");
        return -1;
    }

    let mut where_clauses = Vec::new();
    let mut where_values = Vec::new();
    for pk in &pk_cols {
        let qpk = match quote_ident(dialect, &pk.col_name) {
            Ok(c) => c,
            Err(e) => {
                pool.set_last_error(&e);
                return -1;
            }
        };
        where_clauses.push(format!("{qpk} = ?"));
        where_values.push(unsafe { read_field_value(base, pk) });
    }

    set_values.extend(where_values);
    let sql = format!(
        "UPDATE {qtbl} SET {} WHERE {}",
        set_clauses.join(", "),
        where_clauses.join(" AND ")
    );

    match pool.execute_typed_sync(&sql, &set_values) {
        Ok((affected, _)) => affected,
        Err(e) => {
            pool.set_last_error(&e);
            -1
        }
    }
}

/// 查询首行并按 `@列名` / 成员名填充到目标结构体。
pub fn query_into_struct(
    pool: &SqlPoolInner,
    sql: &str,
    params_json: Option<&str>,
    sarg: StructArgRef<'_>,
) -> bool {
    if sarg.is_array() {
        pool.set_last_error("查询到结构不接受数组变量，请传入单个结构体变量（或使用 查询到结构数组）");
        return false;
    }
    let params = match parse_params_json(params_json) {
        Ok(p) => p,
        Err(e) => {
            pool.set_last_error(&e);
            return false;
        }
    };
    let entity = match extract_entity_schema(sarg.desc(), None) {
        Ok(e) => e,
        Err(e) => {
            pool.set_last_error(&e);
            return false;
        }
    };
    let row = match pool.query_one_typed_sync(sql, &params) {
        Ok(Some(r)) => r,
        Ok(None) => return false,
        Err(e) => {
            pool.set_last_error(&e);
            return false;
        }
    };

    let mut dst = sarg.data_ptr();
    if dst.is_null() {
        if let Some(slot) = sarg.slot_ptr() {
            dst = unsafe { alloc_struct_instance(sarg.desc(), slot) };
        }
    }
    if dst.is_null() {
        pool.set_last_error("目标结构体变量指针为空且无法分配内存");
        return false;
    }

    unsafe { populate_struct_from_row(dst as *mut u8, &entity, &row) };
    true
}

/// 查询全部行并自动分配易语言一维结构体数组（逐行通过 `desc.new_fn()` 构造并填充），返回行数（失败返回 -1）。
pub fn query_into_struct_array(
    pool: &SqlPoolInner,
    sql: &str,
    params_json: Option<&str>,
    sarg: StructArgRef<'_>,
) -> i32 {
    let Some(slot_ptr) = sarg.slot_ptr() else {
        pool.set_last_error("查询到结构数组必须传入可写的结构体数组变量（参考传参）");
        return -1;
    };
    let params = match parse_params_json(params_json) {
        Ok(p) => p,
        Err(e) => {
            pool.set_last_error(&e);
            return -1;
        }
    };
    let desc = sarg.desc();
    let entity = match extract_entity_schema(desc, None) {
        Ok(e) => e,
        Err(e) => {
            pool.set_last_error(&e);
            return -1;
        }
    };
    let rows = match pool.query_rows_typed_sync(sql, &params) {
        Ok(r) => r,
        Err(e) => {
            pool.set_last_error(&e);
            return -1;
        }
    };

    unsafe {
        let old_arr = ptr::read_unaligned(slot_ptr) as *mut u8;
        if !old_arr.is_null() {
            release_struct_array(desc, old_arr);
            ptr::write_unaligned(slot_ptr, ptr::null_mut());
        }

        let count = rows.len();
        let stride = size_of::<*mut c_void>();
        let Some(payload_bytes) = count.checked_mul(stride) else {
            pool.set_last_error("结构体数组大小溢出");
            return -1;
        };
        let Some(total_bytes) = 8usize.checked_add(payload_bytes) else {
            pool.set_last_error("结构体数组总字节数溢出");
            return -1;
        };
        let new_arr = edk::host::alloc(total_bytes) as *mut u8;
        if new_arr.is_null() {
            pool.set_last_error("结构体数组内存分配失败");
            return -1;
        }
        ptr::write_bytes(new_arr, 0, total_bytes);
        ptr::write_unaligned(new_arr as *mut i32, 1);
        ptr::write_unaligned(new_arr.add(4) as *mut i32, count as i32);

        let elem_base = new_arr.add(8);
        for (i, row) in rows.iter().enumerate() {
            let eslot = elem_base.add(i * stride) as *mut *mut c_void;
            let elem_ptr = alloc_struct_instance(desc, eslot);
            if elem_ptr.is_null() {
                release_struct_array(desc, new_arr);
                pool.set_last_error("结构体数组元素内存分配失败");
                return -1;
            }
            populate_struct_from_row(elem_ptr as *mut u8, &entity, row);
        }

        ptr::write_unaligned(slot_ptr, new_arr as *mut c_void);
    }

    rows.len() as i32
}
