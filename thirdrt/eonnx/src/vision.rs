//! 高速纯 Rust 视觉前后处理模块：
//! - 图像解码 + 手机拍照 EXIF 旋转自动纠偏
//! - Letterbox / Stretch / MMPose TopDown-Affine 仿射裁切转张量
//! - YOLOv8/11 & RTMDet 检测解码 + NMS + 原图坐标反算
//! - RTMPose SimCC (Halpe26 / COCO17 / WholeBody) 亚像素关键点解码
//! - YOLOv8/11-Pose 关键点解码
//! - MODNet / PP-HumanSeg / BiRefNet 掩码抠图合成透明 PNG
//! - 抗锯齿矢量风格骨骼/检测框/铅垂线叠加绘制 PNG

use std::io::Cursor;

use image::imageops::FilterType;
use image::{DynamicImage, GenericImageView, ImageFormat, Rgba, RgbaImage};
use serde_json::{json, Value};

use crate::tensor::{OnnxTensorInner, TensorData, TensorState};

pub const HALPE26_NAMES: [&str; 26] = [
    "nose",
    "left_eye",
    "right_eye",
    "left_ear",
    "right_ear",
    "left_shoulder",
    "right_shoulder",
    "left_elbow",
    "right_elbow",
    "left_wrist",
    "right_wrist",
    "left_hip",
    "right_hip",
    "left_knee",
    "right_knee",
    "left_ankle",
    "right_ankle",
    "head",
    "neck",
    "hip",
    "left_big_toe",
    "right_big_toe",
    "left_small_toe",
    "right_small_toe",
    "left_heel",
    "right_heel",
];

pub const COCO17_NAMES: [&str; 17] = [
    "nose",
    "left_eye",
    "right_eye",
    "left_ear",
    "right_ear",
    "left_shoulder",
    "right_shoulder",
    "left_elbow",
    "right_elbow",
    "left_wrist",
    "right_wrist",
    "left_hip",
    "right_hip",
    "left_knee",
    "right_knee",
    "left_ankle",
    "right_ankle",
];

fn read_exif_orientation(bytes: &[u8]) -> u32 {
    let mut cursor = Cursor::new(bytes);
    let Ok(exif) = exif::Reader::new().read_from_container(&mut cursor) else {
        return 1;
    };
    exif.get_field(exif::Tag::Orientation, exif::In::PRIMARY)
        .and_then(|f| f.value.get_uint(0))
        .unwrap_or(1)
}

fn apply_exif_orientation(img: DynamicImage, orientation: u32) -> DynamicImage {
    match orientation {
        2 => img.fliph(),
        3 => img.rotate180(),
        4 => img.flipv(),
        5 => img.rotate90().fliph(),
        6 => img.rotate90(),
        7 => img.rotate270().fliph(),
        8 => img.rotate270(),
        _ => img,
    }
}

pub fn decode_image_auto_orient(bytes: &[u8]) -> Result<(DynamicImage, u32, String), String> {
    if bytes.is_empty() {
        return Err("图像字节集为空".to_string());
    }
    let fmt = image::guess_format(bytes)
        .map(|f| format!("{f:?}").to_ascii_lowercase())
        .unwrap_or_else(|_| "unknown".to_string());
    let orientation = read_exif_orientation(bytes);
    let img = image::load_from_memory(bytes)
        .map_err(|e| format!("解码图像失败: {e}"))?;
    let upright = apply_exif_orientation(img, orientation);
    Ok((upright, orientation, fmt))
}

pub fn encode_png(img: &DynamicImage) -> Result<Vec<u8>, String> {
    let mut out = Cursor::new(Vec::with_capacity(64 * 1024));
    img.write_to(&mut out, ImageFormat::Png)
        .map_err(|e| format!("编码 PNG 失败: {e}"))?;
    Ok(out.into_inner())
}

pub fn image_info_json(bytes: &[u8]) -> Value {
    match decode_image_auto_orient(bytes) {
        Ok((img, orientation, format)) => {
            let (w, h) = img.dimensions();
            json!({
                "ok": true,
                "width": w,
                "height": h,
                "orientation": orientation,
                "format": format,
            })
        }
        Err(e) => json!({
            "ok": false,
            "width": 0,
            "height": 0,
            "error": e,
        }),
    }
}

pub fn image_normalize_png(bytes: &[u8], max_side: i32) -> Result<Vec<u8>, String> {
    let (mut img, _, _) = decode_image_auto_orient(bytes)?;
    if max_side > 0 {
        let (w, h) = img.dimensions();
        let longest = w.max(h);
        if longest > max_side as u32 {
            let ratio = max_side as f64 / longest as f64;
            let nw = ((w as f64 * ratio).round() as u32).max(1);
            let nh = ((h as f64 * ratio).round() as u32).max(1);
            img = img.resize_exact(nw, nh, FilterType::Triangle);
        }
    }
    encode_png(&img)
}

