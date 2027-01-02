//! 高速纯 Rust 视觉前后处理模块：
//! - 图像解码 + 手机拍照 EXIF 旋转自动纠偏
//! - Letterbox / Stretch / MMPose TopDown-Affine 仿射裁切转张量
//! - YOLOv8/11 & RTMDet 检测解码 + NMS + 原图坐标反算
//! - RTMPose SimCC (Halpe26 / COCO17 / WholeBody) 亚像素关键点解码
//! - YOLOv8/11-Pose 关键点解码
//! - MODNet / PP-HumanSeg / BiRefNet 掩码抠图合成透明 PNG
//! - 抗锯齿矢量风格骨骼/检测框/铅垂线叠加绘制 PNG

mod decode;
mod preprocess;
mod render;

pub use decode::{decode_simcc_pose, decode_yolo_det, decode_yolo_pose};
pub use preprocess::{
    decode_image_auto_orient, encode_png, image_info_json, image_normalize_png, image_to_tensor,
};
pub use render::{draw_vision_overlay_png, matting_mask_to_png};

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
