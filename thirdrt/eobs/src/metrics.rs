//! 无锁并发 Prometheus 指标注册表（`指标注册表`）。
//!
//! 特性：
//! - 基于 `DashMap` + `AtomicF64` / `AtomicU64` 实现高并发无锁递增、置值与直方图观测。
//! - 支持 Counter、Gauge、Histogram（默认提供标准 HTTP 延迟分桶）与任意标签集合。
//! - 严格遵循 Prometheus 0.0.4 文本暴露格式（`# HELP`、`# TYPE`、按字典序排列的转义标签、
//!   直方图累计 `_bucket{le="..."}` / `le="+Inf"` / `_sum` / `_count`），可直接挂载至 `HTTP服务器` `/metrics`。
//! - 支持结构化 JSON 快照导出（`导出JSON`）与一键 `重置`。

use std::fmt::Write as _;
use std::sync::atomic::{AtomicU64, Ordering};
use std::sync::Arc;

use dashmap::DashMap;
use serde_json::{Map, Value};

/// 默认 HTTP 请求延迟分桶（单位：秒）。
pub const DEFAULT_HTTP_BUCKETS: &[f64] = &[
    0.005, 0.01, 0.025, 0.05, 0.1, 0.25, 0.5, 1.0, 2.5, 5.0, 10.0,
];

// ============================================================================
// 1. Lock-Free AtomicF64 & Canonical LabelSet
// ============================================================================

pub struct AtomicF64(AtomicU64);

impl AtomicF64 {
    #[inline]
    pub fn new(v: f64) -> Self {
        Self(AtomicU64::new(v.to_bits()))
    }

    #[inline]
    pub fn load(&self) -> f64 {
        f64::from_bits(self.0.load(Ordering::Relaxed))
    }

    #[inline]
    pub fn store(&self, v: f64) {
        self.0.store(v.to_bits(), Ordering::Relaxed);
    }

    #[inline]
    pub fn fetch_add(&self, delta: f64) -> f64 {
        let mut cur = self.0.load(Ordering::Relaxed);
        loop {
            let old = f64::from_bits(cur);
            let next = (old + delta).to_bits();
            match self
                .0
                .compare_exchange_weak(cur, next, Ordering::Relaxed, Ordering::Relaxed)
            {
                Ok(_) => return old,
                Err(actual) => cur = actual,
            }
        }
    }
}

/// 规范化、按键名升序排列的标签集合（保证相同标签不同顺序映射到同一时间序列）。
#[derive(Clone, Debug, Default, PartialEq, Eq, Hash, PartialOrd, Ord)]
pub struct LabelSet(pub Vec<(String, String)>);

/// 无状态零 serde_json 快速解析简单对象标签（如 `{}` 或 `{"ep":"json-async"}`）。
/// 遇到转义字符、多字段、数值/布尔值或任意非简单格式时返回 `None`，回退到完整 `serde_json` 解析。
fn try_parse_simple_label_json(text: &str, strip_le: bool) -> Option<LabelSet> {
    let inner = text.strip_prefix('{')?.strip_suffix('}')?.trim();
    if inner.is_empty() {
        return Some(LabelSet::default());
    }
    // Single-entry fast path: `"key":"val"` with no backslash escapes or nested quotes/braces
    if inner.as_bytes().iter().any(|&b| b == b'\\' || b == b',') {
        return None;
    }
    let bytes = inner.as_bytes();
    if *bytes.first()? != b'"' || *bytes.last()? != b'"' {
        return None;
    }
    let key_end = bytes[1..].iter().position(|&b| b == b'"')? + 1;
    let key = &inner[1..key_end];
    let rest = inner[key_end + 1..].trim_start();
    let val_part = rest.strip_prefix(':')?.trim_start();
    let val = val_part.strip_prefix('"')?.strip_suffix('"')?;
    if val.as_bytes().contains(&b'"') || val.as_bytes().iter().any(|&b| b < 0x20) {
        return None;
    }
    if !is_valid_label_name(key) || (strip_le && key == "le") {
        return Some(LabelSet::default());
    }
    Some(LabelSet(vec![(key.to_owned(), val.to_owned())]))
}

