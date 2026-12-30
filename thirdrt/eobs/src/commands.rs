//! 可观测性支持库命令表：
//! - 槽位 0..=11：`日志记录器` 成员方法
//! - 槽位 12..=24：`指标注册表` 成员方法
//! - 槽位 25..=28：全局追踪上下文（Trace ID）命令

use std::sync::Arc;

use edk::abi::*;

use crate::logger::{
    self, clear_trace_id, generate_trace_id, get_trace_id, set_trace_id, LogLevel, LoggerInner,
};
use crate::metrics::MetricsRegistryInner;
use crate::runtime::{
    copy_arc_slot, drop_arc_slot, ensure_arc_slot_with, read_bool, read_f64, read_i32,
    read_json_text_opt, read_text, read_text_opt, set_arc_slot, slot_from_arg, write_bool,
    write_json_from_str, write_text,
};

const OS_WL: CommandState = CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw());
const ARG_OPT_JSON: ArgState =
    ArgState(ArgState::OPTIONAL.raw() | ArgState::RECEIVE_ALL_TYPE.raw());

#[inline]
fn ensure_logger(self_arg: &MDataInf) -> Arc<LoggerInner> {
    ensure_arc_slot_with(self_arg, LoggerInner::new_arc)
}

#[inline]
fn ensure_metrics(self_arg: &MDataInf) -> Arc<MetricsRegistryInner> {
    ensure_arc_slot_with(self_arg, || Arc::new(MetricsRegistryInner::new()))
}

#[inline]
fn read_opt_i32(args: &[MDataInf], idx: usize) -> Option<i32> {
    let a = slot_from_arg(args, idx)?;
    let base = a.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    if base == SDT_NULL {
        return None;
    }
    Some(read_i32(args, idx, 0))
}

#[inline]
fn read_opt_bool(args: &[MDataInf], idx: usize) -> Option<bool> {
    let a = slot_from_arg(args, idx)?;
    let base = a.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    if base == SDT_NULL {
        return None;
    }
    Some(read_bool(args, idx, true))
}

// ============================================================================
// 0..=11: 日志记录器（StructuredLogger）
// ============================================================================

pub mod logger_ctor {
    use super::*;
    edk::edk_raw_cmd! {
        name: "_日志记录器构造",
        eg: "LoggerCtor",
        explain: "构造 日志记录器 对象。",
        category: -1,
        state: CommandState(CommandState::OBJECT_CONSTRUCT.raw() | CommandState::HIDDEN.raw() | OS_WL.raw()),
        ret: SDT_NULL,
        symbol: "eobs_fnLoggerCtor",
        args: [],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            unsafe { set_arc_slot(s, LoggerInner::new_arc()) };
        }
    }
}

pub mod logger_dtor {
    use super::*;
    edk::edk_raw_cmd! {
        name: "_日志记录器析构",
        eg: "LoggerDtor",
        explain: "析构 日志记录器 对象并释放底层引用。",
        category: -1,
        state: CommandState(CommandState::OBJECT_FREE.raw() | CommandState::HIDDEN.raw() | OS_WL.raw()),
        ret: SDT_NULL,
        symbol: "eobs_fnLoggerDtor",
        args: [],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            unsafe { drop_arc_slot::<LoggerInner>(s) };
        }
    }
}

pub mod logger_copy {
    use super::*;
    edk::edk_raw_cmd! {
        name: "_日志记录器复制",
        eg: "LoggerCopy",
        explain: "复制 日志记录器 对象引用（跨线程共享同一底层日志记录器）。",
        category: -1,
        state: CommandState(CommandState::OBJECT_COPY.raw() | CommandState::HIDDEN.raw() | OS_WL.raw()),
        ret: SDT_NULL,
        symbol: "eobs_fnLoggerCopy",
        args: [edk::edk_arg!("源对象", SDT_ALL, ArgState::NONE, "源 日志记录器")],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if args.len() >= 2 {
            unsafe { copy_arc_slot::<LoggerInner>(&args[0], &args[1]) };
        }
    }
}

