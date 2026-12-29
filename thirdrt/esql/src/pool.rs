//! 跨平台统一异步数据库连接池（SQLite / MySQL / PostgreSQL）与 ACID 事务实现。

use std::sync::atomic::{AtomicI64, Ordering};
use std::sync::{Arc, RwLock};
use std::time::Duration;

use sqlx::mysql::MySqlPoolOptions;
use sqlx::postgres::PgPoolOptions;
use sqlx::sqlite::SqlitePoolOptions;
use sqlx::{MySql, MySqlPool, PgPool, Postgres, Sqlite, SqlitePool, Transaction};

use crate::dialect::{build_sqlite_options, parse_dsn, rewrite_placeholders, Dialect};
use crate::runtime::{
    block_on, ensure_rustls_provider, is_shutdown, spawn_async_fallible_bool,
    spawn_async_fallible_i64, spawn_async_fallible_text,
};
use crate::value::{
    bind_mysql, bind_postgres, bind_sqlite, decode_mysql_row, decode_postgres_row,
    decode_sqlite_row, parse_params_json, row_to_json_string, rows_to_json_string, SqlRowData,
    SqlValue,
};

#[derive(Clone)]
pub enum BackendPool {
    Sqlite(SqlitePool),
    MySql(MySqlPool),
    Postgres(PgPool),
}

impl BackendPool {
    #[inline]
    pub fn dialect(&self) -> Dialect {
        match self {
            BackendPool::Sqlite(_) => Dialect::Sqlite,
            BackendPool::MySql(_) => Dialect::MySql,
            BackendPool::Postgres(_) => Dialect::Postgres,
        }
    }

    pub async fn ping(&self) -> Result<(), String> {
        match self {
            BackendPool::Sqlite(p) => {
                sqlx::query("SELECT 1")
                    .execute(p)
                    .await
                    .map(|_| ())
                    .map_err(|e| format!("SQLite 心跳失败: {e}"))
            }
            BackendPool::MySql(p) => {
                sqlx::query("SELECT 1")
                    .execute(p)
                    .await
                    .map(|_| ())
                    .map_err(|e| format!("MySQL 心跳失败: {e}"))
            }
            BackendPool::Postgres(p) => {
                sqlx::query("SELECT 1")
                    .execute(p)
                    .await
                    .map(|_| ())
                    .map_err(|e| format!("PostgreSQL 心跳失败: {e}"))
            }
        }
    }

    pub async fn close(&self) {
        match self {
            BackendPool::Sqlite(p) => p.close().await,
            BackendPool::MySql(p) => p.close().await,
            BackendPool::Postgres(p) => p.close().await,
        }
    }

    /// 执行非查询 SQL，返回 `(rows_affected, last_insert_id)`。
    pub async fn execute_params(
        &self,
        sql: &str,
        params: &[SqlValue],
    ) -> Result<(i64, i64), String> {
        let dialect = self.dialect();
        let (rewritten, eff_params) = rewrite_placeholders(sql, dialect, params)?;
        match self {
            BackendPool::Sqlite(p) => {
                let q = bind_sqlite(sqlx::query(&rewritten), &eff_params);
                let res = q
                    .execute(p)
                    .await
                    .map_err(|e| format!("SQLite 执行失败: {e}"))?;
                Ok((res.rows_affected() as i64, res.last_insert_rowid()))
            }
            BackendPool::MySql(p) => {
                let q = bind_mysql(sqlx::query(&rewritten), &eff_params);
                let res = q
                    .execute(p)
                    .await
                    .map_err(|e| format!("MySQL 执行失败: {e}"))?;
                Ok((res.rows_affected() as i64, res.last_insert_id() as i64))
            }
            BackendPool::Postgres(p) => {
                let q = bind_postgres(sqlx::query(&rewritten), &eff_params);
                let res = q
                    .execute(p)
                    .await
                    .map_err(|e| format!("PostgreSQL 执行失败: {e}"))?;
                Ok((res.rows_affected() as i64, 0))
            }
        }
    }

