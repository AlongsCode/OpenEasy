//! 「Word文档集」组件 57 项属性读写实现。

use edk::abi::*;

use crate::com::Variant;

use super::dispid;
use super::documents::WordDocumentsState;
use super::window::{read_prop_text, store_prop_text};

impl WordDocumentsState {
    pub unsafe fn set_property(&mut self, idx: i32, val: *const UnitPropertyValue) -> Bool {
        if val.is_null() {
            return 0;
        }
        let v = &*val;
        match idx {
            0 => {} // 文档数量（只读）
            1 => {
                if let Some(docs) = &self.documents {
                    if let Some(doc) = docs.call_disp(dispid::DOCS_ITEM, &[Variant::from_i32(v.int_val)]) {
                        self.document = Some(doc);
                        self.page_setup = None;
                    }
                }
            }
            2 => {
                if let Some(sel) = self.ensure_selection() {
                    let s = read_prop_text(val);
                    let _ = sel.put_prop(dispid::SEL_TEXT, Variant::from_str(&s));
                }
            }
            3 => {} // 内容总长度（只读）
            4 => {
                if let Some(sel) = self.ensure_selection() {
                    let _ = sel.put_prop(dispid::SEL_START, Variant::from_i32(v.int_val));
                }
            }
            5 => {
                if let Some(sel) = self.ensure_selection() {
                    let _ = sel.put_prop(dispid::SEL_END, Variant::from_i32(v.int_val));
                }
            }
            6 => {} // 字体分组线
            7..=31 => {
                if let Some(font) = self.ensure_font() {
                    match idx {
                        7 => { let _ = font.put_prop(dispid::FONT_ALL_CAPS, Variant::from_i32(v.int_val)); }
                        8 => { let _ = font.put_prop(dispid::FONT_ANIMATION, Variant::from_i32(v.int_val)); }
                        9 => { let _ = font.put_prop(dispid::FONT_BOLD, Variant::from_i32(v.int_val)); }
                        10 => { let _ = font.put_prop(dispid::FONT_COLOR, Variant::from_i32(v.int_val)); }
                        11 => { let _ = font.put_prop(dispid::FONT_DOUBLE_STRIKE_THROUGH, Variant::from_i32(v.int_val)); }
                        12 => { let _ = font.put_prop(dispid::FONT_EMPHASIS_MARK, Variant::from_i32(v.int_val)); }
                        13 => { let _ = font.put_prop(dispid::FONT_EMBOSS, Variant::from_i32(v.int_val)); }
                        14 => { let _ = font.put_prop(dispid::FONT_ENGRAVE, Variant::from_i32(v.int_val)); }
                        15 => { let _ = font.put_prop(dispid::FONT_HIDDEN, Variant::from_i32(v.int_val)); }
                        16 => { let _ = font.put_prop(dispid::FONT_ITALIC, Variant::from_i32(v.int_val)); }
                        17 => { let _ = font.put_prop(dispid::FONT_KERNING, Variant::from_f32(v.int_val as f32)); }
                        18 => {
                            let s = read_prop_text(val);
                            let _ = font.put_prop(dispid::FONT_NAME, Variant::from_str(&s));
                        }
                        19 => { let _ = font.put_prop(dispid::FONT_SIZE, Variant::from_f32(v.int_val as f32)); }
                        20 => {
                            let s = read_prop_text(val);
                            let _ = font.put_prop(dispid::FONT_NAME_FAR_EAST, Variant::from_str(&s));
                        }
                        21 => { let _ = font.put_prop(dispid::FONT_OUTLINE, Variant::from_i32(v.int_val)); }
                        22 => { let _ = font.put_prop(dispid::FONT_POSITION, Variant::from_i32(v.int_val)); }
                        23 => { let _ = font.put_prop(dispid::FONT_SCALING, Variant::from_i32(v.int_val)); }
                        24 => { let _ = font.put_prop(dispid::FONT_SHADOW, Variant::from_i32(v.int_val)); }
                        25 => { let _ = font.put_prop(dispid::FONT_SMALL_CAPS, Variant::from_i32(v.int_val)); }
                        26 => { let _ = font.put_prop(dispid::FONT_SPACING, Variant::from_f32(v.int_val as f32)); }
                        27 => { let _ = font.put_prop(dispid::FONT_STRIKE_THROUGH, Variant::from_i32(v.int_val)); }
                        28 => { let _ = font.put_prop(dispid::FONT_SUBSCRIPT, Variant::from_i32(v.int_val)); }
                        29 => { let _ = font.put_prop(dispid::FONT_SUPERSCRIPT, Variant::from_i32(v.int_val)); }
                        30 => { let _ = font.put_prop(dispid::FONT_UNDERLINE, Variant::from_i32(v.int_val)); }
                        31 => { let _ = font.put_prop(dispid::FONT_UNDERLINE_COLOR, Variant::from_i32(v.int_val)); }
                        _ => {}
                    }
                }
            }
            32 => {
                if let Some(sel) = self.ensure_selection() {
                    if let Some(pf) = sel.get_disp(dispid::SEL_PARAGRAPH_FORMAT) {
                        let _ = pf.put_prop(dispid::PARA_ALIGNMENT, Variant::from_i32(v.int_val));
                    }
                }
            }
            33 => {} // 页面设置分组线
            34..=56 => {
                if let Some(ps) = self.ensure_page_setup() {
                    match idx {
                        34 => { let _ = ps.put_prop(dispid::PAGE_BOTTOM_MARGIN, Variant::from_f32(v.int_val as f32)); }
                        35 => { let _ = ps.put_prop(dispid::PAGE_CHARS_LINE, Variant::from_f32(v.int_val as f32)); }
                        36 => { let _ = ps.put_prop(dispid::PAGE_FIRST_PAGE_TRAY, Variant::from_i32(v.int_val)); }
                        37 => { let _ = ps.put_prop(dispid::PAGE_OTHER_PAGES_TRAY, Variant::from_i32(v.int_val)); }
                        38 => { let _ = ps.put_prop(dispid::PAGE_FOOTER_DISTANCE, Variant::from_f32(v.int_val as f32)); }
                        39 => { let _ = ps.put_prop(dispid::PAGE_GUTTER, Variant::from_f32(v.int_val as f32)); }
                        40 => { let _ = ps.put_prop(dispid::PAGE_GUTTER_POS, Variant::from_i32(v.int_val)); }
                        41 => { let _ = ps.put_prop(dispid::PAGE_GUTTER_STYLE, Variant::from_i32(v.int_val)); }
                        42 => { let _ = ps.put_prop(dispid::PAGE_HEADER_DISTANCE, Variant::from_f32(v.int_val as f32)); }
                        43 => { let _ = ps.put_prop(dispid::PAGE_LAYOUT_MODE, Variant::from_i32(v.int_val)); }
                        44 => { let _ = ps.put_prop(dispid::PAGE_LEFT_MARGIN, Variant::from_f32(v.int_val as f32)); }
                        45 => { let _ = ps.put_prop(dispid::PAGE_RIGHT_MARGIN, Variant::from_f32(v.int_val as f32)); }
                        46 => { let _ = ps.put_prop(dispid::PAGE_TOP_MARGIN, Variant::from_f32(v.int_val as f32)); }
                        47 => { let _ = ps.put_prop(dispid::PAGE_LINES_PAGE, Variant::from_f32(v.int_val as f32)); }
                        48 => {
                            let _ = ps.put_prop(
                                dispid::PAGE_MIRROR_MARGINS,
                                Variant::from_i32(if v.bool_val != 0 { -1 } else { 0 }),
                            );
                        }
                        49 => { let _ = ps.put_prop(dispid::PAGE_ORIENTATION, Variant::from_i32(v.int_val)); }
                        50 => { let _ = ps.put_prop(dispid::PAGE_HEIGHT, Variant::from_f32(v.int_val as f32)); }
                        51 => { let _ = ps.put_prop(dispid::PAGE_WIDTH, Variant::from_f32(v.int_val as f32)); }
                        52 => { let _ = ps.put_prop(dispid::PAGE_PAPER_SIZE, Variant::from_i32(v.int_val)); }
                        53 => { let _ = ps.put_prop(dispid::PAGE_SECTION_DIRECTION, Variant::from_i32(v.int_val)); }
                        54 => { let _ = ps.put_prop(dispid::PAGE_SECTION_START, Variant::from_i32(v.int_val)); }
                        55 => {
                            let _ = ps.put_prop(
                                dispid::PAGE_TWO_PAGES_ON_ONE,
                                Variant::from_bool(v.bool_val != 0),
                            );
                        }
                        56 => { let _ = ps.put_prop(dispid::PAGE_VERTICAL_ALIGNMENT, Variant::from_i32(v.int_val)); }
                        _ => {}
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
                if let Some(docs) = &self.documents {
                    (*val).int_val = docs.get_i32(dispid::DOCS_COUNT);
                }
            }
            1 | 6 | 33 => {} // 文档索引（只写）、分组线
            2 => {
                let s = self
                    .ensure_selection()
                    .map(|sel| sel.get_string(dispid::SEL_TEXT))
                    .unwrap_or_default();
                (*val).text = store_prop_text(&s);
            }
            3 => {
                if let Some(sel) = self.ensure_selection() {
                    (*val).int_val = sel.get_i32(dispid::SEL_STORY_LENGTH);
                }
            }
            4 => {
                if let Some(sel) = self.ensure_selection() {
                    (*val).int_val = sel.get_i32(dispid::SEL_START);
                }
            }
            5 => {
                if let Some(sel) = self.ensure_selection() {
                    (*val).int_val = sel.get_i32(dispid::SEL_END);
                }
            }
            7..=31 => {
                let font = self.ensure_font();
                match idx {
                    18 => {
                        let s = font
                            .map(|f| f.get_string(dispid::FONT_NAME))
                            .unwrap_or_default();
                        (*val).text = store_prop_text(&s);
                    }
                    20 => {
                        let s = font
                            .map(|f| f.get_string(dispid::FONT_NAME_FAR_EAST))
                            .unwrap_or_default();
                        (*val).text = store_prop_text(&s);
                    }
                    _ => {
                        if let Some(font) = font {
                            (*val).int_val = match idx {
                                7 => font.get_i32(dispid::FONT_ALL_CAPS),
                                8 => font.get_i32(dispid::FONT_ANIMATION),
                                9 => font.get_i32(dispid::FONT_BOLD),
                                10 => font.get_i32(dispid::FONT_COLOR),
                                11 => font.get_i32(dispid::FONT_DOUBLE_STRIKE_THROUGH),
                                12 => font.get_i32(dispid::FONT_EMPHASIS_MARK),
                                13 => font.get_i32(dispid::FONT_EMBOSS),
                                14 => font.get_i32(dispid::FONT_ENGRAVE),
                                15 => font.get_i32(dispid::FONT_HIDDEN),
                                16 => font.get_i32(dispid::FONT_ITALIC),
                                17 => font.get_f32(dispid::FONT_KERNING) as i32,
                                19 => font.get_f32(dispid::FONT_SIZE) as i32,
                                21 => font.get_i32(dispid::FONT_OUTLINE),
                                22 => font.get_i32(dispid::FONT_POSITION),
                                23 => font.get_i32(dispid::FONT_SCALING),
                                24 => font.get_i32(dispid::FONT_SHADOW),
                                25 => font.get_i32(dispid::FONT_SMALL_CAPS),
                                26 => font.get_f32(dispid::FONT_SPACING) as i32,
                                27 => font.get_i32(dispid::FONT_STRIKE_THROUGH),
                                28 => font.get_i32(dispid::FONT_SUBSCRIPT),
                                29 => font.get_i32(dispid::FONT_SUPERSCRIPT),
                                30 => font.get_i32(dispid::FONT_UNDERLINE),
                                31 => font.get_i32(dispid::FONT_UNDERLINE_COLOR),
                                _ => 0,
                            };
                        }
                    }
                }
            }
            32 => {
                if let Some(sel) = self.ensure_selection() {
                    if let Some(pf) = sel.get_disp(dispid::SEL_PARAGRAPH_FORMAT) {
                        (*val).int_val = pf.get_i32(dispid::PARA_ALIGNMENT);
                    }
                }
            }
            34..=56 => {
                if let Some(ps) = self.ensure_page_setup() {
                    match idx {
                        48 => {
                            (*val).bool_val = if ps.get_i32(dispid::PAGE_MIRROR_MARGINS) != 0 {
                                1
                            } else {
                                0
                            };
                        }
                        55 => {
                            (*val).bool_val = if ps.get_bool(dispid::PAGE_TWO_PAGES_ON_ONE) {
                                1
                            } else {
                                0
                            };
                        }
                        _ => {
                            (*val).int_val = match idx {
                                34 => ps.get_f32(dispid::PAGE_BOTTOM_MARGIN) as i32,
                                35 => ps.get_f32(dispid::PAGE_CHARS_LINE) as i32,
                                36 => ps.get_i32(dispid::PAGE_FIRST_PAGE_TRAY),
                                37 => ps.get_i32(dispid::PAGE_OTHER_PAGES_TRAY),
                                38 => ps.get_f32(dispid::PAGE_FOOTER_DISTANCE) as i32,
                                39 => ps.get_f32(dispid::PAGE_GUTTER) as i32,
                                40 => ps.get_i32(dispid::PAGE_GUTTER_POS),
                                41 => ps.get_i32(dispid::PAGE_GUTTER_STYLE),
                                42 => ps.get_f32(dispid::PAGE_HEADER_DISTANCE) as i32,
                                43 => ps.get_i32(dispid::PAGE_LAYOUT_MODE),
                                44 => ps.get_f32(dispid::PAGE_LEFT_MARGIN) as i32,
                                45 => ps.get_f32(dispid::PAGE_RIGHT_MARGIN) as i32,
                                46 => ps.get_f32(dispid::PAGE_TOP_MARGIN) as i32,
                                47 => ps.get_f32(dispid::PAGE_LINES_PAGE) as i32,
                                49 => ps.get_i32(dispid::PAGE_ORIENTATION),
                                50 => ps.get_f32(dispid::PAGE_HEIGHT) as i32,
                                51 => ps.get_f32(dispid::PAGE_WIDTH) as i32,
                                52 => ps.get_i32(dispid::PAGE_PAPER_SIZE),
                                53 => ps.get_i32(dispid::PAGE_SECTION_DIRECTION),
                                54 => ps.get_i32(dispid::PAGE_SECTION_START),
                                56 => ps.get_i32(dispid::PAGE_VERTICAL_ALIGNMENT),
                                _ => 0,
                            };
                        }
                    }
                }
            }
            _ => return 0,
        }
        1
    }
}