impl LabelSet {
    pub fn from_json(raw: Option<&str>, strip_le: bool) -> Self {
        let Some(text) = raw.map(str::trim).filter(|s| !s.is_empty()) else {
            return Self::default();
        };
        if let Some(fast) = try_parse_simple_label_json(text, strip_le) {
            return fast;
        }
        let Ok(Value::Object(map)) = serde_json::from_str::<Value>(text) else {
            return Self::default();
        };
        let mut pairs: Vec<(String, String)> = Vec::with_capacity(map.len());
        for (k, v) in map {
            if !is_valid_label_name(&k) {
                continue;
            }
            if strip_le && k == "le" {
                continue;
            }
            let val_str = match v {
                Value::String(s) => s,
                Value::Number(n) => n.to_string(),
                Value::Bool(b) => if b { "true" } else { "false" }.to_owned(),
                Value::Null => String::new(),
                other => other.to_string(),
            };
            pairs.push((k, val_str));
        }
        pairs.sort_by(|a, b| a.0.cmp(&b.0));
        Self(pairs)
    }
}

/// 校验 Prometheus 指标名 `[a-zA-Z_:][a-zA-Z0-9_:]*`。
pub fn is_valid_metric_name(name: &str) -> bool {
    let mut bytes = name.bytes();
    let Some(first) = bytes.next() else {
        return false;
    };
    if !(first.is_ascii_alphabetic() || first == b'_' || first == b':') {
        return false;
    }
    bytes.all(|b| b.is_ascii_alphanumeric() || b == b'_' || b == b':')
}

/// 校验 Prometheus 标签名 `[a-zA-Z_][a-zA-Z0-9_]*`。
pub fn is_valid_label_name(name: &str) -> bool {
    let mut bytes = name.bytes();
    let Some(first) = bytes.next() else {
        return false;
    };
    if !(first.is_ascii_alphabetic() || first == b'_') {
        return false;
    }
    bytes.all(|b| b.is_ascii_alphanumeric() || b == b'_')
}

fn parse_buckets(raw: Option<&str>) -> Option<Vec<f64>> {
    let Some(text) = raw.map(str::trim).filter(|s| !s.is_empty()) else {
        return Some(DEFAULT_HTTP_BUCKETS.to_vec());
    };
    let parsed: Vec<f64> = serde_json::from_str(text).ok()?;
    let mut bounds: Vec<f64> = Vec::with_capacity(parsed.len());
    for v in parsed {
        if v.is_nan() {
            return None;
        }
        if v.is_finite() {
            bounds.push(v);
        }
    }
    bounds.sort_by(f64::total_cmp);
    bounds.dedup_by(|a, b| a.to_bits() == b.to_bits());
    Some(bounds)
}

// ============================================================================
// 2. Metric Families
// ============================================================================

struct CounterFamily {
    help: String,
    series: DashMap<LabelSet, Arc<AtomicF64>>,
}

struct GaugeFamily {
    help: String,
    series: DashMap<LabelSet, Arc<AtomicF64>>,
}

struct HistogramSeries {
    /// 长度 = `bounds.len() + 1`：前 `bounds.len()` 槽位存储落入对应单桶的计数，末槽位存储 `> last_bound` 计数。
    /// 导出时前缀和自动满足单调性与 `bucket[+Inf] == _count`，无锁且无撕裂读取。
    bucket_counts: Box<[AtomicU64]>,
    sum: AtomicF64,
}

impl HistogramSeries {
    fn new(bound_count: usize) -> Self {
        let mut counts = Vec::with_capacity(bound_count + 1);
        for _ in 0..=bound_count {
            counts.push(AtomicU64::new(0));
        }
        Self {
            bucket_counts: counts.into_boxed_slice(),
            sum: AtomicF64::new(0.0),
        }
    }

    #[inline]
    fn observe(&self, bounds: &[f64], value: f64) {
        if value.is_nan() {
            return;
        }
        let idx = bounds.partition_point(|&b| b < value);
        self.bucket_counts[idx].fetch_add(1, Ordering::Relaxed);
        self.sum.fetch_add(value);
    }

    fn snapshot(&self, bounds: &[f64]) -> (Vec<(f64, u64)>, u64, f64) {
        let mut cum = 0u64;
        let mut out = Vec::with_capacity(bounds.len());
        for (i, &bound) in bounds.iter().enumerate() {
            cum = cum.saturating_add(self.bucket_counts[i].load(Ordering::Relaxed));
            out.push((bound, cum));
        }
        let total = cum.saturating_add(self.bucket_counts[bounds.len()].load(Ordering::Relaxed));
        let sum = self.sum.load();
        (out, total, sum)
    }
}

