//! ONNX 推理支持库数据类型定义：
//! - 类型 0：`ONNX会话`（槽位 0..=11）
//! - 类型 1：`ONNX张量`（槽位 12..=29）
//! - 类型 2：`ONNX输入集`（槽位 30..=35）
//! - 类型 3：`ONNX输出集`（槽位 36..=44）

use edk::abi::*;

static SESSION_CMDS: [i32; 12] = [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11];
static TENSOR_CMDS: [i32; 18] = [
    12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29,
];
static INPUTS_CMDS: [i32; 6] = [30, 31, 32, 33, 34, 35];
static OUTPUTS_CMDS: [i32; 9] = [36, 37, 38, 39, 40, 41, 42, 43, 44];

static SESSION_HANDLE_ELEMENT: [LibDataTypeElement; 1] = [edk::edk_struct_field!(
    "内部句柄指针",
    "InternalPtr",
    SDT_INT_PTR,
    "内部 ONNX 会话 Arc 智能指针（32/64位自动对齐）",
    ElementState(ElementState::HAS_DEFAULT_VALUE.raw() | ElementState::HIDDEN.raw()),
    0
)];

static TENSOR_HANDLE_ELEMENT: [LibDataTypeElement; 1] = [edk::edk_struct_field!(
    "内部句柄指针",
    "InternalPtr",
    SDT_INT_PTR,
    "内部 ONNX 张量 Arc 智能指针（32/64位自动对齐）",
    ElementState(ElementState::HAS_DEFAULT_VALUE.raw() | ElementState::HIDDEN.raw()),
    0
)];

static INPUTS_HANDLE_ELEMENT: [LibDataTypeElement; 1] = [edk::edk_struct_field!(
    "内部句柄指针",
    "InternalPtr",
    SDT_INT_PTR,
    "内部 ONNX 输入集 Arc 智能指针（32/64位自动对齐）",
    ElementState(ElementState::HAS_DEFAULT_VALUE.raw() | ElementState::HIDDEN.raw()),
    0
)];

static OUTPUTS_HANDLE_ELEMENT: [LibDataTypeElement; 1] = [edk::edk_struct_field!(
    "内部句柄指针",
    "InternalPtr",
    SDT_INT_PTR,
    "内部 ONNX 输出集 Arc 智能指针（32/64位自动对齐）",
    ElementState(ElementState::HAS_DEFAULT_VALUE.raw() | ElementState::HIDDEN.raw()),
    0
)];

const OS_ALL_DT: DataTypeState = DataTypeState(
    DataTypeState::OS_WIN.raw() | DataTypeState::OS_LINUX.raw() | DataTypeState::OS_ANDROID.raw(),
);

pub static TYPES: [LibDataTypeInfo; 4] = [
    LibDataTypeInfo {
        name: edk::cstr!("ONNX会话"),
        eg_name: edk::cstr!("OnnxSession"),
        explain: edk::cstr!(
            "跨平台 ONNX Runtime 模型推理会话：支持从文件或内存字节集加载 .onnx 模型，支持 CPU/DirectML/CUDA/NNAPI/XNNPACK 执行提供器，以及同步与 @异步 + @可错误 非阻塞推理。"
        ),
        cmd_count: SESSION_CMDS.len() as i32,
        cmds_index: SESSION_CMDS.as_ptr(),
        state: OS_ALL_DT,
        unit_bmp_id: 0,
        event_count: 0,
        event_begin: core::ptr::null(),
        property_count: 0,
        property_begin: core::ptr::null(),
        get_interface: None,
        element_count: 1,
        element_begin: SESSION_HANDLE_ELEMENT.as_ptr(),
    },
    LibDataTypeInfo {
        name: edk::cstr!("ONNX张量"),
        eg_name: edk::cstr!("OnnxTensor"),
        explain: edk::cstr!(
            "强类型多维张量对象（支持 float32/int64/int32/uint8/bool），支持从 JSON、原始字节集或图像预处理创建，附带图像变换元信息供目标检测与姿态估计反算原图坐标。"
        ),
        cmd_count: TENSOR_CMDS.len() as i32,
        cmds_index: TENSOR_CMDS.as_ptr(),
        state: OS_ALL_DT,
        unit_bmp_id: 0,
        event_count: 0,
        event_begin: core::ptr::null(),
        property_count: 0,
        property_begin: core::ptr::null(),
        get_interface: None,
        element_count: 1,
        element_begin: TENSOR_HANDLE_ELEMENT.as_ptr(),
    },
    LibDataTypeInfo {
        name: edk::cstr!("ONNX输入集"),
        eg_name: edk::cstr!("OnnxInputs"),
        explain: edk::cstr!(
            "ONNX 推理多输入张量容器，支持按输入名绑定或留空按模型输入顺序自动绑定。"
        ),
        cmd_count: INPUTS_CMDS.len() as i32,
        cmds_index: INPUTS_CMDS.as_ptr(),
        state: OS_ALL_DT,
        unit_bmp_id: 0,
        event_count: 0,
        event_begin: core::ptr::null(),
        property_count: 0,
        property_begin: core::ptr::null(),
        get_interface: None,
        element_count: 1,
        element_begin: INPUTS_HANDLE_ELEMENT.as_ptr(),
    },
    LibDataTypeInfo {
        name: edk::cstr!("ONNX输出集"),
        eg_name: edk::cstr!("OnnxOutputs"),
        explain: edk::cstr!(
            "不可变 ONNX 推理输出集合，支持按输出名称或索引读取结果张量，多线程与协程并发安全。"
        ),
        cmd_count: OUTPUTS_CMDS.len() as i32,
        cmds_index: OUTPUTS_CMDS.as_ptr(),
        state: OS_ALL_DT,
        unit_bmp_id: 0,
        event_count: 0,
        event_begin: core::ptr::null(),
        property_count: 0,
        property_begin: core::ptr::null(),
        get_interface: None,
        element_count: 1,
        element_begin: OUTPUTS_HANDLE_ELEMENT.as_ptr(),
    },
];
