//! 结构化滚动日志记录器（`日志记录器`）与线程级追踪上下文（Trace ID）。
//!
//! 特性：
//! - 有界通道（bounded channel）后台异步写盘线程，避免业务线程阻塞在磁盘 I/O 上。
//! - 支持 JSON（单行 NDJSON，适配 ELK / Loki）与人类可读文本两种输出格式。
//! - 自动按天 + 按单文件大小（字节/MB）滚动切分（`<prefix>-YYYY-MM-DD.log`、`.1.log` ...）
//!   并按确定性顺序自动清理超出 `保留文件数` 的最旧文件。
//! - 线程本地 Trace Context 自动在调用线程捕获并注入 `"trace_id"` 字段。
//! - `刷新()` 同步落盘，`关闭()` 与 `FREE_LIB_DATA` 全局回调安全排空并回收后台线程。

use std::cell::RefCell;
use std::collections::BTreeMap;
use std::fs::{self, File, OpenOptions};
use std::io::{self, BufWriter, Write};
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicU8, Ordering};
use std::sync::mpsc::{self, SyncSender};
use std::sync::{Arc, Mutex, OnceLock, Weak};
use std::thread::{self, JoinHandle};

use chrono::{DateTime, Local, SecondsFormat};
use serde_json::{Map, Value};

const CHANNEL_CAPACITY: usize = 8192;
const DEFAULT_PREFIX: &str = "app";
const DEFAULT_MAX_FILE_MB: u64 = 100;
const DEFAULT_KEEP_FILES: usize = 7;

// ============================================================================
// 1. Thread-Local Trace Context
// ============================================================================

thread_local! {
    static TRACE_ID: RefCell<Option<String>> = const { RefCell::new(None) };
}

/// 生成 32 位小写十六进制追踪 ID（128-bit UUIDv4，兼容 W3C Trace Context）。
pub fn generate_trace_id() -> String {
    uuid::Uuid::new_v4().simple().to_string()
}

/// 设置当前线程的追踪 ID（空字符串视为清除）。
pub fn set_trace_id(id: &str) {
    let trimmed = id.trim();
    TRACE_ID.with(|cell| {
        if trimmed.is_empty() {
            *cell.borrow_mut() = None;
        } else {
            *cell.borrow_mut() = Some(trimmed.to_owned());
        }
    });
}

/// 获取当前线程的追踪 ID（未设置时返回空字符串）。
pub fn get_trace_id() -> String {
    TRACE_ID.with(|cell| cell.borrow().clone().unwrap_or_default())
}

/// 清除当前线程的追踪 ID。
pub fn clear_trace_id() {
    TRACE_ID.with(|cell| {
        *cell.borrow_mut() = None;
    });
}

fn current_trace_id_opt() -> Option<String> {
    TRACE_ID.with(|cell| cell.borrow().clone())
}

// ============================================================================
// 2. Log Level & Format
// ============================================================================

#[repr(u8)]
#[derive(Copy, Clone, Debug, PartialEq, Eq, PartialOrd, Ord)]
pub enum LogLevel {
    Debug = 0,
    Info = 1,
    Warn = 2,
    Error = 3,
}

impl LogLevel {
    pub fn parse(raw: &str) -> Option<Self> {
        let s = raw.trim();
        if s.eq_ignore_ascii_case("debug")
            || s.eq_ignore_ascii_case("dbg")
            || s.eq_ignore_ascii_case("trace")
            || s == "调试"
        {
            Some(Self::Debug)
        } else if s.eq_ignore_ascii_case("info")
            || s.eq_ignore_ascii_case("information")
            || s == "信息"
        {
            Some(Self::Info)
        } else if s.eq_ignore_ascii_case("warn")
            || s.eq_ignore_ascii_case("warning")
            || s == "警告"
        {
            Some(Self::Warn)
        } else if s.eq_ignore_ascii_case("error")
            || s.eq_ignore_ascii_case("err")
            || s.eq_ignore_ascii_case("fatal")
            || s == "错误"
        {
            Some(Self::Error)
        } else {
            None
        }
    }

