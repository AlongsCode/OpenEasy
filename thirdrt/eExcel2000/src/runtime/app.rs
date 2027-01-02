//! 「Excel程序」组件运行时状态与属性读写。

use edk::abi::*;

use crate::com::{ComDispatch, ExcelEventSubscription, ExcelEventTarget, Variant};

use super::dispid;
use super::window::{read_prop_text, store_prop_text};
use super::EXCEL_PROG_IDS;

pub struct ExcelAppState {
    pub form_id: Dword,
    pub unit_id: Dword,
    pub hwnd: Handle,
    pub app: Option<ComDispatch>,
    pub event_sub: Option<ExcelEventSubscription>,
}

impl ExcelAppState {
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

    /// 供生产 `Create` 与单元测试（注入 Mock `IDispatch`）共用的挂载路径。
    pub fn attach_dispatch(&mut self, disp: ComDispatch) -> Result<(), String> {
        self.clear();
        let target = ExcelEventTarget {
            form_id: self.form_id,
            unit_id: self.unit_id,
            hwnd: self.hwnd,
        };
        // 若对象支持 IConnectionPointContainer + IID_EXCEL_APP_EVENTS 则订阅事件；
        // 对某些精简 WPS/自动化实例若不支持连接点，仍保持可用并继续返回成功。
        self.event_sub = ExcelEventSubscription::attach(&disp, target);
        self.app = Some(disp);
        Ok(())
    }

    pub fn create(&mut self) -> Result<(), String> {
        self.clear();
        let disp = ComDispatch::create_from_progids(EXCEL_PROG_IDS).map_err(|(_, msg)| msg)?;
        self.attach_dispatch(disp)
    }

    pub fn quit(&self) {
        if let Some(app) = &self.app {
            let _ = app.call_method(dispid::APP_QUIT, &[]);
        }
    }

    pub fn activate(&self) {
        if let Some(app) = &self.app {
            if let Some(win) = app.get_disp(dispid::APP_ACTIVE_WINDOW) {
                let _ = win.call_method(dispid::WINDOW_ACTIVATE, &[]);
            }
        }
    }

    pub fn send_keys(&self, keys: &str, wait: bool) {
        if let Some(app) = &self.app {
            let _ = app.call_method(
                dispid::APP_SEND_KEYS,
                &[Variant::from_str(keys), Variant::from_bool(wait)],
            );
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
                let _ = app.put_prop(dispid::APP_LEFT, Variant::from_f64(v.double_val));
            }
            1 => {
                let _ = app.put_prop(dispid::APP_TOP, Variant::from_f64(v.double_val));
            }
            2 => {
                let _ = app.put_prop(dispid::APP_WIDTH, Variant::from_f64(v.double_val));
            }
            3 => {
                let _ = app.put_prop(dispid::APP_HEIGHT, Variant::from_f64(v.double_val));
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
            7 => {
                let _ = app.put_prop(
                    dispid::APP_ENABLE_EVENTS,
                    Variant::from_bool(v.bool_val != 0),
                );
            }
            8 => {} // 版本（只读）
            9 => {
                let s = read_prop_text(val);
                let _ = app.put_prop(dispid::APP_ACTIVE_PRINTER, Variant::from_str(&s));
            }
            10 => {
                let _ = app.put_prop(
                    dispid::APP_DISPLAY_FULL_SCREEN,
                    Variant::from_bool(v.bool_val != 0),
                );
            }
            11 => {
                let s = read_prop_text(val);
                let _ = app.put_prop(dispid::APP_STANDARD_FONT, Variant::from_str(&s));
            }
            12 => {
                let _ = app.put_prop(
                    dispid::APP_STANDARD_FONT_SIZE,
                    Variant::from_f64(v.int_val as f64),
                );
            }
            13 => {
                if let Some(win) = app.get_disp(dispid::APP_ACTIVE_WINDOW) {
                    let _ = win.put_prop(dispid::WINDOW_ZOOM, Variant::from_i32(v.int_val));
                }
            }
            14 => {} // 是否已创建（只读）
            _ => {}
        }
        0 // 不需要重建窗口
    }

    pub unsafe fn get_property(&self, idx: i32, val: *mut UnitPropertyValue) -> Bool {
        if val.is_null() {
            return 0;
        }
        *val = UnitPropertyValue::zeroed();
        if idx == 14 {
            (*val).bool_val = if self.app.is_some() { 1 } else { 0 };
            return 1;
        }
        let Some(app) = &self.app else {
            return match idx {
                4 | 8 | 9 | 11 => {
                    (*val).text = store_prop_text("");
                    1
                }
                0..=13 => 1,
                _ => 0,
            };
        };
        match idx {
            0 => (*val).double_val = app.get_f64(dispid::APP_LEFT),
            1 => (*val).double_val = app.get_f64(dispid::APP_TOP),
            2 => (*val).double_val = app.get_f64(dispid::APP_WIDTH),
            3 => (*val).double_val = app.get_f64(dispid::APP_HEIGHT),
            4 => (*val).text = store_prop_text(&app.get_string(dispid::APP_CAPTION)),
            5 => (*val).int_val = app.get_i32(dispid::APP_WINDOW_STATE),
            6 => (*val).bool_val = if app.get_bool(dispid::APP_VISIBLE) { 1 } else { 0 },
            7 => {
                (*val).bool_val = if app.get_bool(dispid::APP_ENABLE_EVENTS) {
                    1
                } else {
                    0
                }
            }
            8 => (*val).text = store_prop_text(&app.get_string(dispid::APP_VERSION)),
            9 => (*val).text = store_prop_text(&app.get_string(dispid::APP_ACTIVE_PRINTER)),
            10 => {
                (*val).bool_val = if app.get_bool(dispid::APP_DISPLAY_FULL_SCREEN) {
                    1
                } else {
                    0
                }
            }
            11 => (*val).text = store_prop_text(&app.get_string(dispid::APP_STANDARD_FONT)),
            12 => (*val).int_val = app.get_f64(dispid::APP_STANDARD_FONT_SIZE) as i32,
            13 => {
                if let Some(win) = app.get_disp(dispid::APP_ACTIVE_WINDOW) {
                    (*val).int_val = win.get_i32(dispid::WINDOW_ZOOM);
                }
            }
            _ => return 0,
        }
        1
    }
}
