//! 跨平台 Cron 与间隔定时任务调度（定时任务）。

use core::ffi::c_char;
use std::collections::HashMap;
use std::ffi::CString;
use std::str::FromStr;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex, RwLock};
use std::time::Duration;

use chrono::Local;
use cron::Schedule;
use tokio::sync::watch;

use crate::runtime::tokio_rt;

/// 定时任务回调签名（对齐易语言子程序 `文本型` 参数传槽指针 `char**` ABI）：
/// `extern "system" fn(job_name_slot: *const *const c_char)`
pub type PfnCronCallback = extern "system" fn(job_name_slot: *const *const c_char);

#[derive(Clone)]
enum JobKind {
    Cron(Schedule),
    Interval { ms: u64, immediate: bool },
}

#[derive(Clone)]
struct JobSpec {
    name: String,
    kind: JobKind,
    cb: PfnCronCallback,
}

pub struct CronSchedulerInner {
    jobs: RwLock<HashMap<String, JobSpec>>,
    running: AtomicBool,
    stop_tx: Mutex<Option<watch::Sender<bool>>>,
    last_error: RwLock<String>,
}

impl CronSchedulerInner {
    pub fn new() -> Self {
        Self {
            jobs: RwLock::new(HashMap::new()),
            running: AtomicBool::new(false),
            stop_tx: Mutex::new(None),
            last_error: RwLock::new(String::new()),
        }
    }

    fn set_error(&self, msg: &str) {
        *self.last_error.write().unwrap_or_else(|e| e.into_inner()) = msg.to_string();
    }

    pub fn last_error(&self) -> String {
        self.last_error.read().unwrap_or_else(|e| e.into_inner()).clone()
    }

    pub fn add_cron_job(&self, name: &str, expr: &str, cb: PfnCronCallback) -> bool {
        if name.is_empty() {
            self.set_error("任务名不能为空");
            return false;
        }
        let normalized = normalize_cron_expr(expr);
        let schedule = match Schedule::from_str(&normalized) {
            Ok(s) => s,
            Err(e) => {
                self.set_error(&format!("Cron 表达式无效({expr}): {e}"));
                return false;
            }
        };
        let spec = JobSpec {
            name: name.to_string(),
            kind: JobKind::Cron(schedule),
            cb,
        };
        self.jobs
            .write()
            .unwrap_or_else(|e| e.into_inner())
            .insert(name.to_string(), spec.clone());
        if self.running.load(Ordering::Acquire) {
            if let Some(tx) = self.stop_tx.lock().unwrap_or_else(|e| e.into_inner()).as_ref() {
                spawn_job_loop(spec, tx.subscribe());
            }
        }
        self.set_error("");
        true
    }

    pub fn add_interval_job(
        &self,
        name: &str,
        interval_ms: u64,
        cb: PfnCronCallback,
        immediate: bool,
    ) -> bool {
        if name.is_empty() {
            self.set_error("任务名不能为空");
            return false;
        }
        let spec = JobSpec {
            name: name.to_string(),
            kind: JobKind::Interval {
                ms: interval_ms.max(10),
                immediate,
            },
            cb,
        };
        self.jobs
            .write()
            .unwrap_or_else(|e| e.into_inner())
            .insert(name.to_string(), spec.clone());
        if self.running.load(Ordering::Acquire) {
            if let Some(tx) = self.stop_tx.lock().unwrap_or_else(|e| e.into_inner()).as_ref() {
                spawn_job_loop(spec, tx.subscribe());
            }
        }
        self.set_error("");
        true
    }

    pub fn start(self: &Arc<Self>) -> bool {
        if self.running.load(Ordering::Acquire) {
            return true;
        }
        let (stop_tx, stop_rx) = watch::channel(false);
        *self.stop_tx.lock().unwrap_or_else(|e| e.into_inner()) = Some(stop_tx);
        self.running.store(true, Ordering::Release);

        let snapshot: Vec<JobSpec> = self
            .jobs
            .read()
            .unwrap_or_else(|e| e.into_inner())
            .values()
            .cloned()
            .collect();
        for job in snapshot {
            spawn_job_loop(job, stop_rx.clone());
        }
        true
    }

    pub fn stop(&self) -> bool {
        let tx = self.stop_tx.lock().unwrap_or_else(|e| e.into_inner()).take();
        self.running.store(false, Ordering::Release);
        if let Some(tx) = tx {
            let _ = tx.send(true);
            true
        } else {
            false
        }
    }

    pub fn remove_job(&self, name: &str) -> bool {
        self.jobs
            .write()
            .unwrap_or_else(|e| e.into_inner())
            .remove(name)
            .is_some()
    }

    pub fn clear(&self) {
        self.stop();
        self.jobs.write().unwrap_or_else(|e| e.into_inner()).clear();
    }

    pub fn is_running(&self) -> bool {
        self.running.load(Ordering::Acquire)
    }

    pub fn job_count(&self) -> usize {
        self.jobs.read().unwrap_or_else(|e| e.into_inner()).len()
    }
}

impl Drop for CronSchedulerInner {
    fn drop(&mut self) {
        self.stop();
    }
}

/// Converts standard 5-field Unix cron expressions (`min hour dom month dow`) into
/// 6-field `cron` crate expressions (`0 min hour dom month dow`).
pub fn normalize_cron_expr(expr: &str) -> String {
    let trimmed = expr.trim();
    if trimmed.starts_with('@') {
        return trimmed.to_string();
    }
    let parts: Vec<&str> = trimmed.split_whitespace().collect();
    if parts.len() == 5 {
        format!("0 {trimmed}")
    } else {
        trimmed.to_string()
    }
}

fn spawn_job_loop(spec: JobSpec, mut stop_rx: watch::Receiver<bool>) {
    tokio_rt().spawn(async move {
        match spec.kind {
            JobKind::Interval { ms, immediate } => {
                let dur = Duration::from_millis(ms);
                if immediate {
                    invoke_cb(spec.cb, &spec.name).await;
                }
                let mut ticker = tokio::time::interval(dur);
                ticker.set_missed_tick_behavior(tokio::time::MissedTickBehavior::Skip);
                // Consume the immediate first tick of tokio::time::interval
                ticker.tick().await;
                loop {
                    tokio::select! {
                        changed = stop_rx.changed() => {
                            if changed.is_err() || *stop_rx.borrow() {
                                break;
                            }
                        }
                        _ = ticker.tick() => {
                            invoke_cb(spec.cb, &spec.name).await;
                        }
                    }
                }
            }
            JobKind::Cron(schedule) => {
                for next_dt in schedule.upcoming(Local) {
                    let now = Local::now();
                    let wait_ms = (next_dt - now).num_milliseconds().max(0) as u64;
                    tokio::select! {
                        changed = stop_rx.changed() => {
                            if changed.is_err() || *stop_rx.borrow() {
                                break;
                            }
                        }
                        _ = tokio::time::sleep(Duration::from_millis(wait_ms)) => {
                            if *stop_rx.borrow() {
                                break;
                            }
                            invoke_cb(spec.cb, &spec.name).await;
                        }
                    }
                }
            }
        }
    });
}

async fn invoke_cb(cb: PfnCronCallback, name: &str) {
    let owned = name.to_string();
    let _ = tokio::task::spawn_blocking(move || {
        let c = CString::new(owned.replace('\0', "")).unwrap_or_default();
        let ptr = c.as_ptr();
        cb(&ptr);
    })
    .await;
}