struct HistogramFamily {
    help: String,
    bounds: Vec<f64>,
    series: DashMap<LabelSet, Arc<HistogramSeries>>,
}

enum MetricFamily {
    Counter(CounterFamily),
    Gauge(GaugeFamily),
    Histogram(HistogramFamily),
}

// ============================================================================
// 3. MetricsRegistryInner
// ============================================================================

pub struct MetricsRegistryInner {
    families: DashMap<String, MetricFamily>,
}

impl Default for MetricsRegistryInner {
    fn default() -> Self {
        Self::new()
    }
}

impl MetricsRegistryInner {
    pub fn new() -> Self {
        Self {
            families: DashMap::new(),
        }
    }

    pub fn register_counter(&self, name: &str, help: Option<&str>) -> bool {
        let name = name.trim();
        if !is_valid_metric_name(name) {
            return false;
        }
        let help_str = help.unwrap_or("").to_owned();
        use dashmap::mapref::entry::Entry;
        match self.families.entry(name.to_owned()) {
            Entry::Vacant(v) => {
                v.insert(MetricFamily::Counter(CounterFamily {
                    help: help_str,
                    series: DashMap::new(),
                }));
                true
            }
            Entry::Occupied(mut o) => match o.get_mut() {
                MetricFamily::Counter(c) => {
                    if !help_str.is_empty() {
                        c.help = help_str;
                    }
                    true
                }
                _ => false,
            },
        }
    }

    pub fn counter_inc(&self, name: &str, delta: f64, labels_json: Option<&str>) {
        let name = name.trim();
        if !is_valid_metric_name(name) || delta.is_nan() || delta < 0.0 || delta.is_infinite() {
            return;
        }
        let labels = LabelSet::from_json(labels_json, false);

        if let Some(fam) = self.families.get(name) {
            if let MetricFamily::Counter(c) = fam.value() {
                inc_counter_series(c, labels, delta);
            }
            return;
        }

        // 未预先注册时自动按 Counter 注册
        let _ = self.register_counter(name, None);
        if let Some(fam) = self.families.get(name) {
            if let MetricFamily::Counter(c) = fam.value() {
                inc_counter_series(c, labels, delta);
            }
        }
    }

    pub fn register_gauge(&self, name: &str, help: Option<&str>) -> bool {
        let name = name.trim();
        if !is_valid_metric_name(name) {
            return false;
        }
        let help_str = help.unwrap_or("").to_owned();
        use dashmap::mapref::entry::Entry;
        match self.families.entry(name.to_owned()) {
            Entry::Vacant(v) => {
                v.insert(MetricFamily::Gauge(GaugeFamily {
                    help: help_str,
                    series: DashMap::new(),
                }));
                true
            }
            Entry::Occupied(mut o) => match o.get_mut() {
                MetricFamily::Gauge(g) => {
                    if !help_str.is_empty() {
                        g.help = help_str;
                    }
                    true
                }
                _ => false,
            },
        }
    }

    pub fn gauge_set(&self, name: &str, value: f64, labels_json: Option<&str>) {
        let name = name.trim();
        if !is_valid_metric_name(name) {
            return;
        }
        let labels = LabelSet::from_json(labels_json, false);

        if let Some(fam) = self.families.get(name) {
            if let MetricFamily::Gauge(g) = fam.value() {
                set_gauge_series(g, labels, value);
            }
            return;
        }

        let _ = self.register_gauge(name, None);
        if let Some(fam) = self.families.get(name) {
            if let MetricFamily::Gauge(g) = fam.value() {
                set_gauge_series(g, labels, value);
            }
        }
    }

    pub fn gauge_add(&self, name: &str, delta: f64, labels_json: Option<&str>) {
        let name = name.trim();
        if !is_valid_metric_name(name) {
            return;
        }
        let labels = LabelSet::from_json(labels_json, false);

        if let Some(fam) = self.families.get(name) {
            if let MetricFamily::Gauge(g) = fam.value() {
                add_gauge_series(g, labels, delta);
            }
            return;
        }

        let _ = self.register_gauge(name, None);
        if let Some(fam) = self.families.get(name) {
            if let MetricFamily::Gauge(g) = fam.value() {
                add_gauge_series(g, labels, delta);
            }
        }
    }

