//! 可观测性支持库数据类型定义：
//! - 类型 0：`日志记录器`（单隐藏 `SDT_INT_PTR` 成员持有 `Arc<LoggerInner>`）
//! - 类型 1：`指标注册表`（单隐藏 `SDT_INT_PTR` 成员持有 `Arc<MetricsRegistryInner>`）

use edk::abi::*;

static LOGGER_CMDS: [i32; 12] = [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11];

static METRICS_CMDS: [i32; 13] = [12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24];

static LOGGER_HANDLE_ELEMENT: [LibDataTypeElement; 1] = [edk::edk_struct_field!(
    "内部句柄指针",
    "InternalPtr",
    SDT_INT_PTR,
    "内部结构化日志记录器 Arc 智能指针（32/64位自动对齐）",
    ElementState(ElementState::HAS_DEFAULT_VALUE.raw() | ElementState::HIDDEN.raw()),
    0
)];

static METRICS_HANDLE_ELEMENT: [LibDataTypeElement; 1] = [edk::edk_struct_field!(
    "内部句柄指针",
    "InternalPtr",
    SDT_INT_PTR,
    "内部无锁 Prometheus 指标注册表 Arc 智能指针（32/64位自动对齐）",
    ElementState(ElementState::HAS_DEFAULT_VALUE.raw() | ElementState::HIDDEN.raw()),
    0
)];

const OS_BOTH: DataTypeState =
    DataTypeState(DataTypeState::OS_WIN.raw() | DataTypeState::OS_LINUX.raw());

pub static TYPES: [LibDataTypeInfo; 2] = [
    LibDataTypeInfo {
        name: edk::cstr!("日志记录器"),
        eg_name: edk::cstr!("StructuredLogger"),
        explain: edk::cstr!(
            "跨平台线程安全结构化日志记录器：支持 JSON（ELK/Loki）/文本格式、有界通道后台异步落盘、按天与按大小自动滚动切分及历史文件清理，自动注入线程级 trace_id。"
        ),
        cmd_count: LOGGER_CMDS.len() as i32,
        cmds_index: LOGGER_CMDS.as_ptr(),
        state: OS_BOTH,
        unit_bmp_id: 0,
        event_count: 0,
        event_begin: core::ptr::null(),
        property_count: 0,
        property_begin: core::ptr::null(),
        get_interface: None,
        element_count: 1,
        element_begin: LOGGER_HANDLE_ELEMENT.as_ptr(),
    },
    LibDataTypeInfo {
        name: edk::cstr!("指标注册表"),
        eg_name: edk::cstr!("MetricsRegistry"),
        explain: edk::cstr!(
            "跨平台无锁并发 Prometheus 指标注册表：支持 Counter / Gauge / Histogram（默认 HTTP 延迟分桶）与任意标签集合，支持 Prometheus 0.0.4 文本导出（直挂 /metrics）与原生 JSON 快照导出。"
        ),
        cmd_count: METRICS_CMDS.len() as i32,
        cmds_index: METRICS_CMDS.as_ptr(),
        state: OS_BOTH,
        unit_bmp_id: 0,
        event_count: 0,
        event_begin: core::ptr::null(),
        property_count: 0,
        property_begin: core::ptr::null(),
        get_interface: None,
        element_count: 1,
        element_begin: METRICS_HANDLE_ELEMENT.as_ptr(),
    },
];
