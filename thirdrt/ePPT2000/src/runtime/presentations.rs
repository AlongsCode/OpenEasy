//! 「PPT文稿」组件运行时状态与命令方法。

use edk::abi::*;

use crate::com::{ComDispatch, Variant};

use super::dispid;

pub struct PptPresentationsState {
    pub form_id: Dword,
    pub unit_id: Dword,
    pub hwnd: Handle,
    pub presentations: Option<ComDispatch>,
    pub presentation: Option<ComDispatch>,
    pub slides: Option<ComDispatch>,
    pub slide: Option<ComDispatch>,
    pub shapes: Option<ComDispatch>,
    pub shape: Option<ComDispatch>,
}

impl PptPresentationsState {
    pub fn new(form_id: Dword, unit_id: Dword, hwnd: Handle) -> Self {
        Self {
            form_id,
            unit_id,
            hwnd,
            presentations: None,
            presentation: None,
            slides: None,
            slide: None,
            shapes: None,
            shape: None,
        }
    }

    pub fn clear(&mut self) {
        self.shape = None;
        self.shapes = None;
        self.slide = None;
        self.slides = None;
        self.presentation = None;
        self.presentations = None;
    }

    pub(super) fn ensure_presentation(&mut self) -> Option<ComDispatch> {
        if let Some(p) = &self.presentation {
            return Some(p.clone());
        }
        let pres_col = self.presentations.as_ref()?;
        let p = pres_col.call_disp(dispid::PRES_COL_ITEM, &[Variant::from_i32(1)])?;
        self.presentation = Some(p.clone());
        Some(p)
    }

    pub(super) fn ensure_slides(&mut self) -> Option<ComDispatch> {
        if let Some(s) = &self.slides {
            return Some(s.clone());
        }
        let pre = self.ensure_presentation()?;
        let s = pre.get_disp(dispid::PRES_SLIDES)?;
        self.slides = Some(s.clone());
        Some(s)
    }

    pub(super) fn ensure_slide(&mut self) -> Option<ComDispatch> {
        if let Some(s) = &self.slide {
            return Some(s.clone());
        }
        let slides = self.ensure_slides()?;
        let s = slides.call_disp(dispid::SLIDES_ITEM, &[Variant::from_i32(1)])?;
        self.slide = Some(s.clone());
        Some(s)
    }

    pub(super) fn ensure_shapes(&mut self) -> Option<ComDispatch> {
        let slide = self.ensure_slide()?;
        let shapes = slide.get_disp(dispid::SLIDE_SHAPES)?;
        self.shapes = Some(shapes.clone());
        Some(shapes)
    }

    pub(super) fn ensure_shape(&mut self) -> Option<ComDispatch> {
        if let Some(sh) = &self.shape {
            return Some(sh.clone());
        }
        let shapes = self.ensure_shapes()?;
        let sh = shapes.call_disp(dispid::SHAPES_ITEM, &[Variant::from_i32(1)])?;
        self.shape = Some(sh.clone());
        Some(sh)
    }

    pub fn set_app(&mut self, app_disp: &ComDispatch, add_new: bool) -> bool {
        self.clear();
        let Some(pres_col) = app_disp.get_disp(dispid::APP_PRESENTATIONS) else {
            return false;
        };
        let pre = if add_new {
            let Some(p) = pres_col.call_disp(dispid::PRES_COL_ADD, &[Variant::from_tristate(true)])
            else {
                self.presentations = Some(pres_col);
                return false;
            };
            Some(p)
        } else {
            None
        };
        self.presentations = Some(pres_col);
        self.presentation = pre;
        true
    }

    pub fn run_macro(&self, macro_name: &str, extra_args: &[Variant]) -> bool {
        let Some(pres_col) = &self.presentations else {
            return false;
        };
        let Some(app) = pres_col.get_disp(dispid::PRES_COL_APPLICATION) else {
            return false;
        };
        let mut items = Vec::with_capacity(extra_args.len().min(20));
        for a in extra_args.iter().take(20) {
            items.push(a.clone());
        }
        let Some(sa) = Variant::from_variant_safearray(&items) else {
            return false;
        };
        app.call_method(dispid::APP_RUN, &[Variant::from_str(macro_name), sa])
            .is_ok()
    }

