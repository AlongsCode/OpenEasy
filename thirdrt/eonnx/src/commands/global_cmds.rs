//! 全局 ONNX 运行时管理命令（槽位 45..=48）与视觉前后处理命令（槽位 49..=56）。

use std::sync::Arc;

use edk::abi::*;
use serde_json::Value;

use crate::engine;
use crate::runtime::*;
use crate::tensor::{OnnxTensorInner, ONNX_TENSOR_TYPE};
use crate::vision;

use super::read_tensor_arg;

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
        explain: "解码 YOLOv8/11（[1,4+C,N]）与内置 NMS 的 RTMDet/YOLO（[1,N,5]/[1,N,6]）检测输出，执行按类 NMS 并按变换元信息反算原图坐标，返回 JSON 检测框数组。",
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