    #[inline]
    pub const fn as_lower(self) -> &'static str {
        match self {
            Self::Debug => "debug",
            Self::Info => "info",
            Self::Warn => "warn",
            Self::Error => "error",
        }
    }

    #[inline]
    pub const fn as_upper(self) -> &'static str {
        match self {
            Self::Debug => "DEBUG",
            Self::Info => "INFO",
            Self::Warn => "WARN",
            Self::Error => "ERROR",
        }
    }
}

#[derive(Copy, Clone, Debug, PartialEq, Eq)]
pub enum LogFormat {
    Json,
    Text,
}

impl LogFormat {
    pub fn parse(raw: &str) -> Option<Self> {
        let s = raw.trim();
        if s.is_empty() || s.eq_ignore_ascii_case("json") {
            Some(Self::Json)
        } else if s.eq_ignore_ascii_case("text") || s.eq_ignore_ascii_case("plain") || s == "文本"
        {
            Some(Self::Text)
        } else {
            None
        }
    }
}

// ============================================================================
// 3. Configuration & Record Formatting
// ============================================================================

#[derive(Clone, Debug)]
pub struct LoggerConfig {
    pub log_dir: Option<PathBuf>,
    pub prefix: String,
    pub format: LogFormat,
    pub min_level: LogLevel,
    pub max_file_bytes: u64,
    pub max_files: usize,
    pub console: bool,
}

impl Default for LoggerConfig {
    fn default() -> Self {
        Self {
            log_dir: None,
            prefix: DEFAULT_PREFIX.to_owned(),
            format: LogFormat::Json,
            min_level: LogLevel::Info,
            max_file_bytes: DEFAULT_MAX_FILE_MB * 1024 * 1024,
            max_files: DEFAULT_KEEP_FILES,
            console: true,
        }
    }
}

fn sanitize_prefix(raw: &str) -> String {
    let trimmed = raw.trim();
    if trimmed.is_empty() {
        return DEFAULT_PREFIX.to_owned();
    }
    let cleaned: String = trimmed
        .chars()
        .map(|c| match c {
            '/' | '\\' | ':' | '*' | '?' | '"' | '<' | '>' | '|' | '\0' => '_',
            _ => c,
        })
        .collect();
    if cleaned.is_empty() {
        DEFAULT_PREFIX.to_owned()
    } else {
        cleaned
    }
}

struct LogRecord {
    timestamp: DateTime<Local>,
    level: LogLevel,
    trace_id: Option<String>,
    message: String,
    extra_json: Option<String>,
}

enum WorkerMsg {
    Write(LogRecord),
    Flush(SyncSender<()>),
    Shutdown,
}

/// 格式化单条日志为 JSON 或人类可读文本（包含末尾 `\n`）。
pub fn format_log_line(
    format: LogFormat,
    timestamp: DateTime<Local>,
    level: LogLevel,
    trace_id: Option<&str>,
    message: &str,
    extra_json: Option<&str>,
) -> String {
    let ts_str = timestamp.to_rfc3339_opts(SecondsFormat::Millis, true);
    let parsed_extra = parse_extra_fields(extra_json);

    match format {
        LogFormat::Json => {
            let mut obj = Map::new();
            obj.insert("timestamp".to_owned(), Value::String(ts_str));
            obj.insert("level".to_owned(), Value::String(level.as_lower().to_owned()));
            if let Some(tid) = trace_id.filter(|s| !s.is_empty()) {
                obj.insert("trace_id".to_owned(), Value::String(tid.to_owned()));
            }
            obj.insert("msg".to_owned(), Value::String(message.to_owned()));
            if let Some(extra) = parsed_extra {
                for (k, v) in extra {
                    if k == "timestamp" || k == "level" || k == "msg" {
                        continue;
                    }
                    if k == "trace_id" && obj.contains_key("trace_id") {
                        continue;
                    }
                    obj.insert(k, v);
                }
            }
            let mut line = serde_json::to_string(&Value::Object(obj)).unwrap_or_else(|_| {
                format!(
                    "{{\"timestamp\":\"{}\",\"level\":\"{}\",\"msg\":\"\"}}",
                    timestamp.to_rfc3339_opts(SecondsFormat::Millis, true),
                    level.as_lower()
                )
            });
            line.push('\n');
            line
        }
        LogFormat::Text => {
            let mut line = String::with_capacity(96 + message.len());
            line.push_str(&ts_str);
            line.push_str(" [");
            line.push_str(level.as_upper());
            line.push(']');
            if let Some(tid) = trace_id.filter(|s| !s.is_empty()) {
                line.push_str(" [trace=");
                line.push_str(tid);
                line.push(']');
            }
            line.push(' ');
            push_single_line(&mut line, message);
            if let Some(extra) = parsed_extra {
                let sorted: BTreeMap<String, Value> = extra.into_iter().collect();
                for (k, v) in sorted {
                    line.push(' ');
                    line.push_str(&k);
                    line.push('=');
                    format_text_value(&mut line, &v);
                }
            }
            line.push('\n');
            line
        }
    }
}

