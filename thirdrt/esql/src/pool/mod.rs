//! 跨平台统一异步数据库连接池（SQLite / MySQL / PostgreSQL）与 ACID 事务实现。

mod backend;
mod slow_sql;
mod tx;

pub use backend::{BackendPool, BackendTx};
pub use slow_sql::{SlowSqlEntry, SlowSqlMonitor, SLOW_SQL_RING_CAPACITY};
pub use tx::SqlTxInner;

use std::sync::atomic::{AtomicBool, AtomicI64, Ordering};
use std::sync::{Arc, RwLock};
use std::time::Instant;

use crate::dialect::Dialect;
use crate::migration::{get_applied_migrations_async, run_migrations_async};
use crate::runtime::{
    block_on, is_shutdown, spawn_async_fallible_bool, spawn_async_fallible_i32,
    spawn_async_fallible_i64, spawn_async_fallible_text,
};
use crate::value::{
    parse_params_json, row_to_json_string, rows_to_json_string, SqlRowData, SqlValue,
};

use backend::connect_backend;

// ============================================================================
// SqlPoolInner (Datatype 0: 数据库连接池)
// ============================================================================

pub struct SqlPoolInner {
    backend: RwLock<Option<BackendPool>>,
    last_error: RwLock<String>,
    has_error: AtomicBool,
    last_insert_id: AtomicI64,
    slow_sql: Arc<SlowSqlMonitor>,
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
            has_error: AtomicBool::new(false),
            last_insert_id: AtomicI64::new(0),
            slow_sql: Arc::new(SlowSqlMonitor::new()),
        }
    }

    pub fn set_slow_sql_threshold(&self, threshold_ms: i64) {
        self.slow_sql.set_threshold_ms(threshold_ms);
    }

    pub fn slow_sql_logs_json(&self, max_count: i32) -> String {
        self.slow_sql.logs_json(max_count)
    }

    pub fn clear_slow_sql_logs(&self) {
        self.slow_sql.clear();
    }

    #[inline]
    pub fn record_slow_sql_if_needed(
        &self,
        sql: &str,
        start: Instant,
        dialect: Dialect,
        param_count: usize,
        ok: bool,
        error: Option<&str>,
    ) {
        let elapsed_ms = start.elapsed().as_millis() as u64;
        self.slow_sql
            .record_elapsed(sql, elapsed_ms, dialect, param_count, ok, error);
    }

    #[cfg(test)]
    pub fn slow_sql_monitor(&self) -> &SlowSqlMonitor {
        &self.slow_sql
    }

    pub fn set_last_error(&self, msg: &str) {
        if let Ok(mut g) = self.last_error.write() {
            g.clear();
            g.push_str(msg);
            self.has_error.store(!msg.is_empty(), Ordering::Release);
        }
    }

    #[inline]
    pub fn clear_last_error(&self) {
        if !self.has_error.load(Ordering::Acquire) {
            return;
        }
        if let Ok(mut g) = self.last_error.write() {
            g.clear();
            self.has_error.store(false, Ordering::Release);
        }
    }

    pub fn last_error(&self) -> String {
        if !self.has_error.load(Ordering::Acquire) {
            return String::new();
        }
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
        let dialect = pool.dialect();
        let started = self.slow_sql.start_timer();
        let res = block_on(pool.execute_params(sql, params));
        self.slow_sql.finish_timer(
            started,
            sql,
            dialect,
            params.len(),
            res.is_ok(),
            res.as_ref().err().map(String::as_str),
        );
        let (affected, insert_id) = res?;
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
        let dialect = pool.dialect();
        let started = self.slow_sql.start_timer();
        let res = block_on(pool.query_rows(sql, params));
        self.slow_sql.finish_timer(
            started,
            sql,
            dialect,
            params.len(),
            res.is_ok(),
            res.as_ref().err().map(String::as_str),
        );
        let rows = res?;
        self.clear_last_error();
        Ok(rows)
    }

    pub fn query_one_typed_sync(
        &self,
        sql: &str,
        params: &[SqlValue],
    ) -> Result<Option<SqlRowData>, String> {
        let pool = self.clone_backend()?;
        let dialect = pool.dialect();
        let started = self.slow_sql.start_timer();
        let res = block_on(pool.query_one_row(sql, params));
        self.slow_sql.finish_timer(
            started,
            sql,
            dialect,
            params.len(),
            res.is_ok(),
            res.as_ref().err().map(String::as_str),
        );
        let row = res?;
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
            let dialect = pool.dialect();
            let started = self.slow_sql.start_timer();
            let res = pool.execute_params(&sql, &params).await;
            self.slow_sql.finish_timer(
                started,
                &sql,
                dialect,
                params.len(),
                res.is_ok(),
                res.as_ref().err().map(String::as_str),
            );
            match res {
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
            let dialect = pool.dialect();
            let started = self.slow_sql.start_timer();
            let res = pool.query_rows(&sql, &params).await;
            self.slow_sql.finish_timer(
                started,
                &sql,
                dialect,
                params.len(),
                res.is_ok(),
                res.as_ref().err().map(String::as_str),
            );
            match res {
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
            let dialect = pool.dialect();
            let started = self.slow_sql.start_timer();
            let res = pool.query_one_row(&sql, &params).await;
            self.slow_sql.finish_timer(
                started,
                &sql,
                dialect,
                params.len(),
                res.is_ok(),
                res.as_ref().err().map(String::as_str),
            );
            match res {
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
                Arc::new(SqlTxInner::new_active(tx, Arc::clone(&self.slow_sql)))
            }
            Err(e) => {
                self.set_last_error(&e);
                Arc::new(SqlTxInner::new_with_error(e))
            }
        }
    }

    pub fn run_migrations_sync(&self, dir_path: &str, table_name: Option<&str>) -> i32 {
        match block_on(run_migrations_async(self, dir_path, table_name)) {
            Ok(count) => count,
            Err(e) => {
                self.set_last_error(&e);
                -1
            }
        }
    }

    pub fn run_migrations_async(
        self: Arc<Self>,
        dir_path: String,
        table_name: Option<String>,
    ) -> i64 {
        spawn_async_fallible_i32("数据库连接池.异步执行迁移目录", async move {
            match run_migrations_async(&self, &dir_path, table_name.as_deref()).await {
                Ok(count) => Ok(count),
                Err(e) => {
                    self.set_last_error(&e);
                    Err((-1, e))
                }
            }
        })
    }

    pub fn applied_migrations_json_sync(&self, table_name: Option<&str>) -> String {
        match block_on(get_applied_migrations_async(self, table_name)) {
            Ok(json) => json,
            Err(e) => {
                self.set_last_error(&e);
                "[]".to_string()
            }
        }
    }
}

