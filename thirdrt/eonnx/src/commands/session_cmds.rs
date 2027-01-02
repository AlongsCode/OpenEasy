//! `ONNX会话` 类方法命令（槽位 0..=11）。

use std::sync::Arc;

use edk::abi::*;
use serde_json::Value;

use crate::engine::OnnxSessionInner;
use crate::runtime::*;
use crate::tensor::{OnnxOutputsInner, ONNX_INPUTS_TYPE, ONNX_OUTPUTS_TYPE};

use super::{ensure_session, read_inputs_arg};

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