#[inline]
fn sample_bilinear_rgb(rgb: &image::RgbImage, x: f64, y: f64, pad_val: f32) -> [f32; 3] {
    let w = rgb.width() as i32;
    let h = rgb.height() as i32;
    if w <= 0 || h <= 0 {
        return [pad_val; 3];
    }
    if x < -0.5 || y < -0.5 || x > (w as f64 - 0.5) || y > (h as f64 - 0.5) {
        return [pad_val; 3];
    }
    let x0 = x.floor() as i32;
    let y0 = y.floor() as i32;
    let x1 = x0 + 1;
    let y1 = y0 + 1;
    let fx = (x - x0 as f64) as f32;
    let fy = (y - y0 as f64) as f32;

    let get_px = |px: i32, py: i32| -> [f32; 3] {
        let cx = px.clamp(0, w - 1) as u32;
        let cy = py.clamp(0, h - 1) as u32;
        let p = rgb.get_pixel(cx, cy).0;
        [p[0] as f32, p[1] as f32, p[2] as f32]
    };

    let p00 = get_px(x0, y0);
    let p10 = get_px(x1, y0);
    let p01 = get_px(x0, y1);
    let p11 = get_px(x1, y1);

    let w00 = (1.0 - fx) * (1.0 - fy);
    let w10 = fx * (1.0 - fy);
    let w01 = (1.0 - fx) * fy;
    let w11 = fx * fy;

    [
        p00[0] * w00 + p10[0] * w10 + p01[0] * w01 + p11[0] * w11,
        p00[1] * w00 + p10[1] * w10 + p01[1] * w01 + p11[1] * w11,
        p00[2] * w00 + p10[2] * w10 + p01[2] * w01 + p11[2] * w11,
    ]
}

fn parse_vec3(v: Option<&Value>, default: [f32; 3]) -> [f32; 3] {
    let Some(arr) = v.and_then(|x| x.as_array()) else {
        return default;
    };
    if arr.len() < 3 {
        return default;
    }
    [
        arr[0].as_f64().unwrap_or(default[0] as f64) as f32,
        arr[1].as_f64().unwrap_or(default[1] as f64) as f32,
        arr[2].as_f64().unwrap_or(default[2] as f64) as f32,
    ]
}

