//! 版本化 SQL 迁移引擎：
//! - 自动创建跨方言迁移记录表（默认 `_esql_migrations`，兼容 SQLite / MySQL / PostgreSQL）
//! - 扫描目录内 `*.sql`，解析版本前缀（支持 `V001__init.sql`、`001_init.sql`、`20261230_add_users.sql` 等）并确定性排序
//! - 计算每个脚本的 SHA-256 十六进制校验和，对已应用脚本强制防篡改校验
//! - 词法级安全拆分多语句 SQL（跳过字符串字面量、引号标识符、`$tag$`、行注释 `--` 与块注释 `/* */`，兼容触发器 `BEGIN ... END`）
//! - 单版本事务内原子执行脚本并写入迁移记录

use std::collections::HashMap;
use std::path::{Path, PathBuf};
use std::time::Instant;

use chrono::Utc;
use serde_json::{json, Value};
use sha2::{Digest, Sha256};

use crate::dialect::{quote_ident, Dialect};
use crate::pool::SqlPoolInner;
use crate::value::SqlValue;

pub const DEFAULT_MIGRATION_TABLE: &str = "_esql_migrations";

/// 解析后的迁移脚本元数据。
#[derive(Clone, Debug)]
pub struct MigrationFile {
    pub version: String,
    pub name: String,
    pub file_name: String,
    pub path: PathBuf,
    pub checksum: String,
    pub sql: String,
    pub numeric_key: Option<Vec<u128>>,
}

/// 规范化迁移表名（省略或留空时回退默认 `_esql_migrations`），并校验安全标识符。
pub fn resolve_migration_table(table_name: Option<&str>) -> Result<String, String> {
    let raw = table_name
        .map(str::trim)
        .filter(|s| !s.is_empty())
        .unwrap_or(DEFAULT_MIGRATION_TABLE);
    if raw.contains('\0')
        || raw.contains(';')
        || raw.contains("--")
        || raw.contains("/*")
        || raw.contains("*/")
    {
        return Err(format!("迁移表名包含非法字符: \"{raw}\""));
    }
    Ok(raw.to_string())
}

/// 生成跨 SQLite / MySQL / PostgreSQL 兼容的迁移记录表建表 DDL。
pub fn build_create_migrations_table_ddl(
    dialect: Dialect,
    table_name: &str,
) -> Result<String, String> {
    let qtbl = quote_ident(dialect, table_name)?;
    let ddl = match dialect {
        Dialect::Sqlite | Dialect::Postgres => format!(
            "CREATE TABLE IF NOT EXISTS {qtbl} (\
             version TEXT PRIMARY KEY, \
             name TEXT NOT NULL, \
             checksum TEXT NOT NULL, \
             applied_at TEXT NOT NULL)"
        ),
        // MySQL InnoDB 要求主键列具有显式长度，不可直接对 TEXT 建主键。
        Dialect::MySql => format!(
            "CREATE TABLE IF NOT EXISTS {qtbl} (\
             `version` VARCHAR(255) PRIMARY KEY, \
             `name` VARCHAR(255) NOT NULL, \
             `checksum` VARCHAR(64) NOT NULL, \
             `applied_at` VARCHAR(64) NOT NULL) \
             ENGINE=InnoDB DEFAULT CHARSET=utf8mb4"
        ),
    };
    Ok(ddl)
}

/// 解析迁移文件名中的版本前缀、描述名称与数字排序键。
///
/// 支持常见命名规范：
/// - `V001__init.sql` -> `("V001", "init", Some([1]))`
/// - `V1.2__add_col.sql` -> `("V1.2", "add_col", Some([1, 2]))`
/// - `001_init.sql` -> `("001", "init", Some([1]))`
/// - `20261230_add_users.sql` -> `("20261230", "add_users", Some([20261230]))`
pub fn parse_migration_filename(file_name: &str) -> Option<(String, String, Option<Vec<u128>>)> {
    let lower = file_name.to_ascii_lowercase();
    if !lower.ends_with(".sql") || file_name.len() <= 4 {
        return None;
    }
    let stem = &file_name[..file_name.len() - 4];
    let stem_trimmed = stem.trim();
    if stem_trimmed.is_empty() {
        return None;
    }

    let (ver_raw, desc_raw) = if let Some((v, d)) = stem_trimmed.split_once("__") {
        (v.trim(), d.trim())
    } else if let Some((v, d)) = stem_trimmed.split_once('_') {
        (v.trim(), d.trim())
    } else if let Some((v, d)) = stem_trimmed.split_once('-') {
        (v.trim(), d.trim())
    } else {
        (stem_trimmed, stem_trimmed)
    };

    let version = if ver_raw.is_empty() {
        stem_trimmed.to_string()
    } else {
        ver_raw.to_string()
    };
    let name = if desc_raw.is_empty() {
        version.clone()
    } else {
        desc_raw.to_string()
    };
    let numeric_key = parse_numeric_version_key(&version);
    Some((version, name, numeric_key))
}

