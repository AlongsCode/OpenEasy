//! 「Word程序」组件运行时状态与属性读写。

use edk::abi::*;

use crate::com::{ComDispatch, Variant, WordEventSubscription, WordEventTarget};

use super::dispid;
use super::window::{read_prop_text, store_prop_text};
use super::WORD_PROG_IDS;

pub struct WordAppState {
    pub form_id: Dword,
    pub unit_id: Dword,
    pub hwnd: Handle,
    pub app: Option<ComDispatch>,
    pub event_sub: Option<WordEventSubscription>,
}

impl WordAppState {
    pub fn new(form_id: Dword, unit_id: Dword, hwnd: Handle) -> Self {
        Self {
            form_id,
            unit_id,
            hwnd,
            app: None,
            event_sub: None,
        }
    }

    pub fn clear(&mut self) {
        self.event_sub = None;
        self.app = None;
    }

    pub fn attach_dispatch(&mut self, disp: ComDispatch) -> Result<(), String> {
        self.clear();
        let target = WordEventTarget {
            form_id: self.form_id,
            unit_id: self.unit_id,
            hwnd: self.hwnd,
        };
        self.event_sub = WordEventSubscription::attach(&disp, target);
        self.app = Some(disp);
        Ok(())
    }

    pub fn create(&mut self) -> Result<(), String> {
        self.clear();
        let disp = ComDispatch::create_from_progids(WORD_PROG_IDS).map_err(|(_, msg)| msg)?;
        self.attach_dispatch(disp)
    }

    pub fn quit(&self) {
        if let Some(app) = &self.app {
            let _ = app.call_method(
                dispid::APP_QUIT,
                &[Variant::missing(), Variant::missing(), Variant::missing()],
            );
        }
    }

    pub fn activate(&self) {
        if let Some(app) = &self.app {
            let _ = app.call_method(dispid::APP_ACTIVATE, &[]);
        }
    }

    pub unsafe fn set_property(&mut self, idx: i32, val: *const UnitPropertyValue) -> Bool {
        if val.is_null() {
            return 0;
        }
        let Some(app) = &self.app else {
            return 0;
        };
        let v = &*val;
        match idx {
            0 => {
                let _ = app.put_prop(dispid::APP_LEFT, Variant::from_i32(v.int_val));
            }
            1 => {
                let _ = app.put_prop(dispid::APP_TOP, Variant::from_i32(v.int_val));
            }
            2 => {
                let _ = app.put_prop(dispid::APP_WIDTH, Variant::from_i32(v.int_val));
            }
            3 => {
                let _ = app.put_prop(dispid::APP_HEIGHT, Variant::from_i32(v.int_val));
            }
            4 => {
                let s = read_prop_text(val);
                let _ = app.put_prop(dispid::APP_CAPTION, Variant::from_str(&s));
            }
            5 => {
                let _ = app.put_prop(dispid::APP_WINDOW_STATE, Variant::from_i32(v.int_val));
            }
            6 => {
                let _ = app.put_prop(dispid::APP_VISIBLE, Variant::from_bool(v.bool_val != 0));
            }
            7 => {} // 版本（只读）
            8 => {
                let s = read_prop_text(val);
                let _ = app.put_prop(dispid::APP_ACTIVE_PRINTER, Variant::from_str(&s));
            }
            9 => {
                if let Some(win) = app.get_disp(dispid::APP_ACTIVE_WINDOW) {
                    if let Some(view) = win.get_disp(dispid::WINDOW_VIEW) {
                        let _ = view.put_prop(
                            dispid::VIEW_FULL_SCREEN,
                            Variant::from_bool(v.bool_val != 0),
                        );
                    }
                }
            }
            10 => {
                if let Some(win) = app.get_disp(dispid::APP_ACTIVE_WINDOW) {
                    if let Some(pane) = win.get_disp(dispid::WINDOW_ACTIVE_PANE) {
                        if let Some(view) = pane.get_disp(dispid::PANE_VIEW) {
                            if let Some(zoom) = view.get_disp(dispid::VIEW_ZOOM) {
                                let _ = zoom
                                    .put_prop(dispid::ZOOM_PERCENTAGE, Variant::from_i32(v.int_val));
                            }
                        }
                    }
                }
            }
            11 => {
                if let Some(opts) = app.get_disp(dispid::APP_OPTIONS) {
                    let _ = opts.put_prop(
                        dispid::OPTIONS_DISPLAY_GRID_LINES,
                        Variant::from_bool(v.bool_val != 0),
                    );
                }
            }
            12 => {} // 是否已创建（只读）
            _ => {}
        }
        0
    }

    pub unsafe fn get_property(&self, idx: i32, val: *mut UnitPropertyValue) -> Bool {
        if val.is_null() {
            return 0;
        }
        *val = UnitPropertyValue::zeroed();
        if idx == 12 {
            (*val).bool_val = if self.app.is_some() { 1 } else { 0 };
            return 1;
        }
        let Some(app) = &self.app else {
            return match idx {
                4 | 7 | 8 => {
                    (*val).text = store_prop_text("");
                    1
                }
                0..=11 => 1,
                _ => 0,
            };
        };
        match idx {
            0 => (*val).int_val = app.get_i32(dispid::APP_LEFT),
            1 => (*val).int_val = app.get_i32(dispid::APP_TOP),
            2 => (*val).int_val = app.get_i32(dispid::APP_WIDTH),
            3 => (*val).int_val = app.get_i32(dispid::APP_HEIGHT),
            4 => (*val).text = store_prop_text(&app.get_string(dispid::APP_CAPTION)),
            5 => (*val).int_val = app.get_i32(dispid::APP_WINDOW_STATE),
            6 => (*val).bool_val = if app.get_bool(dispid::APP_VISIBLE) { 1 } else { 0 },
            7 => (*val).text = store_prop_text(&app.get_string(dispid::APP_VERSION)),
            8 => (*val).text = store_prop_text(&app.get_string(dispid::APP_ACTIVE_PRINTER)),
            9 => {
                if let Some(win) = app.get_disp(dispid::APP_ACTIVE_WINDOW) {
                    if let Some(view) = win.get_disp(dispid::WINDOW_VIEW) {
                        (*val).bool_val = if view.get_bool(dispid::VIEW_FULL_SCREEN) {
                            1
                        } else {
                            0
                        };
                    }
                }
            }
            10 => {
                if let Some(win) = app.get_disp(dispid::APP_ACTIVE_WINDOW) {
                    if let Some(pane) = win.get_disp(dispid::WINDOW_ACTIVE_PANE) {
                        if let Some(view) = pane.get_disp(dispid::PANE_VIEW) {
                            if let Some(zoom) = view.get_disp(dispid::VIEW_ZOOM) {
                                (*val).int_val = zoom.get_i32(dispid::ZOOM_PERCENTAGE);
                            }
                        }
                    }
                }
            }
            11 => {
                if let Some(opts) = app.get_disp(dispid::APP_OPTIONS) {
                    (*val).bool_val = if opts.get_bool(dispid::OPTIONS_DISPLAY_GRID_LINES) {
                        1
                    } else {
                        0
                    };
                }
            }
            _ => return 0,
        }
        1
    }
}