fn parse_extra_fields(extra_json: Option<&str>) -> Option<Map<String, Value>> {
    let raw = extra_json?.trim();
    if raw.is_empty() {
        return None;
    }
    match serde_json::from_str::<Value>(raw) {
        Ok(Value::Object(map)) => Some(map),
        Ok(other) => {
            let mut m = Map::new();
            m.insert("fields".to_owned(), other);
            Some(m)
        }
        Err(_) => {
            let mut m = Map::new();
            m.insert("raw_fields".to_owned(), Value::String(raw.to_owned()));
            Some(m)
        }
    }
}

fn push_single_line(out: &mut String, s: &str) {
    for ch in s.chars() {
        match ch {
            '\n' => out.push_str("\\n"),
            '\r' => out.push_str("\\r"),
            _ => out.push(ch),
        }
    }
}

fn format_text_value(out: &mut String, v: &Value) {
    match v {
        Value::String(s) => {
            let needs_quote = s.is_empty()
                || s.chars()
                    .any(|c| c.is_whitespace() || c == '"' || c == '=' || c == '\\');
            if needs_quote {
                if let Ok(quoted) = serde_json::to_string(s) {
                    out.push_str(&quoted);
                } else {
                    out.push('"');
                    push_single_line(out, s);
                    out.push('"');
                }
            } else {
                out.push_str(s);
            }
        }
        Value::Null => out.push_str("null"),
        Value::Bool(b) => out.push_str(if *b { "true" } else { "false" }),
        Value::Number(n) => out.push_str(&n.to_string()),
        Value::Array(_) | Value::Object(_) => {
            if let Ok(s) = serde_json::to_string(v) {
                out.push_str(&s);
            }
        }
    }
}

// ============================================================================
// 4. Rolling File Writer (Daily + Size Rotation + Deterministic Pruning)
// ============================================================================

struct RollingFileSink {
    dir: PathBuf,
    prefix: String,
    max_file_bytes: u64,
    max_files: usize,
    current_date: String,
    current_bytes: u64,
    writer: Option<BufWriter<File>>,
}

impl RollingFileSink {
    fn new(
        dir: PathBuf,
        prefix: String,
        max_file_bytes: u64,
        max_files: usize,
    ) -> io::Result<Self> {
        fs::create_dir_all(&dir)?;
        let today = Local::now().format("%Y-%m-%d").to_string();
        let mut sink = Self {
            dir,
            prefix,
            max_file_bytes,
            max_files,
            current_date: String::new(),
            current_bytes: 0,
            writer: None,
        };
        sink.open_for_date(&today)?;
        Ok(sink)
    }

    fn active_path(&self, date: &str) -> PathBuf {
        self.dir.join(format!("{}-{}.log", self.prefix, date))
    }

    fn rotated_path(&self, date: &str, index: u32) -> PathBuf {
        self.dir
            .join(format!("{}-{}.{}.log", self.prefix, date, index))
    }