fn parse_numeric_version_key(version: &str) -> Option<Vec<u128>> {
    let bytes = version.as_bytes();
    let stripped = if bytes.len() >= 2
        && (bytes[0] == b'V' || bytes[0] == b'v')
        && bytes[1].is_ascii_digit()
    {
        &version[1..]
    } else {
        version
    };
    if stripped.is_empty() {
        return None;
    }
    let mut parts = Vec::new();
    for seg in stripped.split('.') {
        if seg.is_empty() || !seg.bytes().all(|b| b.is_ascii_digit()) {
            return None;
        }
        parts.push(seg.parse::<u128>().ok()?);
    }
    if parts.is_empty() {
        None
    } else {
        Some(parts)
    }
}

/// 计算字节切片的 SHA-256 小写十六进制校验和。
pub fn sha256_hex(bytes: &[u8]) -> String {
    let digest = Sha256::digest(bytes);
    hex::encode(digest)
}

/// 扫描迁移目录中的所有 `*.sql` 文件并按版本号/文件名确定性排序。
pub fn discover_migrations(dir: &Path) -> Result<Vec<MigrationFile>, String> {
    if !dir.exists() {
        return Err(format!("迁移目录不存在: {}", dir.display()));
    }
    if !dir.is_dir() {
        return Err(format!("迁移路径不是有效目录: {}", dir.display()));
    }
    let entries = std::fs::read_dir(dir)
        .map_err(|e| format!("读取迁移目录失败 ({}): {e}", dir.display()))?;

    let mut files = Vec::new();
    for entry_res in entries {
        let entry =
            entry_res.map_err(|e| format!("遍历迁移目录项失败 ({}): {e}", dir.display()))?;
        let path = entry.path();
        if !path.is_file() {
            continue;
        }
        let Some(file_name) = path.file_name().and_then(|n| n.to_str()) else {
            continue;
        };
        let Some((version, name, numeric_key)) = parse_migration_filename(file_name) else {
            continue;
        };
        let raw_bytes = std::fs::read(&path)
            .map_err(|e| format!("读取迁移脚本失败 ({}): {e}", path.display()))?;
        let checksum = sha256_hex(&raw_bytes);
        let sql = String::from_utf8(raw_bytes)
            .map_err(|e| format!("迁移脚本不是有效的 UTF-8 文本 ({}): {e}", path.display()))?;
        files.push(MigrationFile {
            version,
            name,
            file_name: file_name.to_string(),
            path,
            checksum,
            sql,
            numeric_key,
        });
    }

    // 确定性排序：优先数字版本号（如 2 < 10、1.2 < 1.10），再按小写文件名与原始文件名。
    files.sort_by(|a, b| {
        match (&a.numeric_key, &b.numeric_key) {
            (Some(ka), Some(kb)) => ka.cmp(kb),
            (Some(_), None) => std::cmp::Ordering::Less,
            (None, Some(_)) => std::cmp::Ordering::Greater,
            (None, None) => std::cmp::Ordering::Equal,
        }
        .then_with(|| {
            a.file_name
                .to_ascii_lowercase()
                .cmp(&b.file_name.to_ascii_lowercase())
        })
        .then_with(|| a.file_name.cmp(&b.file_name))
    });

    // 拒绝同一目录下出现重复版本号。
    let mut seen: HashMap<&str, &str> = HashMap::with_capacity(files.len());
    for f in &files {
        if let Some(prev) = seen.insert(f.version.as_str(), f.file_name.as_str()) {
            return Err(format!(
                "迁移目录存在重复版本号 \"{}\": \"{}\" 与 \"{}\"",
                f.version, prev, f.file_name
            ));
        }
    }

    Ok(files)
}

