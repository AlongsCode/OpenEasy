//! 图像解码、EXIF 旋转自动纠偏、PNG 编码以及 Letterbox/Stretch/TopDown-Affine 预处理转张量。

use std::io::Cursor;

use image::imageops::FilterType;
use image::{DynamicImage, GenericImageView, ImageFormat};
use serde_json::{json, Value};

use crate::tensor::{OnnxTensorInner, TensorData};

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
