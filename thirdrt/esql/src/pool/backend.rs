//! SQLite / MySQL / PostgreSQL 底层连接池与事务后端适配。

use std::time::Duration;

use sqlx::mysql::MySqlPoolOptions;
use sqlx::postgres::PgPoolOptions;
use sqlx::sqlite::SqlitePoolOptions;
use sqlx::{MySql, MySqlPool, PgPool, Postgres, Sqlite, SqlitePool, Transaction};

use crate::dialect::{build_sqlite_options, parse_dsn, rewrite_placeholders, Dialect};
use crate::runtime::ensure_rustls_provider;
use crate::value::{
    bind_mysql, bind_postgres, bind_sqlite, decode_mysql_row, decode_postgres_row,
    decode_sqlite_row, SqlRowData, SqlValue,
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
pub(super) async fn connect_backend(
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