    /// 执行查询并返回全部解码行。
    pub async fn query_rows(
        &self,
        sql: &str,
        params: &[SqlValue],
    ) -> Result<Vec<SqlRowData>, String> {
        let dialect = self.dialect();
        let (rewritten, eff_params) = rewrite_placeholders(sql, dialect, params)?;
        match self {
            BackendPool::Sqlite(p) => {
                let q = bind_sqlite(sqlx::query(&rewritten), &eff_params);
                let rows = q
                    .fetch_all(p)
                    .await
                    .map_err(|e| format!("SQLite 查询失败: {e}"))?;
                Ok(rows.iter().map(decode_sqlite_row).collect())
            }
            BackendPool::MySql(p) => {
                let q = bind_mysql(sqlx::query(&rewritten), &eff_params);
                let rows = q
                    .fetch_all(p)
                    .await
                    .map_err(|e| format!("MySQL 查询失败: {e}"))?;
                Ok(rows.iter().map(decode_mysql_row).collect())
            }
            BackendPool::Postgres(p) => {
                let q = bind_postgres(sqlx::query(&rewritten), &eff_params);
                let rows = q
                    .fetch_all(p)
                    .await
                    .map_err(|e| format!("PostgreSQL 查询失败: {e}"))?;
                Ok(rows.iter().map(decode_postgres_row).collect())
            }
        }
    }

    /// 执行查询并返回首行（无结果返回 `Ok(None)`）。
    pub async fn query_one_row(
        &self,
        sql: &str,
        params: &[SqlValue],
    ) -> Result<Option<SqlRowData>, String> {
        let dialect = self.dialect();
        let (rewritten, eff_params) = rewrite_placeholders(sql, dialect, params)?;
        match self {
            BackendPool::Sqlite(p) => {
                let q = bind_sqlite(sqlx::query(&rewritten), &eff_params);
                let row = q
                    .fetch_optional(p)
                    .await
                    .map_err(|e| format!("SQLite 查询失败: {e}"))?;
                Ok(row.as_ref().map(decode_sqlite_row))
            }
            BackendPool::MySql(p) => {
                let q = bind_mysql(sqlx::query(&rewritten), &eff_params);
                let row = q
                    .fetch_optional(p)
                    .await
                    .map_err(|e| format!("MySQL 查询失败: {e}"))?;
                Ok(row.as_ref().map(decode_mysql_row))
            }
            BackendPool::Postgres(p) => {
                let q = bind_postgres(sqlx::query(&rewritten), &eff_params);
                let row = q
                    .fetch_optional(p)
                    .await
                    .map_err(|e| format!("PostgreSQL 查询失败: {e}"))?;
                Ok(row.as_ref().map(decode_postgres_row))
            }
        }
    }

    pub async fn begin(&self) -> Result<BackendTx, String> {
        match self {
            BackendPool::Sqlite(p) => p
                .begin()
                .await
                .map(BackendTx::Sqlite)
                .map_err(|e| format!("SQLite 开启事务失败: {e}")),
            BackendPool::MySql(p) => p
                .begin()
                .await
                .map(BackendTx::MySql)
                .map_err(|e| format!("MySQL 开启事务失败: {e}")),
            BackendPool::Postgres(p) => p
                .begin()
                .await
                .map(BackendTx::Postgres)
                .map_err(|e| format!("PostgreSQL 开启事务失败: {e}")),
        }
    }
}

