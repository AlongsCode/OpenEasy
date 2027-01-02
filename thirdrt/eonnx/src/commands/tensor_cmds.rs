//! `ONNX张量` 类方法命令（槽位 12..=29）。

use std::sync::Arc;

use edk::abi::*;
use serde_json::Value;

use crate::engine;
use crate::runtime::*;
use crate::tensor::OnnxTensorInner;

use super::ensure_tensor;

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

