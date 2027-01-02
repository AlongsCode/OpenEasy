//! ORM 实体元数据注册表、`ReflectStructDesc` 模式提取及跨方言建表 DDL 生成。

use std::sync::{OnceLock, RwLock};

use edk::abi::reflect_type;
use edk::reflect::{AttrHookRegRef, FieldDescRef, StructDescRef};

use crate::dialect::{quote_ident, Dialect};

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
