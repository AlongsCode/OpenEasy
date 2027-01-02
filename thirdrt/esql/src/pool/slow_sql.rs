//! 慢 SQL 环形缓冲区监控器（保留最近 500 条慢查询）。

use std::collections::VecDeque;
use std::sync::atomic::{AtomicI64, Ordering};
use std::sync::Mutex;
use std::time::Instant;

use chrono::Utc;
use serde_json::{json, Value};

use crate::dialect::Dialect;

// ============================================================================
// Slow SQL Monitor (Bounded Ring Buffer of Last 500 Slow Queries)
// ============================================================================

pub const SLOW_SQL_RING_CAPACITY: usize = 500;

#[derive(Clone, Debug)]
pub struct SlowSqlEntry {
    pub sql: String,
    pub elapsed_ms: u64,
    pub dialect: &'static str,
    pub param_count: usize,
    pub timestamp: String,
    pub ok: bool,
    pub error: String,
}

impl SlowSqlEntry {
    fn to_json_value(&self) -> Value {
        json!({
            "sql": self.sql,
            "elapsed_ms": self.elapsed_ms,
            "dialect": self.dialect,
            "param_count": self.param_count,
            "timestamp": self.timestamp,
            "ok": self.ok,
            "error": self.error,
        })
    }
}

pub struct SlowSqlMonitor {
    threshold_ms: AtomicI64,
    entries: Mutex<VecDeque<SlowSqlEntry>>,
}

impl Default for SlowSqlMonitor {
    fn default() -> Self {
        Self::new()
    }
}

impl SlowSqlMonitor {
    pub fn new() -> Self {
        Self {
            threshold_ms: AtomicI64::new(0),
            entries: Mutex::new(VecDeque::new()),
        }
    }

    #[inline]
    pub fn set_threshold_ms(&self, threshold_ms: i64) {
        self.threshold_ms
            .store(if threshold_ms <= 0 { 0 } else { threshold_ms }, Ordering::Release);
    }

    #[inline]
    pub fn threshold_ms(&self) -> i64 {
        self.threshold_ms.load(Ordering::Acquire)
    }

    #[inline]
    pub fn start_timer(&self) -> Option<Instant> {
        if self.threshold_ms() > 0 {
            Some(Instant::now())
        } else {
            None
        }
    }

    pub fn record_elapsed(
        &self,
        sql: &str,
        elapsed_ms: u64,
        dialect: Dialect,
        param_count: usize,
        ok: bool,
        error: Option<&str>,
    ) {
        let threshold = self.threshold_ms();
        if threshold <= 0 || elapsed_ms < threshold as u64 {
            return;
        }
        let entry = SlowSqlEntry {
            sql: sql.to_string(),
            elapsed_ms,
            dialect: dialect.as_str(),
            param_count,
            timestamp: Utc::now().to_rfc3339(),
            ok,
            error: error.unwrap_or("").to_string(),
        };
        if let Ok(mut buf) = self.entries.lock() {
            if buf.len() >= SLOW_SQL_RING_CAPACITY {
                buf.pop_front();
            }
            buf.push_back(entry);
        }
    }

    pub fn finish_timer(
        &self,
        started: Option<Instant>,
        sql: &str,
        dialect: Dialect,
        param_count: usize,
        ok: bool,
        error: Option<&str>,
    ) {
        let Some(start) = started else {
            return;
        };
        let elapsed_ms = start.elapsed().as_millis() as u64;
        self.record_elapsed(sql, elapsed_ms, dialect, param_count, ok, error);
    }

    pub fn logs_json(&self, max_count: i32) -> String {
        let Ok(buf) = self.entries.lock() else {
            return "[]".to_string();
        };
        let total = buf.len();
        let take = if max_count <= 0 {
            total
        } else {
            (max_count as usize).min(total)
        };
        let skip = total.saturating_sub(take);
        let arr: Vec<Value> = buf.iter().skip(skip).map(SlowSqlEntry::to_json_value).collect();
        serde_json::to_string(&Value::Array(arr)).unwrap_or_else(|_| "[]".to_string())
    }

    pub fn clear(&self) {
        if let Ok(mut buf) = self.entries.lock() {
            buf.clear();
        }
    }
}

