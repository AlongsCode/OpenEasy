//! 「PPT程序」组件运行时状态与属性读写。

use edk::abi::*;

use crate::com::{ComDispatch, PptEventSubscription, PptEventTarget, Variant};

use super::dispid;
use super::window::{read_prop_text, store_prop_text, tristate_to_ebool};
use super::PPT_PROG_IDS;

pub struct PptAppState {
    pub form_id: Dword,
    pub unit_id: Dword,
    pub hwnd: Handle,
    pub app: Option<ComDispatch>,
    pub event_sub: Option<PptEventSubscription>,
}

impl PptAppState {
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
        let target = PptEventTarget {
            form_id: self.form_id,
            unit_id: self.unit_id,
            hwnd: self.hwnd,
        };
        self.event_sub = PptEventSubscription::attach(&disp, target);
        self.app = Some(disp);
        Ok(())
    }

    pub fn create(&mut self) -> Result<(), String> {
        self.clear();
        let disp = ComDispatch::create_from_progids(PPT_PROG_IDS).map_err(|(_, msg)| msg)?;
        self.attach_dispatch(disp)
    }

    pub fn quit(&self) {
        if let Some(app) = &self.app {
            let _ = app.call_method(dispid::APP_QUIT, &[]);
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
            0 => { let _ = app.put_prop(dispid::APP_LEFT, Variant::from_f32(v.int_val as f32)); }
            1 => { let _ = app.put_prop(dispid::APP_TOP, Variant::from_f32(v.int_val as f32)); }
            2 => { let _ = app.put_prop(dispid::APP_WIDTH, Variant::from_f32(v.int_val as f32)); }
            3 => { let _ = app.put_prop(dispid::APP_HEIGHT, Variant::from_f32(v.int_val as f32)); }
            4 => {
                let s = read_prop_text(val);
                let _ = app.put_prop(dispid::APP_CAPTION, Variant::from_str(&s));
            }
            5 => { let _ = app.put_prop(dispid::APP_WINDOW_STATE, Variant::from_i32(v.int_val)); }
            6 => {
                let _ = app.put_prop(
                    dispid::APP_VISIBLE,
                    Variant::from_tristate(v.bool_val != 0),
                );
            }
            7 | 9 => {} // 版本 / 是否已创建（只读）
            8 => {
                if let Some(win) = app.get_disp(dispid::APP_ACTIVE_WINDOW) {
                    if let Some(view) = win.get_disp(dispid::DOCWIN_VIEW) {
                        let _ = view.put_prop(dispid::VIEW_ZOOM, Variant::from_i32(v.int_val));
                    }
                }
            }
            _ => {}
        }
        0
    }

    pub unsafe fn get_property(&self, idx: i32, val: *mut UnitPropertyValue) -> Bool {
        if val.is_null() {
            return 0;
        }
        *val = UnitPropertyValue::zeroed();
        if idx == 9 {
            (*val).int_val = if self.app.is_some() { 1 } else { 0 };
            return 1;
        }
        let Some(app) = &self.app else {
            return match idx {
                4 | 7 => {
                    (*val).text = store_prop_text("");
                    1
                }
                0..=8 => 1,
                _ => 0,
            };
        };
        match idx {
            0 => (*val).int_val = app.get_f32(dispid::APP_LEFT) as i32,
            1 => (*val).int_val = app.get_f32(dispid::APP_TOP) as i32,
            2 => (*val).int_val = app.get_f32(dispid::APP_WIDTH) as i32,
            3 => (*val).int_val = app.get_f32(dispid::APP_HEIGHT) as i32,
            4 => (*val).text = store_prop_text(&app.get_string(dispid::APP_CAPTION)),
            5 => (*val).int_val = app.get_i32(dispid::APP_WINDOW_STATE),
            6 => (*val).bool_val = tristate_to_ebool(app.get_i32(dispid::APP_VISIBLE)),
            7 => (*val).text = store_prop_text(&app.get_string(dispid::APP_VERSION)),
            8 => {
                if let Some(win) = app.get_disp(dispid::APP_ACTIVE_WINDOW) {
                    if let Some(view) = win.get_disp(dispid::DOCWIN_VIEW) {
                        (*val).int_val = view.get_i32(dispid::VIEW_ZOOM);
                    }
                }
            }
            _ => return 0,
        }
        1
    }
}
