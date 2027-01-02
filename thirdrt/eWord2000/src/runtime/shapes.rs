//! 「Word图形」组件运行时状态与绘图/艺术字命令。

use edk::abi::*;

use crate::com::{ComDispatch, Variant};

use super::dispid;

pub struct WordShapesState {
    pub form_id: Dword,
    pub unit_id: Dword,
    pub hwnd: Handle,
    pub shapes: Option<ComDispatch>,
}

impl WordShapesState {
    pub fn new(form_id: Dword, unit_id: Dword, hwnd: Handle) -> Self {
        Self {
            form_id,
            unit_id,
            hwnd,
            shapes: None,
        }
    }

    pub fn clear(&mut self) {
        self.shapes = None;
    }

    pub fn set_word_document(&mut self, doc_disp: &ComDispatch) -> bool {
        self.clear();
        let Some(shapes) = doc_disp.get_disp(dispid::DOC_SHAPES) else {
            return false;
        };
        self.shapes = Some(shapes);
        true
    }

    #[allow(clippy::too_many_arguments)]
    pub fn add_picture(
        &self,
        filename: &str,
        link_to_file: bool,
        save_with_doc: bool,
        left: f32,
        top: f32,
        width: f32,
        height: f32,
    ) -> bool {
        let Some(shapes) = &self.shapes else {
            return false;
        };
        shapes
            .call_method(
                dispid::SHAPES_ADD_PICTURE,
                &[
                    Variant::from_str(filename),
                    Variant::from_bool(link_to_file),
                    Variant::from_bool(save_with_doc),
                    Variant::from_f32(left),
                    Variant::from_f32(top),
                    Variant::from_f32(width),
                    Variant::from_f32(height),
                    Variant::missing(),
                ],
            )
            .is_ok()
    }

    pub fn add_shape(&self, shape_type: i32, left: f32, top: f32, width: f32, height: f32) -> bool {
        let Some(shapes) = &self.shapes else {
            return false;
        };
        shapes
            .call_method(
                dispid::SHAPES_ADD_SHAPE,
                &[
                    Variant::from_i32(shape_type),
                    Variant::from_f32(left),
                    Variant::from_f32(top),
                    Variant::from_f32(width),
                    Variant::from_f32(height),
                    Variant::missing(),
                ],
            )
            .is_ok()
    }

    pub fn add_textbox(
        &self,
        text: &str,
        orientation: i32,
        left: f32,
        top: f32,
        width: f32,
        height: f32,
    ) -> bool {
        let Some(shapes) = &self.shapes else {
            return false;
        };
        let Some(shape) = shapes.call_disp(
            dispid::SHAPES_ADD_TEXTBOX,
            &[
                Variant::from_i32(orientation),
                Variant::from_f32(left),
                Variant::from_f32(top),
                Variant::from_f32(width),
                Variant::from_f32(height),
                Variant::missing(),
            ],
        ) else {
            return false;
        };
        if !text.is_empty() {
            let _ = shape.call_method(dispid::SHAPE_SELECT, &[Variant::missing()]);
            if let Some(app) = shapes.get_disp(dispid::SHAPES_APPLICATION) {
                if let Some(sel) = app.get_disp(dispid::APP_SELECTION) {
                    let _ = sel.put_prop(dispid::SEL_TEXT, Variant::from_str(text));
                }
            }
        }
        true
    }

    #[allow(clippy::too_many_arguments)]
    pub fn add_text_effect(
        &self,
        text: &str,
        preset: i32,
        font_name: &str,
        font_size: f32,
        bold: bool,
        italic: bool,
        left: f32,
        top: f32,
    ) -> bool {
        let Some(shapes) = &self.shapes else {
            return false;
        };
        // 注意：Word Shapes.AddTextEffect 第 1 参为 PresetTextEffect，第 2 参为 Text
        shapes
            .call_method(
                dispid::SHAPES_ADD_TEXT_EFFECT,
                &[
                    Variant::from_i32(preset),
                    Variant::from_str(text),
                    Variant::from_str(font_name),
                    Variant::from_f32(font_size),
                    Variant::from_i32(if bold { -1 } else { 0 }),
                    Variant::from_i32(if italic { -1 } else { 0 }),
                    Variant::from_f32(left),
                    Variant::from_f32(top),
                    Variant::missing(),
                ],
            )
            .is_ok()
    }
}
