//! 「Excel工作簿」组件 30 项属性读写实现。

use edk::abi::*;

use crate::com::Variant;

use super::dispid;
use super::window::{read_prop_text, store_prop_text};
use super::workbook::ExcelWorkbookState;

impl ExcelWorkbookState {
    pub unsafe fn set_property(&mut self, idx: i32, val: *const UnitPropertyValue) -> Bool {
        if val.is_null() {
            return 0;
        }
        let v = &*val;
        match idx {
            0 => {
                if let Some(r) = &self.range {
                    let s = read_prop_text(val);
                    let _ = r.put_prop(dispid::RANGE_VALUE, Variant::from_str(&s));
                }
            }
            1 => {
                if let Some(r) = &self.range {
                    let s = read_prop_text(val);
                    let _ = r.put_prop(dispid::RANGE_NUMBER_FORMAT_LOCAL, Variant::from_str(&s));
                }
            }
            2 => {
                if let Some(s) = &self.sheet {
                    let name = read_prop_text(val);
                    let _ = s.put_prop(dispid::SHEET_NAME, Variant::from_str(&name));
                }
            }
            3 => {
                if let Some(sheets) = &self.sheets {
                    self.sheet =
                        sheets.get_disp_args(dispid::SHEETS_ITEM, &[Variant::from_i32(v.int_val)]);
                }
            }
            4 => return 0, // 表格数量（只读）
            5 => {
                if let Some(s) = &self.sheet {
                    let path = read_prop_text(val);
                    let _ = s.call_method(
                        dispid::SHEET_SET_BACKGROUND_PICTURE,
                        &[Variant::from_str(&path)],
                    );
                }
            }
            6 => {
                if let Some(s) = &self.sheet {
                    let _ = s.put_prop(
                        dispid::SHEET_STANDARD_WIDTH,
                        Variant::from_f64(v.double_val),
                    );
                }
            }
            7 => {} // 默认高度（Excel 中 StandardHeight 为只读）
            8 => {
                self.range_first = read_prop_text(val);
            }
            9 => {
                self.range_last = read_prop_text(val);
                if let Some(sheet) = &self.sheet {
                    let c1 = if self.range_first.is_empty() {
                        &self.range_last
                    } else {
                        &self.range_first
                    };
                    self.range = sheet.get_disp_args(
                        dispid::SHEET_RANGE,
                        &[Variant::from_str(c1), Variant::from_str(&self.range_last)],
                    );
                }
            }
            10 => {
                if let Some(r) = &self.range {
                    let _ = r.put_prop(
                        dispid::RANGE_ADD_INDENT,
                        Variant::from_bool(v.bool_val != 0),
                    );
                }
            }
            11 => {
                if let Some(r) = &self.range {
                    let _ = r.put_prop(dispid::RANGE_INDENT_LEVEL, Variant::from_i32(v.int_val));
                }
            }
            12 => {
                if let Some(r) = &self.range {
                    let _ = r.put_prop(dispid::RANGE_H_ALIGN, Variant::from_i32(v.int_val));
                }
            }
            13 => {
                if let Some(r) = &self.range {
                    let _ = r.put_prop(dispid::RANGE_V_ALIGN, Variant::from_i32(v.int_val));
                }
            }
            14 => {
                if let Some(r) = &self.range {
                    let _ = r.put_prop(
                        dispid::RANGE_SHRINK_TO_FIT,
                        Variant::from_bool(v.bool_val != 0),
                    );
                }
            }
            15 => {
                if let Some(r) = &self.range {
                    let _ = r.put_prop(
                        dispid::RANGE_WRAP_TEXT,
                        Variant::from_bool(v.bool_val != 0),
                    );
                }
            }
            16 => {
                if let Some(r) = &self.range {
                    let _ = r.put_prop(dispid::RANGE_READING_ORDER, Variant::from_i32(v.int_val));
                }
            }
            17 => {
                if let Some(r) = &self.range {
                    let _ = r.put_prop(
                        dispid::RANGE_COLUMN_WIDTH,
                        Variant::from_f64(v.int_val as f64),
                    );
                }
            }
            18 => {
                if let Some(r) = &self.range {
                    let _ = r.put_prop(
                        dispid::RANGE_ROW_HEIGHT,
                        Variant::from_f64(v.int_val as f64),
                    );
                }
            }
            19 => return 0, // 字体分组线
            20..=29 => {
                if let Some(r) = &self.range {
                    if let Some(font) = r.get_disp(dispid::RANGE_FONT) {
                        match idx {
                            20 => {
                                let _ = font.put_prop(
                                    dispid::FONT_BOLD,
                                    Variant::from_bool(v.bool_val != 0),
                                );
                            }
                            21 => {
                                let _ = font
                                    .put_prop(dispid::FONT_COLOR, Variant::from_i32(v.int_val));
                            }
                            22 => {
                                let _ = font.put_prop(
                                    dispid::FONT_ITALIC,
                                    Variant::from_bool(v.bool_val != 0),
                                );
                            }
                            23 => {
                                let name = read_prop_text(val);
                                let _ =
                                    font.put_prop(dispid::FONT_NAME, Variant::from_str(&name));
                            }
                            24 => {
                                let _ = font.put_prop(
                                    dispid::FONT_SHADOW,
                                    Variant::from_bool(v.bool_val != 0),
                                );
                            }
                            25 => {
                                let _ = font
                                    .put_prop(dispid::FONT_SIZE, Variant::from_i32(v.int_val));
                            }
                            26 => {
                                let _ = font.put_prop(
                                    dispid::FONT_STRIKETHROUGH,
                                    Variant::from_bool(v.bool_val != 0),
                                );
                            }
                            27 => {
                                let _ = font.put_prop(
                                    dispid::FONT_SUBSCRIPT,
                                    Variant::from_bool(v.bool_val != 0),
                                );
                            }
                            28 => {
                                let _ = font.put_prop(
                                    dispid::FONT_SUPERSCRIPT,
                                    Variant::from_bool(v.bool_val != 0),
                                );
                            }
                            29 => {
                                let _ = font.put_prop(
                                    dispid::FONT_UNDERLINE,
                                    Variant::from_bool(v.bool_val != 0),
                                );
                            }
                            _ => {}
                        }
                    }
                }
            }
            _ => return 0,
        }
        0
    }