    fn open_for_date(&mut self, date: &str) -> io::Result<()> {
        self.flush_and_close();
        let path = self.active_path(date);
        let file = OpenOptions::new().create(true).append(true).open(&path)?;
        let size = file.metadata().map(|m| m.len()).unwrap_or(0);
        self.writer = Some(BufWriter::new(file));
        self.current_date = date.to_owned();
        self.current_bytes = size;
        prune_old_files(&self.dir, &self.prefix, self.max_files);
        Ok(())
    }

    fn rotate_size(&mut self) -> io::Result<()> {
        self.flush_and_close();
        let date = self.current_date.clone();
        if date.is_empty() {
            return Ok(());
        }

        // 查找当天已有滚动序号并按降序重命名，避免覆盖冲突。
        let mut existing_indices: Vec<u32> = Vec::new();
        if let Ok(rd) = fs::read_dir(&self.dir) {
            for entry in rd.flatten() {
                if let Some(name) = entry.file_name().to_str() {
                    if let Some((d, idx)) = parse_log_filename(name, &self.prefix) {
                        if d == date && idx >= 1 {
                            existing_indices.push(idx);
                        }
                    }
                }
            }
        }
        existing_indices.sort_unstable_by(|a, b| b.cmp(a));
        for idx in existing_indices {
            let from = self.rotated_path(&date, idx);
            let to = self.rotated_path(&date, idx.saturating_add(1));
            let _ = fs::rename(from, to);
        }

        let active = self.active_path(&date);
        if active.exists() {
            let first_rolled = self.rotated_path(&date, 1);
            let _ = fs::rename(&active, &first_rolled);
        }

        let file = OpenOptions::new()
            .create(true)
            .write(true)
            .truncate(true)
            .open(&active)?;
        self.writer = Some(BufWriter::new(file));
        self.current_bytes = 0;
        prune_old_files(&self.dir, &self.prefix, self.max_files);
        Ok(())
    }

    fn write_line(&mut self, date: &str, bytes: &[u8]) {
        if self.writer.is_none() || self.current_date != date {
            if self.open_for_date(date).is_err() {
                return;
            }
        }
        if self.max_file_bytes > 0
            && self.current_bytes > 0
            && self.current_bytes.saturating_add(bytes.len() as u64) > self.max_file_bytes
        {
            if self.rotate_size().is_err() {
                return;
            }
        }
        if let Some(w) = self.writer.as_mut() {
            if w.write_all(bytes).is_ok() {
                self.current_bytes = self.current_bytes.saturating_add(bytes.len() as u64);
            }
        }
    }

    fn flush(&mut self) {
        if let Some(w) = self.writer.as_mut() {
            let _ = w.flush();
        }
    }

    fn flush_and_close(&mut self) {
        if let Some(mut w) = self.writer.take() {
            let _ = w.flush();
        }
    }
}

/// 解析日志文件名 `<prefix>-YYYY-MM-DD.log` (index=0) 或 `<prefix>-YYYY-MM-DD.<N>.log` (index=N)。
pub fn parse_log_filename(file_name: &str, prefix: &str) -> Option<(String, u32)> {
    let head_len = prefix.len() + 1;
    if !file_name.starts_with(prefix)
        || !file_name.as_bytes().get(prefix.len()).is_some_and(|&b| b == b'-')
        || !file_name.ends_with(".log")
    {
        return None;
    }
    let body = &file_name[head_len..file_name.len() - 4];
    if body.len() < 10 {
        return None;
    }
    let date_part = &body[..10];
    if !is_yyyy_mm_dd(date_part) {
        return None;
    }
    if body.len() == 10 {
        return Some((date_part.to_owned(), 0));
    }
    if !body[10..].starts_with('.') {
        return None;
    }
    let idx: u32 = body[11..].parse().ok()?;
    if idx == 0 {
        return None;
    }
    Some((date_part.to_owned(), idx))
}

