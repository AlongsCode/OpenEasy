//! 「PPT文稿」组件 65 项属性读写实现。

use edk::abi::*;

use crate::com::Variant;

use super::dispid;
use super::presentations::PptPresentationsState;
use super::window::{read_prop_text, store_prop_text, tristate_to_ebool};

impl PptPresentationsState {
    pub unsafe fn set_property(&mut self, idx: i32, val: *const UnitPropertyValue) -> Bool {
        if val.is_null() {
            return 0;
        }
        let v = &*val;
        match idx {
            0 | 9 | 24 | 31 | 42 | 59 => {} // 只读/分组线/保留
            1 => {
                if let Some(slides) = self.ensure_slides() {
                    if let Some(s) = slides.call_disp(dispid::SLIDES_ITEM, &[Variant::from_i32(v.int_val)]) {
                        self.slide = Some(s);
                        self.shapes = None;
                        self.shape = None;
                    }
                }
            }
            2 => {
                if let (Some(slide), Some(slides)) = (self.ensure_slide(), self.ensure_slides()) {
                    let s_idx = slide.get_i32(dispid::SLIDE_INDEX);
                    if let Some(sr) = slides.call_disp(dispid::SLIDES_ITEM, &[Variant::from_i32(s_idx)]) {
                        if let Some(tr) = sr.get_disp(dispid::SLIDE_TRANSITION) {
                            let _ = tr.put_prop(dispid::TRANS_HIDDEN, Variant::from_tristate(v.bool_val != 0));
                        }
                    }
                }
            }
            3 => {
                if let Some(slide) = self.ensure_slide() {
                    let _ = slide.put_prop(dispid::SLIDE_LAYOUT, Variant::from_i32(v.int_val));
                }
            }
            4 => {
                if let Some(shapes) = self.ensure_shapes() {
                    if let Some(sh) = shapes.call_disp(dispid::SHAPES_ITEM, &[Variant::from_i32(v.int_val)]) {
                        self.shape = Some(sh);
                    }
                }
            }
            5 => {
                if let Some(w) = self.active_doc_window() {
                    let _ = w.put_prop(dispid::DOCWIN_BLACK_AND_WHITE, Variant::from_tristate(v.bool_val != 0));
                }
            }
            6 => {
                if let Some(w) = self.active_doc_window() {
                    let _ = w.put_prop(dispid::DOCWIN_VIEW_TYPE, Variant::from_i32(v.int_val));
                }
            }
            7 | 8 => {
                if let Some(tr) = self.current_shape_text_range() {
                    if let Some(pf) = tr.get_disp(dispid::TR_PARAGRAPH_FORMAT) {
                        let d = if idx == 7 { dispid::PARA_ALIGNMENT } else { dispid::PARA_BASELINE_ALIGNMENT };
                        let _ = pf.put_prop(d, Variant::from_i32(v.int_val));
                    }
                }
            }
            10..=23 => {
                if let Some(tr) = self.current_shape_text_range() {
                    if let Some(font) = tr.get_disp(dispid::TR_FONT) {
                        match idx {
                            10 => { let _ = font.put_prop(dispid::FONT_AUTO_ROTATE_NUMBERS, Variant::from_tristate(v.bool_val != 0)); }
                            11 => { let _ = font.put_prop(dispid::FONT_BASELINE_OFFSET, Variant::from_f32(v.int_val as f32)); }
                            12 => { let _ = font.put_prop(dispid::FONT_BOLD, Variant::from_tristate(v.bool_val != 0)); }
                            13 => {
                                if let Some(cf) = font.get_disp(dispid::FONT_COLOR) {
                                    let _ = cf.put_prop(dispid::COLOR_RGB, Variant::from_i32(v.int_val));
                                }
                            }
                            14 | 15 => {}
                            16 => { let _ = font.put_prop(dispid::FONT_EMBOSS, Variant::from_tristate(v.bool_val != 0)); }
                            17 => { let _ = font.put_prop(dispid::FONT_ITALIC, Variant::from_tristate(v.bool_val != 0)); }
                            18 => { let _ = font.put_prop(dispid::FONT_NAME, Variant::from_str(&read_prop_text(val))); }
                            19 => { let _ = font.put_prop(dispid::FONT_NAME_FAR_EAST, Variant::from_str(&read_prop_text(val))); }
                            20 => { let _ = font.put_prop(dispid::FONT_SIZE, Variant::from_f32(v.int_val as f32)); }
                            21 => { let _ = font.put_prop(dispid::FONT_SUBSCRIPT, Variant::from_tristate(v.bool_val != 0)); }
                            22 => { let _ = font.put_prop(dispid::FONT_SUPERSCRIPT, Variant::from_tristate(v.bool_val != 0)); }
                            23 => { let _ = font.put_prop(dispid::FONT_UNDERLINE, Variant::from_tristate(v.bool_val != 0)); }
                            _ => {}
                        }
                    }
                }
            }
            25..=30 => {
                if let Some(pre) = self.ensure_presentation() {
                    if let Some(ps) = pre.get_disp(dispid::PRES_PAGE_SETUP) {
                        match idx {
                            25 => { let _ = ps.put_prop(dispid::PAGE_FIRST_SLIDE_NUMBER, Variant::from_i32(v.int_val)); }
                            26 => { let _ = ps.put_prop(dispid::PAGE_NOTES_ORIENTATION, Variant::from_i32(v.int_val)); }
                            27 => { let _ = ps.put_prop(dispid::PAGE_SLIDE_ORIENTATION, Variant::from_i32(v.int_val)); }
                            28 => { let _ = ps.put_prop(dispid::PAGE_SLIDE_WIDTH, Variant::from_f32(v.double_val as f32)); }
                            29 => { let _ = ps.put_prop(dispid::PAGE_SLIDE_HEIGHT, Variant::from_f32(v.double_val as f32)); }
                            30 => { let _ = ps.put_prop(dispid::PAGE_SLIDE_SIZE, Variant::from_i32(v.int_val)); }
                            _ => {}
                        }
                    }
                }
            }
            32..=41 => {
                if let Some(slide) = self.ensure_slide() {
                    if let Some(tr) = slide.get_disp(dispid::SLIDE_TRANSITION) {
                        match idx {
                            32 => { let _ = tr.put_prop(dispid::TRANS_ADVANCE_ON_CLICK, Variant::from_tristate(v.bool_val != 0)); }
                            33 => { let _ = tr.put_prop(dispid::TRANS_ADVANCE_ON_TIME, Variant::from_tristate(v.bool_val != 0)); }
                            34 => { let _ = tr.put_prop(dispid::TRANS_ADVANCE_TIME, Variant::from_f32(v.int_val as f32)); }
                            35 => { let _ = tr.put_prop(dispid::TRANS_ENTRY_EFFECT, Variant::from_i32(v.int_val)); }
                            36 => { let _ = tr.put_prop(dispid::TRANS_HIDDEN, Variant::from_tristate(v.bool_val != 0)); }
                            37 => { let _ = tr.put_prop(dispid::TRANS_SPEED, Variant::from_i32(v.int_val)); }
                            38 => { let _ = tr.put_prop(dispid::TRANS_LOOP_SOUND, Variant::from_tristate(v.bool_val != 0)); }
                            39 => {
                                if let Some(se) = tr.get_disp(dispid::TRANS_SOUND_EFFECT) {
                                    let _ = se.put_prop(dispid::SOUND_TYPE, Variant::from_i32(v.int_val));
                                }
                            }
                            40 => {
                                if let Some(se) = tr.get_disp(dispid::TRANS_SOUND_EFFECT) {
                                    let _ = se.put_prop(dispid::SOUND_NAME, Variant::from_str(&read_prop_text(val)));
                                }
                            }
                            41 => {
                                if let Some(se) = tr.get_disp(dispid::TRANS_SOUND_EFFECT) {
                                    let _ = se.call_method(dispid::SOUND_IMPORT_FROM_FILE, &[Variant::from_str(&read_prop_text(val))]);
                                }
                            }
                            _ => {}
                        }
                    }
                }
            }
            43..=64 => {
                if let Some(sh) = self.ensure_shape() {
                    if let Some(ani) = sh.get_disp(dispid::SHAPE_ANIMATION_SETTINGS) {
                        match idx {
                            43 => { let _ = ani.put_prop(dispid::ANI_ADVANCE_MODE, Variant::from_i32(v.int_val)); }
                            44 => { let _ = ani.put_prop(dispid::ANI_ADVANCE_TIME, Variant::from_f32(v.int_val as f32)); }
                            45 => { let _ = ani.put_prop(dispid::ANI_AFTER_EFFECT, Variant::from_i32(v.int_val)); }
                            46 => { let _ = ani.put_prop(dispid::ANI_ANIMATE, Variant::from_tristate(v.bool_val != 0)); }
                            47 => { let _ = ani.put_prop(dispid::ANI_ANIMATE_BACKGROUND, Variant::from_tristate(v.bool_val != 0)); }
                            48 => { let _ = ani.put_prop(dispid::ANI_ANIMATE_TEXT_REVERSE, Variant::from_tristate(v.bool_val != 0)); }
                            49 => { let _ = ani.put_prop(dispid::ANI_ORDER, Variant::from_i32(v.int_val)); }
                            50 => { let _ = ani.put_prop(dispid::ANI_CHART_UNIT_EFFECT, Variant::from_i32(v.int_val)); }
                            51 => {
                                if let Some(cf) = ani.get_disp(dispid::ANI_DIM_COLOR) {
                                    let _ = cf.put_prop(dispid::COLOR_RGB, Variant::from_i32(v.int_val));
                                }
                            }
                            52 => { let _ = ani.put_prop(dispid::ANI_ENTRY_EFFECT, Variant::from_i32(v.int_val)); }
                            53..=58 => {
                                if let Some(ps) = ani.get_disp(dispid::ANI_PLAY_SETTINGS) {
                                    match idx {
                                        53 => { let _ = ps.put_prop(dispid::PLAYSET_HIDE_NOT_PLAYING, Variant::from_tristate(v.bool_val != 0)); }
                                        54 => { let _ = ps.put_prop(dispid::PLAYSET_LOOP_UNTIL_STOPPED, Variant::from_tristate(v.bool_val != 0)); }
                                        55 => { let _ = ps.put_prop(dispid::PLAYSET_PAUSE_ANIMATION, Variant::from_tristate(v.bool_val != 0)); }
                                        56 => { let _ = ps.put_prop(dispid::PLAYSET_PLAY_ON_ENTRY, Variant::from_tristate(v.bool_val != 0)); }
                                        57 => { let _ = ps.put_prop(dispid::PLAYSET_REWIND_MOVIE, Variant::from_tristate(v.bool_val != 0)); }
                                        58 => { let _ = ps.put_prop(dispid::PLAYSET_STOP_AFTER_SLIDES, Variant::from_i32(v.int_val)); }
                                        _ => {}
                                    }
                                }
                            }
                            60 => {
                                if let Some(se) = ani.get_disp(dispid::ANI_SOUND_EFFECT) {
                                    let _ = se.put_prop(dispid::SOUND_TYPE, Variant::from_i32(v.int_val));
                                }
                            }
                            61 => {
                                if let Some(se) = ani.get_disp(dispid::ANI_SOUND_EFFECT) {
                                    let _ = se.put_prop(dispid::SOUND_NAME, Variant::from_str(&read_prop_text(val)));
                                }
                            }
                            62 => {
                                if let Some(se) = ani.get_disp(dispid::ANI_SOUND_EFFECT) {
                                    let _ = se.call_method(dispid::SOUND_IMPORT_FROM_FILE, &[Variant::from_str(&read_prop_text(val))]);
                                }
                            }
                            63 => { let _ = ani.put_prop(dispid::ANI_TEXT_LEVEL_EFFECT, Variant::from_i32(v.int_val)); }
                            64 => { let _ = ani.put_prop(dispid::ANI_TEXT_UNIT_EFFECT, Variant::from_i32(v.int_val)); }
                            _ => {}
                        }
                    }
                }
            }
            _ => {}
        }
        0
    }