/// 将任意 PNG/JPG/WebP/BMP 图像解码（自动 EXIF 转正）、缩放/Letterbox/仿射裁切并归一化为 `OnnxTensorInner`。
/// 生成的张量自带 `meta` 字段（`取元信息JSON()`），可直接传给检测/姿态解码器完成原图坐标反算。
pub fn image_to_tensor(
    bytes: &[u8],
    dst_w: i32,
    dst_h: i32,
    opts: Option<&Value>,
) -> Result<OnnxTensorInner, String> {
    if dst_w <= 0 || dst_h <= 0 {
        return Err(format!("目标尺寸无效: {dst_w}x{dst_h}"));
    }
    let (img, orientation, _) = decode_image_auto_orient(bytes)?;
    let rgb = img.to_rgb8();
    let (src_w, src_h) = (rgb.width() as usize, rgb.height() as usize);
    let dw = dst_w as usize;
    let dh = dst_h as usize;

    let mode = opts
        .and_then(|o| o.get("mode"))
        .and_then(|v| v.as_str())
        .unwrap_or("letterbox")
        .to_ascii_lowercase();
    let is_rgb = opts
        .and_then(|o| o.get("rgb"))
        .and_then(|v| v.as_bool())
        .unwrap_or(true);
    let layout = opts
        .and_then(|o| o.get("layout"))
        .and_then(|v| v.as_str())
        .unwrap_or("nchw")
        .to_ascii_lowercase();
    let pad_val = opts
        .and_then(|o| o.get("pad_value"))
        .and_then(|v| v.as_f64())
        .unwrap_or(114.0) as f32;
    let center_pad = opts
        .and_then(|o| o.get("center_pad"))
        .and_then(|v| v.as_bool())
        .unwrap_or(true);

    let mean = parse_vec3(opts.and_then(|o| o.get("mean")), [0.0, 0.0, 0.0]);
    let std = parse_vec3(opts.and_then(|o| o.get("std")), [1.0, 1.0, 1.0]);
    let default_scale = if mean.iter().any(|&m| m.abs() > 2.0) || std.iter().any(|&s| s.abs() > 2.0)
    {
        1.0_f32
    } else {
        1.0_f32 / 255.0_f32
    };
    let scale_factor = opts
        .and_then(|o| o.get("scale"))
        .and_then(|v| v.as_f64())
        .map(|v| v as f32)
        .unwrap_or(default_scale);

    let mut canvas_rgb = vec![[pad_val; 3]; dw * dh];
    let meta: Value;

    match mode.as_str() {
        "stretch" => {
            let sx = src_w as f64 / dw as f64;
            let sy = src_h as f64 / dh as f64;
            for y in 0..dh {
                let fy = (y as f64 + 0.5) * sy - 0.5;
                for x in 0..dw {
                    let fx = (x as f64 + 0.5) * sx - 0.5;
                    canvas_rgb[y * dw + x] = sample_bilinear_rgb(&rgb, fx, fy, pad_val);
                }
            }
            meta = json!({
                "mode": "stretch",
                "src_w": src_w,
                "src_h": src_h,
                "dst_w": dw,
                "dst_h": dh,
                "scale_x": dw as f64 / src_w as f64,
                "scale_y": dh as f64 / src_h as f64,
                "pad_x": 0.0,
                "pad_y": 0.0,
                "orientation": orientation,
            });
        }
        "topdown_affine" | "affine" => {
            let bbox = opts.and_then(|o| o.get("bbox")).and_then(|v| v.as_array());
            let (x1, y1, x2, y2) = if let Some(b) = bbox.filter(|b| b.len() >= 4) {
                (
                    b[0].as_f64().unwrap_or(0.0),
                    b[1].as_f64().unwrap_or(0.0),
                    b[2].as_f64().unwrap_or(src_w as f64),
                    b[3].as_f64().unwrap_or(src_h as f64),
                )
            } else {
                (0.0, 0.0, src_w as f64, src_h as f64)
            };
            let pad_ratio = opts
                .and_then(|o| o.get("padding"))
                .and_then(|v| v.as_f64())
                .unwrap_or(1.25);

            let cx = (x1 + x2) * 0.5;
            let cy = (y1 + y2) * 0.5;
            let mut bw = (x2 - x1).abs().max(1.0) * pad_ratio;
            let mut bh = (y2 - y1).abs().max(1.0) * pad_ratio;
            let aspect = dw as f64 / dh as f64;
            if bw > aspect * bh {
                bh = bw / aspect;
            } else {
                bw = bh * aspect;
            }

            let step_x = bw / dw as f64;
            let step_y = bh / dh as f64;
            let left = cx - bw * 0.5;
            let top = cy - bh * 0.5;

            for y in 0..dh {
                let sy = top + (y as f64 + 0.5) * step_y - 0.5;
                for x in 0..dw {
                    let sx = left + (x as f64 + 0.5) * step_x - 0.5;
                    canvas_rgb[y * dw + x] = sample_bilinear_rgb(&rgb, sx, sy, 0.0);
                }
            }

            meta = json!({
                "mode": "topdown_affine",
                "src_w": src_w,
                "src_h": src_h,
                "dst_w": dw,
                "dst_h": dh,
                "center_x": cx,
                "center_y": cy,
                "scale_w": bw,
                "scale_h": bh,
                "orientation": orientation,
            });
        }
        _ => {
            // letterbox
            let r = (dw as f64 / src_w as f64).min(dh as f64 / src_h as f64);
            let rw = ((src_w as f64 * r).round() as usize).clamp(1, dw);
            let rh = ((src_h as f64 * r).round() as usize).clamp(1, dh);
            let pad_x = if center_pad { (dw - rw) / 2 } else { 0 };
            let pad_y = if center_pad { (dh - rh) / 2 } else { 0 };

            let inv_sx = src_w as f64 / rw as f64;
            let inv_sy = src_h as f64 / rh as f64;
            for y in 0..rh {
                let sy = (y as f64 + 0.5) * inv_sy - 0.5;
                for x in 0..rw {
                    let sx = (x as f64 + 0.5) * inv_sx - 0.5;
                    canvas_rgb[(y + pad_y) * dw + (x + pad_x)] =
                        sample_bilinear_rgb(&rgb, sx, sy, pad_val);
                }
            }

            meta = json!({
                "mode": "letterbox",
                "src_w": src_w,
                "src_h": src_h,
                "dst_w": dw,
                "dst_h": dh,
                "scale_x": rw as f64 / src_w as f64,
                "scale_y": rh as f64 / src_h as f64,
                "pad_x": pad_x as f64,
                "pad_y": pad_y as f64,
                "orientation": orientation,
            });
        }
    }

    let hw = dw * dh;
    let mut tensor_vec = vec![0.0_f32; 3 * hw];
    let inv_std = [
        if std[0].abs() < 1e-12 { 1.0 } else { 1.0 / std[0] },
        if std[1].abs() < 1e-12 { 1.0 } else { 1.0 / std[1] },
        if std[2].abs() < 1e-12 { 1.0 } else { 1.0 / std[2] },
    ];

    if layout == "nhwc" {
        for i in 0..hw {
            let p = canvas_rgb[i];
            let c = if is_rgb { p } else { [p[2], p[1], p[0]] };
            tensor_vec[i * 3] = (c[0] * scale_factor - mean[0]) * inv_std[0];
            tensor_vec[i * 3 + 1] = (c[1] * scale_factor - mean[1]) * inv_std[1];
            tensor_vec[i * 3 + 2] = (c[2] * scale_factor - mean[2]) * inv_std[2];
        }
        Ok(OnnxTensorInner::from_parts(
            vec![1, dh, dw, 3],
            TensorData::F32(tensor_vec),
            Some(meta),
        ))
    } else {
        for i in 0..hw {
            let p = canvas_rgb[i];
            let c = if is_rgb { p } else { [p[2], p[1], p[0]] };
            tensor_vec[i] = (c[0] * scale_factor - mean[0]) * inv_std[0];
            tensor_vec[hw + i] = (c[1] * scale_factor - mean[1]) * inv_std[1];
            tensor_vec[2 * hw + i] = (c[2] * scale_factor - mean[2]) * inv_std[2];
        }
        Ok(OnnxTensorInner::from_parts(
            vec![1, 3, dh, dw],
            TensorData::F32(tensor_vec),
            Some(meta),
        ))
    }
}