pub enum BackendTx {
    Sqlite(Transaction<'static, Sqlite>),
    MySql(Transaction<'static, MySql>),
    Postgres(Transaction<'static, Postgres>),
}

impl BackendTx {
    #[inline]
    pub fn dialect(&self) -> Dialect {
        match self {
            BackendTx::Sqlite(_) => Dialect::Sqlite,
            BackendTx::MySql(_) => Dialect::MySql,
            BackendTx::Postgres(_) => Dialect::Postgres,
        }
    }

    pub async fn execute_params(
        &mut self,
        sql: &str,
        params: &[SqlValue],
    ) -> Result<(i64, i64), String> {
        let dialect = self.dialect();
        let (rewritten, eff_params) = rewrite_placeholders(sql, dialect, params)?;
        match self {
            BackendTx::Sqlite(tx) => {
                let q = bind_sqlite(sqlx::query(&rewritten), &eff_params);
                let res = q
                    .execute(&mut **tx)
                    .await
                    .map_err(|e| format!("SQLite 事务执行失败: {e}"))?;
                Ok((res.rows_affected() as i64, res.last_insert_rowid()))
            }
            BackendTx::MySql(tx) => {
                let q = bind_mysql(sqlx::query(&rewritten), &eff_params);
                let res = q
                    .execute(&mut **tx)
                    .await
                    .map_err(|e| format!("MySQL 事务执行失败: {e}"))?;
                Ok((res.rows_affected() as i64, res.last_insert_id() as i64))
            }
            BackendTx::Postgres(tx) => {
                let q = bind_postgres(sqlx::query(&rewritten), &eff_params);
                let res = q
                    .execute(&mut **tx)
                    .await
                    .map_err(|e| format!("PostgreSQL 事务执行失败: {e}"))?;
                Ok((res.rows_affected() as i64, 0))
            }
        }
    }

    pub async fn query_rows(
        &mut self,
        sql: &str,
        params: &[SqlValue],
    ) -> Result<Vec<SqlRowData>, String> {
        let dialect = self.dialect();
        let (rewritten, eff_params) = rewrite_placeholders(sql, dialect, params)?;
        match self {
            BackendTx::Sqlite(tx) => {
                let q = bind_sqlite(sqlx::query(&rewritten), &eff_params);
                let rows = q
                    .fetch_all(&mut **tx)
                    .await
                    .map_err(|e| format!("SQLite 事务查询失败: {e}"))?;
                Ok(rows.iter().map(decode_sqlite_row).collect())
            }
            BackendTx::MySql(tx) => {
                let q = bind_mysql(sqlx::query(&rewritten), &eff_params);
                let rows = q
                    .fetch_all(&mut **tx)
                    .await
                    .map_err(|e| format!("MySQL 事务查询失败: {e}"))?;
                Ok(rows.iter().map(decode_mysql_row).collect())
            }
            BackendTx::Postgres(tx) => {
                let q = bind_postgres(sqlx::query(&rewritten), &eff_params);
                let rows = q
                    .fetch_all(&mut **tx)
                    .await
                    .map_err(|e| format!("PostgreSQL 事务查询失败: {e}"))?;
                Ok(rows.iter().map(decode_postgres_row).collect())
            }
        }
    }

    pub async fn commit(self) -> Result<(), String> {
        match self {
            BackendTx::Sqlite(tx) => tx
                .commit()
                .await
                .map_err(|e| format!("SQLite 事务提交失败: {e}")),
            BackendTx::MySql(tx) => tx
                .commit()
                .await
                .map_err(|e| format!("MySQL 事务提交失败: {e}")),
            BackendTx::Postgres(tx) => tx
                .commit()
                .await
                .map_err(|e| format!("PostgreSQL 事务提交失败: {e}")),
        }
    }

    pub async fn rollback(self) -> Result<(), String> {
        match self {
            BackendTx::Sqlite(tx) => tx
                .rollback()
                .await
                .map_err(|e| format!("SQLite 事务回滚失败: {e}")),
            BackendTx::MySql(tx) => tx
                .rollback()
                .await
                .map_err(|e| format!("MySQL 事务回滚失败: {e}")),
            BackendTx::Postgres(tx) => tx
                .rollback()
                .await
                .map_err(|e| format!("PostgreSQL 事务回滚失败: {e}")),
        }
    }
}

/// 建立连接池的异步核心逻辑。
async fn connect_backend(
    dsn: &str,
    max_conns: i32,
    timeout_ms: i32,
) -> Result<BackendPool, String> {
    ensure_rustls_provider();
    let parsed = parse_dsn(dsn)?;
    let max_c = if max_conns <= 0 {
        10u32
    } else {
        (max_conns as u32).clamp(1, 200)
    };
    let dur = Duration::from_millis(if timeout_ms <= 0 {
        10_000u64
    } else {
        (timeout_ms as u64).clamp(100, 300_000)
    });

    match parsed.dialect {
        Dialect::Sqlite => {
            let opts = build_sqlite_options(&parsed)?;
            let mut builder = SqlitePoolOptions::new().acquire_timeout(dur);
            if parsed.sqlite_in_memory {
                // SQLite 内存库若开启多连接会彼此隔离成多个空库，强制单连接并禁用空闲回收。
                builder = builder
                    .max_connections(1)
                    .min_connections(1)
                    .idle_timeout(None)
                    .max_lifetime(None);
            } else {
                builder = builder.max_connections(max_c);
            }
            let pool = builder
                .connect_with(opts)
                .await
                .map_err(|e| format!("连接 SQLite 失败: {e}"))?;
            Ok(BackendPool::Sqlite(pool))
        }
        Dialect::MySql => {
            let pool = MySqlPoolOptions::new()
                .max_connections(max_c)
                .acquire_timeout(dur)
                .connect(&parsed.normalized_url)
                .await
                .map_err(|e| format!("连接 MySQL 失败: {e}"))?;
            Ok(BackendPool::MySql(pool))
        }
        Dialect::Postgres => {
            let pool = PgPoolOptions::new()
                .max_connections(max_c)
                .acquire_timeout(dur)
                .connect(&parsed.normalized_url)
                .await
                .map_err(|e| format!("连接 PostgreSQL 失败: {e}"))?;
            Ok(BackendPool::Postgres(pool))
        }
    }
}

// ============================================================================
// SqlPoolInner (Datatype 0: 数据库连接池)
// ============================================================================

pub struct SqlPoolInner {
    backend: RwLock<Option<BackendPool>>,
    last_error: RwLock<String>,
    last_insert_id: AtomicI64,
}

impl Default for SqlPoolInner {
    fn default() -> Self {
        Self::new()
    }
}

impl SqlPoolInner {
    pub fn new() -> Self {
        Self {
            backend: RwLock::new(None),
            last_error: RwLock::new(String::new()),
            last_insert_id: AtomicI64::new(0),
        }
    }

    pub fn set_last_error(&self, msg: &str) {
        if let Ok(mut g) = self.last_error.write() {
            g.clear();
            g.push_str(msg);
        }
    }

    pub fn clear_last_error(&self) {
        if let Ok(mut g) = self.last_error.write() {
            g.clear();
        }
    }

    pub fn last_error(&self) -> String {
        self.last_error
            .read()
            .map(|g| g.clone())
            .unwrap_or_default()
    }

    pub fn last_insert_id(&self) -> i64 {
        self.last_insert_id.load(Ordering::Acquire)
    }

    pub fn set_last_insert_id(&self, id: i64) {
        self.last_insert_id.store(id, Ordering::Release);
    }

    pub fn clone_backend(&self) -> Result<BackendPool, String> {
        self.backend
            .read()
            .ok()
            .and_then(|g| g.clone())
            .ok_or_else(|| "数据库连接池尚未连接".to_string())
    }

    pub fn is_connected(&self) -> bool {
        self.backend
            .read()
            .map(|g| g.is_some())
            .unwrap_or(false)
    }

    pub fn dialect(&self) -> Option<Dialect> {
        self.backend
            .read()
            .ok()
            .and_then(|g| g.as_ref().map(BackendPool::dialect))
    }

    pub fn driver_name(&self) -> &'static str {
        self.dialect().map(Dialect::as_str).unwrap_or("")
    }

    async fn connect_impl(&self, dsn: &str, max_conns: i32, timeout_ms: i32) -> Result<(), String> {
        let new_pool = connect_backend(dsn, max_conns, timeout_ms).await?;
        let old = {
            let mut g = self
                .backend
                .write()
                .map_err(|_| "连接池状态锁异常".to_string())?;
            g.replace(new_pool)
        };
        if let Some(old_pool) = old {
            old_pool.close().await;
        }
        self.last_insert_id.store(0, Ordering::Release);
        self.clear_last_error();
        Ok(())
    }

    pub fn connect_sync(&self, dsn: &str, max_conns: i32, timeout_ms: i32) -> bool {
        match block_on(self.connect_impl(dsn, max_conns, timeout_ms)) {
            Ok(()) => true,
            Err(e) => {
                self.set_last_error(&e);
                false
            }
        }
    }

    pub fn connect_async(
        self: Arc<Self>,
        dsn: String,
        max_conns: i32,
        timeout_ms: i32,
    ) -> i64 {
        spawn_async_fallible_bool("数据库连接池.异步连接", async move {
            match self.connect_impl(&dsn, max_conns, timeout_ms).await {
                Ok(()) => Ok(true),
                Err(e) => {
                    self.set_last_error(&e);
                    Err((-1, e))
                }
            }
        })
    }

    pub fn close(&self) {
        let old = self.backend.write().ok().and_then(|mut g| g.take());
        if let Some(pool) = old {
            if !is_shutdown() {
                let _ = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
                    block_on(pool.close());
                }));
            }
        }
    }

    pub fn ping_sync(&self) -> bool {
        let pool = match self.clone_backend() {
            Ok(p) => p,
            Err(e) => {
                self.set_last_error(&e);
                return false;
            }
        };
        match block_on(pool.ping()) {
            Ok(()) => {
                self.clear_last_error();
                true
            }
            Err(e) => {
                self.set_last_error(&e);
                false
            }
        }
    }

    pub fn execute_typed_sync(
        &self,
        sql: &str,
        params: &[SqlValue],
    ) -> Result<(i64, i64), String> {
        let pool = self.clone_backend()?;
        let (affected, insert_id) = block_on(pool.execute_params(sql, params))?;
        if insert_id != 0 {
            self.last_insert_id.store(insert_id, Ordering::Release);
        }
        self.clear_last_error();
        Ok((affected, insert_id))
    }

    pub fn query_rows_typed_sync(
        &self,
        sql: &str,
        params: &[SqlValue],
    ) -> Result<Vec<SqlRowData>, String> {
        let pool = self.clone_backend()?;
        let rows = block_on(pool.query_rows(sql, params))?;
        self.clear_last_error();
        Ok(rows)
    }

    pub fn query_one_typed_sync(
        &self,
        sql: &str,
        params: &[SqlValue],
    ) -> Result<Option<SqlRowData>, String> {
        let pool = self.clone_backend()?;
        let row = block_on(pool.query_one_row(sql, params))?;
        self.clear_last_error();
        Ok(row)
    }

    pub fn execute_sync(&self, sql: &str, params_json: Option<&str>) -> i64 {
        let params = match parse_params_json(params_json) {
            Ok(p) => p,
            Err(e) => {
                self.set_last_error(&e);
                return -1;
            }
        };
        match self.execute_typed_sync(sql, &params) {
            Ok((affected, _)) => affected,
            Err(e) => {
                self.set_last_error(&e);
                -1
            }
        }
    }

    pub fn execute_async(
        self: Arc<Self>,
        sql: String,
        params_json: Option<String>,
    ) -> i64 {
        spawn_async_fallible_i64("数据库连接池.异步执行", async move {
            let params = match parse_params_json(params_json.as_deref()) {
                Ok(p) => p,
                Err(e) => {
                    self.set_last_error(&e);
                    return Err((-1, e));
                }
            };
            let pool = match self.clone_backend() {
                Ok(p) => p,
                Err(e) => {
                    self.set_last_error(&e);
                    return Err((-1, e));
                }
            };
            match pool.execute_params(&sql, &params).await {
                Ok((affected, insert_id)) => {
                    if insert_id != 0 {
                        self.last_insert_id.store(insert_id, Ordering::Release);
                    }
                    self.clear_last_error();
                    Ok(affected)
                }
                Err(e) => {
                    self.set_last_error(&e);
                    Err((-1, e))
                }
            }
        })
    }

    pub fn query_json_sync(&self, sql: &str, params_json: Option<&str>) -> String {
        let params = match parse_params_json(params_json) {
            Ok(p) => p,
            Err(e) => {
                self.set_last_error(&e);
                return String::new();
            }
        };
        match self.query_rows_typed_sync(sql, &params) {
            Ok(rows) => rows_to_json_string(&rows),
            Err(e) => {
                self.set_last_error(&e);
                String::new()
            }
        }
    }

    pub fn query_json_async(
        self: Arc<Self>,
        sql: String,
        params_json: Option<String>,
    ) -> i64 {
        spawn_async_fallible_text("数据库连接池.异步查询JSON", async move {
            let params = match parse_params_json(params_json.as_deref()) {
                Ok(p) => p,
                Err(e) => {
                    self.set_last_error(&e);
                    return Err((-1, e));
                }
            };
            let pool = match self.clone_backend() {
                Ok(p) => p,
                Err(e) => {
                    self.set_last_error(&e);
                    return Err((-1, e));
                }
            };
            match pool.query_rows(&sql, &params).await {
                Ok(rows) => {
                    self.clear_last_error();
                    Ok(rows_to_json_string(&rows))
                }
                Err(e) => {
                    self.set_last_error(&e);
                    Err((-1, e))
                }
            }
        })
    }

    pub fn query_one_json_sync(&self, sql: &str, params_json: Option<&str>) -> String {
        let params = match parse_params_json(params_json) {
            Ok(p) => p,
            Err(e) => {
                self.set_last_error(&e);
                return String::new();
            }
        };
        match self.query_one_typed_sync(sql, &params) {
            Ok(Some(row)) => row_to_json_string(&row),
            Ok(None) => String::new(),
            Err(e) => {
                self.set_last_error(&e);
                String::new()
            }
        }
    }

    pub fn query_one_json_async(
        self: Arc<Self>,
        sql: String,
        params_json: Option<String>,
    ) -> i64 {
        spawn_async_fallible_text("数据库连接池.异步查询单行JSON", async move {
            let params = match parse_params_json(params_json.as_deref()) {
                Ok(p) => p,
                Err(e) => {
                    self.set_last_error(&e);
                    return Err((-1, e));
                }
            };
            let pool = match self.clone_backend() {
                Ok(p) => p,
                Err(e) => {
                    self.set_last_error(&e);
                    return Err((-1, e));
                }
            };
            match pool.query_one_row(&sql, &params).await {
                Ok(Some(row)) => {
                    self.clear_last_error();
                    Ok(row_to_json_string(&row))
                }
                Ok(None) => {
                    self.clear_last_error();
                    Ok(String::new())
                }
                Err(e) => {
                    self.set_last_error(&e);
                    Err((-1, e))
                }
            }
        })
    }

    pub fn query_scalar_text_sync(
        &self,
        sql: &str,
        params_json: Option<&str>,
        default_val: &str,
    ) -> String {
        let params = match parse_params_json(params_json) {
            Ok(p) => p,
            Err(e) => {
                self.set_last_error(&e);
                return default_val.to_string();
            }
        };
        match self.query_one_typed_sync(sql, &params) {
            Ok(Some(row)) => row
                .columns
                .first()
                .and_then(|(_, v)| v.as_text())
                .unwrap_or_else(|| default_val.to_string()),
            Ok(None) => default_val.to_string(),
            Err(e) => {
                self.set_last_error(&e);
                default_val.to_string()
            }
        }
    }

    pub fn query_scalar_int_sync(
        &self,
        sql: &str,
        params_json: Option<&str>,
        default_val: i64,
    ) -> i64 {
        let params = match parse_params_json(params_json) {
            Ok(p) => p,
            Err(e) => {
                self.set_last_error(&e);
                return default_val;
            }
        };
        match self.query_one_typed_sync(sql, &params) {
            Ok(Some(row)) => row
                .columns
                .first()
                .and_then(|(_, v)| v.as_i64())
                .unwrap_or(default_val),
            Ok(None) => default_val,
            Err(e) => {
                self.set_last_error(&e);
                default_val
            }
        }
    }

    pub fn begin_tx_sync(&self) -> Arc<SqlTxInner> {
        let pool = match self.clone_backend() {
            Ok(p) => p,
            Err(e) => {
                self.set_last_error(&e);
                return Arc::new(SqlTxInner::new_with_error(e));
            }
        };
        match block_on(pool.begin()) {
            Ok(tx) => {
                self.clear_last_error();
                Arc::new(SqlTxInner::new_active(tx))
            }
            Err(e) => {
                self.set_last_error(&e);
                Arc::new(SqlTxInner::new_with_error(e))
            }
        }
    }
}

