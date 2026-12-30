//! ONNX 推理支持库命令表（槽位 0..=56）：
//! - 0..=11：`ONNX会话` 类方法
//! - 12..=29：`ONNX张量` 类方法
//! - 30..=35：`ONNX输入集` 类方法
//! - 36..=44：`ONNX输出集` 类方法
//! - 45..=48：全局运行时管理命令（类别 1）
//! - 49..=56：全局视觉前后处理命令（类别 2）

use std::sync::Arc;

use edk::abi::*;
use serde_json::Value;

use crate::engine::{self, OnnxSessionInner};
use crate::runtime::*;
use crate::tensor::{
    OnnxInputsInner, OnnxOutputsInner, OnnxTensorInner, ONNX_INPUTS_TYPE, ONNX_OUTPUTS_TYPE,
    ONNX_TENSOR_TYPE,
};
use crate::vision;

fn ensure_session(self_arg: &MDataInf) -> Arc<OnnxSessionInner> {
    ensure_arc_slot(self_arg, OnnxSessionInner::new)
}

fn ensure_tensor(self_arg: &MDataInf) -> Arc<OnnxTensorInner> {
    ensure_arc_slot(self_arg, OnnxTensorInner::new_empty)
}

fn ensure_inputs(self_arg: &MDataInf) -> Arc<OnnxInputsInner> {
    ensure_arc_slot(self_arg, OnnxInputsInner::new)
}

fn ensure_outputs(self_arg: &MDataInf) -> Arc<OnnxOutputsInner> {
    ensure_arc_slot(self_arg, OnnxOutputsInner::new_empty)
}

fn read_tensor_arg(args: &[MDataInf], idx: usize) -> Option<Arc<OnnxTensorInner>> {
    args.get(idx)
        .and_then(|a| unsafe { clone_arc_slot::<OnnxTensorInner>(a) })
}

fn read_inputs_arg(args: &[MDataInf], idx: usize) -> Option<Arc<OnnxInputsInner>> {
    args.get(idx)
        .and_then(|a| unsafe { clone_arc_slot::<OnnxInputsInner>(a) })
}

// ============================================================================
// 0..=11: ONNX会话
// ============================================================================

pub mod session_ctor {
    use super::*;
    edk::edk_raw_cmd! {
        name: "_ONNX会话构造",
        eg: "OnnxSessionCtor",
        explain: "构造 ONNX会话 对象。",
        category: -1,
        state: CommandState(CommandState::OBJECT_CONSTRUCT.raw() | CommandState::HIDDEN.raw() | OS_ALL.raw()),
        ret: SDT_NULL,
        symbol: "eonnx_fnSessionCtor",
        args: [],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            unsafe { set_arc_slot(s, Arc::new(OnnxSessionInner::new())) };
        }
    }
}

pub mod session_dtor {
    use super::*;
    edk::edk_raw_cmd! {
        name: "_ONNX会话析构",
        eg: "OnnxSessionDtor",
        explain: "析构 ONNX会话 对象并释放底层推理会话。",
        category: -1,
        state: CommandState(CommandState::OBJECT_FREE.raw() | CommandState::HIDDEN.raw() | OS_ALL.raw()),
        ret: SDT_NULL,
        symbol: "eonnx_fnSessionDtor",
        args: [],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            unsafe { drop_arc_slot::<OnnxSessionInner>(s) };
        }
    }
}

pub mod session_copy {
    use super::*;
    edk::edk_raw_cmd! {
        name: "_ONNX会话复制",
        eg: "OnnxSessionCopy",
        explain: "复制 ONNX会话 对象引用（共享底层线程安全模型会话）。",
        category: -1,
        state: CommandState(CommandState::OBJECT_COPY.raw() | CommandState::HIDDEN.raw() | OS_ALL.raw()),
        ret: SDT_NULL,
        symbol: "eonnx_fnSessionCopy",
        args: [edk::edk_arg!("源对象", SDT_ALL, ArgState::NONE, "源 ONNX会话")],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if args.len() >= 2 {
            unsafe { copy_arc_slot::<OnnxSessionInner>(&args[0], &args[1]) };
        }
    }
}