    pub unsafe fn get_property(&self, idx: i32, val: *mut UnitPropertyValue) -> Bool {
        if val.is_null() {
            return 0;
        }
        *val = UnitPropertyValue::zeroed();
        match idx {
            0 => {
                // 内容：优先按原版取首单元格 (range_first, range_first) 的值，未设置时默认回退到 self.range
                let text = if let Some(sheet) = &self.sheet {
                    if !self.range_first.is_empty() {
                        sheet
                            .get_disp_args(
                                dispid::SHEET_RANGE,
                                &[
                                    Variant::from_str(&self.range_first),
                                    Variant::from_str(&self.range_first),
                                ],
                            )
                            .map(|r| r.get_string(dispid::RANGE_VALUE))
                            .unwrap_or_default()
                    } else if let Some(r) = &self.range {
                        r.get_string(dispid::RANGE_VALUE)
                    } else {
                        String::new()
                    }
                } else {
                    String::new()
                };
                (*val).text = store_prop_text(&text);
            }
            1 => {
                let s = self
                    .range
                    .as_ref()
                    .map(|r| r.get_string(dispid::RANGE_NUMBER_FORMAT_LOCAL))
                    .unwrap_or_default();
                (*val).text = store_prop_text(&s);
            }
            2 => {
                let s = self
                    .sheet
                    .as_ref()
                    .map(|sh| sh.get_string(dispid::SHEET_NAME))
                    .unwrap_or_default();
                (*val).text = store_prop_text(&s);
            }
            3 => {
                if let Some(sh) = &self.sheet {
                    (*val).int_val = sh.get_i32(dispid::SHEET_INDEX);
                }
            }
            4 => {
                if let Some(sheets) = &self.sheets {
                    (*val).int_val = sheets.get_i32(dispid::SHEETS_COUNT);
                }
            }
            5 => return 0, // 背景图只写
            6 => {
                if let Some(sh) = &self.sheet {
                    (*val).double_val = sh.get_f64(dispid::SHEET_STANDARD_WIDTH);
                }
            }
            7 => {
                if let Some(sh) = &self.sheet {
                    (*val).double_val = sh.get_f64(dispid::SHEET_STANDARD_HEIGHT);
                }
            }
            8 => {
                let s = if self.range.is_some() {
                    self.range_first.as_str()
                } else {
                    ""
                };
                (*val).text = store_prop_text(s);
            }
            9 => {
                let s = if self.range.is_some() {
                    self.range_last.as_str()
                } else {
                    ""
                };
                (*val).text = store_prop_text(s);
            }
            10 => {
                if let Some(r) = &self.range {
                    (*val).bool_val = if r.get_bool(dispid::RANGE_ADD_INDENT) {
                        1
                    } else {
                        0
                    };
                }
            }
            11 => {
                if let Some(r) = &self.range {
                    (*val).int_val = r.get_i32(dispid::RANGE_INDENT_LEVEL);
                }
            }
            12 => {
                if let Some(r) = &self.range {
                    (*val).int_val = r.get_i32(dispid::RANGE_H_ALIGN);
                }
            }
            13 => {
                if let Some(r) = &self.range {
                    (*val).int_val = r.get_i32(dispid::RANGE_V_ALIGN);
                }
            }
            14 => {
                if let Some(r) = &self.range {
                    (*val).bool_val = if r.get_bool(dispid::RANGE_SHRINK_TO_FIT) {
                        1
                    } else {
                        0
                    };
                }
            }
            15 => {
                if let Some(r) = &self.range {
                    (*val).bool_val = if r.get_bool(dispid::RANGE_WRAP_TEXT) {
                        1
                    } else {
                        0
                    };
                }
            }
            16 => {
                if let Some(r) = &self.range {
                    (*val).int_val = r.get_i32(dispid::RANGE_READING_ORDER);
                }
            }
            17 => {
                if let Some(r) = &self.range {
                    (*val).int_val = r.get_f64(dispid::RANGE_COLUMN_WIDTH) as i32;
                }
            }
            18 => {
                if let Some(r) = &self.range {
                    (*val).int_val = r.get_f64(dispid::RANGE_ROW_HEIGHT) as i32;
                }
            }
            19 => return 0, // 字体分组线
            20..=29 => {
                if let Some(font) = self
                    .range
                    .as_ref()
                    .and_then(|r| r.get_disp(dispid::RANGE_FONT))
                {
                    match idx {
                        20 => {
                            (*val).bool_val = if font.get_bool(dispid::FONT_BOLD) {
                                1
                            } else {
                                0
                            }
                        }
                        21 => (*val).int_val = font.get_i32(dispid::FONT_COLOR),
                        22 => {
                            (*val).bool_val = if font.get_bool(dispid::FONT_ITALIC) {
                                1
                            } else {
                                0
                            }
                        }
                        23 => (*val).text = store_prop_text(&font.get_string(dispid::FONT_NAME)),
                        24 => {
                            (*val).bool_val = if font.get_bool(dispid::FONT_SHADOW) {
                                1
                            } else {
                                0
                            }
                        }
                        25 => (*val).int_val = font.get_i32(dispid::FONT_SIZE),
                        26 => {
                            (*val).bool_val = if font.get_bool(dispid::FONT_STRIKETHROUGH) {
                                1
                            } else {
                                0
                            }
                        }
                        27 => {
                            (*val).bool_val = if font.get_bool(dispid::FONT_SUBSCRIPT) {
                                1
                            } else {
                                0
                            }
                        }
                        28 => {
                            (*val).bool_val = if font.get_bool(dispid::FONT_SUPERSCRIPT) {
                                1
                            } else {
                                0
                            }
                        }
                        29 => {
                            (*val).bool_val = if font.get_bool(dispid::FONT_UNDERLINE) {
                                1
                            } else {
                                0
                            }
                        }
                        _ => {}
                    }
                } else if idx == 23 {
                    (*val).text = store_prop_text("");
                }
            }
            _ => return 0,
        }
        1
    }
}
