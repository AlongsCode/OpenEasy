//! 安全动态 SQL 查询构造器（`SQL查询构造器` / `SqlQueryBuilder`）：
//! - 严格校验表名、列名、选择列与排序表达式，杜绝表名/列名/ORDER BY 注入
//! - 全部条件值均通过参数绑定输出（配合 `取参数JSON()` 直接传入 `数据库连接池.查询JSON` / `异步查询JSON`）
//! - `可选条件` 自动跳过空文本、零值或省略参数，专为多条件后台列表筛选设计
//! - 自动按方言（`sqlite` / `mysql` / `postgres`）转义标识符并转写 `?` ↔ `$1, $2` 占位符

use std::sync::RwLock;

use serde_json::Value;

use crate::dialect::{quote_ident, rewrite_placeholders, Dialect};
use crate::runtime::DynamicArgValue;
use crate::value::SqlValue;

#[derive(Clone, Debug)]
enum SelectItem {
    Star,
    TableStar(Vec<String>),
    Column {
        distinct: bool,
        col: Vec<String>,
        alias: Option<String>,
    },
    Func {
        name: String,
        distinct: bool,
        args: Vec<FuncArg>,
        alias: Option<String>,
    },
}

#[derive(Clone, Debug)]
enum FuncArg {
    Star,
    Column(Vec<String>),
}

#[derive(Clone, Debug)]
enum WherePart {
    Raw(String),
    Like { col: Vec<String> },
    Compare { col: Vec<String>, op: &'static str },
}

#[derive(Copy, Clone, Debug, PartialEq, Eq)]
enum OrderDir {
    Default,
    Asc,
    Desc,
}

#[derive(Copy, Clone, Debug, PartialEq, Eq)]
enum OrderNulls {
    Default,
    First,
    Last,
}

#[derive(Clone, Debug)]
struct OrderTerm {
    col: Vec<String>,
    dir: OrderDir,
    nulls: OrderNulls,
}

#[derive(Default)]
struct QueryBuilderState {
    table: Option<Vec<String>>,
    select_items: Option<Vec<SelectItem>>,
    where_parts: Vec<WherePart>,
    params: Vec<SqlValue>,
    order_by: Vec<OrderTerm>,
    pagination: Option<(u64, u64)>,
    last_error: Option<String>,
}

/// 线程安全的动态 SQL 查询构造器内部状态（Datatype 2: `SQL查询构造器`）。
pub struct SqlQueryBuilderInner {
    state: RwLock<QueryBuilderState>,
}

impl Default for SqlQueryBuilderInner {
    fn default() -> Self {
        Self::new()
    }
}

impl SqlQueryBuilderInner {
    pub fn new() -> Self {
        Self {
            state: RwLock::new(QueryBuilderState::default()),
        }
    }

    pub fn last_error(&self) -> String {
        self.state
            .read()
            .ok()
            .and_then(|g| g.last_error.clone())
            .unwrap_or_default()
    }

    pub fn set_table(&self, table: &str) {
        if let Ok(mut g) = self.state.write() {
            match parse_ident_path(table, 2) {
                Ok(parts) => {
                    g.table = Some(parts);
                    g.last_error = None;
                }
                Err(e) => {
                    g.table = None;
                    g.last_error = Some(format!("非法表名: {e}"));
                }
            }
        }
    }

    pub fn set_select(&self, cols_expr: &str) {
        if let Ok(mut g) = self.state.write() {
            match parse_select_expr(cols_expr) {
                Ok(items) => {
                    g.select_items = items;
                }
                Err(e) => {
                    g.last_error = Some(format!("非法选择列表达式: {e}"));
                }
            }
        }
    }

    pub fn add_where(&self, cond: &str, param_arg: DynamicArgValue) {
        let trimmed = cond.trim();
        if trimmed.is_empty() {
            return;
        }
        if let Ok(mut g) = self.state.write() {
            let valid_cond = match validate_condition_expr(trimmed) {
                Ok(c) => c,
                Err(e) => {
                    g.last_error = Some(e);
                    return;
                }
            };
            let extracted = match extract_where_params(&valid_cond, param_arg) {
                Ok(p) => p,
                Err(e) => {
                    g.last_error = Some(e);
                    return;
                }
            };
            g.where_parts.push(WherePart::Raw(valid_cond));
            g.params.extend(extracted);
        }
    }

