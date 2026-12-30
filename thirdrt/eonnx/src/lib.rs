//! ONNX 通用 AI 推理支持库入口与元数据注册（动态 `.fne` 与静态 `_static.lib` / `libeonnx_static.a` 同源编译）。

pub mod commands;
pub mod engine;
pub mod runtime;
pub mod tensor;
pub mod types;
pub mod vision;

fn eonnx_on_notify(
    msg: edk::abi::NotifyLib,
    _p1: edk::abi::NotifyParam,
    _p2: edk::abi::NotifyParam,
) -> edk::abi::NotifyRet {
    if msg == edk::abi::NotifyLib::FREE_LIB_DATA {
        return edk::abi::notify_result::OK;
    }
    edk::abi::notify_result::ERR
}

const EXPORTED_COMMANDS: [edk::CmdEntry; commands::COMMANDS.len()] =
    edk::library::with_android_commands(commands::COMMANDS);
static EXPORTED_TYPES: [edk::abi::LibDataTypeInfo; types::TYPES.len()] =
    edk::library::with_android_types(types::TYPES);

edk::edk_scaffold_library! {
    notify_name: "eonnx_ProcessNotifyLib",
    guid: "9e4a1f62c8d347b1a5290e6f3d8c41b7",
    name: "ONNX推理支持库",
    version: (1, 0, 0),
    rq_sys_ver: (6, 0),
    rq_krnl_ver: (1, 0),
    explain: "跨平台通用 ONNX Runtime 本地 AI 推理支持库（v1.0）：动态加载官方 onnxruntime.dll / libonnxruntime.so（支持 CPU / DirectML / CUDA / NNAPI / XNNPACK 硬件加速），提供同步与 @异步+@可错误 非阻塞推理会话、强类型多维张量，以及高速纯 Rust 视觉前后处理（EXIF 自动转正、Letterbox/TopDown-Affine 仿射裁切、YOLOv8/11 与 RTMDet 检测解码、RTMPose Halpe26/COCO17 SimCC 姿态解码、MODNet/HumanSeg 发丝级抠图与抗锯齿骨骼叠加绘制）。",
    state: edk::abi::LibState(
        edk::abi::LibState::OS_WIN.raw()
            | edk::abi::LibState::OS_LINUX.raw()
            | edk::abi::LibState::OS_ANDROID.raw()
    ),
    author: "OpenEasyCore",
    zip_code: "",
    address: "",
    photo: "",
    fax: "",
    email: "",
    home_page: "",
    other: "",
    depend_libs: [
        "ws2_32.lib",
        "userenv.lib",
        "bcrypt.lib",
        "ntdll.lib",
        "synchronization.lib",
        "advapi32.lib"
    ],
    categories: (2, "0000ONNX运行时\00000视觉前后处理\0"),
    commands: EXPORTED_COMMANDS,
    data_types: EXPORTED_TYPES,
    on_notify: eonnx_on_notify,
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::tensor::{OnnxTensorInner, TensorData, TensorState};
    use image::{DynamicImage, Rgba, RgbaImage};
    use serde_json::json;

    fn make_test_png(w: u32, h: u32) -> Vec<u8> {
        let mut img = RgbaImage::new(w, h);
        for y in 0..h {
            for x in 0..w {
                img.put_pixel(
                    x,
                    y,
                    Rgba([
                        ((x * 255) / w.max(1)) as u8,
                        ((y * 255) / h.max(1)) as u8,
                        128,
                        255,
                    ]),
                );
            }
        }
        vision::encode_png(&DynamicImage::ImageRgba8(img)).unwrap()
    }

    #[test]
    fn tensor_json_and_raw_roundtrip() {
        let t = OnnxTensorInner::new_empty();
        assert!(!t.is_valid());
        t.set_from_json(&json!([2, 3]), &json!([[1.0, 5.5, 2.0], [9.25, -1.0, 3.0]]), "float32")
            .unwrap();
        assert!(t.is_valid());
        assert_eq!(t.dtype_name(), "float32");
        assert_eq!(t.ndim(), 2);
        assert_eq!(t.dim_at(0), 2);
        assert_eq!(t.dim_at(1), 3);
        assert_eq!(t.numel(), 6);
        assert_eq!(t.argmax(), 3);
        assert!((t.get_f64(3) - 9.25).abs() < 1e-5);

        let raw = t.raw_bytes();
        let t2 = OnnxTensorInner::new_empty();
        t2.set_from_raw_bytes(&json!([2, 3]), &raw, "float32").unwrap();
        assert_eq!(t2.argmax(), 3);
        assert!((t2.get_f64(1) - 5.5).abs() < 1e-5);
    }

    #[test]
    fn image_letterbox_and_yolo_det_inverse_map() {
        let png = make_test_png(400, 200);
        let info = vision::image_info_json(&png);
        assert_eq!(info["ok"], true);
        assert_eq!(info["width"], 400);
        assert_eq!(info["height"], 200);

        let tensor = vision::image_to_tensor(
            &png,
            640,
            640,
            Some(&json!({ "mode": "letterbox", "rgb": true })),
        )
        .unwrap();
        assert_eq!(tensor.shape_json(), json!([1, 3, 640, 640]));
        let meta = tensor.meta_json();
        // 400x200 -> 640x320 with pad_y=160, scale=1.6
        assert!((meta["scale_x"].as_f64().unwrap() - 1.6).abs() < 1e-5);
        assert!((meta["pad_y"].as_f64().unwrap() - 160.0).abs() < 1e-5);

        // Synthetic end2end detection box in model coords covering center of image:
        // orig [100, 50, 300, 150] -> model [160, 160+80=240, 480, 160+240=400]
        let det_st = TensorState {
            shape: vec![1, 2, 6],
            data: TensorData::F32(vec![
                160.0, 240.0, 480.0, 400.0, 0.92, 0.0, // person
                162.0, 242.0, 478.0, 398.0, 0.60, 0.0, // overlapping lower score (NMS suppressed)
            ]),
            meta: None,
        };
        let decoded = vision::decode_yolo_det(
            &det_st,
            0.3,
            0.45,
            Some(&meta),
            Some(&json!({ "class_filter": [0] })),
        );
        let arr = decoded.as_array().unwrap();
        assert_eq!(arr.len(), 1);
        assert!((arr[0]["x1"].as_f64().unwrap() - 100.0).abs() < 0.5);
        assert!((arr[0]["y1"].as_f64().unwrap() - 50.0).abs() < 0.5);
        assert!((arr[0]["x2"].as_f64().unwrap() - 300.0).abs() < 0.5);
        assert!((arr[0]["y2"].as_f64().unwrap() - 150.0).abs() < 0.5);
    }

    #[test]
    fn topdown_affine_and_simcc_halpe26_roundtrip() {
        let png = make_test_png(600, 800);
        let tensor = vision::image_to_tensor(
            &png,
            192,
            256,
            Some(&json!({
                "mode": "topdown_affine",
                "bbox": [100.0, 100.0, 500.0, 700.0],
                "padding": 1.0,
                "rgb": false,
                "mean": [123.675, 116.28, 103.53],
                "std": [58.395, 57.12, 57.375]
            })),
        )
        .unwrap();
        assert_eq!(tensor.shape_json(), json!([1, 3, 256, 192]));
        let meta = tensor.meta_json();

        // Build synthetic Halpe26 SimCC logits: bins_x=384 (192*2), bins_y=512 (256*2)
        // Center of model input (mx=95.5, my=127.5) should map right back to bbox center (300, 400)!
        let mut sx = vec![-5.0_f32; 26 * 384];
        let mut sy = vec![-5.0_f32; 26 * 512];
        for k in 0..26 {
            sx[k * 384 + 191] = 0.95; // 191 / 2.0 = 95.5
            sy[k * 512 + 255] = 0.97; // 255 / 2.0 = 127.5
        }
        let tx = TensorState {
            shape: vec![1, 26, 384],
            data: TensorData::F32(sx),
            meta: None,
        };
        let ty = TensorState {
            shape: vec![1, 26, 512],
            data: TensorData::F32(sy),
            meta: None,
        };
        let pose = vision::decode_simcc_pose(&tx, &ty, Some(&meta), None);
        assert_eq!(pose["count"], 26);
        assert_eq!(pose["schema"], "halpe26");
        let kpts = pose["keypoints"].as_array().unwrap();
        assert_eq!(kpts[17]["name"], "head");
        assert_eq!(kpts[18]["name"], "neck");
        assert_eq!(kpts[19]["name"], "hip");
        assert!((kpts[17]["x"].as_f64().unwrap() - 300.0).abs() < 1.5);
        assert!((kpts[17]["y"].as_f64().unwrap() - 400.0).abs() < 1.5);
    }

    #[test]
    fn matting_and_overlay_produce_valid_png() {
        let png = make_test_png(120, 160);
        let mask_st = TensorState {
            shape: vec![1, 1, 16, 12],
            data: TensorData::F32(vec![0.8_f32; 16 * 12]),
            meta: None,
        };
        let cutout = vision::matting_mask_to_png(&png, &mask_st, None).unwrap();
        let cutout_info = vision::image_info_json(&cutout);
        assert_eq!(cutout_info["ok"], true);
        assert_eq!(cutout_info["width"], 120);
        assert_eq!(cutout_info["height"], 160);

        let overlay = vision::draw_vision_overlay_png(
            &png,
            &json!({
                "boxes": [{"x1": 10, "y1": 10, "x2": 100, "y2": 150, "color": "#2563EB"}],
                "lines": [{"x1": 60, "y1": 10, "x2": 60, "y2": 150, "color": "#10B981", "dashed": true}],
                "points": [{"x": 60, "y": 40, "r": 5, "color": "#EF4444"}]
            }),
        )
        .unwrap();
        let ov_info = vision::image_info_json(&overlay);
        assert_eq!(ov_info["ok"], true);
        assert_eq!(ov_info["width"], 120);
        assert_eq!(ov_info["height"], 160);
    }

    #[test]
    fn metadata_export_and_command_count_align() {
        assert_eq!(EXPORTED_COMMANDS.len(), 57);
        assert_eq!(EXPORTED_TYPES.len(), 4);
        assert_eq!(
            EXPORTED_TYPES[0].cmd_count
                + EXPORTED_TYPES[1].cmd_count
                + EXPORTED_TYPES[2].cmd_count
                + EXPORTED_TYPES[3].cmd_count,
            45
        );
    }
}