/// 匹配 PostgreSQL `$tag$` dollar-quote 起始标签长度。
fn match_dollar_quote_tag(bytes: &[u8], start: usize) -> Option<usize> {
    if bytes.get(start) != Some(&b'$') {
        return None;
    }
    let mut i = start + 1;
    if bytes.get(i) == Some(&b'$') {
        return Some(2);
    }
    let first = *bytes.get(i)?;
    if !(first.is_ascii_alphabetic() || first == b'_') {
        return None;
    }
    i += 1;
    while i < bytes.len() {
        let b = bytes[i];
        if b == b'$' {
            return Some(i - start + 1);
        }
        if !(b.is_ascii_alphanumeric() || b == b'_') {
            return None;
        }
        i += 1;
    }
    None
}

/// 词法级安全拆分多语句 SQL：
/// - 正确跳过 `'...'`（含 `''` 与 MySQL `\'`）、`"..."`（含 `""`）、`` `...` ``（含 `` `` ``）、
///   PostgreSQL `$tag$...$tag$`、单行注释 `-- ...` 与块注释 `/* ... */`（Postgres 支持嵌套）
/// - 兼容 SQLite/MySQL `CREATE [TEMP|TEMPORARY] TRIGGER ... BEGIN ...; END;` 块内分号
/// - 自动剔除纯空白或纯注释片段
pub fn split_sql_statements(sql: &str, dialect: Dialect) -> Vec<String> {
    let sql = sql.strip_prefix('\u{FEFF}').unwrap_or(sql);
    let bytes = sql.as_bytes();
    let len = bytes.len();

    let mut statements = Vec::new();
    let mut stmt_start = 0usize;
    let mut has_code = false;
    let mut leading_words: Vec<String> = Vec::with_capacity(4);
    let mut is_trigger_stmt = false;
    let mut trigger_block_depth = 0usize;

    let mut i = 0usize;
    while i < len {
        let b = bytes[i];
        match b {
            b' ' | b'\t' | b'\r' | b'\n' => {
                i += 1;
            }
            b'\'' => {
                has_code = true;
                i += 1;
                while i < len {
                    if dialect == Dialect::MySql && bytes[i] == b'\\' && i + 1 < len {
                        i += 2;
                        continue;
                    }
                    if bytes[i] == b'\'' {
                        if i + 1 < len && bytes[i + 1] == b'\'' {
                            i += 2;
                            continue;
                        }
                        i += 1;
                        break;
                    }
                    i += 1;
                }
            }
            b'"' => {
                has_code = true;
                i += 1;
                while i < len {
                    if bytes[i] == b'"' {
                        if i + 1 < len && bytes[i + 1] == b'"' {
                            i += 2;
                            continue;
                        }
                        i += 1;
                        break;
                    }
                    i += 1;
                }
            }
            b'`' => {
                has_code = true;
                i += 1;
                while i < len {
                    if bytes[i] == b'`' {
                        if i + 1 < len && bytes[i + 1] == b'`' {
                            i += 2;
                            continue;
                        }
                        i += 1;
                        break;
                    }
                    i += 1;
                }
            }
            b'-' if i + 1 < len && bytes[i + 1] == b'-' => {
                i += 2;
                while i < len && bytes[i] != b'\n' {
                    i += 1;
                }
            }
            b'/' if i + 1 < len && bytes[i + 1] == b'*' => {
                i += 2;
                let mut depth = 1usize;
                while i < len && depth > 0 {
                    if dialect == Dialect::Postgres
                        && i + 1 < len
                        && bytes[i] == b'/'
                        && bytes[i + 1] == b'*'
                    {
                        depth += 1;
                        i += 2;
                    } else if i + 1 < len && bytes[i] == b'*' && bytes[i + 1] == b'/' {
                        depth -= 1;
                        i += 2;
                    } else {
                        i += 1;
                    }
                }
            }
            b'$' => {
                has_code = true;
                if let Some(tag_len) = match_dollar_quote_tag(bytes, i) {
                    let tag = &bytes[i..i + tag_len];
                    i += tag_len;
                    while i + tag_len <= len {
                        if &bytes[i..i + tag_len] == tag {
                            i += tag_len;
                            break;
                        }
                        i += 1;
                    }
                } else {
                    i += 1;
                }
            }
            b';' if trigger_block_depth == 0 => {
                if has_code {
                    let chunk = sql[stmt_start..i].trim();
                    if !chunk.is_empty() {
                        statements.push(chunk.to_string());
                    }
                }
                i += 1;
                stmt_start = i;
                has_code = false;
                leading_words.clear();
                is_trigger_stmt = false;
                trigger_block_depth = 0;
            }
            c if c.is_ascii_alphabetic() || c == b'_' => {
                has_code = true;
                let wstart = i;
                i += 1;
                while i < len && (bytes[i].is_ascii_alphanumeric() || bytes[i] == b'_') {
                    i += 1;
                }
                let word_upper = sql[wstart..i].to_ascii_uppercase();
                if leading_words.len() < 4 {
                    leading_words.push(word_upper.clone());
                    if leading_words.first().map(String::as_str) == Some("CREATE")
                        && leading_words.iter().any(|w| w == "TRIGGER")
                    {
                        is_trigger_stmt = true;
                    }
                }
                if is_trigger_stmt {
                    if word_upper == "BEGIN" || word_upper == "CASE" {
                        trigger_block_depth += 1;
                    } else if word_upper == "END" {
                        trigger_block_depth = trigger_block_depth.saturating_sub(1);
                    }
                }
            }
            _ => {
                has_code = true;
                i += 1;
            }
        }
    }

    if has_code && stmt_start < len {
        let tail = sql[stmt_start..].trim();
        if !tail.is_empty() {
            statements.push(tail.to_string());
        }
    }

    statements
}