    pub fn register_histogram(
        &self,
        name: &str,
        help: Option<&str>,
        buckets_json: Option<&str>,
    ) -> bool {
        let name = name.trim();
        if !is_valid_metric_name(name) {
            return false;
        }
        let Some(bounds) = parse_buckets(buckets_json) else {
            return false;
        };
        let help_str = help.unwrap_or("").to_owned();
        use dashmap::mapref::entry::Entry;
        match self.families.entry(name.to_owned()) {
            Entry::Vacant(v) => {
                v.insert(MetricFamily::Histogram(HistogramFamily {
                    help: help_str,
                    bounds,
                    series: DashMap::new(),
                }));
                true
            }
            Entry::Occupied(mut o) => match o.get_mut() {
                MetricFamily::Histogram(h) => {
                    if !help_str.is_empty() {
                        h.help = help_str;
                    }
                    true
                }
                _ => false,
            },
        }
    }

    pub fn histogram_observe(&self, name: &str, value: f64, labels_json: Option<&str>) {
        let name = name.trim();
        if !is_valid_metric_name(name) || value.is_nan() {
            return;
        }
        let labels = LabelSet::from_json(labels_json, true);

        if let Some(fam) = self.families.get(name) {
            if let MetricFamily::Histogram(h) = fam.value() {
                observe_histogram_series(h, labels, value);
            }
            return;
        }

        let _ = self.register_histogram(name, None, None);
        if let Some(fam) = self.families.get(name) {
            if let MetricFamily::Histogram(h) = fam.value() {
                observe_histogram_series(h, labels, value);
            }
        }
    }

    /// 导出严格符合 Prometheus 0.0.4 文本暴露格式的字符串。
    pub fn export_prometheus(&self) -> String {
        let mut names: Vec<String> = self.families.iter().map(|e| e.key().clone()).collect();
        names.sort();

        let mut out = String::new();
        for name in names {
            let Some(fam) = self.families.get(&name) else {
                continue;
            };
            match fam.value() {
                MetricFamily::Counter(c) => {
                    write_help_and_type(&mut out, &name, &c.help, "counter");
                    let mut items: Vec<(LabelSet, f64)> = c
                        .series
                        .iter()
                        .map(|s| (s.key().clone(), s.value().load()))
                        .collect();
                    items.sort_by(|a, b| a.0.cmp(&b.0));
                    for (labels, val) in items {
                        write_sample(&mut out, &name, &labels, None, &format_prom_f64(val));
                    }
                }
                MetricFamily::Gauge(g) => {
                    write_help_and_type(&mut out, &name, &g.help, "gauge");
                    let mut items: Vec<(LabelSet, f64)> = g
                        .series
                        .iter()
                        .map(|s| (s.key().clone(), s.value().load()))
                        .collect();
                    items.sort_by(|a, b| a.0.cmp(&b.0));
                    for (labels, val) in items {
                        write_sample(&mut out, &name, &labels, None, &format_prom_f64(val));
                    }
                }
                MetricFamily::Histogram(h) => {
                    write_help_and_type(&mut out, &name, &h.help, "histogram");
                    let mut items: Vec<(LabelSet, Vec<(f64, u64)>, u64, f64)> = h
                        .series
                        .iter()
                        .map(|s| {
                            let (buckets, total, sum) = s.value().snapshot(&h.bounds);
                            (s.key().clone(), buckets, total, sum)
                        })
                        .collect();
                    items.sort_by(|a, b| a.0.cmp(&b.0));

                    let bucket_name = format!("{name}_bucket");
                    let sum_name = format!("{name}_sum");
                    let count_name = format!("{name}_count");

                    for (labels, buckets, total, sum) in items {
                        for (bound, cum) in buckets {
                            let le_str = format_prom_f64(bound);
                            write_sample(
                                &mut out,
                                &bucket_name,
                                &labels,
                                Some(("le", le_str.as_str())),
                                &cum.to_string(),
                            );
                        }
                        write_sample(
                            &mut out,
                            &bucket_name,
                            &labels,
                            Some(("le", "+Inf")),
                            &total.to_string(),
                        );
                        write_sample(&mut out, &sum_name, &labels, None, &format_prom_f64(sum));
                        write_sample(&mut out, &count_name, &labels, None, &total.to_string());
                    }
                }
            }
        }
        out
    }

