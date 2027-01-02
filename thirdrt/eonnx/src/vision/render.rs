//! 人像掩码抠图合成与抗锯齿矢量骨骼/框/参考线叠加绘制。

use image::{DynamicImage, Rgba, RgbaImage};
use serde_json::Value;

use crate::tensor::TensorState;

use super::{decode_image_auto_orient, encode_png};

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