    pub fn add_where_optional(&self, cond: &str, val: DynamicArgValue) {
        let trimmed = cond.trim();
        if trimmed.is_empty() {
            return;
        }
        let Some(bound) = extract_optional_cond_params(val) else {
            return;
        };
        if let Ok(mut g) = self.state.write() {
            let valid_cond = match validate_condition_expr(trimmed) {
                Ok(c) => c,
                Err(e) => {
                    g.last_error = Some(e);
                    return;
                }
            };
            g.where_parts.push(WherePart::Raw(valid_cond));
            g.params.extend(bound);
        }
    }

    pub fn add_where_like(&self, col: &str, keyword: &str) {
        if keyword.is_empty() {
            return;
        }
        if let Ok(mut g) = self.state.write() {
            let parts = match parse_ident_path(col, 2) {
                Ok(p) => p,
                Err(e) => {
                    g.last_error = Some(format!("模糊条件列名非法: {e}"));
                    return;
                }
            };
            g.where_parts.push(WherePart::Like { col: parts });
            g.params.push(SqlValue::Text(format!("%{keyword}%")));
        }
    }

    pub fn add_where_range(&self, col: &str, min: DynamicArgValue, max: DynamicArgValue) {
        let min_val = extract_range_bound(min);
        let max_val = extract_range_bound(max);
        if min_val.is_none() && max_val.is_none() {
            return;
        }
        if let Ok(mut g) = self.state.write() {
            let parts = match parse_ident_path(col, 2) {
                Ok(p) => p,
                Err(e) => {
                    g.last_error = Some(format!("范围条件列名非法: {e}"));
                    return;
                }
            };
            if let Some(v) = min_val {
                g.where_parts.push(WherePart::Compare {
                    col: parts.clone(),
                    op: ">=",
                });
                g.params.push(v);
            }
            if let Some(v) = max_val {
                g.where_parts.push(WherePart::Compare {
                    col: parts,
                    op: "<=",
                });
                g.params.push(v);
            }
        }
    }

    pub fn add_order_by(&self, order_expr: &str) {
        let trimmed = order_expr.trim();
        if let Ok(mut g) = self.state.write() {
            if trimmed.is_empty() {
                g.order_by.clear();
                return;
            }
            match parse_order_by_expr(trimmed) {
                Ok(terms) => g.order_by.extend(terms),
                Err(e) => {
                    g.last_error = Some(format!("非法排序表达式: {e}"));
                }
            }
        }
    }

    pub fn set_paginate(&self, page: i64, page_size: i64) {
        if let Ok(mut g) = self.state.write() {
            if page_size <= 0 {
                g.pagination = None;
                return;
            }
            let p = page.max(1) as u64;
            let limit = page_size as u64;
            let offset = (p - 1).saturating_mul(limit);
            g.pagination = Some((limit, offset));
        }
    }

    pub fn reset(&self) {
        if let Ok(mut g) = self.state.write() {
            *g = QueryBuilderState::default();
        }
    }

    pub fn build_sql(&self, dialect_opt: Option<&str>) -> String {
        let Ok(g) = self.state.read() else {
            return String::new();
        };
        if g.last_error.is_some() {
            return String::new();
        }
        let Some(table) = g.table.as_deref() else {
            return String::new();
        };
        let dialect = parse_builder_dialect(dialect_opt);

        let cols = render_select_items(g.select_items.as_deref(), dialect);
        let tbl = render_ident_path(dialect, table);

        let mut sql = format!("SELECT {cols} FROM {tbl}");
        if !g.where_parts.is_empty() {
            let clauses: Vec<String> = g
                .where_parts
                .iter()
                .map(|w| render_where_part(w, dialect))
                .collect();
            sql.push_str(" WHERE ");
            sql.push_str(&clauses.join(" AND "));
        }
        if !g.order_by.is_empty() {
            let terms: Vec<String> = g
                .order_by
                .iter()
                .map(|t| render_order_term(t, dialect))
                .collect();
            sql.push_str(" ORDER BY ");
            sql.push_str(&terms.join(", "));
        }
        if let Some((limit, offset)) = g.pagination {
            sql.push_str(&format!(" LIMIT {limit} OFFSET {offset}"));
        }

        match rewrite_placeholders(&sql, dialect, &g.params) {
            Ok((rewritten, _)) => rewritten,
            Err(_) => String::new(),
        }
    }