pub mod session_load_file {
    use super::*;
    edk::edk_raw_cmd! {
        name: "从文件加载",
        eg: "LoadFromFile",
        explain: "从本地 .onnx 模型文件加载推理会话（若尚未初始化 ONNX Runtime 会自动探测加载）。",
        category: -1,
        state: OS_ALL,
        ret: SDT_BOOL,
        symbol: "eonnx_fnSessionLoadFile",
        args: [
            edk::edk_arg!("模型路径", SDT_TEXT, ArgState::NONE, ".onnx 模型文件路径"),
            edk::edk_arg!("线程数", SDT_INT, ArgState::OPTIONAL, "算子内并行线程数，默认自动（最多 4）"),
            edk::edk_arg!("执行提供器", SDT_TEXT, ArgState::OPTIONAL, "cpu（默认）/ dml / cuda / nnapi / xnnpack / auto"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| {
                ensure_session(s).load_from_file(
                    &read_text(args, 1),
                    read_i32_opt(args, 2).unwrap_or(0),
                    &read_text(args, 3),
                )
            })
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod session_load_bytes {
    use super::*;
    edk::edk_raw_cmd! {
        name: "从字节集加载",
        eg: "LoadFromBytes",
        explain: "直接从内存字节集加载 .onnx 模型。",
        category: -1,
        state: OS_ALL,
        ret: SDT_BOOL,
        symbol: "eonnx_fnSessionLoadBytes",
        args: [
            edk::edk_arg!("模型字节集", SDT_BIN, ArgState::NONE, ".onnx 模型原始字节内容"),
            edk::edk_arg!("线程数", SDT_INT, ArgState::OPTIONAL, "算子内并行线程数，默认自动"),
            edk::edk_arg!("执行提供器", SDT_TEXT, ArgState::OPTIONAL, "cpu（默认）/ dml / cuda / nnapi / xnnpack / auto"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| {
                ensure_session(s).load_from_bytes(
                    &read_bin(args, 1),
                    read_i32_opt(args, 2).unwrap_or(0),
                    &read_text(args, 3),
                )
            })
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod session_is_loaded {
    use super::*;
    edk::edk_raw_cmd! {
        name: "是否已加载",
        eg: "IsLoaded",
        explain: "返回当前会话是否已成功加载 ONNX 模型。",
        category: -1,
        state: OS_ALL,
        ret: SDT_BOOL,
        symbol: "eonnx_fnSessionIsLoaded",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| ensure_session(s).is_loaded())
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod session_inputs_json {
    use super::*;
    edk::edk_raw_cmd! {
        name: "取输入信息JSON",
        eg: "GetInputsInfoJson",
        explain: "返回模型全部输入节点的名称、数据类型与维度形状 JSON 数组。",
        category: -1,
        state: OS_ALL,
        ret: JSON_DATA_TYPE,
        symbol: "eonnx_fnSessionInputsJson",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let v = args
            .first()
            .map(|s| ensure_session(s).inputs_info_json())
            .unwrap_or_else(|| Value::Array(Vec::new()));
        write_json_value(ret, &v);
    }
}

pub mod session_outputs_json {
    use super::*;
    edk::edk_raw_cmd! {
        name: "取输出信息JSON",
        eg: "GetOutputsInfoJson",
        explain: "返回模型全部输出节点的名称、数据类型与维度形状 JSON 数组。",
        category: -1,
        state: OS_ALL,
        ret: JSON_DATA_TYPE,
        symbol: "eonnx_fnSessionOutputsJson",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let v = args
            .first()
            .map(|s| ensure_session(s).outputs_info_json())
            .unwrap_or_else(|| Value::Array(Vec::new()));
        write_json_value(ret, &v);
    }
}

pub mod session_run {
    use super::*;
    edk::edk_raw_cmd! {
        name: "推理",
        eg: "Run",
        explain: "同步执行一次模型前向推理，返回不可变 ONNX输出集 对象（失败时 是否成功() 为假，可用 取错误() 查看原因）。",
        category: -1,
        state: OS_ALL,
        ret: ONNX_OUTPUTS_TYPE,
        symbol: "eonnx_fnSessionRun",
        args: [edk::edk_arg!("输入集", ONNX_INPUTS_TYPE, ArgState::NONE, "已填充输入张量的 ONNX输入集")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let out = match (args.first(), read_inputs_arg(args, 1)) {
            (Some(s), Some(inp)) => ensure_session(s).run_sync(inp.snapshot()),
            _ => Arc::new(OnnxOutputsInner::from_err("会话或输入集无效".to_string())),
        };
        write_arc_compound_ret(ret, ONNX_OUTPUTS_TYPE, out);
    }
}

pub mod session_run_async {
    use super::*;
    edk::edk_raw_cmd! {
        name: "异步推理",
        eg: "RunAsync",
        explain: "在后台推理线程池非阻塞执行模型推理（@异步 + @可错误），绝不卡顿 UI 主线程；失败时自动触发 .出错。",
        category: -1,
        state: OS_ALL_ASYNC_FALLIBLE,
        ret: ONNX_OUTPUTS_TYPE,
        symbol: "eonnx_fnSessionRunAsync",
        args: [edk::edk_arg!("输入集", ONNX_INPUTS_TYPE, ArgState::NONE, "已填充输入张量的 ONNX输入集")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let tid = match (args.first(), read_inputs_arg(args, 1)) {
            (Some(s), Some(inp)) => ensure_session(s).run_async(inp.snapshot()),
            _ => 0,
        };
        write_i64(ret, tid);
    }
}

pub mod session_last_error {
    use super::*;
    edk::edk_raw_cmd! {
        name: "取最后错误",
        eg: "GetLastError",
        explain: "返回当前会话最近一次加载或推理的错误信息。",
        category: -1,
        state: OS_ALL,
        ret: SDT_TEXT,
        symbol: "eonnx_fnSessionLastError",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let e = args
            .first()
            .map(|s| ensure_session(s).last_error())
            .unwrap_or_default();
        write_text(ret, &e);
    }
}

pub mod session_close {
    use super::*;
    edk::edk_raw_cmd! {
        name: "关闭",
        eg: "Close",
        explain: "立即释放已加载的模型权重与会话资源。",
        category: -1,
        state: OS_ALL,
        ret: SDT_NULL,
        symbol: "eonnx_fnSessionClose",
        args: [],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            ensure_session(s).close();
        }
    }
}

// ============================================================================
// 12..=29: ONNX张量
// ============================================================================

pub mod tensor_ctor {
    use super::*;
    edk::edk_raw_cmd! {
        name: "_ONNX张量构造",
        eg: "OnnxTensorCtor",
        explain: "构造 ONNX张量 对象。",
        category: -1,
        state: CommandState(CommandState::OBJECT_CONSTRUCT.raw() | CommandState::HIDDEN.raw() | OS_ALL.raw()),
        ret: SDT_NULL,
        symbol: "eonnx_fnTensorCtor",
        args: [],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            unsafe { set_arc_slot(s, Arc::new(OnnxTensorInner::new_empty())) };
        }
    }
}

pub mod tensor_dtor {
    use super::*;
    edk::edk_raw_cmd! {
        name: "_ONNX张量析构",
        eg: "OnnxTensorDtor",
        explain: "析构 ONNX张量 对象。",
        category: -1,
        state: CommandState(CommandState::OBJECT_FREE.raw() | CommandState::HIDDEN.raw() | OS_ALL.raw()),
        ret: SDT_NULL,
        symbol: "eonnx_fnTensorDtor",
        args: [],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            unsafe { drop_arc_slot::<OnnxTensorInner>(s) };
        }
    }
}

pub mod tensor_copy {
    use super::*;
    edk::edk_raw_cmd! {
        name: "_ONNX张量复制",
        eg: "OnnxTensorCopy",
        explain: "复制 ONNX张量 对象引用。",
        category: -1,
        state: CommandState(CommandState::OBJECT_COPY.raw() | CommandState::HIDDEN.raw() | OS_ALL.raw()),
        ret: SDT_NULL,
        symbol: "eonnx_fnTensorCopy",
        args: [edk::edk_arg!("源对象", SDT_ALL, ArgState::NONE, "源 ONNX张量")],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if args.len() >= 2 {
            unsafe { copy_arc_slot::<OnnxTensorInner>(&args[0], &args[1]) };
        }
    }
}

pub mod tensor_is_valid {
    use super::*;
    edk::edk_raw_cmd! {
        name: "是否有效",
        eg: "IsValid",
        explain: "返回当前张量是否包含有效数据。",
        category: -1,
        state: OS_ALL,
        ret: SDT_BOOL,
        symbol: "eonnx_fnTensorIsValid",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        write_bool(
            ret,
            args.first().map(|s| ensure_tensor(s).is_valid()).unwrap_or(false),
        );
    }
}

pub mod tensor_dtype {
    use super::*;
    edk::edk_raw_cmd! {
        name: "取数据类型",
        eg: "GetDtype",
        explain: "返回张量元素类型名称（float32 / int64 / int32 / uint8 / bool / empty）。",
        category: -1,
        state: OS_ALL,
        ret: SDT_TEXT,
        symbol: "eonnx_fnTensorDtype",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let dt = args
            .first()
            .map(|s| ensure_tensor(s).dtype_name())
            .unwrap_or("empty");
        write_text(ret, dt);
    }
}

pub mod tensor_shape_json {
    use super::*;
    edk::edk_raw_cmd! {
        name: "取形状JSON",
        eg: "GetShapeJson",
        explain: "返回张量各维度大小的 JSON 数组，如 [1, 3, 256, 192]。",
        category: -1,
        state: OS_ALL,
        ret: JSON_DATA_TYPE,
        symbol: "eonnx_fnTensorShapeJson",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let v = args
            .first()
            .map(|s| ensure_tensor(s).shape_json())
            .unwrap_or_else(|| Value::Array(Vec::new()));
        write_json_value(ret, &v);
    }
}

pub mod tensor_ndim {
    use super::*;
    edk::edk_raw_cmd! {
        name: "取维度数",
        eg: "GetNdim",
        explain: "返回张量的维度数量（Rank）。",
        category: -1,
        state: OS_ALL,
        ret: SDT_INT,
        symbol: "eonnx_fnTensorNdim",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        write_i32(ret, args.first().map(|s| ensure_tensor(s).ndim()).unwrap_or(0));
    }
}

pub mod tensor_dim_at {
    use super::*;
    edk::edk_raw_cmd! {
        name: "取维度大小",
        eg: "GetDimAt",
        explain: "按 0 起始维度索引返回该维大小。",
        category: -1,
        state: OS_ALL,
        ret: SDT_INT64,
        symbol: "eonnx_fnTensorDimAt",
        args: [edk::edk_arg!("维度索引", SDT_INT, ArgState::NONE, "0 起始维度下标")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let axis = read_i32_opt(args, 1).unwrap_or(0);
        write_i64(
            ret,
            args.first().map(|s| ensure_tensor(s).dim_at(axis)).unwrap_or(0),
        );
    }
}

pub mod tensor_numel {
    use super::*;
    edk::edk_raw_cmd! {
        name: "取元素数",
        eg: "GetNumel",
        explain: "返回张量包含的元素总数。",
        category: -1,
        state: OS_ALL,
        ret: SDT_INT64,
        symbol: "eonnx_fnTensorNumel",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        write_i64(ret, args.first().map(|s| ensure_tensor(s).numel()).unwrap_or(0));
    }
}

pub mod tensor_get_f64 {
    use super::*;
    edk::edk_raw_cmd! {
        name: "取浮点值",
        eg: "GetFloat",
        explain: "按 0 起始一维展平下标读取浮点数值（整数/布尔类型自动转换）。",
        category: -1,
        state: OS_ALL,
        ret: SDT_DOUBLE,
        symbol: "eonnx_fnTensorGetF64",
        args: [edk::edk_arg!("索引", SDT_INT64, ArgState::NONE, "0 起始展平元素索引")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let idx = read_i64_opt(args, 1).unwrap_or(0);
        write_f64(
            ret,
            args.first().map(|s| ensure_tensor(s).get_f64(idx)).unwrap_or(0.0),
        );
    }
}

pub mod tensor_slice_f64_json {
    use super::*;
    edk::edk_raw_cmd! {
        name: "取浮点切片JSON",
        eg: "GetFloatSliceJson",
        explain: "以原生 JSON 浮点数组返回指定区间的张量元素（默认从 0 起最多 4096 项）。",
        category: -1,
        state: OS_ALL,
        ret: JSON_DATA_TYPE,
        symbol: "eonnx_fnTensorSliceF64Json",
        args: [
            edk::edk_arg!("起始索引", SDT_INT64, ArgState::OPTIONAL, "0 起始偏移，默认 0"),
            edk::edk_arg!("数量", SDT_INT, ArgState::OPTIONAL, "读取元素数量，省略或 <=0 表示最多 4096 项"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let st = read_i64_opt(args, 1).unwrap_or(0);
        let cnt = read_i32_opt(args, 2).unwrap_or(0);
        let v = args
            .first()
            .map(|s| ensure_tensor(s).slice_f64_json(st, cnt))
            .unwrap_or_else(|| Value::Array(Vec::new()));
        write_json_value(ret, &v);
    }
}

pub mod tensor_get_i64 {
    use super::*;
    edk::edk_raw_cmd! {
        name: "取整数值",
        eg: "GetInt64",
        explain: "按 0 起始展平下标读取 64 位整数值。",
        category: -1,
        state: OS_ALL,
        ret: SDT_INT64,
        symbol: "eonnx_fnTensorGetI64",
        args: [edk::edk_arg!("索引", SDT_INT64, ArgState::NONE, "0 起始展平元素索引")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let idx = read_i64_opt(args, 1).unwrap_or(0);
        write_i64(
            ret,
            args.first().map(|s| ensure_tensor(s).get_i64(idx)).unwrap_or(0),
        );
    }
}

pub mod tensor_argmax {
    use super::*;
    edk::edk_raw_cmd! {
        name: "取最大索引",
        eg: "ArgMax",
        explain: "返回张量中最大值所在的 0 起始展平下标（空张量返回 -1，常用于分类模型输出）。",
        category: -1,
        state: OS_ALL,
        ret: SDT_INT64,
        symbol: "eonnx_fnTensorArgmax",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        write_i64(
            ret,
            args.first().map(|s| ensure_tensor(s).argmax()).unwrap_or(-1),
        );
    }
}

pub mod tensor_raw_bytes {
    use super::*;
    edk::edk_raw_cmd! {
        name: "取原始字节集",
        eg: "GetRawBytes",
        explain: "返回张量底层小端序原始字节集。",
        category: -1,
        state: OS_ALL,
        ret: SDT_BIN,
        symbol: "eonnx_fnTensorRawBytes",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let b = args
            .first()
            .map(|s| ensure_tensor(s).raw_bytes())
            .unwrap_or_default();
        write_bin(ret, &b);
    }
}

pub mod tensor_meta_json {
    use super::*;
    edk::edk_raw_cmd! {
        name: "取元信息JSON",
        eg: "GetMetaJson",
        explain: "返回张量附带的元信息 JSON（如 图像转张量 生成的缩放/填充/仿射变换参数，供检测与姿态解码器反算原图坐标）。",
        category: -1,
        state: OS_ALL,
        ret: JSON_DATA_TYPE,
        symbol: "eonnx_fnTensorMetaJson",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let v = args
            .first()
            .map(|s| ensure_tensor(s).meta_json())
            .unwrap_or(Value::Null);
        write_json_value(ret, &v);
    }
}

pub mod tensor_from_json {
    use super::*;
    edk::edk_raw_cmd! {
        name: "从JSON创建",
        eg: "FromJson",
        explain: "从形状 JSON 数组与数值 JSON 数组（支持嵌套数组自动展平）初始化张量。",
        category: -1,
        state: OS_ALL,
        ret: SDT_BOOL,
        symbol: "eonnx_fnTensorFromJson",
        args: [
            edk::edk_arg!("形状JSON", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw()), "形状 JSON 数组或文本，如 [1, 4]"),
            edk::edk_arg!("数据JSON", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw()), "数值 JSON 数组（支持多维嵌套）"),
            edk::edk_arg!("数据类型", SDT_TEXT, ArgState::OPTIONAL, "float32（默认）/ int64 / int32 / uint8 / bool"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = (|| -> Result<(), String> {
            let s = args.first().ok_or_else(|| "张量对象无效".to_string())?;
            let shape = read_json_value(args, 1).ok_or_else(|| "形状JSON解析失败".to_string())?;
            let data = read_json_value(args, 2).ok_or_else(|| "数据JSON解析失败".to_string())?;
            let dtype = read_text(args, 3);
            ensure_tensor(s).set_from_json(&shape, &data, &dtype)
        })();
        if let Err(ref e) = ok {
            engine::set_global_error(e);
        }
        write_bool(ret, ok.is_ok());
    }
}

pub mod tensor_from_raw_bytes {
    use super::*;
    edk::edk_raw_cmd! {
        name: "从原始字节集创建",
        eg: "FromRawBytes",
        explain: "从形状 JSON 与小端序原始字节集零转换构造张量。",
        category: -1,
        state: OS_ALL,
        ret: SDT_BOOL,
        symbol: "eonnx_fnTensorFromRawBytes",
        args: [
            edk::edk_arg!("形状JSON", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw()), "形状 JSON 数组"),
            edk::edk_arg!("字节数据", SDT_BIN, ArgState::NONE, "小端序原始字节集"),
            edk::edk_arg!("数据类型", SDT_TEXT, ArgState::OPTIONAL, "float32（默认）/ int64 / int32 / uint8 / bool"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = (|| -> Result<(), String> {
            let s = args.first().ok_or_else(|| "张量对象无效".to_string())?;
            let shape = read_json_value(args, 1).ok_or_else(|| "形状JSON解析失败".to_string())?;
            let raw = read_bin(args, 2);
            let dtype = read_text(args, 3);
            ensure_tensor(s).set_from_raw_bytes(&shape, &raw, &dtype)
        })();
        if let Err(ref e) = ok {
            engine::set_global_error(e);
        }
        write_bool(ret, ok.is_ok());
    }
}

pub mod tensor_clear {
    use super::*;
    edk::edk_raw_cmd! {
        name: "释放",
        eg: "Clear",
        explain: "清空张量内存与元信息。",
        category: -1,
        state: OS_ALL,
        ret: SDT_NULL,
        symbol: "eonnx_fnTensorClear",
        args: [],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            ensure_tensor(s).clear();
        }
    }
}

// ============================================================================
// 30..=35: ONNX输入集
// ============================================================================

pub mod inputs_ctor {
    use super::*;
    edk::edk_raw_cmd! {
        name: "_ONNX输入集构造",
        eg: "OnnxInputsCtor",
        explain: "构造 ONNX输入集 对象。",
        category: -1,
        state: CommandState(CommandState::OBJECT_CONSTRUCT.raw() | CommandState::HIDDEN.raw() | OS_ALL.raw()),
        ret: SDT_NULL,
        symbol: "eonnx_fnInputsCtor",
        args: [],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            unsafe { set_arc_slot(s, Arc::new(OnnxInputsInner::new())) };
        }
    }
}

pub mod inputs_dtor {
    use super::*;
    edk::edk_raw_cmd! {
        name: "_ONNX输入集析构",
        eg: "OnnxInputsDtor",
        explain: "析构 ONNX输入集 对象。",
        category: -1,
        state: CommandState(CommandState::OBJECT_FREE.raw() | CommandState::HIDDEN.raw() | OS_ALL.raw()),
        ret: SDT_NULL,
        symbol: "eonnx_fnInputsDtor",
        args: [],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            unsafe { drop_arc_slot::<OnnxInputsInner>(s) };
        }
    }
}

pub mod inputs_copy {
    use super::*;
    edk::edk_raw_cmd! {
        name: "_ONNX输入集复制",
        eg: "OnnxInputsCopy",
        explain: "复制 ONNX输入集 对象引用。",
        category: -1,
        state: CommandState(CommandState::OBJECT_COPY.raw() | CommandState::HIDDEN.raw() | OS_ALL.raw()),
        ret: SDT_NULL,
        symbol: "eonnx_fnInputsCopy",
        args: [edk::edk_arg!("源对象", SDT_ALL, ArgState::NONE, "源 ONNX输入集")],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if args.len() >= 2 {
            unsafe { copy_arc_slot::<OnnxInputsInner>(&args[0], &args[1]) };
        }
    }
}

pub mod inputs_set {
    use super::*;
    edk::edk_raw_cmd! {
        name: "置张量",
        eg: "SetTensor",
        explain: "向输入集添加或覆盖一个输入张量；名称留空时按插入顺序自动对应模型的第 i 个输入节点。",
        category: -1,
        state: OS_ALL,
        ret: SDT_BOOL,
        symbol: "eonnx_fnInputsSet",
        args: [
            edk::edk_arg!("名称", SDT_TEXT, ArgState::NONE, "模型输入节点名，留空表示按顺序自动绑定"),
            edk::edk_arg!("张量", ONNX_TENSOR_TYPE, ArgState::NONE, "输入 ONNX张量 对象"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = match (args.first(), read_tensor_arg(args, 2)) {
            (Some(s), Some(t)) => {
                ensure_inputs(s).set(read_text(args, 1), t);
                true
            }
            _ => false,
        };
        write_bool(ret, ok);
    }
}

pub mod inputs_count {
    use super::*;
    edk::edk_raw_cmd! {
        name: "取数量",
        eg: "Count",
        explain: "返回当前输入集中的张量数量。",
        category: -1,
        state: OS_ALL,
        ret: SDT_INT,
        symbol: "eonnx_fnInputsCount",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        write_i32(ret, args.first().map(|s| ensure_inputs(s).count()).unwrap_or(0));
    }
}

pub mod inputs_clear {
    use super::*;
    edk::edk_raw_cmd! {
        name: "清空",
        eg: "Clear",
        explain: "清空输入集中的全部输入张量。",
        category: -1,
        state: OS_ALL,
        ret: SDT_NULL,
        symbol: "eonnx_fnInputsClear",
        args: [],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            ensure_inputs(s).clear();
        }
    }
}

// ============================================================================
// 36..=44: ONNX输出集
// ============================================================================

pub mod outputs_ctor {
    use super::*;
    edk::edk_raw_cmd! {
        name: "_ONNX输出集构造",
        eg: "OnnxOutputsCtor",
        explain: "构造 ONNX输出集 对象。",
        category: -1,
        state: CommandState(CommandState::OBJECT_CONSTRUCT.raw() | CommandState::HIDDEN.raw() | OS_ALL.raw()),
        ret: SDT_NULL,
        symbol: "eonnx_fnOutputsCtor",
        args: [],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            unsafe { set_arc_slot(s, Arc::new(OnnxOutputsInner::new_empty())) };
        }
    }
}

pub mod outputs_dtor {
    use super::*;
    edk::edk_raw_cmd! {
        name: "_ONNX输出集析构",
        eg: "OnnxOutputsDtor",
        explain: "析构 ONNX输出集 对象。",
        category: -1,
        state: CommandState(CommandState::OBJECT_FREE.raw() | CommandState::HIDDEN.raw() | OS_ALL.raw()),
        ret: SDT_NULL,
        symbol: "eonnx_fnOutputsDtor",
        args: [],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            unsafe { drop_arc_slot::<OnnxOutputsInner>(s) };
        }
    }
}

pub mod outputs_copy {
    use super::*;
    edk::edk_raw_cmd! {
        name: "_ONNX输出集复制",
        eg: "OnnxOutputsCopy",
        explain: "复制 ONNX输出集 对象引用。",
        category: -1,
        state: CommandState(CommandState::OBJECT_COPY.raw() | CommandState::HIDDEN.raw() | OS_ALL.raw()),
        ret: SDT_NULL,
        symbol: "eonnx_fnOutputsCopy",
        args: [edk::edk_arg!("源对象", SDT_ALL, ArgState::NONE, "源 ONNX输出集")],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if args.len() >= 2 {
            unsafe { copy_arc_slot::<OnnxOutputsInner>(&args[0], &args[1]) };
        }
    }
}

pub mod outputs_is_ok {
    use super::*;
    edk::edk_raw_cmd! {
        name: "是否成功",
        eg: "IsOk",
        explain: "返回本次推理是否执行成功。",
        category: -1,
        state: OS_ALL,
        ret: SDT_BOOL,
        symbol: "eonnx_fnOutputsIsOk",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        write_bool(ret, args.first().map(|s| ensure_outputs(s).ok).unwrap_or(false));
    }
}

pub mod outputs_error {
    use super::*;
    edk::edk_raw_cmd! {
        name: "取错误",
        eg: "GetError",
        explain: "返回推理失败时的错误描述。",
        category: -1,
        state: OS_ALL,
        ret: SDT_TEXT,
        symbol: "eonnx_fnOutputsError",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let e = args
            .first()
            .map(|s| ensure_outputs(s).error.clone())
            .unwrap_or_default();
        write_text(ret, &e);
    }
}

pub mod outputs_count {
    use super::*;
    edk::edk_raw_cmd! {
        name: "取数量",
        eg: "Count",
        explain: "返回输出张量数量。",
        category: -1,
        state: OS_ALL,
        ret: SDT_INT,
        symbol: "eonnx_fnOutputsCount",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        write_i32(
            ret,
            args.first()
                .map(|s| ensure_outputs(s).entries.len() as i32)
                .unwrap_or(0),
        );
    }
}

pub mod outputs_names_json {
    use super::*;
    edk::edk_raw_cmd! {
        name: "取名称列表JSON",
        eg: "GetNamesJson",
        explain: "返回全部输出张量名称的 JSON 字符串数组。",
        category: -1,
        state: OS_ALL,
        ret: JSON_DATA_TYPE,
        symbol: "eonnx_fnOutputsNamesJson",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let v = args
            .first()
            .map(|s| ensure_outputs(s).names_json())
            .unwrap_or_else(|| Value::Array(Vec::new()));
        write_json_value(ret, &v);
    }
}

pub mod outputs_get_by_name {
    use super::*;
    edk::edk_raw_cmd! {
        name: "按名称取张量",
        eg: "GetTensorByName",
        explain: "按输出节点名称获取对应的 ONNX张量 对象。",
        category: -1,
        state: OS_ALL,
        ret: ONNX_TENSOR_TYPE,
        symbol: "eonnx_fnOutputsGetByName",
        args: [edk::edk_arg!("名称", SDT_TEXT, ArgState::NONE, "输出节点名称")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let t = args
            .first()
            .map(|s| ensure_outputs(s).get_by_name(&read_text(args, 1)))
            .unwrap_or_else(|| Arc::new(OnnxTensorInner::new_empty()));
        write_arc_compound_ret(ret, ONNX_TENSOR_TYPE, t);
    }
}

pub mod outputs_get_by_index {
    use super::*;
    edk::edk_raw_cmd! {
        name: "按索引取张量",
        eg: "GetTensorByIndex",
        explain: "按 0 起始输出序号获取对应的 ONNX张量 对象。",
        category: -1,
        state: OS_ALL,
        ret: ONNX_TENSOR_TYPE,
        symbol: "eonnx_fnOutputsGetByIndex",
        args: [edk::edk_arg!("索引", SDT_INT, ArgState::NONE, "0 起始输出索引")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let idx = read_i32_opt(args, 1).unwrap_or(0);
        let t = args
            .first()
            .map(|s| ensure_outputs(s).get_by_index(idx))
            .unwrap_or_else(|| Arc::new(OnnxTensorInner::new_empty()));
        write_arc_compound_ret(ret, ONNX_TENSOR_TYPE, t);
    }
}

// ============================================================================
// 45..=48: 全局 ONNX 运行时管理（类别 1）
// ============================================================================

pub mod init_runtime_cmd {
    use super::*;
    edk::edk_raw_cmd! {
        name: "初始化ONNX运行时",
        eg: "InitOnnxRuntime",
        explain: "动态加载官方 ONNX Runtime 运行库（onnxruntime.dll / libonnxruntime.so）；留空时自动搜索 ORT_DYLIB_PATH、程序目录、runtime/models 子目录及系统路径（含 Android jniLibs）。",
        category: 1,
        state: OS_ALL,
        ret: SDT_BOOL,
        symbol: "eonnx_fnInitRuntime",
        args: [edk::edk_arg!("库路径", SDT_TEXT, ArgState::OPTIONAL, "onnxruntime 动态库完整路径，留空自动探测")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let p = read_text_opt(args, 0).unwrap_or_default();
        write_bool(ret, engine::init_runtime(&p).is_ok());
    }
}

pub mod is_runtime_ready_cmd {
    use super::*;
    edk::edk_raw_cmd! {
        name: "ONNX运行时已就绪",
        eg: "IsOnnxRuntimeReady",
        explain: "返回全局 ONNX Runtime 是否已成功加载并初始化。",
        category: 1,
        state: OS_ALL,
        ret: SDT_BOOL,
        symbol: "eonnx_fnIsRuntimeReady",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, _args: &[MDataInf]) {
        write_bool(ret, engine::is_runtime_ready());
    }
}

pub mod runtime_version_cmd {
    use super::*;
    edk::edk_raw_cmd! {
        name: "取ONNX运行时版本",
        eg: "GetOnnxRuntimeVersion",
        explain: "返回当前已加载的 ONNX Runtime 版本字符串（未初始化返回空文本）。",
        category: 1,
        state: OS_ALL,
        ret: SDT_TEXT,
        symbol: "eonnx_fnRuntimeVersion",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, _args: &[MDataInf]) {
        write_text(ret, &engine::runtime_version());
    }
}

pub mod last_error_cmd {
    use super::*;
    edk::edk_raw_cmd! {
        name: "取ONNX最后错误",
        eg: "GetOnnxLastError",
        explain: "返回最近一次 ONNX 运行时、张量或视觉处理的全局错误信息。",
        category: 1,
        state: OS_ALL,
        ret: SDT_TEXT,
        symbol: "eonnx_fnLastError",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, _args: &[MDataInf]) {
        write_text(ret, &engine::get_global_error());
    }
}

// ============================================================================
// 49..=56: 全局视觉前后处理加速命令（类别 2）
// ============================================================================

pub mod image_info_json_cmd {
    use super::*;
    edk::edk_raw_cmd! {
        name: "图像取信息JSON",
        eg: "ImageGetInfoJson",
        explain: "解析 PNG/JPG/WebP/BMP 图像尺寸、格式与 EXIF 方向（返回自动转正后的宽高）。",
        category: 2,
        state: OS_ALL,
        ret: JSON_DATA_TYPE,
        symbol: "eonnx_fnImageInfoJson",
        args: [edk::edk_arg!("图像字节集", SDT_BIN, ArgState::NONE, "原始图片文件字节集")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let v = vision::image_info_json(&read_bin(args, 0));
        write_json_value(ret, &v);
    }
}

pub mod image_normalize_png_cmd {
    use super::*;
    edk::edk_raw_cmd! {
        name: "图像转正PNG",
        eg: "ImageNormalizePng",
        explain: "解码任意 PNG/JPG/WebP/BMP 并自动根据手机 EXIF 信息旋转转正，可选限制最大边长，输出标准 PNG 字节集。",
        category: 2,
        state: OS_ALL,
        ret: SDT_BIN,
        symbol: "eonnx_fnImageNormalizePng",
        args: [
            edk::edk_arg!("图像字节集", SDT_BIN, ArgState::NONE, "原始图片文件字节集"),
            edk::edk_arg!("最大边长", SDT_INT, ArgState::OPTIONAL, "限制输出最长边像素（<=0 表示保持原尺寸）"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        match vision::image_normalize_png(&read_bin(args, 0), read_i32_opt(args, 1).unwrap_or(0)) {
            Ok(png) => write_bin(ret, &png),
            Err(e) => {
                engine::set_global_error(e);
                write_bin(ret, &[]);
            }
        }
    }
}

pub mod image_to_tensor_cmd {
    use super::*;
    edk::edk_raw_cmd! {
        name: "图像转张量",
        eg: "ImageToTensor",
        explain: "高速纯 Rust 图像预处理：自动 EXIF 转正 + letterbox / stretch / topdown_affine 缩放裁切 + RGB/BGR 与均值方差归一化，输出 ONNX张量（内置元信息可供后续解码器精确反算原图坐标）。",
        category: 2,
        state: OS_ALL,
        ret: ONNX_TENSOR_TYPE,
        symbol: "eonnx_fnImageToTensor",
        args: [
            edk::edk_arg!("图像字节集", SDT_BIN, ArgState::NONE, "原始图片字节集（支持 PNG/JPG/WebP/BMP）"),
            edk::edk_arg!("目标宽度", SDT_INT, ArgState::NONE, "模型输入宽度，如 640 / 192 / 288"),
            edk::edk_arg!("目标高度", SDT_INT, ArgState::NONE, "模型输入高度，如 640 / 256 / 384"),
            edk::edk_arg!("选项JSON", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::OPTIONAL.raw()), "可选 JSON：mode(letterbox/stretch/topdown_affine)、bbox([x1,y1,x2,y2])、padding(1.25)、rgb(真/假)、layout(nchw/nhwc)、scale、mean、std、pad_value、center_pad"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let bytes = read_bin(args, 0);
        let w = read_i32_opt(args, 1).unwrap_or(0);
        let h = read_i32_opt(args, 2).unwrap_or(0);
        let opts = read_json_value(args, 3);
        let tensor = match vision::image_to_tensor(&bytes, w, h, opts.as_ref()) {
            Ok(t) => Arc::new(t),
            Err(e) => {
                engine::set_global_error(e);
                Arc::new(OnnxTensorInner::new_empty())
            }
        };
        write_arc_compound_ret(ret, ONNX_TENSOR_TYPE, tensor);
    }
}

pub mod decode_yolo_det_cmd {
    use super::*;
    edk::edk_raw_cmd! {
        name: "解码YOLO检测",
        eg: "DecodeYoloDet",
        explain: "解码 YOLOv8/11（[1,4+C,N]）与端到端 RTMDet/NMS（[1,N,5]/[1,N,6]）检测输出，执行按类 NMS 并按变换元信息反算原图坐标，返回 JSON 检测框数组。",
        category: 2,
        state: OS_ALL,
        ret: JSON_DATA_TYPE,
        symbol: "eonnx_fnDecodeYoloDet",
        args: [
            edk::edk_arg!("输出张量", ONNX_TENSOR_TYPE, ArgState::NONE, "检测模型输出张量"),
            edk::edk_arg!("置信度阈值", SDT_DOUBLE, ArgState::OPTIONAL, "置信度过滤阈值，默认 0.25"),
            edk::edk_arg!("NMS阈值", SDT_DOUBLE, ArgState::OPTIONAL, "IOU NMS 阈值，默认 0.45"),
            edk::edk_arg!("变换信息JSON", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::OPTIONAL.raw()), "来自 图像转张量.取元信息JSON() 的坐标映射参数"),
            edk::edk_arg!("选项JSON", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::OPTIONAL.raw()), "可选 JSON：class_filter([0])、max_det(50)、format(xyxy_score)"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(t) = read_tensor_arg(args, 0) else {
            write_json_value(ret, &Value::Array(Vec::new()));
            return;
        };
        let conf = read_f64_opt(args, 1).unwrap_or(0.25);
        let nms = read_f64_opt(args, 2).unwrap_or(0.45);
        let meta = read_json_value(args, 3);
        let opts = read_json_value(args, 4);
        let v = vision::decode_yolo_det(&t.snapshot(), conf, nms, meta.as_ref(), opts.as_ref());
        write_json_value(ret, &v);
    }
}

pub mod decode_simcc_pose_cmd {
    use super::*;
    edk::edk_raw_cmd! {
        name: "解码SimCC姿态",
        eg: "DecodeSimccPose",
        explain: "解码 RTMPose（Halpe26 / COCO17 / WholeBody）SimCC X/Y 向量输出并反算回原图亚像素关键点坐标 JSON（自动标注 Halpe26/COCO17 部位名称）。",
        category: 2,
        state: OS_ALL,
        ret: JSON_DATA_TYPE,
        symbol: "eonnx_fnDecodeSimccPose",
        args: [
            edk::edk_arg!("X张量", ONNX_TENSOR_TYPE, ArgState::NONE, "simcc_x 输出张量 [1, K, W*ratio]"),
            edk::edk_arg!("Y张量", ONNX_TENSOR_TYPE, ArgState::NONE, "simcc_y 输出张量 [1, K, H*ratio]"),
            edk::edk_arg!("变换信息JSON", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::OPTIONAL.raw()), "来自 图像转张量.取元信息JSON() 的仿射/缩放参数"),
            edk::edk_arg!("选项JSON", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::OPTIONAL.raw()), "可选 JSON：simcc_split_ratio(默认 2.0)"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let (Some(tx), Some(ty)) = (read_tensor_arg(args, 0), read_tensor_arg(args, 1)) else {
            write_json_value(ret, &serde_json::json!({ "count": 0, "keypoints": [] }));
            return;
        };
        let meta = read_json_value(args, 2);
        let opts = read_json_value(args, 3);
        let v = vision::decode_simcc_pose(&tx.snapshot(), &ty.snapshot(), meta.as_ref(), opts.as_ref());
        write_json_value(ret, &v);
    }
}

pub mod decode_yolo_pose_cmd {
    use super::*;
    edk::edk_raw_cmd! {
        name: "解码YOLO姿态",
        eg: "DecodeYoloPose",
        explain: "解码 YOLOv8/11-Pose 输出张量（[1, 5+K*3, N]），执行 NMS 并反算原图人物框与关键点 JSON 数组。",
        category: 2,
        state: OS_ALL,
        ret: JSON_DATA_TYPE,
        symbol: "eonnx_fnDecodeYoloPose",
        args: [
            edk::edk_arg!("输出张量", ONNX_TENSOR_TYPE, ArgState::NONE, "YOLO-Pose 输出张量"),
            edk::edk_arg!("关键点数", SDT_INT, ArgState::OPTIONAL, "关键点数量，省略时自动推断（常见 17）"),
            edk::edk_arg!("置信度阈值", SDT_DOUBLE, ArgState::OPTIONAL, "置信度阈值，默认 0.25"),
            edk::edk_arg!("NMS阈值", SDT_DOUBLE, ArgState::OPTIONAL, "IOU NMS 阈值，默认 0.45"),
            edk::edk_arg!("变换信息JSON", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::OPTIONAL.raw()), "来自 图像转张量.取元信息JSON() 的坐标映射参数"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(t) = read_tensor_arg(args, 0) else {
            write_json_value(ret, &Value::Array(Vec::new()));
            return;
        };
        let k = read_i32_opt(args, 1).unwrap_or(0);
        let conf = read_f64_opt(args, 2).unwrap_or(0.25);
        let nms = read_f64_opt(args, 3).unwrap_or(0.45);
        let meta = read_json_value(args, 4);
        let v = vision::decode_yolo_pose(&t.snapshot(), k, conf, nms, meta.as_ref());
        write_json_value(ret, &v);
    }
}

pub mod matting_mask_to_png_cmd {
    use super::*;
    edk::edk_raw_cmd! {
        name: "掩码抠图合成PNG",
        eg: "MattingMaskToPng",
        explain: "将 MODNet / PP-HumanSeg / BiRefNet 输出的 alpha 掩码张量双线性插值回原图尺寸，合成发丝级透明或纯色底 PNG 字节集。",
        category: 2,
        state: OS_ALL,
        ret: SDT_BIN,
        symbol: "eonnx_fnMattingMaskToPng",
        args: [
            edk::edk_arg!("原图字节集", SDT_BIN, ArgState::NONE, "原始图像字节集"),
            edk::edk_arg!("掩码张量", ONNX_TENSOR_TYPE, ArgState::NONE, "分割或 Matting 模型输出掩码张量（[1,1,H,W] 或 [1,2,H,W]）"),
            edk::edk_arg!("选项JSON", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::OPTIONAL.raw()), "可选 JSON：sigmoid(真/假)、threshold(0~1 硬阈值，0 为软抠图)、bg_color([r,g,b] 留空透明底)"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(t) = read_tensor_arg(args, 1) else {
            engine::set_global_error("掩码张量无效");
            write_bin(ret, &[]);
            return;
        };
        let opts = read_json_value(args, 2);
        match vision::matting_mask_to_png(&read_bin(args, 0), &t.snapshot(), opts.as_ref()) {
            Ok(png) => write_bin(ret, &png),
            Err(e) => {
                engine::set_global_error(e);
                write_bin(ret, &[]);
            }
        }
    }
}

pub mod draw_vision_overlay_png_cmd {
    use super::*;
    edk::edk_raw_cmd! {
        name: "绘制视觉标注PNG",
        eg: "DrawVisionOverlayPng",
        explain: "在原图上抗锯齿绘制检测框、骨骼连线、铅垂参考线与关键点圆点（传入含 boxes/lines/points 的 JSON），输出高清 PNG 字节集。",
        category: 2,
        state: OS_ALL,
        ret: SDT_BIN,
        symbol: "eonnx_fnDrawVisionOverlayPng",
        args: [
            edk::edk_arg!("原图字节集", SDT_BIN, ArgState::NONE, "底图字节集（支持 PNG/JPG/WebP/BMP）"),
            edk::edk_arg!("标注JSON", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw()), "JSON 对象：boxes([{x1,y1,x2,y2,color,width}])、lines([{x1,y1,x2,y2,color,width,dashed}])、points([{x,y,r,color,border}])"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(overlay) = read_json_value(args, 1) else {
            engine::set_global_error("标注JSON解析失败");
            write_bin(ret, &[]);
            return;
        };
        match vision::draw_vision_overlay_png(&read_bin(args, 0), &overlay) {
            Ok(png) => write_bin(ret, &png),
            Err(e) => {
                engine::set_global_error(e);
                write_bin(ret, &[]);
            }
        }
    }
}

// ============================================================================
// 命令导出总表（57 条，槽位 0..=56）
// ============================================================================

pub const COMMANDS: [edk::CmdEntry; 57] = [
    // 0..=11: ONNX会话
    session_ctor::CMD,
    session_dtor::CMD,
    session_copy::CMD,
    session_load_file::CMD,
    session_load_bytes::CMD,
    session_is_loaded::CMD,
    session_inputs_json::CMD,
    session_outputs_json::CMD,
    session_run::CMD,
    session_run_async::CMD,
    session_last_error::CMD,
    session_close::CMD,
    // 12..=29: ONNX张量
    tensor_ctor::CMD,
    tensor_dtor::CMD,
    tensor_copy::CMD,
    tensor_is_valid::CMD,
    tensor_dtype::CMD,
    tensor_shape_json::CMD,
    tensor_ndim::CMD,
    tensor_dim_at::CMD,
    tensor_numel::CMD,
    tensor_get_f64::CMD,
    tensor_slice_f64_json::CMD,
    tensor_get_i64::CMD,
    tensor_argmax::CMD,
    tensor_raw_bytes::CMD,
    tensor_meta_json::CMD,
    tensor_from_json::CMD,
    tensor_from_raw_bytes::CMD,
    tensor_clear::CMD,
    // 30..=35: ONNX输入集
    inputs_ctor::CMD,
    inputs_dtor::CMD,
    inputs_copy::CMD,
    inputs_set::CMD,
    inputs_count::CMD,
    inputs_clear::CMD,
    // 36..=44: ONNX输出集
    outputs_ctor::CMD,
    outputs_dtor::CMD,
    outputs_copy::CMD,
    outputs_is_ok::CMD,
    outputs_error::CMD,
    outputs_count::CMD,
    outputs_names_json::CMD,
    outputs_get_by_name::CMD,
    outputs_get_by_index::CMD,
    // 45..=48: 运行时管理
    init_runtime_cmd::CMD,
    is_runtime_ready_cmd::CMD,
    runtime_version_cmd::CMD,
    last_error_cmd::CMD,
    // 49..=56: 视觉前后处理
    image_info_json_cmd::CMD,
    image_normalize_png_cmd::CMD,
    image_to_tensor_cmd::CMD,
    decode_yolo_det_cmd::CMD,
    decode_simcc_pose_cmd::CMD,
    decode_yolo_pose_cmd::CMD,
    matting_mask_to_png_cmd::CMD,
    draw_vision_overlay_png_cmd::CMD,
];