    pub fn open(&mut self, file: &str, read_only: bool, untitled: bool, with_window: bool) -> bool {
        let Some(pres_col) = &self.presentations else {
            return false;
        };
        let Some(pre) = pres_col.call_disp(
            dispid::PRES_COL_OPEN,
            &[
                Variant::from_str(file),
                Variant::from_tristate(read_only),
                Variant::from_tristate(untitled),
                Variant::from_tristate(with_window),
            ],
        ) else {
            return false;
        };
        self.shape = None;
        self.shapes = None;
        self.slide = None;
        self.slides = None;
        self.presentation = Some(pre);
        true
    }

    pub fn save_as(&self, file: &str, format: i32, embed_fonts: bool) -> bool {
        let Some(pre) = &self.presentation else {
            return false;
        };
        pre.call_method(
            dispid::PRES_SAVE_AS,
            &[
                Variant::from_str(file),
                Variant::from_i32(format),
                Variant::from_tristate(embed_fonts),
            ],
        )
        .is_ok()
    }

    pub fn close(&mut self) -> bool {
        let Some(pre) = self.presentation.take() else {
            return false;
        };
        self.shape = None;
        self.shapes = None;
        self.slide = None;
        self.slides = None;
        pre.call_method(dispid::PRES_CLOSE, &[]).is_ok()
    }

    pub fn print_out(
        &self,
        from: i32,
        to: i32,
        print_to_file: &str,
        copies: i32,
        collate: bool,
    ) -> bool {
        let Some(pre) = &self.presentation else {
            return false;
        };
        pre.call_method(
            dispid::PRES_PRINT_OUT,
            &[
                Variant::from_i32(from),
                Variant::from_i32(to),
                Variant::from_str(print_to_file),
                Variant::from_i32(copies.max(1)),
                Variant::from_tristate(collate),
            ],
        )
        .is_ok()
    }

    pub fn apply_template(&self, template_name: &str) -> bool {
        let Some(pre) = &self.presentation else {
            return false;
        };
        pre.call_method(dispid::PRES_APPLY_TEMPLATE, &[Variant::from_str(template_name)])
            .is_ok()
    }

    pub fn insert_new_slide(&mut self, index: i32, layout: i32) -> bool {
        let Some(slides) = self.ensure_slides() else {
            return false;
        };
        let actual_idx = if index == -1 {
            slides.get_i32(dispid::SLIDES_COUNT) + 1
        } else {
            index
        };
        let Some(slide) = slides.call_disp(
            dispid::SLIDES_ADD,
            &[Variant::from_i32(actual_idx), Variant::from_i32(layout)],
        ) else {
            return false;
        };
        self.shape = None;
        self.shapes = None;
        self.slide = Some(slide);
        true
    }

    pub fn delete_slide(&mut self, index: i32) -> bool {
        let Some(slides) = self.ensure_slides() else {
            return false;
        };
        let Some(sr) = slides.call_disp(dispid::SLIDES_ITEM, &[Variant::from_i32(index)]) else {
            return false;
        };
        self.shape = None;
        self.shapes = None;
        self.slide = None;
        sr.call_method(dispid::SLIDE_DELETE, &[]).is_ok()
    }

    pub fn delete_all_slides(&mut self) -> bool {
        let Some(slides) = self.ensure_slides() else {
            return false;
        };
        self.shape = None;
        self.shapes = None;
        self.slide = None;
        let mut safety = 0;
        loop {
            let count = slides.get_i32(dispid::SLIDES_COUNT);
            if count <= 0 || safety > 100_000 {
                break;
            }
            safety += 1;
            let Some(sr) = slides.call_disp(dispid::SLIDES_ITEM, &[Variant::from_i32(count)]) else {
                return false;
            };
            if sr.call_method(dispid::SLIDE_DELETE, &[]).is_err() {
                return false;
            }
        }
        true
    }

    pub fn add_media_object(
        &mut self,
        file: &str,
        left: i32,
        top: i32,
        width: i32,
        height: i32,
    ) -> bool {
        let Some(shapes) = self.ensure_shapes() else {
            return false;
        };
        let Some(sh) = shapes.call_disp(
            dispid::SHAPES_ADD_MEDIA_OBJECT,
            &[
                Variant::from_str(file),
                Variant::from_f32(left as f32),
                Variant::from_f32(top as f32),
                Variant::from_f32(width as f32),
                Variant::from_f32(height as f32),
            ],
        ) else {
            return false;
        };
        self.shape = Some(sh);
        true
    }

