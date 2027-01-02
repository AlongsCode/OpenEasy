//! `ONNX输入集`（槽位 30..=35）与 `ONNX输出集`（槽位 36..=44）类方法命令。

use std::sync::Arc;

use edk::abi::*;
use serde_json::Value;

use crate::runtime::*;
use crate::tensor::{OnnxInputsInner, OnnxOutputsInner, OnnxTensorInner, ONNX_TENSOR_TYPE};

use super::{ensure_inputs, ensure_outputs, read_tensor_arg};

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