fn is_yyyy_mm_dd(s: &str) -> bool {
    let b = s.as_bytes();
    b.len() == 10
        && b[0].is_ascii_digit()
        && b[1].is_ascii_digit()
        && b[2].is_ascii_digit()
        && b[3].is_ascii_digit()
        && b[4] == b'-'
        && b[5].is_ascii_digit()
        && b[6].is_ascii_digit()
        && b[7] == b'-'
        && b[8].is_ascii_digit()
        && b[9].is_ascii_digit()
}

fn prune_old_files(dir: &Path, prefix: &str, max_files: usize) {
    if max_files == 0 {
        return;
    }
    let Ok(rd) = fs::read_dir(dir) else {
        return;
    };
    let mut matched: Vec<(String, u32, PathBuf)> = Vec::new();
    for entry in rd.flatten() {
        if let Some(name) = entry.file_name().to_str() {
            if let Some((date, idx)) = parse_log_filename(name, prefix) {
                matched.push((date, idx, entry.path()));
            }
        }
    }
    if matched.len() <= max_files {
        return;
    }
    // 最新在前：日期降序，同日期序号升序（0 为活跃文件，1 为最近切分，N 越大越旧）。
    matched.sort_by(|a, b| b.0.cmp(&a.0).then_with(|| a.1.cmp(&b.1)));
    for (_, _, path) in matched.into_iter().skip(max_files) {
        let _ = fs::remove_file(path);
    }
}

// ============================================================================
// 5. LoggerInner & Global Lifecycle Registry (FREE_LIB_DATA)
// ============================================================================

struct LoggerState {
    config: LoggerConfig,
    tx: Option<SyncSender<WorkerMsg>>,
    worker: Option<JoinHandle<()>>,
    closed: bool,
}

pub struct LoggerInner {
    min_level: AtomicU8,
    state: Mutex<LoggerState>,
}

static ACTIVE_LOGGERS: OnceLock<Mutex<Vec<Weak<LoggerInner>>>> = OnceLock::new();

fn active_loggers() -> &'static Mutex<Vec<Weak<LoggerInner>>> {
    ACTIVE_LOGGERS.get_or_init(|| Mutex::new(Vec::new()))
}

fn register_active_logger(logger: &Arc<LoggerInner>) {
    let mut list = active_loggers().lock().unwrap_or_else(|e| e.into_inner());
    list.retain(|w| w.strong_count() > 0);
    list.push(Arc::downgrade(logger));
}

/// 在 `NotifyLib::FREE_LIB_DATA` 时排空并安全关闭所有存活日志记录器的后台线程。
pub fn shutdown_all_loggers() {
    let loggers: Vec<Arc<LoggerInner>> = {
        let mut list = active_loggers().lock().unwrap_or_else(|e| e.into_inner());
        let live: Vec<Arc<LoggerInner>> = list.iter().filter_map(Weak::upgrade).collect();
        list.clear();
        live
    };
    for logger in loggers {
        logger.close();
    }
}

impl LoggerInner {
    pub fn new_arc() -> Arc<Self> {
        let cfg = LoggerConfig::default();
        let arc = Arc::new(Self {
            min_level: AtomicU8::new(cfg.min_level as u8),
            state: Mutex::new(LoggerState {
                config: cfg,
                tx: None,
                worker: None,
                closed: false,
            }),
        });
        register_active_logger(&arc);
        arc
    }

    /// 配置日志记录器（易语言命令入口：单文件大小单位为 MB）。
    #[allow(clippy::too_many_arguments)]
    pub fn configure(
        &self,
        log_dir: Option<&str>,
        prefix: Option<&str>,
        format: Option<&str>,
        min_level: Option<&str>,
        max_file_mb: Option<i32>,
        max_files: Option<i32>,
        console: Option<bool>,
    ) -> bool {
        let fmt = match format {
            Some(s) => match LogFormat::parse(s) {
                Some(f) => f,
                None => return false,
            },
            None => LogFormat::Json,
        };
        let level = match min_level {
            Some(s) if !s.trim().is_empty() => match LogLevel::parse(s) {
                Some(l) => l,
                None => return false,
            },
            _ => LogLevel::Info,
        };
        let mb = match max_file_mb {
            Some(v) if v > 0 => v as u64,
            _ => DEFAULT_MAX_FILE_MB,
        };
        let keep = match max_files {
            Some(v) if v > 0 => v as usize,
            _ => DEFAULT_KEEP_FILES,
        };
        let dir = log_dir
            .map(str::trim)
            .filter(|s| !s.is_empty())
            .map(PathBuf::from);
        let cfg = LoggerConfig {
            log_dir: dir,
            prefix: sanitize_prefix(prefix.unwrap_or(DEFAULT_PREFIX)),
            format: fmt,
            min_level: level,
            max_file_bytes: mb.saturating_mul(1024 * 1024),
            max_files: keep,
            console: console.unwrap_or(true),
        };
        self.apply_config(cfg)
    }