pub mod logger_configure {
    use super::*;
    edk::edk_raw_cmd! {
        name: "配置",
        eg: "Configure",
        explain: "配置结构化滚动日志输出参数（目录、前缀、JSON/文本格式、级别、单文件大小上限、保留文件数与控制台输出）。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "eobs_fnLoggerConfigure",
        args: [
            edk::edk_arg!("日志目录", SDT_TEXT, ArgState::OPTIONAL, "日志文件保存目录；省略或留空表示不写文件"),
            edk::edk_arg!("文件前缀", SDT_TEXT, ArgState::OPTIONAL, "日志文件名前缀，默认 \"app\"（生成 <前缀>-YYYY-MM-DD.log）"),
            edk::edk_arg!("格式", SDT_TEXT, ArgState::OPTIONAL, "\"json\"（默认，单行 JSON 适配 ELK/Loki）或 \"text\"（人类可读文本）"),
            edk::edk_arg!("最低级别", SDT_TEXT, ArgState::OPTIONAL, "\"debug\"/\"info\"/\"warn\"/\"error\" 或 \"调试\"/\"信息\"/\"警告\"/\"错误\"，默认 \"info\""),
            edk::edk_arg!("最大单文件MB", SDT_INT, ArgState::OPTIONAL, "单个日志文件触发大小滚动的上限（MB），默认 100"),
            edk::edk_arg!("保留文件数", SDT_INT, ArgState::OPTIONAL, "最多保留的滚动日志文件总数，超出自动清理最旧文件，默认 7"),
            edk::edk_arg!("输出控制台", SDT_BOOL, ArgState::OPTIONAL, "是否同时输出到标准输出控制台，默认 真"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_bool(ret, false);
            return;
        };
        let log_dir = read_text_opt(args, 1);
        let prefix = read_text_opt(args, 2);
        let format = read_text_opt(args, 3);
        let min_level = read_text_opt(args, 4);
        let max_file_mb = read_opt_i32(args, 5);
        let max_files = read_opt_i32(args, 6);
        let console = read_opt_bool(args, 7);
        let ok = ensure_logger(s).configure(
            log_dir.as_deref(),
            prefix.as_deref(),
            format.as_deref(),
            min_level.as_deref(),
            max_file_mb,
            max_files,
            console,
        );
        write_bool(ret, ok);
    }
}

pub mod logger_set_level {
    use super::*;
    edk::edk_raw_cmd! {
        name: "置级别",
        eg: "SetLevel",
        explain: "动态调整最低输出日志级别（支持 debug/info/warn/error 及 调试/信息/警告/错误）。",
        category: -1,
        state: OS_WL,
        ret: SDT_NULL,
        symbol: "eobs_fnLoggerSetLevel",
        args: [edk::edk_arg!("级别", SDT_TEXT, ArgState::NONE, "目标最低日志级别")],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            let _ = ensure_logger(s).set_level(&read_text(args, 1));
        }
    }
}

pub mod logger_debug {
    use super::*;
    edk::edk_raw_cmd! {
        name: "调试",
        eg: "Debug",
        explain: "输出一条 DEBUG 级别结构化日志（自动注入当前线程 trace_id）。",
        category: -1,
        state: OS_WL,
        ret: SDT_NULL,
        symbol: "eobs_fnLoggerDebug",
        args: [
            edk::edk_arg!("消息", SDT_TEXT, ArgState::NONE, "日志消息正文"),
            edk::edk_arg!("附加字段JSON", SDT_ALL, ARG_OPT_JSON, "可选结构化附加字段（JSON 文本或原生 JSON 对象）"),
        ],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            let extra = read_json_text_opt(args, 2);
            ensure_logger(s).log(LogLevel::Debug, &read_text(args, 1), extra.as_deref());
        }
    }
}

pub mod logger_info {
    use super::*;
    edk::edk_raw_cmd! {
        name: "信息",
        eg: "Info",
        explain: "输出一条 INFO 级别结构化日志（自动注入当前线程 trace_id）。",
        category: -1,
        state: OS_WL,
        ret: SDT_NULL,
        symbol: "eobs_fnLoggerInfo",
        args: [
            edk::edk_arg!("消息", SDT_TEXT, ArgState::NONE, "日志消息正文"),
            edk::edk_arg!("附加字段JSON", SDT_ALL, ARG_OPT_JSON, "可选结构化附加字段（JSON 文本或原生 JSON 对象）"),
        ],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            let extra = read_json_text_opt(args, 2);
            ensure_logger(s).log(LogLevel::Info, &read_text(args, 1), extra.as_deref());
        }
    }
}

