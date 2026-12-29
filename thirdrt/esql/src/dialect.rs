//! SQL 方言识别、连接串解析、标识符安全转义与占位符（`?` ↔ `$1,$2`）词法级转写。

use std::str::FromStr;

use sqlx::sqlite::{SqliteConnectOptions, SqliteJournalMode};

use crate::value::SqlValue;

/// 受支持的关系型数据库方言。
#[derive(Copy, Clone, Debug, PartialEq, Eq, Hash)]
pub enum Dialect {
    Sqlite,
    MySql,
    Postgres,
}

impl Dialect {
    #[inline]
    pub const fn as_str(self) -> &'static str {
        match self {
            Dialect::Sqlite => "sqlite",
            Dialect::MySql => "mysql",
            Dialect::Postgres => "postgres",
        }
    }
}

/// 解析后的连接串信息。
#[derive(Clone, Debug)]
pub struct ParsedDsn {
    pub dialect: Dialect,
    pub normalized_url: String,
    pub sqlite_in_memory: bool,
}

/// 按连接串前缀自动识别数据库方言。
pub fn parse_dsn(raw: &str) -> Result<ParsedDsn, String> {
    let trimmed = raw.trim();
    if trimmed.is_empty() {
        return Err("数据库连接串不能为空".to_string());
    }
    let lower = trimmed.to_ascii_lowercase();

    if lower == ":memory:"
        || lower == "sqlite::memory:"
        || lower == "sqlite://:memory:"
        || lower.starts_with("sqlite::memory:?")
        || lower.starts_with("sqlite://:memory:?")
    {
        return Ok(ParsedDsn {
            dialect: Dialect::Sqlite,
            normalized_url: "sqlite::memory:".to_string(),
            sqlite_in_memory: true,
        });
    }

    if lower.starts_with("sqlite://") || lower.starts_with("sqlite:") {
        let in_mem = lower.contains("mode=memory") && !lower.contains("cache=shared");
        return Ok(ParsedDsn {
            dialect: Dialect::Sqlite,
            normalized_url: trimmed.to_string(),
            sqlite_in_memory: in_mem,
        });
    }

    if lower.starts_with("mysql://") {
        return Ok(ParsedDsn {
            dialect: Dialect::MySql,
            normalized_url: trimmed.to_string(),
            sqlite_in_memory: false,
        });
    }

    if lower.starts_with("mariadb://") {
        let rest = &trimmed["mariadb://".len()..];
        return Ok(ParsedDsn {
            dialect: Dialect::MySql,
            normalized_url: format!("mysql://{rest}"),
            sqlite_in_memory: false,
        });
    }

    if lower.starts_with("postgres://") || lower.starts_with("postgresql://") {
        return Ok(ParsedDsn {
            dialect: Dialect::Postgres,
            normalized_url: trimmed.to_string(),
            sqlite_in_memory: false,
        });
    }

    Err(format!(
        "不支持的数据库连接串协议: \"{trimmed}\"（仅支持 sqlite://、sqlite::memory:、mysql://、postgres://、postgresql://）"
    ))
}

/// 构造 SQLite 连接选项（自动兼容 Windows 盘符路径、内存库以及 `create_if_missing(true)`）。
pub fn build_sqlite_options(parsed: &ParsedDsn) -> Result<SqliteConnectOptions, String> {
    if parsed.sqlite_in_memory && !parsed.normalized_url.contains('?') {
        return Ok(SqliteConnectOptions::new().in_memory(true));
    }

    let url = parsed.normalized_url.as_str();
    let lower = url.to_ascii_lowercase();
    let stripped = if lower.starts_with("sqlite://") {
        &url["sqlite://".len()..]
    } else if lower.starts_with("sqlite:") {
        &url["sqlite:".len()..]
    } else {
        url
    };

    if stripped.eq_ignore_ascii_case(":memory:") {
        return Ok(SqliteConnectOptions::new().in_memory(true));
    }

    // 不含 query 参数时直接走 filename()，彻底规避 Windows 反斜杠和盘符冒号 URI 解析差异。
    if !stripped.contains('?') {
        let mut path = stripped;
        // 兼容 sqlite:///C:/foo/bar.db 形式的额外前导斜杠
        let bytes = path.as_bytes();
        if bytes.len() >= 3 && bytes[0] == b'/' && bytes[1].is_ascii_alphabetic() && bytes[2] == b':'
        {
            path = &path[1..];
        }
        if path.is_empty() {
            return Err("SQLite 文件路径不能为空".to_string());
        }
        return Ok(SqliteConnectOptions::new()
            .filename(path)
            .create_if_missing(true)
            .journal_mode(SqliteJournalMode::Wal));
    }

    let normalized_slashes = url.replace('\\', "/");
    SqliteConnectOptions::from_str(&normalized_slashes)
        .map(|opts| opts.create_if_missing(true))
        .map_err(|e| format!("无效的 SQLite 连接串: {e}"))
}