fn inverse_map_point(mx: f64, my: f64, meta: Option<&Value>) -> (f64, f64) {
    let Some(m) = meta else {
        return (mx, my);
    };
    let mode = m.get("mode").and_then(|v| v.as_str()).unwrap_or("");
    match mode {
        "topdown_affine" | "affine" => {
            let cx = m.get("center_x").and_then(|v| v.as_f64()).unwrap_or(0.0);
            let cy = m.get("center_y").and_then(|v| v.as_f64()).unwrap_or(0.0);
            let sw = m.get("scale_w").and_then(|v| v.as_f64()).unwrap_or(1.0);
            let sh = m.get("scale_h").and_then(|v| v.as_f64()).unwrap_or(1.0);
            let dw = m.get("dst_w").and_then(|v| v.as_f64()).unwrap_or(1.0).max(1.0);
            let dh = m.get("dst_h").and_then(|v| v.as_f64()).unwrap_or(1.0).max(1.0);
            let ox = (cx - sw * 0.5) + (mx + 0.5) * (sw / dw) - 0.5;
            let oy = (cy - sh * 0.5) + (my + 0.5) * (sh / dh) - 0.5;
            (ox, oy)
        }
        "letterbox" | "stretch" => {
            let sx = m.get("scale_x").and_then(|v| v.as_f64()).unwrap_or(1.0).max(1e-9);
            let sy = m.get("scale_y").and_then(|v| v.as_f64()).unwrap_or(1.0).max(1e-9);
            let px = m.get("pad_x").and_then(|v| v.as_f64()).unwrap_or(0.0);
            let py = m.get("pad_y").and_then(|v| v.as_f64()).unwrap_or(0.0);
            ((mx - px) / sx, (my - py) / sy)
        }
        _ => (mx, my),
    }
}

#[derive(Clone, Debug)]
struct DetBox {
    x1: f64,
    y1: f64,
    x2: f64,
    y2: f64,
    score: f64,
    class_id: i32,
}

fn iou(a: &DetBox, b: &DetBox) -> f64 {
    let xx1 = a.x1.max(b.x1);
    let yy1 = a.y1.max(b.y1);
    let xx2 = a.x2.min(b.x2);
    let yy2 = a.y2.min(b.y2);
    let w = (xx2 - xx1).max(0.0);
    let h = (yy2 - yy1).max(0.0);
    let inter = w * h;
    let area_a = (a.x2 - a.x1).max(0.0) * (a.y2 - a.y1).max(0.0);
    let area_b = (b.x2 - b.x1).max(0.0) * (b.y2 - b.y1).max(0.0);
    let denom = area_a + area_b - inter;
    if denom <= 1e-9 { 0.0 } else { inter / denom }
}

fn nms_boxes(mut boxes: Vec<DetBox>, iou_thresh: f64, max_det: usize) -> Vec<DetBox> {
    boxes.sort_by(|a, b| {
        b.score
            .partial_cmp(&a.score)
            .unwrap_or(std::cmp::Ordering::Equal)
    });
    let mut keep: Vec<DetBox> = Vec::new();
    for b in boxes {
        if keep.len() >= max_det {
            break;
        }
        let suppressed = keep
            .iter()
            .any(|k| k.class_id == b.class_id && iou(k, &b) > iou_thresh);
        if !suppressed {
            keep.push(b);
        }
    }
    keep
}

/// 解码 YOLO (YOLOv8/11 `[1, 4+C, N]` / `[1, N, 4+C]`) 与端到端 RTMDet/NMS (`[1, N, 5]` / `[1, N, 6]`) 检测输出。
pub fn decode_yolo_det(
    st: &TensorState,
    conf_thresh: f64,
    nms_thresh: f64,
    meta: Option<&Value>,
    opts: Option<&Value>,
) -> Value {
    let data = st.data.to_f32_vec();
    if data.is_empty() || st.shape.len() < 2 {
        return Value::Array(Vec::new());
    }
    let class_filter: Option<Vec<i32>> = opts
        .and_then(|o| o.get("class_filter"))
        .and_then(|v| v.as_array())
        .map(|arr| {
            arr.iter()
                .filter_map(|x| x.as_i64().map(|n| n as i32))
                .collect()
        });
    let max_det = opts
        .and_then(|o| o.get("max_det"))
        .and_then(|v| v.as_u64())
        .unwrap_or(50) as usize;
    let forced_fmt = opts
        .and_then(|o| o.get("format"))
        .and_then(|v| v.as_str())
        .unwrap_or("")
        .to_ascii_lowercase();

    // 统一压扁 batch 维（取 batch=0）
    let (d1, d2) = if st.shape.len() == 3 {
        (st.shape[1], st.shape[2])
    } else {
        (st.shape[0], st.shape[1])
    };
    let mut raw_boxes = Vec::new();

    if forced_fmt == "xyxy_score" || (forced_fmt.is_empty() && (d2 == 5 || d2 == 6) && d1 >= 1) {
        // 端到端 [1, N, 5] (x1,y1,x2,y2,score) 或 [1, N, 6] (x1,y1,x2,y2,score,class_id)
        for i in 0..d1 {
            let base = i * d2;
            if base + 4 >= data.len() {
                break;
            }
            let score = data[base + 4] as f64;
            if score < conf_thresh {
                continue;
            }
            let cid = if d2 >= 6 { data[base + 5] as i32 } else { 0 };
            if let Some(ref flt) = class_filter {
                if !flt.contains(&cid) {
                    continue;
                }
            }
            raw_boxes.push(DetBox {
                x1: data[base] as f64,
                y1: data[base + 1] as f64,
                x2: data[base + 2] as f64,
                y2: data[base + 3] as f64,
                score,
                class_id: cid,
            });
        }
    } else {
        // 标准 YOLOv8/11: [1, 4+C, N] (d1 < d2) 或 [1, N, 4+C] (d1 >= d2)
        let channels_first = d1 < d2;
        let (num_ch, num_anchors) = if channels_first { (d1, d2) } else { (d2, d1) };
        if num_ch < 5 {
            return Value::Array(Vec::new());
        }
        let num_classes = num_ch - 4;
        for a in 0..num_anchors {
            let get = |c: usize| -> f64 {
                let idx = if channels_first {
                    c * num_anchors + a
                } else {
                    a * num_ch + c
                };
                data.get(idx).copied().unwrap_or(0.0) as f64
            };
            let mut best_c = 0i32;
            let mut best_s = f64::NEG_INFINITY;
            for c in 0..num_classes {
                let s = get(4 + c);
                if s > best_s {
                    best_s = s;
                    best_c = c as i32;
                }
            }
            if best_s < conf_thresh {
                continue;
            }
            if let Some(ref flt) = class_filter {
                if !flt.contains(&best_c) {
                    continue;
                }
            }
            let cx = get(0);
            let cy = get(1);
            let w = get(2);
            let h = get(3);
            raw_boxes.push(DetBox {
                x1: cx - w * 0.5,
                y1: cy - h * 0.5,
                x2: cx + w * 0.5,
                y2: cy + h * 0.5,
                score: best_s,
                class_id: best_c,
            });
        }
    }

    let kept = nms_boxes(raw_boxes, nms_thresh, max_det);
    let src_w = meta.and_then(|m| m.get("src_w")).and_then(|v| v.as_f64());
    let src_h = meta.and_then(|m| m.get("src_h")).and_then(|v| v.as_f64());

    let out: Vec<Value> = kept
        .into_iter()
        .map(|b| {
            let (mut x1, mut y1) = inverse_map_point(b.x1, b.y1, meta);
            let (mut x2, mut y2) = inverse_map_point(b.x2, b.y2, meta);
            if let (Some(sw), Some(sh)) = (src_w, src_h) {
                x1 = x1.clamp(0.0, sw);
                y1 = y1.clamp(0.0, sh);
                x2 = x2.clamp(0.0, sw);
                y2 = y2.clamp(0.0, sh);
            }
            json!({
                "x1": (x1 * 100.0).round() / 100.0,
                "y1": (y1 * 100.0).round() / 100.0,
                "x2": (x2 * 100.0).round() / 100.0,
                "y2": (y2 * 100.0).round() / 100.0,
                "width": ((x2 - x1).max(0.0) * 100.0).round() / 100.0,
                "height": ((y2 - y1).max(0.0) * 100.0).round() / 100.0,
                "score": (b.score * 10000.0).round() / 10000.0,
                "class_id": b.class_id,
            })
        })
        .collect();
    Value::Array(out)
}