    #[allow(clippy::too_many_arguments)]
    pub fn add_picture(
        &mut self,
        file: &str,
        link: bool,
        save: bool,
        left: i32,
        top: i32,
        width: i32,
        height: i32,
    ) -> bool {
        let Some(shapes) = self.ensure_shapes() else {
            return false;
        };
        let Some(sh) = shapes.call_disp(
            dispid::SHAPES_ADD_PICTURE,
            &[
                Variant::from_str(file),
                Variant::from_tristate(link),
                Variant::from_tristate(save),
                Variant::from_f32(left as f32),
                Variant::from_f32(top as f32),
                Variant::from_f32(width as f32),
                Variant::from_f32(height as f32),
            ],
        ) else {
            return false;
        };
        self.shape = Some(sh);
        true
    }

    pub fn add_shape(
        &mut self,
        shape_type: i32,
        left: i32,
        top: i32,
        width: i32,
        height: i32,
    ) -> bool {
        let Some(shapes) = self.ensure_shapes() else {
            return false;
        };
        let Some(sh) = shapes.call_disp(
            dispid::SHAPES_ADD_SHAPE,
            &[
                Variant::from_i32(shape_type),
                Variant::from_f32(left as f32),
                Variant::from_f32(top as f32),
                Variant::from_f32(width as f32),
                Variant::from_f32(height as f32),
            ],
        ) else {
            return false;
        };
        self.shape = Some(sh);
        true
    }

    #[allow(clippy::too_many_arguments)]
    pub fn add_text_effect(
        &mut self,
        preset: i32,
        text: &str,
        font_name: &str,
        font_size: i32,
        bold: bool,
        italic: bool,
        left: i32,
        top: i32,
    ) -> bool {
        let Some(shapes) = self.ensure_shapes() else {
            return false;
        };
        let Some(sh) = shapes.call_disp(
            dispid::SHAPES_ADD_TEXT_EFFECT,
            &[
                Variant::from_i32(preset),
                Variant::from_str(text),
                Variant::from_str(font_name),
                Variant::from_f32(font_size as f32),
                Variant::from_tristate(bold),
                Variant::from_tristate(italic),
                Variant::from_f32(left as f32),
                Variant::from_f32(top as f32),
            ],
        ) else {
            return false;
        };
        self.shape = Some(sh);
        true
    }

    #[allow(clippy::too_many_arguments)]
    pub fn add_textbox(
        &mut self,
        text: &str,
        orient: i32,
        left: i32,
        top: i32,
        width: i32,
        height: i32,
        auto_size: bool,
        margin_left: i32,
        margin_right: i32,
        margin_top: i32,
        margin_bottom: i32,
        word_wrap: bool,
        h_anchor: i32,
        v_anchor: i32,
    ) -> bool {
        let Some(shapes) = self.ensure_shapes() else {
            return false;
        };
        let Some(sh) = shapes.call_disp(
            dispid::SHAPES_ADD_TEXTBOX,
            &[
                Variant::from_i32(orient),
                Variant::from_f32(left as f32),
                Variant::from_f32(top as f32),
                Variant::from_f32(width as f32),
                Variant::from_f32(height as f32),
            ],
        ) else {
            return false;
        };
        let Some(tf) = sh.get_disp(dispid::SHAPE_TEXT_FRAME) else {
            self.shape = Some(sh);
            return false;
        };
        let Some(tr) = tf.get_disp(dispid::TF_TEXT_RANGE) else {
            self.shape = Some(sh);
            return false;
        };
        let _ = tr.put_prop(dispid::TR_TEXT, Variant::from_str(text));
        let _ = tf.put_prop(dispid::TF_AUTO_SIZE, Variant::from_i32(if auto_size { 1 } else { 0 }));
        let _ = tf.put_prop(dispid::TF_MARGIN_LEFT, Variant::from_f32(margin_left as f32));
        let _ = tf.put_prop(dispid::TF_MARGIN_RIGHT, Variant::from_f32(margin_right as f32));
        let _ = tf.put_prop(dispid::TF_MARGIN_TOP, Variant::from_f32(margin_top as f32));
        let _ = tf.put_prop(dispid::TF_MARGIN_BOTTOM, Variant::from_f32(margin_bottom as f32));
        let _ = tf.put_prop(dispid::TF_WORD_WRAP, Variant::from_tristate(word_wrap));
        let _ = tf.put_prop(dispid::TF_HORIZONTAL_ANCHOR, Variant::from_i32(h_anchor));
        let _ = tf.put_prop(dispid::TF_VERTICAL_ANCHOR, Variant::from_i32(v_anchor));
        self.shape = Some(sh);
        true
    }

