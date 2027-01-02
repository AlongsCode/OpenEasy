//! ONNX 推理支持库命令表（槽位 0..=56）：
//! - 0..=11：`ONNX会话` 类方法
//! - 12..=29：`ONNX张量` 类方法
//! - 30..=35：`ONNX输入集` 类方法
//! - 36..=44：`ONNX输出集` 类方法
//! - 45..=48：全局运行时管理命令（类别 1）
//! - 49..=56：全局视觉前后处理命令（类别 2）

mod global_cmds;
mod io_set_cmds;
mod session_cmds;
mod tensor_cmds;

pub use global_cmds::*;
pub use io_set_cmds::*;
pub use session_cmds::*;
pub use tensor_cmds::*;

use std::sync::Arc;

use edk::abi::MDataInf;

use crate::engine::OnnxSessionInner;
use crate::runtime::{clone_arc_slot, ensure_arc_slot};
use crate::tensor::{OnnxInputsInner, OnnxOutputsInner, OnnxTensorInner};

pub(super) fn ensure_session(self_arg: &MDataInf) -> Arc<OnnxSessionInner> {
    ensure_arc_slot(self_arg, OnnxSessionInner::new)
}

pub(super) fn ensure_tensor(self_arg: &MDataInf) -> Arc<OnnxTensorInner> {
    ensure_arc_slot(self_arg, OnnxTensorInner::new_empty)
}

pub(super) fn ensure_inputs(self_arg: &MDataInf) -> Arc<OnnxInputsInner> {
    ensure_arc_slot(self_arg, OnnxInputsInner::new)
}

pub(super) fn ensure_outputs(self_arg: &MDataInf) -> Arc<OnnxOutputsInner> {
    ensure_arc_slot(self_arg, OnnxOutputsInner::new_empty)
}

pub(super) fn read_tensor_arg(args: &[MDataInf], idx: usize) -> Option<Arc<OnnxTensorInner>> {
    args.get(idx)
        .and_then(|a| unsafe { clone_arc_slot::<OnnxTensorInner>(a) })
}

pub(super) fn read_inputs_arg(args: &[MDataInf], idx: usize) -> Option<Arc<OnnxInputsInner>> {
    args.get(idx)
        .and_then(|a| unsafe { clone_arc_slot::<OnnxInputsInner>(a) })
}

// ============================================================================
// 命令导出总表（57 条，槽位 0..=56）
// ============================================================================

pub const COMMANDS: [edk::CmdEntry; 57] = [
    // 0..=11: ONNX会话
    session_ctor::CMD,
    session_dtor::CMD,
    session_copy::CMD,
    session_load_file::CMD,
    session_load_bytes::CMD,
    session_is_loaded::CMD,
    session_inputs_json::CMD,
    session_outputs_json::CMD,
    session_run::CMD,
    session_run_async::CMD,
    session_last_error::CMD,
    session_close::CMD,
    // 12..=29: ONNX张量
    tensor_ctor::CMD,
    tensor_dtor::CMD,
    tensor_copy::CMD,
    tensor_is_valid::CMD,
    tensor_dtype::CMD,
    tensor_shape_json::CMD,
    tensor_ndim::CMD,
    tensor_dim_at::CMD,
    tensor_numel::CMD,
    tensor_get_f64::CMD,
    tensor_slice_f64_json::CMD,
    tensor_get_i64::CMD,
    tensor_argmax::CMD,
    tensor_raw_bytes::CMD,
    tensor_meta_json::CMD,
    tensor_from_json::CMD,
    tensor_from_raw_bytes::CMD,
    tensor_clear::CMD,
    // 30..=35: ONNX输入集
    inputs_ctor::CMD,
    inputs_dtor::CMD,
    inputs_copy::CMD,
    inputs_set::CMD,
    inputs_count::CMD,
    inputs_clear::CMD,
    // 36..=44: ONNX输出集
    outputs_ctor::CMD,
    outputs_dtor::CMD,
    outputs_copy::CMD,
    outputs_is_ok::CMD,
    outputs_error::CMD,
    outputs_count::CMD,
    outputs_names_json::CMD,
    outputs_get_by_name::CMD,
    outputs_get_by_index::CMD,
    // 45..=48: 运行时管理
    init_runtime_cmd::CMD,
    is_runtime_ready_cmd::CMD,
    runtime_version_cmd::CMD,
    last_error_cmd::CMD,
    // 49..=56: 视觉前后处理
    image_info_json_cmd::CMD,
    image_normalize_png_cmd::CMD,
    image_to_tensor_cmd::CMD,
    decode_yolo_det_cmd::CMD,
    decode_simcc_pose_cmd::CMD,
    decode_yolo_pose_cmd::CMD,
    matting_mask_to_png_cmd::CMD,
    draw_vision_overlay_png_cmd::CMD,
];