    /// 导出结构化 JSON 快照文本（按指标类别与指标名排序）。
    pub fn export_json_string(&self) -> String {
        let mut names: Vec<String> = self.families.iter().map(|e| e.key().clone()).collect();
        names.sort();

        let mut counters = Map::new();
        let mut gauges = Map::new();
        let mut histograms = Map::new();

        for name in names {
            let Some(fam) = self.families.get(&name) else {
                continue;
            };
            match fam.value() {
                MetricFamily::Counter(c) => {
                    let mut items: Vec<(LabelSet, f64)> = c
                        .series
                        .iter()
                        .map(|s| (s.key().clone(), s.value().load()))
                        .collect();
                    items.sort_by(|a, b| a.0.cmp(&b.0));
                    let series_arr: Vec<Value> = items
                        .into_iter()
                        .map(|(labels, val)| {
                            let mut obj = Map::new();
                            obj.insert("labels".to_owned(), labels_to_json(&labels));
                            obj.insert("value".to_owned(), json_number_or_str(val));
                            Value::Object(obj)
                        })
                        .collect();
                    let mut entry = Map::new();
                    entry.insert("help".to_owned(), Value::String(c.help.clone()));
                    entry.insert("series".to_owned(), Value::Array(series_arr));
                    counters.insert(name, Value::Object(entry));
                }
                MetricFamily::Gauge(g) => {
                    let mut items: Vec<(LabelSet, f64)> = g
                        .series
                        .iter()
                        .map(|s| (s.key().clone(), s.value().load()))
                        .collect();
                    items.sort_by(|a, b| a.0.cmp(&b.0));
                    let series_arr: Vec<Value> = items
                        .into_iter()
                        .map(|(labels, val)| {
                            let mut obj = Map::new();
                            obj.insert("labels".to_owned(), labels_to_json(&labels));
                            obj.insert("value".to_owned(), json_number_or_str(val));
                            Value::Object(obj)
                        })
                        .collect();
                    let mut entry = Map::new();
                    entry.insert("help".to_owned(), Value::String(g.help.clone()));
                    entry.insert("series".to_owned(), Value::Array(series_arr));
                    gauges.insert(name, Value::Object(entry));
                }
                MetricFamily::Histogram(h) => {
                    let mut items: Vec<(LabelSet, Vec<(f64, u64)>, u64, f64)> = h
                        .series
                        .iter()
                        .map(|s| {
                            let (buckets, total, sum) = s.value().snapshot(&h.bounds);
                            (s.key().clone(), buckets, total, sum)
                        })
                        .collect();
                    items.sort_by(|a, b| a.0.cmp(&b.0));
                    let series_arr: Vec<Value> = items
                        .into_iter()
                        .map(|(labels, buckets, total, sum)| {
                            let mut b_arr = Vec::with_capacity(buckets.len() + 1);
                            for (bound, cum) in buckets {
                                let mut bo = Map::new();
                                bo.insert("le".to_owned(), Value::String(format_prom_f64(bound)));
                                bo.insert("count".to_owned(), Value::from(cum));
                                b_arr.push(Value::Object(bo));
                            }
                            let mut inf_o = Map::new();
                            inf_o.insert("le".to_owned(), Value::String("+Inf".to_owned()));
                            inf_o.insert("count".to_owned(), Value::from(total));
                            b_arr.push(Value::Object(inf_o));

                            let mut obj = Map::new();
                            obj.insert("labels".to_owned(), labels_to_json(&labels));
                            obj.insert("count".to_owned(), Value::from(total));
                            obj.insert("sum".to_owned(), json_number_or_str(sum));
                            obj.insert("buckets".to_owned(), Value::Array(b_arr));
                            Value::Object(obj)
                        })
                        .collect();
                    let mut entry = Map::new();
                    entry.insert("help".to_owned(), Value::String(h.help.clone()));
                    entry.insert(
                        "buckets".to_owned(),
                        Value::Array(h.bounds.iter().map(|&b| json_number_or_str(b)).collect()),
                    );
                    entry.insert("series".to_owned(), Value::Array(series_arr));
                    histograms.insert(name, Value::Object(entry));
                }
            }
        }

        let mut root = Map::new();
        root.insert("counters".to_owned(), Value::Object(counters));
        root.insert("gauges".to_owned(), Value::Object(gauges));
        root.insert("histograms".to_owned(), Value::Object(histograms));
        serde_json::to_string(&Value::Object(root)).unwrap_or_else(|_| "{}".to_owned())
    }

    /// 清空全部已注册指标及观测数据。
    pub fn reset(&self) {
        self.families.clear();
    }
}

// ============================================================================
// 4. Internal Helpers & Prometheus 0.0.4 Formatting
// ============================================================================