// ============================================================================
// SqlTxInner (Datatype 1: 数据库事务)
// ============================================================================

pub struct SqlTxInner {
    tx: tokio::sync::Mutex<Option<BackendTx>>,
    last_error: RwLock<String>,
    last_insert_id: AtomicI64,
}

impl Default for SqlTxInner {
    fn default() -> Self {
        Self::new_empty()
    }
}

impl SqlTxInner {
    pub fn new_empty() -> Self {
        Self {
            tx: tokio::sync::Mutex::new(None),
            last_error: RwLock::new(String::new()),
            last_insert_id: AtomicI64::new(0),
        }
    }

    pub fn new_with_error(err: String) -> Self {
        Self {
            tx: tokio::sync::Mutex::new(None),
            last_error: RwLock::new(err),
            last_insert_id: AtomicI64::new(0),
        }
    }

    pub fn new_active(tx: BackendTx) -> Self {
        Self {
            tx: tokio::sync::Mutex::new(Some(tx)),
            last_error: RwLock::new(String::new()),
            last_insert_id: AtomicI64::new(0),
        }
    }

    fn set_last_error(&self, msg: &str) {
        if let Ok(mut g) = self.last_error.write() {
            g.clear();
            g.push_str(msg);
        }
    }

    fn clear_last_error(&self) {
        if let Ok(mut g) = self.last_error.write() {
            g.clear();
        }
    }