    pub(super) fn prepare_slide_bg_fill(&mut self, display_master_shapes: bool) -> Option<ComDispatch> {
        let slide = self.ensure_slide()?;
        let slides = self.ensure_slides()?;
        let idx = slide.get_i32(dispid::SLIDE_INDEX);
        let sr = slides.call_disp(dispid::SLIDES_ITEM, &[Variant::from_i32(idx)])?;
        let _ = sr.put_prop(dispid::SLIDE_FOLLOW_MASTER_BG, Variant::from_tristate(false));
        let _ = sr.put_prop(
            dispid::SLIDE_DISPLAY_MASTER_SHAPES,
            Variant::from_tristate(display_master_shapes),
        );
        let bg = sr.get_disp(dispid::SLIDE_BACKGROUND)?;
        let fill = bg.get_disp(dispid::SHAPE_FILL)?;
        let _ = fill.put_prop(dispid::FILL_VISIBLE, Variant::from_tristate(true));
        let _ = fill.put_prop(dispid::FILL_TRANSPARENCY, Variant::from_f32(0.0));
        Some(fill)
    }

    pub fn add_solid_bkg(&mut self, color: i32, style: i32, variant: i32, degree: f32) -> bool {
        let Some(fill) = self.prepare_slide_bg_fill(false) else {
            return false;
        };
        let Some(fc) = fill.get_disp(dispid::FILL_FORE_COLOR) else {
            return false;
        };
        let _ = fc.put_prop(dispid::COLOR_RGB, Variant::from_i32(color));
        fill.call_method(
            dispid::FILL_ONE_COLOR_GRADIENT,
            &[
                Variant::from_i32(style),
                Variant::from_i32(variant),
                Variant::from_f32(degree),
            ],
        )
        .is_ok()
    }

    pub fn add_two_color_gradient_bkg(
        &mut self,
        style: i32,
        color1: i32,
        color2: i32,
        variant: i32,
    ) -> bool {
        let Some(fill) = self.prepare_slide_bg_fill(true) else {
            return false;
        };
        let Some(bc) = fill.get_disp(dispid::FILL_BACK_COLOR) else {
            return false;
        };
        let _ = bc.put_prop(dispid::COLOR_RGB, Variant::from_i32(color1));
        let Some(fc) = fill.get_disp(dispid::FILL_FORE_COLOR) else {
            return false;
        };
        let _ = fc.put_prop(dispid::COLOR_RGB, Variant::from_i32(color2));
        fill.call_method(
            dispid::FILL_TWO_COLOR_GRADIENT,
            &[Variant::from_i32(style), Variant::from_i32(variant)],
        )
        .is_ok()
    }

    pub fn add_preset_gradient_bkg(&mut self, style: i32, preset: i32, variant: i32) -> bool {
        let Some(fill) = self.prepare_slide_bg_fill(true) else {
            return false;
        };
        // PowerPoint FillFormat.PresetGradient(Style, Variant, PresetGradientType)
        fill.call_method(
            dispid::FILL_PRESET_GRADIENT,
            &[
                Variant::from_i32(style),
                Variant::from_i32(variant),
                Variant::from_i32(preset),
            ],
        )
        .is_ok()
    }

    pub fn add_patterned_bkg(&mut self, pattern: i32) -> bool {
        let Some(fill) = self.prepare_slide_bg_fill(true) else {
            return false;
        };
        fill.call_method(dispid::FILL_PATTERNED, &[Variant::from_i32(pattern)])
            .is_ok()
    }

    pub fn add_preset_textured_bkg(&mut self, texture: i32) -> bool {
        let Some(fill) = self.prepare_slide_bg_fill(true) else {
            return false;
        };
        fill.call_method(dispid::FILL_PRESET_TEXTURED, &[Variant::from_i32(texture)])
            .is_ok()
    }

    pub fn add_picture_bkg(&mut self, file: &str) -> bool {
        let Some(fill) = self.prepare_slide_bg_fill(true) else {
            return false;
        };
        fill.call_method(dispid::FILL_USER_PICTURE, &[Variant::from_str(file)])
            .is_ok()
    }

    pub(super) fn current_shape_text_range(&mut self) -> Option<ComDispatch> {
        let sh = self.ensure_shape()?;
        let tf = sh.get_disp(dispid::SHAPE_TEXT_FRAME)?;
        tf.get_disp(dispid::TF_TEXT_RANGE)
    }

    pub(super) fn active_doc_window(&self) -> Option<ComDispatch> {
        let pres_col = self.presentations.as_ref()?;
        let app = pres_col.get_disp(dispid::PRES_COL_APPLICATION)?;
        app.get_disp(dispid::APP_ACTIVE_WINDOW)
    }
}