#[inline]
fn inc_counter_series(c: &CounterFamily, labels: LabelSet, delta: f64) {
    if let Some(atom) = c.series.get(&labels) {
        if delta > 0.0 {
            atom.fetch_add(delta);
        }
        return;
    }
    let atom = c
        .series
        .entry(labels)
        .or_insert_with(|| Arc::new(AtomicF64::new(0.0)))
        .clone();
    if delta > 0.0 {
        atom.fetch_add(delta);
    }
}

#[inline]
fn set_gauge_series(g: &GaugeFamily, labels: LabelSet, value: f64) {
    if let Some(atom) = g.series.get(&labels) {
        atom.store(value);
        return;
    }
    let atom = g
        .series
        .entry(labels)
        .or_insert_with(|| Arc::new(AtomicF64::new(0.0)))
        .clone();
    atom.store(value);
}

#[inline]
fn add_gauge_series(g: &GaugeFamily, labels: LabelSet, delta: f64) {
    if let Some(atom) = g.series.get(&labels) {
        atom.fetch_add(delta);
        return;
    }
    let atom = g
        .series
        .entry(labels)
        .or_insert_with(|| Arc::new(AtomicF64::new(0.0)))
        .clone();
    atom.fetch_add(delta);
}

#[inline]
fn observe_histogram_series(h: &HistogramFamily, labels: LabelSet, value: f64) {
    if let Some(series) = h.series.get(&labels) {
        series.observe(&h.bounds, value);
        return;
    }
    let bound_len = h.bounds.len();
    let series = h
        .series
        .entry(labels)
        .or_insert_with(|| Arc::new(HistogramSeries::new(bound_len)))
        .clone();
    series.observe(&h.bounds, value);
}

fn write_help_and_type(out: &mut String, name: &str, help: &str, kind: &str) {
    if !help.is_empty() {
        out.push_str("# HELP ");
        out.push_str(name);
        out.push(' ');
        push_escaped_help(out, help);
        out.push('\n');
    }
    let _ = writeln!(out, "# TYPE {name} {kind}");
}

fn write_sample(
    out: &mut String,
    metric_name: &str,
    labels: &LabelSet,
    extra_label: Option<(&str, &str)>,
    val_str: &str,
) {
    out.push_str(metric_name);
    let has_labels = !labels.0.is_empty() || extra_label.is_some();
    if has_labels {
        out.push('{');
        let mut first = true;
        for (k, v) in &labels.0 {
            if !first {
                out.push(',');
            }
            first = false;
            out.push_str(k);
            out.push_str("=\"");
            push_escaped_label_val(out, v);
            out.push('"');
        }
        if let Some((ek, ev)) = extra_label {
            if !first {
                out.push(',');
            }
            out.push_str(ek);
            out.push_str("=\"");
            push_escaped_label_val(out, ev);
            out.push('"');
        }
        out.push('}');
    }
    out.push(' ');
    out.push_str(val_str);
    out.push('\n');
}

fn push_escaped_help(out: &mut String, s: &str) {
    for ch in s.chars() {
        match ch {
            '\\' => out.push_str("\\\\"),
            '\n' => out.push_str("\\n"),
            '\r' => {}
            _ => out.push(ch),
        }
    }
}

fn push_escaped_label_val(out: &mut String, s: &str) {
    for ch in s.chars() {
        match ch {
            '\\' => out.push_str("\\\\"),
            '"' => out.push_str("\\\""),
            '\n' => out.push_str("\\n"),
            _ => out.push(ch),
        }
    }
}

pub fn format_prom_f64(v: f64) -> String {
    if v.is_nan() {
        "NaN".to_owned()
    } else if v.is_infinite() {
        if v.is_sign_positive() {
            "+Inf".to_owned()
        } else {
            "-Inf".to_owned()
        }
    } else if v == 0.0 {
        "0".to_owned()
    } else {
        v.to_string()
    }
}

fn labels_to_json(labels: &LabelSet) -> Value {
    let mut m = Map::new();
    for (k, v) in &labels.0 {
        m.insert(k.clone(), Value::String(v.clone()));
    }
    Value::Object(m)
}

fn json_number_or_str(v: f64) -> Value {
    let normalized = if v == 0.0 { 0.0 } else { v };
    serde_json::Number::from_f64(normalized)
        .map(Value::Number)
        .unwrap_or_else(|| Value::String(format_prom_f64(v)))
}