pub mod logger_warn {
    use super::*;
    edk::edk_raw_cmd! {
        name: "警告",
        eg: "Warn",
        explain: "输出一条 WARN 级别结构化日志（自动注入当前线程 trace_id）。",
        category: -1,
        state: OS_WL,
        ret: SDT_NULL,
        symbol: "eobs_fnLoggerWarn",
        args: [
            edk::edk_arg!("消息", SDT_TEXT, ArgState::NONE, "日志消息正文"),
            edk::edk_arg!("附加字段JSON", SDT_ALL, ARG_OPT_JSON, "可选结构化附加字段（JSON 文本或原生 JSON 对象）"),
        ],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            let extra = read_json_text_opt(args, 2);
            ensure_logger(s).log(LogLevel::Warn, &read_text(args, 1), extra.as_deref());
        }
    }
}

pub mod logger_error {
    use super::*;
    edk::edk_raw_cmd! {
        name: "错误",
        eg: "Error",
        explain: "输出一条 ERROR 级别结构化日志（自动注入当前线程 trace_id）。",
        category: -1,
        state: OS_WL,
        ret: SDT_NULL,
        symbol: "eobs_fnLoggerError",
        args: [
            edk::edk_arg!("消息", SDT_TEXT, ArgState::NONE, "日志消息正文"),
            edk::edk_arg!("附加字段JSON", SDT_ALL, ARG_OPT_JSON, "可选结构化附加字段（JSON 文本或原生 JSON 对象）"),
        ],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            let extra = read_json_text_opt(args, 2);
            ensure_logger(s).log(LogLevel::Error, &read_text(args, 1), extra.as_deref());
        }
    }
}

pub mod logger_log {
    use super::*;
    edk::edk_raw_cmd! {
        name: "记录",
        eg: "Log",
        explain: "按指定级别输出一条结构化日志（自动注入当前线程 trace_id）。",
        category: -1,
        state: OS_WL,
        ret: SDT_NULL,
        symbol: "eobs_fnLoggerLog",
        args: [
            edk::edk_arg!("级别", SDT_TEXT, ArgState::NONE, "日志级别：debug/info/warn/error 或 调试/信息/警告/错误"),
            edk::edk_arg!("消息", SDT_TEXT, ArgState::NONE, "日志消息正文"),
            edk::edk_arg!("附加字段JSON", SDT_ALL, ARG_OPT_JSON, "可选结构化附加字段（JSON 文本或原生 JSON 对象）"),
        ],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            let extra = read_json_text_opt(args, 3);
            ensure_logger(s).log_str(&read_text(args, 1), &read_text(args, 2), extra.as_deref());
        }
    }
}

pub mod logger_flush {
    use super::*;
    edk::edk_raw_cmd! {
        name: "刷新",
        eg: "Flush",
        explain: "阻塞等待后台写盘线程完成所有已入队日志的写入与缓冲区刷新。",
        category: -1,
        state: OS_WL,
        ret: SDT_NULL,
        symbol: "eobs_fnLoggerFlush",
        args: [],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            ensure_logger(s).flush();
        }
    }
}

pub mod logger_close {
    use super::*;
    edk::edk_raw_cmd! {
        name: "关闭",
        eg: "Close",
        explain: "排空剩余日志缓冲、刷新磁盘并关闭后台写盘线程（幂等安全）。",
        category: -1,
        state: OS_WL,
        ret: SDT_NULL,
        symbol: "eobs_fnLoggerClose",
        args: [],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            ensure_logger(s).close();
        }
    }
}

// ============================================================================
// 12..=24: 指标注册表（MetricsRegistry）
// ============================================================================

pub mod metrics_ctor {
    use super::*;
    edk::edk_raw_cmd! {
        name: "_指标注册表构造",
        eg: "MetricsCtor",
        explain: "构造 指标注册表 对象。",
        category: -1,
        state: CommandState(CommandState::OBJECT_CONSTRUCT.raw() | CommandState::HIDDEN.raw() | OS_WL.raw()),
        ret: SDT_NULL,
        symbol: "eobs_fnMetricsCtor",
        args: [],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            unsafe { set_arc_slot(s, Arc::new(MetricsRegistryInner::new())) };
        }
    }
}

pub mod metrics_dtor {
    use super::*;
    edk::edk_raw_cmd! {
        name: "_指标注册表析构",
        eg: "MetricsDtor",
        explain: "析构 指标注册表 对象并释放底层引用。",
        category: -1,
        state: CommandState(CommandState::OBJECT_FREE.raw() | CommandState::HIDDEN.raw() | OS_WL.raw()),
        ret: SDT_NULL,
        symbol: "eobs_fnMetricsDtor",
        args: [],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            unsafe { drop_arc_slot::<MetricsRegistryInner>(s) };
        }
    }
}