fn is_missing_table_error(err: &str) -> bool {
    let lower = err.to_ascii_lowercase();
    lower.contains("no such table")
        || lower.contains("doesn't exist")
        || lower.contains("does not exist")
        || lower.contains("42p01")
        || lower.contains("1146")
}

/// 异步执行目录中所有未应用的版本化 SQL 迁移，返回本次新应用的迁移数量。
pub async fn run_migrations_async(
    pool: &SqlPoolInner,
    dir_path: &str,
    table_name: Option<&str>,
) -> Result<i32, String> {
    let backend = pool.clone_backend()?;
    let dialect = backend.dialect();
    let tbl = resolve_migration_table(table_name)?;
    let qtbl = quote_ident(dialect, &tbl)?;

    let dir_owned = PathBuf::from(dir_path.trim());
    if dir_owned.as_os_str().is_empty() {
        return Err("迁移目录路径不能为空".to_string());
    }

    // 磁盘 IO 在阻塞线程池中完成，避免阻塞 Tokio 工作线程。
    let files = tokio::task::spawn_blocking(move || discover_migrations(&dir_owned))
        .await
        .map_err(|e| format!("扫描迁移目录任务异常: {e}"))??;

    // 1. 自动创建迁移记录表
    let create_ddl = build_create_migrations_table_ddl(dialect, &tbl)?;
    let start = Instant::now();
    let create_res = backend.execute_params(&create_ddl, &[]).await;
    pool.record_slow_sql_if_needed(
        &create_ddl,
        start,
        dialect,
        0,
        create_res.is_ok(),
        create_res.as_ref().err().map(String::as_str),
    );
    create_res.map_err(|e| format!("创建迁移记录表 \"{tbl}\" 失败: {e}"))?;

    // 2. 读取已应用迁移记录
    let select_sql = format!(
        "SELECT version, name, checksum, applied_at FROM {qtbl} ORDER BY applied_at ASC, version ASC"
    );
    let rows = backend
        .query_rows(&select_sql, &[])
        .await
        .map_err(|e| format!("读取迁移记录表 \"{tbl}\" 失败: {e}"))?;

    let mut applied_map: HashMap<String, (String, String)> = HashMap::with_capacity(rows.len());
    for row in &rows {
        let ver = row
            .find_column(&["version"])
            .and_then(SqlValue::as_text)
            .unwrap_or_default();
        let name = row
            .find_column(&["name"])
            .and_then(SqlValue::as_text)
            .unwrap_or_default();
        let checksum = row
            .find_column(&["checksum"])
            .and_then(SqlValue::as_text)
            .unwrap_or_default();
        if !ver.is_empty() {
            applied_map.insert(ver, (name, checksum));
        }
    }

    // 3. 逐个校验已应用脚本完整性，并在事务中执行所有待应用迁移
    let insert_sql = format!(
        "INSERT INTO {qtbl} (version, name, checksum, applied_at) VALUES (?, ?, ?, ?)"
    );
    let mut newly_applied = 0i32;

    for mig in &files {
        if let Some((_old_name, old_checksum)) = applied_map.get(&mig.version) {
            if !old_checksum.eq_ignore_ascii_case(&mig.checksum) {
                return Err(format!(
                    "迁移脚本校验和不匹配（已应用脚本可能被篡改）：版本 \"{}\" ({}) 已记录校验和 {}，当前文件校验和 {}",
                    mig.version, mig.file_name, old_checksum, mig.checksum
                ));
            }
            continue;
        }

        let statements = split_sql_statements(&mig.sql, dialect);
        let mut tx = backend
            .begin()
            .await
            .map_err(|e| format!("迁移版本 \"{}\" ({}) 开启事务失败: {e}", mig.version, mig.file_name))?;

        for (idx, stmt) in statements.iter().enumerate() {
            let st_start = Instant::now();
            let exec_res = tx.execute_params(stmt, &[]).await;
            pool.record_slow_sql_if_needed(
                stmt,
                st_start,
                dialect,
                0,
                exec_res.is_ok(),
                exec_res.as_ref().err().map(String::as_str),
            );
            if let Err(e) = exec_res {
                let _ = tx.rollback().await;
                return Err(format!(
                    "执行迁移版本 \"{}\" ({}) 第 {} 条 SQL 语句失败: {e}",
                    mig.version,
                    mig.file_name,
                    idx + 1
                ));
            }
        }

        let applied_at = Utc::now().to_rfc3339();
        let rec_params = [
            SqlValue::Text(mig.version.clone()),
            SqlValue::Text(mig.name.clone()),
            SqlValue::Text(mig.checksum.clone()),
            SqlValue::Text(applied_at),
        ];
        if let Err(e) = tx.execute_params(&insert_sql, &rec_params).await {
            let _ = tx.rollback().await;
            return Err(format!(
                "写入迁移版本 \"{}\" ({}) 记录失败: {e}",
                mig.version, mig.file_name
            ));
        }

        tx.commit().await.map_err(|e| {
            format!(
                "提交迁移版本 \"{}\" ({}) 事务失败: {e}",
                mig.version, mig.file_name
            )
        })?;
        newly_applied += 1;
    }

    pool.clear_last_error();
    Ok(newly_applied)
}