    /// 使用精确配置（支持字节级 `max_file_bytes`，便于高精测试滚动切分）。
    pub fn apply_config(&self, cfg: LoggerConfig) -> bool {
        let file_sink = match cfg.log_dir.as_ref() {
            Some(dir) => match RollingFileSink::new(
                dir.clone(),
                cfg.prefix.clone(),
                cfg.max_file_bytes,
                cfg.max_files,
            ) {
                Ok(s) => Some(s),
                Err(_) => return false,
            },
            None => None,
        };

        let (tx, worker) = spawn_worker(cfg.format, cfg.console, file_sink);
        self.min_level.store(cfg.min_level as u8, Ordering::Release);

        let (old_tx, old_worker) = {
            let mut st = self.state.lock().unwrap_or_else(|e| e.into_inner());
            let old_tx = st.tx.replace(tx);
            let old_worker = st.worker.replace(worker);
            st.config = cfg;
            st.closed = false;
            (old_tx, old_worker)
        };

        join_worker(old_tx, old_worker);
        true
    }

    /// 动态调整最低日志级别。
    pub fn set_level(&self, level_str: &str) -> bool {
        let Some(level) = LogLevel::parse(level_str) else {
            return false;
        };
        self.min_level.store(level as u8, Ordering::Release);
        let mut st = self.state.lock().unwrap_or_else(|e| e.into_inner());
        st.config.min_level = level;
        true
    }

    pub fn min_level(&self) -> LogLevel {
        match self.min_level.load(Ordering::Acquire) {
            0 => LogLevel::Debug,
            1 => LogLevel::Info,
            2 => LogLevel::Warn,
            _ => LogLevel::Error,
        }
    }

    /// 写入结构化日志（按当前本地时间并自动注入当前线程 Trace ID）。
    pub fn log(&self, level: LogLevel, message: &str, extra_json: Option<&str>) {
        self.log_at(level, message, extra_json, Local::now());
    }

    /// 按指定级别文本写入日志（未知级别自动回退为 `Info`）。
    pub fn log_str(&self, level_str: &str, message: &str, extra_json: Option<&str>) {
        let level = LogLevel::parse(level_str).unwrap_or(LogLevel::Info);
        self.log(level, message, extra_json);
    }

    /// 指定时间戳写入日志（供按天滚动单元测试确定性验证）。
    pub fn log_at(
        &self,
        level: LogLevel,
        message: &str,
        extra_json: Option<&str>,
        timestamp: DateTime<Local>,
    ) {
        if (level as u8) < self.min_level.load(Ordering::Acquire) {
            return;
        }
        let record = LogRecord {
            timestamp,
            level,
            trace_id: current_trace_id_opt(),
            message: message.to_owned(),
            extra_json: extra_json.map(ToOwned::to_owned),
        };

        let tx = {
            let mut st = self.state.lock().unwrap_or_else(|e| e.into_inner());
            if st.closed {
                return;
            }
            if st.tx.is_none() {
                let file_sink = st.config.log_dir.as_ref().and_then(|dir| {
                    RollingFileSink::new(
                        dir.clone(),
                        st.config.prefix.clone(),
                        st.config.max_file_bytes,
                        st.config.max_files,
                    )
                    .ok()
                });
                let (new_tx, new_worker) =
                    spawn_worker(st.config.format, st.config.console, file_sink);
                st.tx = Some(new_tx);
                st.worker = Some(new_worker);
            }
            st.tx.clone()
        };

        if let Some(sender) = tx {
            let _ = sender.send(WorkerMsg::Write(record));
        }
    }