pub mod metrics_copy {
    use super::*;
    edk::edk_raw_cmd! {
        name: "_指标注册表复制",
        eg: "MetricsCopy",
        explain: "复制 指标注册表 对象引用（跨线程共享同一底层无锁注册表）。",
        category: -1,
        state: CommandState(CommandState::OBJECT_COPY.raw() | CommandState::HIDDEN.raw() | OS_WL.raw()),
        ret: SDT_NULL,
        symbol: "eobs_fnMetricsCopy",
        args: [edk::edk_arg!("源对象", SDT_ALL, ArgState::NONE, "源 指标注册表")],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if args.len() >= 2 {
            unsafe { copy_arc_slot::<MetricsRegistryInner>(&args[0], &args[1]) };
        }
    }
}

pub mod metrics_register_counter {
    use super::*;
    edk::edk_raw_cmd! {
        name: "注册计数器",
        eg: "RegisterCounter",
        explain: "注册一个单调递增的 Prometheus Counter 计数器指标。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "eobs_fnMetricsRegisterCounter",
        args: [
            edk::edk_arg!("名称", SDT_TEXT, ArgState::NONE, "Prometheus 指标名称（匹配 [a-zA-Z_:][a-zA-Z0-9_:]*）"),
            edk::edk_arg!("帮助说明", SDT_TEXT, ArgState::OPTIONAL, "输出到 # HELP 的指标说明文本"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let help = read_text_opt(args, 2);
        let ok = args
            .first()
            .map(|s| ensure_metrics(s).register_counter(&read_text(args, 1), help.as_deref()))
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod metrics_counter_inc {
    use super::*;
    edk::edk_raw_cmd! {
        name: "计数器递增",
        eg: "CounterInc",
        explain: "将指定计数器按增量原子递增（默认增量为 1.0，支持任意标签 JSON）。",
        category: -1,
        state: OS_WL,
        ret: SDT_NULL,
        symbol: "eobs_fnMetricsCounterInc",
        args: [
            edk::edk_arg!("名称", SDT_TEXT, ArgState::NONE, "计数器指标名称"),
            edk::edk_arg!("增量", SDT_DOUBLE, ArgState::OPTIONAL, "非负递增步长，省略默认为 1.0"),
            edk::edk_arg!("标签JSON", SDT_ALL, ARG_OPT_JSON, "可选标签键值对 JSON，如 {\"method\":\"GET\",\"status\":\"200\"}"),
        ],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            let delta = read_f64(args, 2, 1.0);
            let labels = read_json_text_opt(args, 3);
            ensure_metrics(s).counter_inc(&read_text(args, 1), delta, labels.as_deref());
        }
    }
}

pub mod metrics_register_gauge {
    use super::*;
    edk::edk_raw_cmd! {
        name: "注册仪表盘",
        eg: "RegisterGauge",
        explain: "注册一个可任意增减与置值的 Prometheus Gauge 仪表盘指标。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "eobs_fnMetricsRegisterGauge",
        args: [
            edk::edk_arg!("名称", SDT_TEXT, ArgState::NONE, "Prometheus 指标名称"),
            edk::edk_arg!("帮助说明", SDT_TEXT, ArgState::OPTIONAL, "输出到 # HELP 的指标说明文本"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let help = read_text_opt(args, 2);
        let ok = args
            .first()
            .map(|s| ensure_metrics(s).register_gauge(&read_text(args, 1), help.as_deref()))
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod metrics_gauge_set {
    use super::*;
    edk::edk_raw_cmd! {
        name: "仪表盘置值",
        eg: "GaugeSet",
        explain: "将指定仪表盘指标设置为给定浮点数值（支持任意标签 JSON）。",
        category: -1,
        state: OS_WL,
        ret: SDT_NULL,
        symbol: "eobs_fnMetricsGaugeSet",
        args: [
            edk::edk_arg!("名称", SDT_TEXT, ArgState::NONE, "仪表盘指标名称"),
            edk::edk_arg!("数值", SDT_DOUBLE, ArgState::NONE, "目标数值"),
            edk::edk_arg!("标签JSON", SDT_ALL, ARG_OPT_JSON, "可选标签键值对 JSON"),
        ],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            let val = read_f64(args, 2, 0.0);
            let labels = read_json_text_opt(args, 3);
            ensure_metrics(s).gauge_set(&read_text(args, 1), val, labels.as_deref());
        }
    }
}

pub mod metrics_gauge_add {
    use super::*;
    edk::edk_raw_cmd! {
        name: "仪表盘增减",
        eg: "GaugeAdd",
        explain: "将指定仪表盘指标原子增减给定增量（正数递增、负数递减，支持任意标签 JSON）。",
        category: -1,
        state: OS_WL,
        ret: SDT_NULL,
        symbol: "eobs_fnMetricsGaugeAdd",
        args: [
            edk::edk_arg!("名称", SDT_TEXT, ArgState::NONE, "仪表盘指标名称"),
            edk::edk_arg!("增量", SDT_DOUBLE, ArgState::NONE, "增减数值（可为负）"),
            edk::edk_arg!("标签JSON", SDT_ALL, ARG_OPT_JSON, "可选标签键值对 JSON"),
        ],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            let delta = read_f64(args, 2, 0.0);
            let labels = read_json_text_opt(args, 3);
            ensure_metrics(s).gauge_add(&read_text(args, 1), delta, labels.as_deref());
        }
    }
}

pub mod metrics_register_histogram {
    use super::*;
    edk::edk_raw_cmd! {
        name: "注册直方图",
        eg: "RegisterHistogram",
        explain: "注册一个 Prometheus Histogram 直方图指标（省略分桶时使用标准 HTTP 延迟分桶 [0.005..10.0]）。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "eobs_fnMetricsRegisterHistogram",
        args: [
            edk::edk_arg!("名称", SDT_TEXT, ArgState::NONE, "Prometheus 指标名称"),
            edk::edk_arg!("帮助说明", SDT_TEXT, ArgState::OPTIONAL, "输出到 # HELP 的指标说明文本"),
            edk::edk_arg!("分桶数组JSON", SDT_ALL, ARG_OPT_JSON, "可选上界分桶 JSON 数组，如 [0.01,0.05,0.1,0.5,1.0]"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let help = read_text_opt(args, 2);
        let buckets = read_json_text_opt(args, 3);
        let ok = args
            .first()
            .map(|s| {
                ensure_metrics(s).register_histogram(
                    &read_text(args, 1),
                    help.as_deref(),
                    buckets.as_deref(),
                )
            })
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod metrics_histogram_observe {
    use super::*;
    edk::edk_raw_cmd! {
        name: "直方图观测",
        eg: "HistogramObserve",
        explain: "向指定直方图记录一次样本观测值（支持任意标签 JSON）。",
        category: -1,
        state: OS_WL,
        ret: SDT_NULL,
        symbol: "eobs_fnMetricsHistogramObserve",
        args: [
            edk::edk_arg!("名称", SDT_TEXT, ArgState::NONE, "直方图指标名称"),
            edk::edk_arg!("数值", SDT_DOUBLE, ArgState::NONE, "本次观测到的样本数值"),
            edk::edk_arg!("标签JSON", SDT_ALL, ARG_OPT_JSON, "可选标签键值对 JSON"),
        ],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            let val = read_f64(args, 2, 0.0);
            let labels = read_json_text_opt(args, 3);
            ensure_metrics(s).histogram_observe(&read_text(args, 1), val, labels.as_deref());
        }
    }
}

pub mod metrics_export_prometheus {
    use super::*;
    edk::edk_raw_cmd! {
        name: "导出Prometheus文本",
        eg: "ExportPrometheus",
        explain: "按 Prometheus 0.0.4 文本暴露格式导出当前全部指标，可直接挂载到 HTTP服务器 的 /metrics 端点。",
        category: -1,
        state: OS_WL,
        ret: SDT_TEXT,
        symbol: "eobs_fnMetricsExportPrometheus",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let out = args
            .first()
            .map(|s| ensure_metrics(s).export_prometheus())
            .unwrap_or_default();
        write_text(ret, &out);
    }
}

pub mod metrics_export_json {
    use super::*;
    edk::edk_raw_cmd! {
        name: "导出JSON",
        eg: "ExportJson",
        explain: "将当前全部 Counter / Gauge / Histogram 指标导出为结构化原生 JSON 对象快照。",
        category: -1,
        state: OS_WL,
        ret: JSON_DATA_TYPE,
        symbol: "eobs_fnMetricsExportJson",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let out = args
            .first()
            .map(|s| ensure_metrics(s).export_json_string())
            .unwrap_or_else(|| "{\"counters\":{},\"gauges\":{},\"histograms\":{}}".to_owned());
        write_json_from_str(ret, &out);
    }
}

pub mod metrics_reset {
    use super::*;
    edk::edk_raw_cmd! {
        name: "重置",
        eg: "Reset",
        explain: "清空注册表中全部已注册指标及观测数据，恢复初始状态。",
        category: -1,
        state: OS_WL,
        ret: SDT_NULL,
        symbol: "eobs_fnMetricsReset",
        args: [],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            ensure_metrics(s).reset();
        }
    }
}

// ============================================================================
// 25..=28: 全局追踪上下文命令（Trace ID）
// ============================================================================

pub mod gen_trace_id {
    use super::*;
    edk::edk_raw_cmd! {
        name: "生成追踪ID",
        eg: "GenerateTraceId",
        explain: "生成一个新的 32 位十六进制随机追踪 ID（128-bit UUIDv4，兼容 W3C Trace Context）。",
        category: 1,
        state: OS_WL,
        ret: SDT_TEXT,
        symbol: "eobs_fnGenerateTraceId",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, _args: &[MDataInf]) {
        write_text(ret, &generate_trace_id());
    }
}

pub mod set_trace_id_cmd {
    use super::*;
    edk::edk_raw_cmd! {
        name: "置追踪ID",
        eg: "SetTraceId",
        explain: "设置当前线程上下文的追踪 ID；设置后该线程写入的所有日志将自动携带 \"trace_id\" 字段。",
        category: 1,
        state: OS_WL,
        ret: SDT_NULL,
        symbol: "eobs_fnSetTraceId",
        args: [edk::edk_arg!("追踪ID", SDT_TEXT, ArgState::NONE, "追踪标识文本（留空表示清除）")],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        set_trace_id(&read_text(args, 0));
    }
}

pub mod get_trace_id_cmd {
    use super::*;
    edk::edk_raw_cmd! {
        name: "取追踪ID",
        eg: "GetTraceId",
        explain: "获取当前线程上下文的追踪 ID（未设置时返回空文本）。",
        category: 1,
        state: OS_WL,
        ret: SDT_TEXT,
        symbol: "eobs_fnGetTraceId",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, _args: &[MDataInf]) {
        write_text(ret, &get_trace_id());
    }
}

pub mod clear_trace_id_cmd {
    use super::*;
    edk::edk_raw_cmd! {
        name: "清除追踪ID",
        eg: "ClearTraceId",
        explain: "清除当前线程上下文的追踪 ID。",
        category: 1,
        state: OS_WL,
        ret: SDT_NULL,
        symbol: "eobs_fnClearTraceId",
        args: [],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, _args: &[MDataInf]) {
        clear_trace_id();
    }
}

// 避免未用 import 警告
#[allow(dead_code)]
const _KEEP_LOGGER_MOD: fn() = logger::shutdown_all_loggers;

pub const COMMANDS: [edk::CmdEntry; 29] = [
    logger_ctor::CMD,                // 0
    logger_dtor::CMD,                // 1
    logger_copy::CMD,                // 2
    logger_configure::CMD,           // 3
    logger_set_level::CMD,           // 4
    logger_debug::CMD,               // 5
    logger_info::CMD,                // 6
    logger_warn::CMD,                // 7
    logger_error::CMD,               // 8
    logger_log::CMD,                 // 9
    logger_flush::CMD,               // 10
    logger_close::CMD,               // 11
    metrics_ctor::CMD,               // 12
    metrics_dtor::CMD,               // 13
    metrics_copy::CMD,               // 14
    metrics_register_counter::CMD,   // 15
    metrics_counter_inc::CMD,        // 16
    metrics_register_gauge::CMD,     // 17
    metrics_gauge_set::CMD,          // 18
    metrics_gauge_add::CMD,          // 19
    metrics_register_histogram::CMD, // 20
    metrics_histogram_observe::CMD,  // 21
    metrics_export_prometheus::CMD,  // 22
    metrics_export_json::CMD,        // 23
    metrics_reset::CMD,              // 24
    gen_trace_id::CMD,               // 25
    set_trace_id_cmd::CMD,           // 26
    get_trace_id_cmd::CMD,           // 27
    clear_trace_id_cmd::CMD,         // 28
];