/// 解码 RTMPose SimCC 输出 (`simcc_x [1, K, W*ratio]`, `simcc_y [1, K, H*ratio]`)。
/// 自动映射回原图坐标并标注 Halpe26 / COCO17 关键点名称。
pub fn decode_simcc_pose(
    tx: &TensorState,
    ty: &TensorState,
    meta: Option<&Value>,
    opts: Option<&Value>,
) -> Value {
    let dx = tx.data.to_f32_vec();
    let dy = ty.data.to_f32_vec();
    if dx.is_empty() || dy.is_empty() || tx.shape.len() < 2 || ty.shape.len() < 2 {
        return json!({ "count": 0, "keypoints": [] });
    }
    let (k_x, bins_x) = if tx.shape.len() == 3 {
        (tx.shape[1], tx.shape[2])
    } else {
        (tx.shape[0], tx.shape[1])
    };
    let (k_y, bins_y) = if ty.shape.len() == 3 {
        (ty.shape[1], ty.shape[2])
    } else {
        (ty.shape[0], ty.shape[1])
    };
    let k_num = k_x.min(k_y);
    if k_num == 0 || bins_x == 0 || bins_y == 0 {
        return json!({ "count": 0, "keypoints": [] });
    }

    let split_ratio = opts
        .and_then(|o| o.get("simcc_split_ratio"))
        .and_then(|v| v.as_f64())
        .unwrap_or(2.0)
        .max(1e-6);

    let mut kpts = Vec::with_capacity(k_num);
    for k in 0..k_num {
        let sx = &dx[k * bins_x..(k + 1) * bins_x];
        let sy = &dy[k * bins_y..(k + 1) * bins_y];

        let mut ix = 0usize;
        let mut vx = f32::NEG_INFINITY;
        for (i, &v) in sx.iter().enumerate() {
            if v > vx {
                vx = v;
                ix = i;
            }
        }
        let mut iy = 0usize;
        let mut vy = f32::NEG_INFINITY;
        for (i, &v) in sy.iter().enumerate() {
            if v > vy {
                vy = v;
                iy = i;
            }
        }

        let score = 0.5 * (vx as f64 + vy as f64);
        let mx = ix as f64 / split_ratio;
        let my = iy as f64 / split_ratio;
        let (ox, oy) = inverse_map_point(mx, my, meta);

        let name = if k_num == 26 {
            HALPE26_NAMES[k].to_string()
        } else if k_num == 17 {
            COCO17_NAMES[k].to_string()
        } else {
            format!("kp_{k}")
        };

        kpts.push(json!({
            "id": k,
            "name": name,
            "x": (ox * 100.0).round() / 100.0,
            "y": (oy * 100.0).round() / 100.0,
            "score": (score * 10000.0).round() / 10000.0,
        }));
    }

    json!({
        "count": k_num,
        "schema": if k_num == 26 { "halpe26" } else if k_num == 17 { "coco17" } else { "custom" },
        "keypoints": kpts,
    })
}