    pub fn last_error(&self) -> String {
        self.last_error
            .read()
            .map(|g| g.clone())
            .unwrap_or_default()
    }

    pub fn is_active(&self) -> bool {
        block_on(async { self.tx.lock().await.is_some() })
    }

    pub fn execute_sync(&self, sql: &str, params_json: Option<&str>) -> i64 {
        let params = match parse_params_json(params_json) {
            Ok(p) => p,
            Err(e) => {
                self.set_last_error(&e);
                return -1;
            }
        };
        let res = block_on(async {
            let mut guard = self.tx.lock().await;
            let Some(tx) = guard.as_mut() else {
                return Err("数据库事务已结束或未开启".to_string());
            };
            tx.execute_params(sql, &params).await
        });
        match res {
            Ok((affected, insert_id)) => {
                if insert_id != 0 {
                    self.last_insert_id.store(insert_id, Ordering::Release);
                }
                self.clear_last_error();
                affected
            }
            Err(e) => {
                self.set_last_error(&e);
                -1
            }
        }
    }

    pub fn query_json_sync(&self, sql: &str, params_json: Option<&str>) -> String {
        let params = match parse_params_json(params_json) {
            Ok(p) => p,
            Err(e) => {
                self.set_last_error(&e);
                return String::new();
            }
        };
        let res = block_on(async {
            let mut guard = self.tx.lock().await;
            let Some(tx) = guard.as_mut() else {
                return Err("数据库事务已结束或未开启".to_string());
            };
            tx.query_rows(sql, &params).await
        });
        match res {
            Ok(rows) => {
                self.clear_last_error();
                rows_to_json_string(&rows)
            }
            Err(e) => {
                self.set_last_error(&e);
                String::new()
            }
        }
    }