    /// 阻塞等待所有已入队日志写入并刷新到操作系统缓冲区。
    pub fn flush(&self) {
        let tx = {
            let st = self.state.lock().unwrap_or_else(|e| e.into_inner());
            st.tx.clone()
        };
        if let Some(sender) = tx {
            let (ack_tx, ack_rx) = mpsc::sync_channel::<()>(1);
            if sender.send(WorkerMsg::Flush(ack_tx)).is_ok() {
                let _ = ack_rx.recv();
            }
        }
    }

    /// 优雅排空队列、刷新磁盘并停止后台写入线程（幂等，可重复调用）。
    pub fn close(&self) {
        let (tx, worker) = {
            let mut st = self.state.lock().unwrap_or_else(|e| e.into_inner());
            st.closed = true;
            (st.tx.take(), st.worker.take())
        };
        join_worker(tx, worker);
    }
}

impl Drop for LoggerInner {
    fn drop(&mut self) {
        self.close();
    }
}

fn spawn_worker(
    format: LogFormat,
    console: bool,
    mut file_sink: Option<RollingFileSink>,
) -> (SyncSender<WorkerMsg>, JoinHandle<()>) {
    let (tx, rx) = mpsc::sync_channel::<WorkerMsg>(CHANNEL_CAPACITY);
    let handle = thread::Builder::new()
        .name("eobs-logger".to_owned())
        .spawn(move || {
            while let Ok(msg) = rx.recv() {
                match msg {
                    WorkerMsg::Write(rec) => {
                        let line = format_log_line(
                            format,
                            rec.timestamp,
                            rec.level,
                            rec.trace_id.as_deref(),
                            &rec.message,
                            rec.extra_json.as_deref(),
                        );
                        if let Some(sink) = file_sink.as_mut() {
                            let date = rec.timestamp.format("%Y-%m-%d").to_string();
                            sink.write_line(&date, line.as_bytes());
                        }
                        if console {
                            let mut out = io::stdout().lock();
                            let _ = out.write_all(line.as_bytes());
                        }
                    }
                    WorkerMsg::Flush(ack) => {
                        if let Some(sink) = file_sink.as_mut() {
                            sink.flush();
                        }
                        if console {
                            let mut out = io::stdout().lock();
                            let _ = out.flush();
                        }
                        let _ = ack.send(());
                    }
                    WorkerMsg::Shutdown => {
                        break;
                    }
                }
            }
            // 排空通道关闭前可能残余的消息
            while let Ok(msg) = rx.try_recv() {
                match msg {
                    WorkerMsg::Write(rec) => {
                        let line = format_log_line(
                            format,
                            rec.timestamp,
                            rec.level,
                            rec.trace_id.as_deref(),
                            &rec.message,
                            rec.extra_json.as_deref(),
                        );
                        if let Some(sink) = file_sink.as_mut() {
                            let date = rec.timestamp.format("%Y-%m-%d").to_string();
                            sink.write_line(&date, line.as_bytes());
                        }
                        if console {
                            let mut out = io::stdout().lock();
                            let _ = out.write_all(line.as_bytes());
                        }
                    }
                    WorkerMsg::Flush(ack) => {
                        let _ = ack.send(());
                    }
                    WorkerMsg::Shutdown => {}
                }
            }
            if let Some(sink) = file_sink.as_mut() {
                sink.flush_and_close();
            }
            if console {
                let mut out = io::stdout().lock();
                let _ = out.flush();
            }
        })
        .expect("spawn eobs-logger worker thread");
    (tx, handle)
}

fn join_worker(tx: Option<SyncSender<WorkerMsg>>, worker: Option<JoinHandle<()>>) {
    if let Some(sender) = tx {
        let _ = sender.send(WorkerMsg::Shutdown);
        drop(sender);
    }
    if let Some(handle) = worker {
        let _ = handle.join();
    }
}