/// 解码 YOLOv8/11-Pose 输出 (`[1, 4+1+K*3, N]` 或 `[1, N, 4+1+K*3]`)。
pub fn decode_yolo_pose(
    st: &TensorState,
    num_kpts: i32,
    conf_thresh: f64,
    nms_thresh: f64,
    meta: Option<&Value>,
) -> Value {
    let data = st.data.to_f32_vec();
    if data.is_empty() || st.shape.len() < 2 {
        return Value::Array(Vec::new());
    }
    let (d1, d2) = if st.shape.len() == 3 {
        (st.shape[1], st.shape[2])
    } else {
        (st.shape[0], st.shape[1])
    };
    let channels_first = d1 < d2;
    let (num_ch, num_anchors) = if channels_first { (d1, d2) } else { (d2, d1) };
    let k = if num_kpts > 0 {
        num_kpts as usize
    } else if num_ch > 5 && (num_ch - 5) % 3 == 0 {
        (num_ch - 5) / 3
    } else {
        17
    };
    if num_ch < 5 + k * 3 {
        return Value::Array(Vec::new());
    }

    struct PoseCand {
        box_: DetBox,
        anchor: usize,
    }
    let mut cands = Vec::new();
    for a in 0..num_anchors {
        let get = |c: usize| -> f64 {
            let idx = if channels_first {
                c * num_anchors + a
            } else {
                a * num_ch + c
            };
            data.get(idx).copied().unwrap_or(0.0) as f64
        };
        let conf = get(4);
        if conf < conf_thresh {
            continue;
        }
        let cx = get(0);
        let cy = get(1);
        let w = get(2);
        let h = get(3);
        cands.push(PoseCand {
            box_: DetBox {
                x1: cx - w * 0.5,
                y1: cy - h * 0.5,
                x2: cx + w * 0.5,
                y2: cy + h * 0.5,
                score: conf,
                class_id: 0,
            },
            anchor: a,
        });
    }
    cands.sort_by(|a, b| {
        b.box_
            .score
            .partial_cmp(&a.box_.score)
            .unwrap_or(std::cmp::Ordering::Equal)
    });

    let mut kept: Vec<PoseCand> = Vec::new();
    for c in cands {
        if kept.len() >= 20 {
            break;
        }
        if !kept.iter().any(|k0| iou(&k0.box_, &c.box_) > nms_thresh) {
            kept.push(c);
        }
    }

    let out: Vec<Value> = kept
        .into_iter()
        .map(|c| {
            let a = c.anchor;
            let get = |ch: usize| -> f64 {
                let idx = if channels_first {
                    ch * num_anchors + a
                } else {
                    a * num_ch + ch
                };
                data.get(idx).copied().unwrap_or(0.0) as f64
            };
            let (x1, y1) = inverse_map_point(c.box_.x1, c.box_.y1, meta);
            let (x2, y2) = inverse_map_point(c.box_.x2, c.box_.y2, meta);
            let mut kpts = Vec::with_capacity(k);
            for ki in 0..k {
                let (ox, oy) = inverse_map_point(get(5 + ki * 3), get(5 + ki * 3 + 1), meta);
                let ks = get(5 + ki * 3 + 2);
                let name = if k == 26 {
                    HALPE26_NAMES[ki].to_string()
                } else if k == 17 {
                    COCO17_NAMES[ki].to_string()
                } else {
                    format!("kp_{ki}")
                };
                kpts.push(json!({
                    "id": ki,
                    "name": name,
                    "x": (ox * 100.0).round() / 100.0,
                    "y": (oy * 100.0).round() / 100.0,
                    "score": (ks * 10000.0).round() / 10000.0,
                }));
            }
            json!({
                "x1": (x1 * 100.0).round() / 100.0,
                "y1": (y1 * 100.0).round() / 100.0,
                "x2": (x2 * 100.0).round() / 100.0,
                "y2": (y2 * 100.0).round() / 100.0,
                "score": (c.box_.score * 10000.0).round() / 10000.0,
                "keypoints": kpts,
            })
        })
        .collect();
    Value::Array(out)
}