    pub unsafe fn get_property(&mut self, idx: i32, val: *mut UnitPropertyValue) -> Bool {
        if val.is_null() {
            return 0;
        }
        *val = UnitPropertyValue::zeroed();
        match idx {
            0 => {
                if let Some(slides) = self.ensure_slides() {
                    (*val).int_val = slides.get_i32(dispid::SLIDES_COUNT);
                }
            }
            1 => {
                if let Some(slide) = self.ensure_slide() {
                    (*val).int_val = slide.get_i32(dispid::SLIDE_INDEX);
                }
            }
            2 => {
                if let (Some(slide), Some(slides)) = (self.ensure_slide(), self.ensure_slides()) {
                    let s_idx = slide.get_i32(dispid::SLIDE_INDEX);
                    if let Some(sr) = slides.call_disp(dispid::SLIDES_ITEM, &[Variant::from_i32(s_idx)]) {
                        if let Some(tr) = sr.get_disp(dispid::SLIDE_TRANSITION) {
                            (*val).bool_val = tristate_to_ebool(tr.get_i32(dispid::TRANS_HIDDEN));
                        }
                    }
                }
            }
            3 => {
                if let Some(slide) = self.ensure_slide() {
                    (*val).int_val = slide.get_i32(dispid::SLIDE_LAYOUT);
                }
            }
            4 | 9 | 24 | 31 | 42 | 59 => {}
            5 => {
                if let Some(w) = self.active_doc_window() {
                    (*val).bool_val = tristate_to_ebool(w.get_i32(dispid::DOCWIN_BLACK_AND_WHITE));
                }
            }
            6 => {
                if let Some(w) = self.active_doc_window() {
                    (*val).int_val = w.get_i32(dispid::DOCWIN_VIEW_TYPE);
                }
            }
            7 | 8 => {
                if let Some(tr) = self.current_shape_text_range() {
                    if let Some(pf) = tr.get_disp(dispid::TR_PARAGRAPH_FORMAT) {
                        let d = if idx == 7 { dispid::PARA_ALIGNMENT } else { dispid::PARA_BASELINE_ALIGNMENT };
                        (*val).int_val = pf.get_i32(d);
                    }
                }
            }
            10..=23 => {
                let font = self
                    .current_shape_text_range()
                    .and_then(|tr| tr.get_disp(dispid::TR_FONT));
                match idx {
                    18 => {
                        let s = font.map(|f| f.get_string(dispid::FONT_NAME)).unwrap_or_default();
                        (*val).text = store_prop_text(&s);
                    }
                    19 => {
                        let s = font.map(|f| f.get_string(dispid::FONT_NAME_FAR_EAST)).unwrap_or_default();
                        (*val).text = store_prop_text(&s);
                    }
                    _ => {
                        if let Some(font) = font {
                            match idx {
                                10 => (*val).bool_val = tristate_to_ebool(font.get_i32(dispid::FONT_AUTO_ROTATE_NUMBERS)),
                                11 => (*val).int_val = font.get_f32(dispid::FONT_BASELINE_OFFSET) as i32,
                                12 => (*val).bool_val = tristate_to_ebool(font.get_i32(dispid::FONT_BOLD)),
                                13 => {
                                    if let Some(cf) = font.get_disp(dispid::FONT_COLOR) {
                                        (*val).int_val = cf.get_i32(dispid::COLOR_RGB);
                                    }
                                }
                                14 => (*val).bool_val = tristate_to_ebool(font.get_i32(dispid::FONT_EMBEDDABLE)),
                                15 => (*val).bool_val = tristate_to_ebool(font.get_i32(dispid::FONT_EMBEDDED)),
                                16 => (*val).bool_val = tristate_to_ebool(font.get_i32(dispid::FONT_EMBOSS)),
                                17 => (*val).bool_val = tristate_to_ebool(font.get_i32(dispid::FONT_ITALIC)),
                                20 => (*val).int_val = font.get_f32(dispid::FONT_SIZE) as i32,
                                21 => (*val).bool_val = tristate_to_ebool(font.get_i32(dispid::FONT_SUBSCRIPT)),
                                22 => (*val).bool_val = tristate_to_ebool(font.get_i32(dispid::FONT_SUPERSCRIPT)),
                                23 => (*val).bool_val = tristate_to_ebool(font.get_i32(dispid::FONT_UNDERLINE)),
                                _ => {}
                            }
                        }
                    }
                }
            }
            25..=30 => {
                if let Some(pre) = self.ensure_presentation() {
                    if let Some(ps) = pre.get_disp(dispid::PRES_PAGE_SETUP) {
                        match idx {
                            25 => (*val).int_val = ps.get_i32(dispid::PAGE_FIRST_SLIDE_NUMBER),
                            26 => (*val).int_val = ps.get_i32(dispid::PAGE_NOTES_ORIENTATION),
                            27 => (*val).int_val = ps.get_i32(dispid::PAGE_SLIDE_ORIENTATION),
                            28 => (*val).double_val = ps.get_f64(dispid::PAGE_SLIDE_WIDTH),
                            29 => (*val).double_val = ps.get_f64(dispid::PAGE_SLIDE_HEIGHT),
                            30 => (*val).int_val = ps.get_i32(dispid::PAGE_SLIDE_SIZE),
                            _ => {}
                        }
                    }
                }
            }
            32..=41 => {
                let tr = self
                    .ensure_slide()
                    .and_then(|s| s.get_disp(dispid::SLIDE_TRANSITION));
                match idx {
                    40 => {
                        let s = tr
                            .and_then(|t| t.get_disp(dispid::TRANS_SOUND_EFFECT))
                            .map(|se| se.get_string(dispid::SOUND_NAME))
                            .unwrap_or_default();
                        (*val).text = store_prop_text(&s);
                    }
                    41 => (*val).text = store_prop_text(""),
                    _ => {
                        if let Some(tr) = tr {
                            match idx {
                                32 => (*val).bool_val = tristate_to_ebool(tr.get_i32(dispid::TRANS_ADVANCE_ON_CLICK)),
                                33 => (*val).bool_val = tristate_to_ebool(tr.get_i32(dispid::TRANS_ADVANCE_ON_TIME)),
                                34 => (*val).int_val = tr.get_f32(dispid::TRANS_ADVANCE_TIME) as i32,
                                35 => (*val).int_val = tr.get_i32(dispid::TRANS_ENTRY_EFFECT),
                                36 => (*val).bool_val = tristate_to_ebool(tr.get_i32(dispid::TRANS_HIDDEN)),
                                37 => (*val).int_val = tr.get_i32(dispid::TRANS_SPEED),
                                38 => (*val).bool_val = tristate_to_ebool(tr.get_i32(dispid::TRANS_LOOP_SOUND)),
                                39 => {
                                    if let Some(se) = tr.get_disp(dispid::TRANS_SOUND_EFFECT) {
                                        (*val).int_val = se.get_i32(dispid::SOUND_TYPE);
                                    }
                                }
                                _ => {}
                            }
                        }
                    }
                }
            }
            43..=64 => {
                let ani = self
                    .ensure_shape()
                    .and_then(|sh| sh.get_disp(dispid::SHAPE_ANIMATION_SETTINGS));
                match idx {
                    61 => {
                        let s = ani
                            .and_then(|a| a.get_disp(dispid::ANI_SOUND_EFFECT))
                            .map(|se| se.get_string(dispid::SOUND_NAME))
                            .unwrap_or_default();
                        (*val).text = store_prop_text(&s);
                    }
                    62 => (*val).text = store_prop_text(""),
                    _ => {
                        if let Some(ani) = ani {
                            match idx {
                                43 => (*val).int_val = ani.get_i32(dispid::ANI_ADVANCE_MODE),
                                44 => (*val).int_val = ani.get_f32(dispid::ANI_ADVANCE_TIME) as i32,
                                45 => (*val).int_val = ani.get_i32(dispid::ANI_AFTER_EFFECT),
                                46 => (*val).bool_val = tristate_to_ebool(ani.get_i32(dispid::ANI_ANIMATE)),
                                47 => (*val).bool_val = tristate_to_ebool(ani.get_i32(dispid::ANI_ANIMATE_BACKGROUND)),
                                48 => (*val).bool_val = tristate_to_ebool(ani.get_i32(dispid::ANI_ANIMATE_TEXT_REVERSE)),
                                49 => (*val).int_val = ani.get_i32(dispid::ANI_ORDER),
                                50 => (*val).int_val = ani.get_i32(dispid::ANI_CHART_UNIT_EFFECT),
                                51 => {
                                    if let Some(cf) = ani.get_disp(dispid::ANI_DIM_COLOR) {
                                        (*val).int_val = cf.get_i32(dispid::COLOR_RGB);
                                    }
                                }
                                52 => (*val).int_val = ani.get_i32(dispid::ANI_ENTRY_EFFECT),
                                53..=58 => {
                                    if let Some(ps) = ani.get_disp(dispid::ANI_PLAY_SETTINGS) {
                                        match idx {
                                            53 => (*val).bool_val = tristate_to_ebool(ps.get_i32(dispid::PLAYSET_HIDE_NOT_PLAYING)),
                                            54 => (*val).bool_val = tristate_to_ebool(ps.get_i32(dispid::PLAYSET_LOOP_UNTIL_STOPPED)),
                                            55 => (*val).bool_val = tristate_to_ebool(ps.get_i32(dispid::PLAYSET_PAUSE_ANIMATION)),
                                            56 => (*val).bool_val = tristate_to_ebool(ps.get_i32(dispid::PLAYSET_PLAY_ON_ENTRY)),
                                            57 => (*val).bool_val = tristate_to_ebool(ps.get_i32(dispid::PLAYSET_REWIND_MOVIE)),
                                            58 => (*val).int_val = ps.get_i32(dispid::PLAYSET_STOP_AFTER_SLIDES),
                                            _ => {}
                                        }
                                    }
                                }
                                60 => {
                                    if let Some(se) = ani.get_disp(dispid::ANI_SOUND_EFFECT) {
                                        (*val).int_val = se.get_i32(dispid::SOUND_TYPE);
                                    }
                                }
                                63 => (*val).int_val = ani.get_i32(dispid::ANI_TEXT_LEVEL_EFFECT),
                                64 => (*val).int_val = ani.get_i32(dispid::ANI_TEXT_UNIT_EFFECT),
                                _ => {}
                            }
                        }
                    }
                }
            }
            _ => return 0,
        }
        1
    }
}