/// 按方言安全转义表名/列名标识符，拒绝空名与 NUL 字符。
pub fn quote_ident(dialect: Dialect, ident: &str) -> Result<String, String> {
    let name = ident.trim();
    if name.is_empty() {
        return Err("SQL 标识符（表名或列名）不能为空".to_string());
    }
    if name.contains('\0') {
        return Err("SQL 标识符包含非法 NUL 字符".to_string());
    }
    match dialect {
        Dialect::MySql => Ok(format!("`{}`", name.replace('`', "``"))),
        Dialect::Sqlite | Dialect::Postgres => Ok(format!("\"{}\"", name.replace('"', "\"\""))),
    }
}

/// 判断字节偏移处是否以 PostgreSQL `$tag$` dollar-quote 开头；若是则返回完整标签长度。
fn match_dollar_quote_tag(bytes: &[u8], start: usize) -> Option<usize> {
    if bytes.get(start) != Some(&b'$') {
        return None;
    }
    let mut i = start + 1;
    if bytes.get(i) == Some(&b'$') {
        return Some(2); // $$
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

/// 词法级 SQL 占位符转写：
/// - 跳过单引号字符串 `'...'`（含 `''` 与 MySQL `\'`）、双引号标识符 `"..."`、反引号 `` `...` ``、
///   PostgreSQL `$tag$...$tag$`、行注释 `-- ...` 与块注释 `/* ... */`。
/// - `Postgres`: 将词法外部的 `?` 依次转写为 `$1`, `$2`, ...
/// - `Sqlite` / `MySql`: 保留 `?`；若语句中无 `?` 但使用 `$1, $2` 编号占位符，则自动转写为 `?` 并按引用顺序重排参数。
pub fn rewrite_placeholders(
    sql: &str,
    dialect: Dialect,
    params: &[SqlValue],
) -> Result<(String, Vec<SqlValue>), String> {
    let bytes = sql.as_bytes();
    let len = bytes.len();

    // 记录词法外占位符位置：(byte_start, byte_end, kind)
    // kind: None = '?', Some(n) = '$n' (1-based)
    let mut placeholders: Vec<(usize, usize, Option<usize>)> = Vec::new();

    let mut i = 0usize;
    while i < len {
        let b = bytes[i];
        match b {
            b'\'' => {
                // 单引号字符串字面量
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
                // 双引号标识符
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
                // 反引号标识符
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
                // 单行注释 --
                i += 2;
                while i < len && bytes[i] != b'\n' {
                    i += 1;
                }
            }
            b'/' if i + 1 < len && bytes[i + 1] == b'*' => {
                // 块注释 /* ... */
                i += 2;
                while i + 1 < len {
                    if bytes[i] == b'*' && bytes[i + 1] == b'/' {
                        i += 2;
                        break;
                    }
                    i += 1;
                }
            }
            b'?' => {
                placeholders.push((i, i + 1, None));
                i += 1;
            }
            b'$' => {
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
                } else if i + 1 < len && bytes[i + 1].is_ascii_digit() {
                    let start = i;
                    let mut j = i + 1;
                    while j < len && bytes[j].is_ascii_digit() {
                        j += 1;
                    }
                    // 确保后面不是标识符字符（如 $1abc 不视为占位符）
                    let next_is_ident = j < len && (bytes[j].is_ascii_alphanumeric() || bytes[j] == b'_');
                    if !next_is_ident {
                        if let Ok(num) = sql[start + 1..j].parse::<usize>() {
                            if num >= 1 {
                                placeholders.push((start, j, Some(num)));
                            }
                        }
                    }
                    i = j;
                } else {
                    i += 1;
                }
            }
            _ => {
                i += 1;
            }
        }
    }

    let has_qmark = placeholders.iter().any(|p| p.2.is_none());
    let has_dollar = placeholders.iter().any(|p| p.2.is_some());

    match dialect {
        Dialect::Postgres => {
            if !has_qmark {
                return Ok((sql.to_string(), params.to_vec()));
            }
            let mut out = String::with_capacity(sql.len() + placeholders.len() * 2);
            let mut last = 0usize;
            let mut next_idx = 1usize;
            for &(s, e, kind) in &placeholders {
                if kind.is_none() {
                    out.push_str(&sql[last..s]);
                    out.push('$');
                    out.push_str(&next_idx.to_string());
                    next_idx += 1;
                    last = e;
                }
            }
            out.push_str(&sql[last..]);
            Ok((out, params.to_vec()))
        }
        Dialect::Sqlite | Dialect::MySql => {
            if has_qmark || !has_dollar {
                return Ok((sql.to_string(), params.to_vec()));
            }
            // 将 $1, $2, ... 转写为 ? 并按引用编号提取对应参数
            let mut out = String::with_capacity(sql.len());
            let mut reordered = Vec::with_capacity(placeholders.len());
            let mut last = 0usize;
            for &(s, e, kind) in &placeholders {
                if let Some(num) = kind {
                    let param = params.get(num - 1).ok_or_else(|| {
                        format!(
                            "SQL 占位符 ${num} 超出参数数量范围（当前共 {} 个参数）",
                            params.len()
                        )
                    })?;
                    out.push_str(&sql[last..s]);
                    out.push('?');
                    reordered.push(param.clone());
                    last = e;
                }
            }
            out.push_str(&sql[last..]);
            Ok((out, reordered))
        }
    }
}