    pub fn commit_sync(&self) -> bool {
        let res = block_on(async {
            let tx = {
                let mut guard = self.tx.lock().await;
                guard.take()
            };
            let Some(tx) = tx else {
                return Err("数据库事务已结束或未开启，无法提交".to_string());
            };
            tx.commit().await
        });
        match res {
            Ok(()) => {
                self.clear_last_error();
                true
            }
            Err(e) => {
                self.set_last_error(&e);
                false
            }
        }
    }

    pub fn rollback_sync(&self) -> bool {
        let res = block_on(async {
            let tx = {
                let mut guard = self.tx.lock().await;
                guard.take()
            };
            let Some(tx) = tx else {
                return Err("数据库事务已结束或未开启，无法回滚".to_string());
            };
            tx.rollback().await
        });
        match res {
            Ok(()) => {
                self.clear_last_error();
                true
            }
            Err(e) => {
                self.set_last_error(&e);
                false
            }
        }
    }
}

impl Drop for SqlTxInner {
    fn drop(&mut self) {
        if let Some(tx) = self.tx.get_mut().take() {
            if !is_shutdown() {
                // 未提交事务在最后一个引用释放时立即显式回滚，确保连接及时归还连接池。
                let _ = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
                    block_on(async move {
                        let _ = tx.rollback().await;
                    });
                }));
            }
        }
    }
}
