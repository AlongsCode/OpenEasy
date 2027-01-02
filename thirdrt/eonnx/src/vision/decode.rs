//! 目标检测与姿态估计输出解码（YOLOv8/11、RTMDet、RTMPose SimCC、YOLOv8/11-Pose）与原图坐标反算。

use serde_json::{json, Value};

use crate::tensor::TensorState;

use super::{COCO17_NAMES, HALPE26_NAMES};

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

/// 解码 YOLO (YOLOv8/11 `[1, 4+C, N]` / `[1, N, 4+C]`) 与内置 NMS 的 RTMDet/YOLO (`[1, N, 5]` / `[1, N, 6]`) 检测输出。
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
        // 内置 NMS 直接检测框输出 [1, N, 5] (x1,y1,x2,y2,score) 或 [1, N, 6] (x1,y1,x2,y2,score,class_id)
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
