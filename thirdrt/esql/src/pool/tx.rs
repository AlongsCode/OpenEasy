//! `SqlTxInner`（`数据库事务`）ACID 事务包装与析构自动回滚。

use std::sync::atomic::{AtomicBool, AtomicI64, Ordering};
use std::sync::{Arc, RwLock};

use crate::runtime::{block_on, is_shutdown};
use crate::value::{parse_params_json, rows_to_json_string};

use super::backend::BackendTx;
use super::slow_sql::SlowSqlMonitor;

// ============================================================================
// SqlTxInner (Datatype 1: 数据库事务)
// ============================================================================

pub struct SqlTxInner {
    tx: tokio::sync::Mutex<Option<BackendTx>>,
    last_error: RwLock<String>,
    has_error: AtomicBool,
    last_insert_id: AtomicI64,
    slow_sql: Option<Arc<SlowSqlMonitor>>,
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
            has_error: AtomicBool::new(false),
            last_insert_id: AtomicI64::new(0),
            slow_sql: None,
        }
    }

    pub fn new_with_error(err: String) -> Self {
        let non_empty = !err.is_empty();
        Self {
            tx: tokio::sync::Mutex::new(None),
            last_error: RwLock::new(err),
            has_error: AtomicBool::new(non_empty),
            last_insert_id: AtomicI64::new(0),
            slow_sql: None,
        }
    }

    pub fn new_active(tx: BackendTx, slow_sql: Arc<SlowSqlMonitor>) -> Self {
        Self {
            tx: tokio::sync::Mutex::new(Some(tx)),
            last_error: RwLock::new(String::new()),
            has_error: AtomicBool::new(false),
            last_insert_id: AtomicI64::new(0),
            slow_sql: Some(slow_sql),
        }
    }

    fn set_last_error(&self, msg: &str) {
        if let Ok(mut g) = self.last_error.write() {
            g.clear();
            g.push_str(msg);
            self.has_error.store(!msg.is_empty(), Ordering::Release);
        }
    }

    #[inline]
    fn clear_last_error(&self) {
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
        let started = self.slow_sql.as_ref().and_then(|m| m.start_timer());
        let res = block_on(async {
            let mut guard = self.tx.lock().await;
            let Some(tx) = guard.as_mut() else {
                return Err(("数据库事务已结束或未开启".to_string(), None));
            };
            let dialect = tx.dialect();
            tx.execute_params(sql, &params)
                .await
                .map(|r| (r, dialect))
                .map_err(|e| (e, Some(dialect)))
        });
        match res {
            Ok(((affected, insert_id), dialect)) => {
                if let Some(m) = &self.slow_sql {
                    m.finish_timer(started, sql, dialect, params.len(), true, None);
                }
                if insert_id != 0 {
                    self.last_insert_id.store(insert_id, Ordering::Release);
                }
                self.clear_last_error();
                affected
            }
            Err((e, dialect_opt)) => {
                if let (Some(m), Some(dialect)) = (&self.slow_sql, dialect_opt) {
                    m.finish_timer(started, sql, dialect, params.len(), false, Some(&e));
                }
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
        let started = self.slow_sql.as_ref().and_then(|m| m.start_timer());
        let res = block_on(async {
            let mut guard = self.tx.lock().await;
            let Some(tx) = guard.as_mut() else {
                return Err(("数据库事务已结束或未开启".to_string(), None));
            };
            let dialect = tx.dialect();
            tx.query_rows(sql, &params)
                .await
                .map(|r| (r, dialect))
                .map_err(|e| (e, Some(dialect)))
        });
        match res {
            Ok((rows, dialect)) => {
                if let Some(m) = &self.slow_sql {
                    m.finish_timer(started, sql, dialect, params.len(), true, None);
                }
                self.clear_last_error();
                rows_to_json_string(&rows)
            }
            Err((e, dialect_opt)) => {
                if let (Some(m), Some(dialect)) = (&self.slow_sql, dialect_opt) {
                    m.finish_timer(started, sql, dialect, params.len(), false, Some(&e));
                }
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