/// 将人像分割/Matting 掩码张量（`[1,1,H,W]` / `[1,2,H,W]` / `[H,W]`）与原图合成为透明或纯色底 PNG。
pub fn matting_mask_to_png(
    orig_bytes: &[u8],
    mask_st: &TensorState,
    opts: Option<&Value>,
) -> Result<Vec<u8>, String> {
    let (img, _, _) = decode_image_auto_orient(orig_bytes)?;
    let rgba_src = img.to_rgba8();
    let (src_w, src_h) = (rgba_src.width() as usize, rgba_src.height() as usize);

    let data = mask_st.data.to_f32_vec();
    if data.is_empty() {
        return Err("掩码张量为空".to_string());
    }
    let (mh, mw, alpha_plane): (usize, usize, Vec<f32>) = match mask_st.shape.as_slice() {
        [1, 1, h, w] | [1, h, w] | [h, w] => {
            let apply_sig = opts
                .and_then(|o| o.get("sigmoid"))
                .and_then(|v| v.as_bool())
                .unwrap_or(false);
            let plane = if apply_sig {
                data.iter().map(|&x| 1.0 / (1.0 + (-x).exp())).collect()
            } else {
                data.iter().map(|&x| x.clamp(0.0, 1.0)).collect()
            };
            (*h, *w, plane)
        }
        [1, 2, h, w] => {
            // 2-class logits (background=0, foreground=1) -> softmax foreground prob
            let hw = h * w;
            let mut plane = Vec::with_capacity(hw);
            for i in 0..hw {
                let b = data[i];
                let f = data[hw + i];
                let m = b.max(f);
                let eb = (b - m).exp();
                let ef = (f - m).exp();
                plane.push((ef / (eb + ef)).clamp(0.0, 1.0));
            }
            (*h, *w, plane)
        }
        other => return Err(format!("不支持的掩码张量形状: {other:?}")),
    };

    let thresh = opts
        .and_then(|o| o.get("threshold"))
        .and_then(|v| v.as_f64())
        .unwrap_or(0.0) as f32;
    let bg_rgb: Option<[u8; 3]> = opts
        .and_then(|o| o.get("bg_color"))
        .and_then(|v| v.as_array())
        .filter(|a| a.len() >= 3)
        .map(|a| {
            [
                a[0].as_u64().unwrap_or(255).min(255) as u8,
                a[1].as_u64().unwrap_or(255).min(255) as u8,
                a[2].as_u64().unwrap_or(255).min(255) as u8,
            ]
        });

    let mut out = RgbaImage::new(src_w as u32, src_h as u32);
    let sx = mw as f64 / src_w as f64;
    let sy = mh as f64 / src_h as f64;

    for y in 0..src_h {
        let my = ((y as f64 + 0.5) * sy - 0.5).clamp(0.0, (mh - 1) as f64);
        let y0 = my.floor() as usize;
        let y1 = (y0 + 1).min(mh - 1);
        let fy = (my - y0 as f64) as f32;
        for x in 0..src_w {
            let mx = ((x as f64 + 0.5) * sx - 0.5).clamp(0.0, (mw - 1) as f64);
            let x0 = mx.floor() as usize;
            let x1 = (x0 + 1).min(mw - 1);
            let fx = (mx - x0 as f64) as f32;

            let a00 = alpha_plane[y0 * mw + x0];
            let a10 = alpha_plane[y0 * mw + x1];
            let a01 = alpha_plane[y1 * mw + x0];
            let a11 = alpha_plane[y1 * mw + x1];
            let mut alpha = a00 * (1.0 - fx) * (1.0 - fy)
                + a10 * fx * (1.0 - fy)
                + a01 * (1.0 - fx) * fy
                + a11 * fx * fy;
            if thresh > 0.0 {
                alpha = if alpha >= thresh { 1.0 } else { 0.0 };
            }
            alpha = alpha.clamp(0.0, 1.0);

            let sp = rgba_src.get_pixel(x as u32, y as u32).0;
            if let Some(bg) = bg_rgb {
                let r = (sp[0] as f32 * alpha + bg[0] as f32 * (1.0 - alpha)).round() as u8;
                let g = (sp[1] as f32 * alpha + bg[1] as f32 * (1.0 - alpha)).round() as u8;
                let b = (sp[2] as f32 * alpha + bg[2] as f32 * (1.0 - alpha)).round() as u8;
                out.put_pixel(x as u32, y as u32, Rgba([r, g, b, 255]));
            } else {
                let a_u8 = (alpha * 255.0).round() as u8;
                out.put_pixel(x as u32, y as u32, Rgba([sp[0], sp[1], sp[2], a_u8]));
            }
        }
    }

    encode_png(&DynamicImage::ImageRgba8(out))
}

fn parse_hex_color(s: Option<&str>, default: [u8; 4]) -> [u8; 4] {
    let Some(raw) = s else {
        return default;
    };
    let h = raw.trim().trim_start_matches('#');
    if h.len() == 6 {
        let r = u8::from_str_radix(&h[0..2], 16).unwrap_or(default[0]);
        let g = u8::from_str_radix(&h[2..4], 16).unwrap_or(default[1]);
        let b = u8::from_str_radix(&h[4..6], 16).unwrap_or(default[2]);
        [r, g, b, 255]
    } else if h.len() == 8 {
        let r = u8::from_str_radix(&h[0..2], 16).unwrap_or(default[0]);
        let g = u8::from_str_radix(&h[2..4], 16).unwrap_or(default[1]);
        let b = u8::from_str_radix(&h[4..6], 16).unwrap_or(default[2]);
        let a = u8::from_str_radix(&h[6..8], 16).unwrap_or(default[3]);
        [r, g, b, a]
    } else {
        default
    }
}

#[inline]
fn blend_px(img: &mut RgbaImage, x: i32, y: i32, col: [u8; 4], cov: f32) {
    if x < 0 || y < 0 || x >= img.width() as i32 || y >= img.height() as i32 || cov <= 0.0 {
        return;
    }
    let alpha = (col[3] as f32 / 255.0) * cov.clamp(0.0, 1.0);
    let dst = img.get_pixel_mut(x as u32, y as u32);
    let inv = 1.0 - alpha;
    dst.0[0] = (col[0] as f32 * alpha + dst.0[0] as f32 * inv).round() as u8;
    dst.0[1] = (col[1] as f32 * alpha + dst.0[1] as f32 * inv).round() as u8;
    dst.0[2] = (col[2] as f32 * alpha + dst.0[2] as f32 * inv).round() as u8;
    dst.0[3] = ((alpha + (dst.0[3] as f32 / 255.0) * inv).min(1.0) * 255.0).round() as u8;
}