    pub fn build_count_sql(&self, dialect_opt: Option<&str>) -> String {
        let Ok(g) = self.state.read() else {
            return String::new();
        };
        if g.last_error.is_some() {
            return String::new();
        }
        let Some(table) = g.table.as_deref() else {
            return String::new();
        };
        let dialect = parse_builder_dialect(dialect_opt);
        let tbl = render_ident_path(dialect, table);

        let mut sql = format!("SELECT COUNT(*) FROM {tbl}");
        if !g.where_parts.is_empty() {
            let clauses: Vec<String> = g
                .where_parts
                .iter()
                .map(|w| render_where_part(w, dialect))
                .collect();
            sql.push_str(" WHERE ");
            sql.push_str(&clauses.join(" AND "));
        }

        match rewrite_placeholders(&sql, dialect, &g.params) {
            Ok((rewritten, _)) => rewritten,
            Err(_) => String::new(),
        }
    }

    pub fn params_json(&self) -> String {
        let Ok(g) = self.state.read() else {
            return "[]".to_string();
        };
        let arr: Vec<Value> = g.params.iter().map(SqlValue::to_json_value).collect();
        serde_json::to_string(&Value::Array(arr)).unwrap_or_else(|_| "[]".to_string())
    }
}

// ============================================================================
// Parsing, Validation & Dialect Rendering Helpers
// ============================================================================

pub fn parse_builder_dialect(raw: Option<&str>) -> Dialect {
    let s = raw.map(str::trim).unwrap_or("");
    if s.eq_ignore_ascii_case("postgres")
        || s.eq_ignore_ascii_case("postgresql")
        || s.eq_ignore_ascii_case("pg")
    {
        Dialect::Postgres
    } else if s.eq_ignore_ascii_case("mysql") || s.eq_ignore_ascii_case("mariadb") {
        Dialect::MySql
    } else {
        Dialect::Sqlite
    }
}

fn is_safe_ident_segment(seg: &str) -> bool {
    let mut chars = seg.chars();
    let Some(first) = chars.next() else {
        return false;
    };
    if !(first.is_ascii_alphabetic() || first == '_' || first.is_alphabetic()) {
        return false;
    }
    chars.all(|c| c.is_ascii_alphanumeric() || c == '_' || c.is_alphanumeric())
}

fn parse_ident_path(raw: &str, max_parts: usize) -> Result<Vec<String>, String> {
    let trimmed = raw.trim();
    if trimmed.is_empty() {
        return Err("标识符不能为空".to_string());
    }
    if trimmed.contains('\0') {
        return Err("标识符包含 NUL 字符".to_string());
    }
    let parts: Vec<&str> = trimmed.split('.').collect();
    if parts.is_empty() || parts.len() > max_parts {
        return Err(format!("标识符段数超出限制: \"{trimmed}\""));
    }
    let mut out = Vec::with_capacity(parts.len());
    for part in parts {
        if !is_safe_ident_segment(part) {
            return Err(format!("标识符包含非法字符: \"{trimmed}\""));
        }
        out.push(part.to_string());
    }
    Ok(out)
}

fn render_ident_path(dialect: Dialect, parts: &[String]) -> String {
    parts
        .iter()
        .map(|seg| quote_ident(dialect, seg).unwrap_or_else(|_| seg.clone()))
        .collect::<Vec<_>>()
        .join(".")
}

fn validate_condition_expr(cond: &str) -> Result<String, String> {
    let trimmed = cond.trim();
    if trimmed.is_empty() {
        return Err("条件表达式不能为空".to_string());
    }
    if trimmed.contains('\0') {
        return Err("条件表达式包含非法 NUL 字符".to_string());
    }
    let bytes = trimmed.as_bytes();
    let len = bytes.len();
    let mut i = 0usize;
    while i < len {
        match bytes[i] {
            b'\'' => {
                i += 1;
                let mut closed = false;
                while i < len {
                    if bytes[i] == b'\'' {
                        if i + 1 < len && bytes[i + 1] == b'\'' {
                            i += 2;
                            continue;
                        }
                        i += 1;
                        closed = true;
                        break;
                    }
                    i += 1;
                }
                if !closed {
                    return Err("条件表达式存在未闭合的单引号字符串".to_string());
                }
            }
            b';' => {
                return Err("条件表达式禁止包含分号 ';'".to_string());
            }
            b'-' if i + 1 < len && bytes[i + 1] == b'-' => {
                return Err("条件表达式禁止包含 SQL 注释 '--'".to_string());
            }
            b'/' if i + 1 < len && bytes[i + 1] == b'*' => {
                return Err("条件表达式禁止包含 SQL 块注释 '/*'".to_string());
            }
            b'*' if i + 1 < len && bytes[i + 1] == b'/' => {
                return Err("条件表达式禁止包含 SQL 块注释 '*/'".to_string());
            }
            _ => i += 1,
        }
    }
    Ok(trimmed.to_string())
}

fn cond_has_placeholder(cond: &str) -> bool {
    let bytes = cond.as_bytes();
    let len = bytes.len();
    let mut i = 0usize;
    while i < len {
        match bytes[i] {
            b'\'' => {
                i += 1;
                while i < len {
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
            b'?' => return true,
            b'$' if i + 1 < len && bytes[i + 1].is_ascii_digit() => return true,
            _ => i += 1,
        }
    }
    false
}

fn json_value_to_sql_value(val: Value) -> SqlValue {
    match val {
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
        Value::Array(_) | Value::Object(_) => SqlValue::Text(val.to_string()),
    }
}

fn extract_where_params(cond: &str, arg: DynamicArgValue) -> Result<Vec<SqlValue>, String> {
    match arg {
        DynamicArgValue::Null => Ok(Vec::new()),
        DynamicArgValue::Bool(b) => Ok(vec![SqlValue::Bool(b)]),
        DynamicArgValue::Int(i) => Ok(vec![SqlValue::Int(i)]),
        DynamicArgValue::UInt(u) => Ok(vec![SqlValue::UInt(u)]),
        DynamicArgValue::Float(f) => Ok(vec![SqlValue::Float(f)]),
        DynamicArgValue::Bytes(b) => Ok(vec![SqlValue::Bytes(b)]),
        DynamicArgValue::Text(s) => {
            let trimmed = s.trim();
            if trimmed.is_empty() && !cond_has_placeholder(cond) {
                return Ok(Vec::new());
            }
            if trimmed.starts_with('[') {
                if let Ok(Value::Array(items)) = serde_json::from_str::<Value>(trimmed) {
                    return Ok(items.into_iter().map(json_value_to_sql_value).collect());
                }
            }
            Ok(vec![SqlValue::Text(s)])
        }
        DynamicArgValue::Json(j) => {
            let trimmed = j.trim();
            if trimmed.is_empty() {
                return Ok(Vec::new());
            }
            let parsed: Value =
                serde_json::from_str(trimmed).map_err(|e| format!("条件参数 JSON 解析失败: {e}"))?;
            match parsed {
                Value::Null => {
                    if cond_has_placeholder(cond) {
                        Ok(vec![SqlValue::Null])
                    } else {
                        Ok(Vec::new())
                    }
                }
                Value::Array(items) => Ok(items.into_iter().map(json_value_to_sql_value).collect()),
                other => Ok(vec![json_value_to_sql_value(other)]),
            }
        }
    }
}

/// 解析 `可选条件` 参数：空文本、零值、假、空 JSON/空数组或省略时返回 `None`（跳过该条件）。
fn extract_optional_cond_params(arg: DynamicArgValue) -> Option<Vec<SqlValue>> {
    match arg {
        DynamicArgValue::Null => None,
        DynamicArgValue::Bool(false) => None,
        DynamicArgValue::Bool(true) => Some(vec![SqlValue::Bool(true)]),
        DynamicArgValue::Int(0) => None,
        DynamicArgValue::Int(i) => Some(vec![SqlValue::Int(i)]),
        DynamicArgValue::UInt(0) => None,
        DynamicArgValue::UInt(u) => Some(vec![SqlValue::UInt(u)]),
        DynamicArgValue::Float(f) if f == 0.0 || f.is_nan() => None,
        DynamicArgValue::Float(f) => Some(vec![SqlValue::Float(f)]),
        DynamicArgValue::Text(s) if s.is_empty() => None,
        DynamicArgValue::Text(s) => Some(vec![SqlValue::Text(s)]),
        DynamicArgValue::Bytes(b) if b.is_empty() => None,
        DynamicArgValue::Bytes(b) => Some(vec![SqlValue::Bytes(b)]),
        DynamicArgValue::Json(j) => {
            let trimmed = j.trim();
            if trimmed.is_empty() {
                return None;
            }
            let parsed: Value = serde_json::from_str(trimmed).ok()?;
            match parsed {
                Value::Null => None,
                Value::Bool(false) => None,
                Value::Bool(true) => Some(vec![SqlValue::Bool(true)]),
                Value::Number(ref n) => {
                    if n.as_i64() == Some(0) || n.as_u64() == Some(0) || n.as_f64() == Some(0.0) {
                        None
                    } else {
                        Some(vec![json_value_to_sql_value(parsed)])
                    }
                }
                Value::String(ref s) if s.is_empty() => None,
                Value::String(s) => Some(vec![SqlValue::Text(s)]),
                Value::Array(items) if items.is_empty() => None,
                Value::Array(items) => Some(items.into_iter().map(json_value_to_sql_value).collect()),
                other => Some(vec![json_value_to_sql_value(other)]),
            }
        }
    }
}

/// 解析 `范围条件` 边界值：省略、空文本或 JSON null 跳过，显式传入的数值（含 0）保留。
fn extract_range_bound(arg: DynamicArgValue) -> Option<SqlValue> {
    match arg {
        DynamicArgValue::Null => None,
        DynamicArgValue::Text(s) if s.is_empty() => None,
        DynamicArgValue::Text(s) => Some(SqlValue::Text(s)),
        DynamicArgValue::Bool(b) => Some(SqlValue::Bool(b)),
        DynamicArgValue::Int(i) => Some(SqlValue::Int(i)),
        DynamicArgValue::UInt(u) => Some(SqlValue::UInt(u)),
        DynamicArgValue::Float(f) if f.is_nan() => None,
        DynamicArgValue::Float(f) => Some(SqlValue::Float(f)),
        DynamicArgValue::Bytes(b) if b.is_empty() => None,
        DynamicArgValue::Bytes(b) => Some(SqlValue::Bytes(b)),
        DynamicArgValue::Json(j) => {
            let trimmed = j.trim();
            if trimmed.is_empty() {
                return None;
            }
            let parsed: Value = serde_json::from_str(trimmed).ok()?;
            match parsed {
                Value::Null => None,
                Value::String(ref s) if s.is_empty() => None,
                other => Some(json_value_to_sql_value(other)),
            }
        }
    }
}

const ALLOWED_SELECT_FUNCS: &[&str] = &[
    "COUNT", "SUM", "AVG", "MIN", "MAX", "COALESCE", "LOWER", "UPPER", "LENGTH", "TRIM",
];

fn split_top_level_commas(input: &str) -> Result<Vec<&str>, String> {
    let mut parts = Vec::new();
    let mut depth = 0i32;
    let mut start = 0usize;
    for (idx, ch) in input.char_indices() {
        match ch {
            '(' => {
                depth += 1;
                if depth > 1 {
                    return Err("选择列不支持多层嵌套括号表达式".to_string());
                }
            }
            ')' => {
                depth -= 1;
                if depth < 0 {
                    return Err("选择列括号不匹配".to_string());
                }
            }
            ',' if depth == 0 => {
                parts.push(&input[start..idx]);
                start = idx + 1;
            }
            _ => {}
        }
    }
    if depth != 0 {
        return Err("选择列括号未闭合".to_string());
    }
    parts.push(&input[start..]);
    Ok(parts)
}

fn parse_alias_tail(tokens: &[&str]) -> Result<Option<String>, String> {
    match tokens {
        [] => Ok(None),
        [kw, alias] if kw.eq_ignore_ascii_case("AS") => {
            if !is_safe_ident_segment(alias) {
                return Err(format!("非法列别名: \"{alias}\""));
            }
            Ok(Some((*alias).to_string()))
        }
        [alias] => {
            if !is_safe_ident_segment(alias) {
                return Err(format!("非法列别名: \"{alias}\""));
            }
            Ok(Some((*alias).to_string()))
        }
        _ => Err(format!("无法识别的列别名片段: \"{}\"", tokens.join(" "))),
    }
}

fn parse_select_expr(raw: &str) -> Result<Option<Vec<SelectItem>>, String> {
    let trimmed = raw.trim();
    if trimmed.is_empty() || trimmed == "*" {
        return Ok(None);
    }
    if trimmed.contains('\0')
        || trimmed.contains(';')
        || trimmed.contains("--")
        || trimmed.contains("/*")
        || trimmed.contains("*/")
        || trimmed.contains('\'')
        || trimmed.contains('"')
        || trimmed.contains('`')
    {
        return Err(format!("包含禁止字符: \"{trimmed}\""));
    }

    let chunks = split_top_level_commas(trimmed)?;
    let mut out = Vec::with_capacity(chunks.len());
    for chunk in chunks {
        let item = chunk.trim();
        if item.is_empty() {
            return Err("选择列包含空项".to_string());
        }
        if item == "*" {
            out.push(SelectItem::Star);
            continue;
        }
        if let Some(prefix) = item.strip_suffix(".*") {
            let tbl = parse_ident_path(prefix, 2)?;
            out.push(SelectItem::TableStar(tbl));
            continue;
        }
        if let Some(open_idx) = item.find('(') {
            let close_idx = item
                .rfind(')')
                .ok_or_else(|| format!("函数调用缺少右括号: \"{item}\""))?;
            if close_idx < open_idx {
                return Err(format!("函数调用括号顺序非法: \"{item}\""));
            }
            let fn_name = item[..open_idx].trim().to_ascii_uppercase();
            if !ALLOWED_SELECT_FUNCS.contains(&fn_name.as_str()) {
                return Err(format!("不支持的选择列函数: \"{fn_name}\""));
            }
            let inner_raw = item[open_idx + 1..close_idx].trim();
            if inner_raw.is_empty() {
                return Err(format!("函数 \"{fn_name}\" 参数不能为空"));
            }
            let (distinct, inner_rest) = if inner_raw.len() > 9
                && inner_raw[..8].eq_ignore_ascii_case("DISTINCT")
                && inner_raw.as_bytes()[8].is_ascii_whitespace()
            {
                (true, inner_raw[8..].trim())
            } else {
                (false, inner_raw)
            };
            let mut fn_args = Vec::new();
            for a in inner_rest.split(',') {
                let at = a.trim();
                if at == "*" {
                    fn_args.push(FuncArg::Star);
                } else {
                    fn_args.push(FuncArg::Column(parse_ident_path(at, 2)?));
                }
            }
            let tail_tokens: Vec<&str> = item[close_idx + 1..].split_whitespace().collect();
            let alias = parse_alias_tail(&tail_tokens)?;
            out.push(SelectItem::Func {
                name: fn_name,
                distinct,
                args: fn_args,
                alias,
            });
            continue;
        }

        let tokens: Vec<&str> = item.split_whitespace().collect();
        if tokens.is_empty() {
            return Err("选择列包含空项".to_string());
        }
        let (distinct, rest) = if tokens[0].eq_ignore_ascii_case("DISTINCT") {
            (true, &tokens[1..])
        } else {
            (false, &tokens[..])
        };
        if rest.is_empty() {
            return Err("DISTINCT 后缺少列名".to_string());
        }
        let col = parse_ident_path(rest[0], 2)?;
        let alias = parse_alias_tail(&rest[1..])?;
        out.push(SelectItem::Column {
            distinct,
            col,
            alias,
        });
    }
    Ok(Some(out))
}

fn parse_order_by_expr(raw: &str) -> Result<Vec<OrderTerm>, String> {
    let trimmed = raw.trim();
    if trimmed.contains('\0')
        || trimmed.contains(';')
        || trimmed.contains("--")
        || trimmed.contains("/*")
        || trimmed.contains("*/")
        || trimmed.contains('\'')
        || trimmed.contains('"')
        || trimmed.contains('`')
        || trimmed.contains('(')
        || trimmed.contains(')')
    {
        return Err(format!("包含禁止字符: \"{trimmed}\""));
    }

    let mut out = Vec::new();
    for chunk in trimmed.split(',') {
        let item = chunk.trim();
        if item.is_empty() {
            return Err("排序表达式包含空项".to_string());
        }
        let tokens: Vec<&str> = item.split_whitespace().collect();
        let col = parse_ident_path(tokens[0], 2)?;
        let mut idx = 1usize;
        let mut dir = OrderDir::Default;
        let mut nulls = OrderNulls::Default;

        if idx < tokens.len() {
            if tokens[idx].eq_ignore_ascii_case("ASC") {
                dir = OrderDir::Asc;
                idx += 1;
            } else if tokens[idx].eq_ignore_ascii_case("DESC") {
                dir = OrderDir::Desc;
                idx += 1;
            }
        }
        if idx + 1 < tokens.len() && tokens[idx].eq_ignore_ascii_case("NULLS") {
            if tokens[idx + 1].eq_ignore_ascii_case("FIRST") {
                nulls = OrderNulls::First;
                idx += 2;
            } else if tokens[idx + 1].eq_ignore_ascii_case("LAST") {
                nulls = OrderNulls::Last;
                idx += 2;
            } else {
                return Err(format!("非法 NULLS 排序方向: \"{}\"", tokens[idx + 1]));
            }
        }
        if idx != tokens.len() {
            return Err(format!("排序表达式包含未知标记: \"{}\"", tokens[idx]));
        }
        out.push(OrderTerm { col, dir, nulls });
    }
    Ok(out)
}

fn render_select_items(items: Option<&[SelectItem]>, dialect: Dialect) -> String {
    let Some(list) = items else {
        return "*".to_string();
    };
    list.iter()
        .map(|it| match it {
            SelectItem::Star => "*".to_string(),
            SelectItem::TableStar(tbl) => format!("{}.*", render_ident_path(dialect, tbl)),
            SelectItem::Column {
                distinct,
                col,
                alias,
            } => {
                let mut s = String::new();
                if *distinct {
                    s.push_str("DISTINCT ");
                }
                s.push_str(&render_ident_path(dialect, col));
                if let Some(a) = alias {
                    s.push_str(" AS ");
                    s.push_str(&quote_ident(dialect, a).unwrap_or_else(|_| a.clone()));
                }
                s
            }
            SelectItem::Func {
                name,
                distinct,
                args,
                alias,
            } => {
                let rendered_args: Vec<String> = args
                    .iter()
                    .map(|a| match a {
                        FuncArg::Star => "*".to_string(),
                        FuncArg::Column(c) => render_ident_path(dialect, c),
                    })
                    .collect();
                let mut s = if *distinct {
                    format!("{name}(DISTINCT {})", rendered_args.join(", "))
                } else {
                    format!("{name}({})", rendered_args.join(", "))
                };
                if let Some(a) = alias {
                    s.push_str(" AS ");
                    s.push_str(&quote_ident(dialect, a).unwrap_or_else(|_| a.clone()));
                }
                s
            }
        })
        .collect::<Vec<_>>()
        .join(", ")
}

fn render_where_part(part: &WherePart, dialect: Dialect) -> String {
    match part {
        WherePart::Raw(cond) => format!("({cond})"),
        WherePart::Like { col } => format!("({} LIKE ?)", render_ident_path(dialect, col)),
        WherePart::Compare { col, op } => format!("({} {op} ?)", render_ident_path(dialect, col)),
    }
}

fn render_order_term(term: &OrderTerm, dialect: Dialect) -> String {
    let mut s = render_ident_path(dialect, &term.col);
    match term.dir {
        OrderDir::Default => {}
        OrderDir::Asc => s.push_str(" ASC"),
        OrderDir::Desc => s.push_str(" DESC"),
    }
    match term.nulls {
        OrderNulls::Default => {}
        OrderNulls::First => s.push_str(" NULLS FIRST"),
        OrderNulls::Last => s.push_str(" NULLS LAST"),
    }
    s
}