/// 查询已应用的迁移记录列表，返回 JSON 数组文本 `[{version, name, checksum, applied_at}]`。
pub async fn get_applied_migrations_async(
    pool: &SqlPoolInner,
    table_name: Option<&str>,
) -> Result<String, String> {
    let backend = pool.clone_backend()?;
    let dialect = backend.dialect();
    let tbl = resolve_migration_table(table_name)?;
    let qtbl = quote_ident(dialect, &tbl)?;

    let select_sql = format!(
        "SELECT version, name, checksum, applied_at FROM {qtbl} ORDER BY applied_at ASC, version ASC"
    );
    let rows = match backend.query_rows(&select_sql, &[]).await {
        Ok(r) => r,
        Err(e) if is_missing_table_error(&e) => {
            pool.clear_last_error();
            return Ok("[]".to_string());
        }
        Err(e) => return Err(format!("查询已应用迁移记录失败: {e}")),
    };

    let mut out = Vec::with_capacity(rows.len());
    for row in &rows {
        let version = row
            .find_column(&["version"])
            .and_then(SqlValue::as_text)
            .unwrap_or_default();
        let name = row
            .find_column(&["name"])
            .and_then(SqlValue::as_text)
            .unwrap_or_default();
        let checksum = row
            .find_column(&["checksum"])
            .and_then(SqlValue::as_text)
            .unwrap_or_default();
        let applied_at = row
            .find_column(&["applied_at"])
            .and_then(SqlValue::as_text)
            .unwrap_or_default();
        out.push(json!({
            "version": version,
            "name": name,
            "checksum": checksum,
            "applied_at": applied_at,
        }));
    }

    pool.clear_last_error();
    Ok(serde_json::to_string(&Value::Array(out)).unwrap_or_else(|_| "[]".to_string()))
}