fn draw_aa_segment(
    img: &mut RgbaImage,
    x1: f32,
    y1: f32,
    x2: f32,
    y2: f32,
    width: f32,
    col: [u8; 4],
    dashed: bool,
) {
    let dx = x2 - x1;
    let dy = y2 - y1;
    let len = (dx * dx + dy * dy).sqrt();
    if len < 1e-4 {
        return;
    }
    let half_w = (width * 0.5).max(0.5);
    let min_x = (x1.min(x2) - half_w - 2.0).floor() as i32;
    let max_x = (x1.max(x2) + half_w + 2.0).ceil() as i32;
    let min_y = (y1.min(y2) - half_w - 2.0).floor() as i32;
    let max_y = (y1.max(y2) + half_w + 2.0).ceil() as i32;
    let inv_len2 = 1.0 / (len * len);

    for py in min_y.max(0)..=max_y.min(img.height() as i32 - 1) {
        for px in min_x.max(0)..=max_x.min(img.width() as i32 - 1) {
            let t = (((px as f32 - x1) * dx + (py as f32 - y1) * dy) * inv_len2).clamp(0.0, 1.0);
            if dashed {
                let along = t * len;
                if (along % 16.0) > 9.0 {
                    continue;
                }
            }
            let cx = x1 + t * dx;
            let cy = y1 + t * dy;
            let dist = ((px as f32 - cx).powi(2) + (py as f32 - cy).powi(2)).sqrt();
            if dist <= half_w + 1.0 {
                let cov = (half_w + 0.5 - dist).clamp(0.0, 1.0);
                blend_px(img, px, py, col, cov);
            }
        }
    }
}

fn draw_aa_circle(img: &mut RgbaImage, cx: f32, cy: f32, radius: f32, col: [u8; 4]) {
    let min_x = (cx - radius - 2.0).floor() as i32;
    let max_x = (cx + radius + 2.0).ceil() as i32;
    let min_y = (cy - radius - 2.0).floor() as i32;
    let max_y = (cy + radius + 2.0).ceil() as i32;
    for py in min_y.max(0)..=max_y.min(img.height() as i32 - 1) {
        for px in min_x.max(0)..=max_x.min(img.width() as i32 - 1) {
            let dist = ((px as f32 - cx).powi(2) + (py as f32 - cy).powi(2)).sqrt();
            if dist <= radius + 1.0 {
                let cov = (radius + 0.5 - dist).clamp(0.0, 1.0);
                blend_px(img, px, py, col, cov);
            }
        }
    }
}

/// 在原图上抗锯齿绘制检测框、骨骼连线、铅垂参考线与关键点圆点，输出 PNG 字节集。
pub fn draw_vision_overlay_png(orig_bytes: &[u8], overlay: &Value) -> Result<Vec<u8>, String> {
    let (img, _, _) = decode_image_auto_orient(orig_bytes)?;
    let mut canvas = img.to_rgba8();

    if let Some(boxes) = overlay.get("boxes").and_then(|v| v.as_array()) {
        for b in boxes {
            let x1 = b.get("x1").and_then(|v| v.as_f64()).unwrap_or(0.0) as f32;
            let y1 = b.get("y1").and_then(|v| v.as_f64()).unwrap_or(0.0) as f32;
            let x2 = b.get("x2").and_then(|v| v.as_f64()).unwrap_or(0.0) as f32;
            let y2 = b.get("y2").and_then(|v| v.as_f64()).unwrap_or(0.0) as f32;
            let w = b.get("width").and_then(|v| v.as_f64()).unwrap_or(2.5) as f32;
            let col = parse_hex_color(b.get("color").and_then(|v| v.as_str()), [37, 99, 235, 255]);
            draw_aa_segment(&mut canvas, x1, y1, x2, y1, w, col, false);
            draw_aa_segment(&mut canvas, x2, y1, x2, y2, w, col, false);
            draw_aa_segment(&mut canvas, x2, y2, x1, y2, w, col, false);
            draw_aa_segment(&mut canvas, x1, y2, x1, y1, w, col, false);
        }
    }

    if let Some(lines) = overlay.get("lines").and_then(|v| v.as_array()) {
        for l in lines {
            let x1 = l.get("x1").and_then(|v| v.as_f64()).unwrap_or(0.0) as f32;
            let y1 = l.get("y1").and_then(|v| v.as_f64()).unwrap_or(0.0) as f32;
            let x2 = l.get("x2").and_then(|v| v.as_f64()).unwrap_or(0.0) as f32;
            let y2 = l.get("y2").and_then(|v| v.as_f64()).unwrap_or(0.0) as f32;
            let w = l.get("width").and_then(|v| v.as_f64()).unwrap_or(3.0) as f32;
            let dashed = l.get("dashed").and_then(|v| v.as_bool()).unwrap_or(false);
            let col = parse_hex_color(l.get("color").and_then(|v| v.as_str()), [16, 185, 129, 230]);
            draw_aa_segment(&mut canvas, x1, y1, x2, y2, w, col, dashed);
        }
    }

    if let Some(points) = overlay.get("points").and_then(|v| v.as_array()) {
        for p in points {
            let x = p.get("x").and_then(|v| v.as_f64()).unwrap_or(0.0) as f32;
            let y = p.get("y").and_then(|v| v.as_f64()).unwrap_or(0.0) as f32;
            let r = p.get("r").and_then(|v| v.as_f64()).unwrap_or(5.5) as f32;
            let col = parse_hex_color(p.get("color").and_then(|v| v.as_str()), [239, 68, 68, 255]);
            let border = parse_hex_color(
                p.get("border").and_then(|v| v.as_str()),
                [255, 255, 255, 255],
            );
            draw_aa_circle(&mut canvas, x, y, r + 2.0, border);
            draw_aa_circle(&mut canvas, x, y, r, col);
        }
    }

    encode_png(&DynamicImage::ImageRgba8(canvas))
}
