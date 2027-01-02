//! 「PPT播放」组件运行时状态、放映控制命令与属性读写。

use edk::abi::*;

use crate::com::{ComDispatch, Variant};

use super::dispid;
use super::window::tristate_to_ebool;

pub struct PptPlayState {
    pub form_id: Dword,
    pub unit_id: Dword,
    pub hwnd: Handle,
    pub settings: Option<ComDispatch>,
    pub view: Option<ComDispatch>,
    pub window: Option<ComDispatch>,
}

impl PptPlayState {
    pub fn new(form_id: Dword, unit_id: Dword, hwnd: Handle) -> Self {
        Self {
            form_id,
            unit_id,
            hwnd,
            settings: None,
            view: None,
            window: None,
        }
    }

    pub fn clear(&mut self) {
        self.view = None;
        self.window = None;
        self.settings = None;
    }

    pub fn set_presentation(&mut self, pre_disp: &ComDispatch) -> bool {
        self.clear();
        let Some(settings) = pre_disp.get_disp(dispid::PRES_SLIDE_SHOW_SETTINGS) else {
            return false;
        };
        self.settings = Some(settings);
        true
    }

    fn ensure_window(&mut self) -> Option<ComDispatch> {
        if let Some(w) = &self.window {
            return Some(w.clone());
        }
        let settings = self.settings.as_ref()?;
        let app = settings.get_disp(dispid::SSS_APPLICATION)?;
        let wins = app.get_disp(dispid::APP_SLIDE_SHOW_WINDOWS)?;
        let w = wins.call_disp(dispid::SSWINS_ITEM, &[Variant::from_i32(1)])?;
        self.window = Some(w.clone());
        Some(w)
    }

    fn ensure_view(&mut self) -> Option<ComDispatch> {
        let w = self.ensure_window()?;
        let v = w.get_disp(dispid::SSWIN_VIEW)?;
        self.view = Some(v.clone());
        Some(v)
    }

    pub fn play(&mut self) -> bool {
        let Some(settings) = &self.settings else {
            return false;
        };
        let Some(w) = settings.call_disp(dispid::SSS_RUN, &[]) else {
            return false;
        };
        self.view = w.get_disp(dispid::SSWIN_VIEW);
        self.window = Some(w);
        true
    }

    pub fn quit(&mut self) {
        if let Some(v) = self.ensure_view() {
            let _ = v.call_method(dispid::SSVIEW_EXIT, &[]);
        }
        self.view = None;
        self.window = None;
    }

    pub fn goto_slide(&mut self, index: i32) -> bool {
        let Some(v) = self.ensure_view() else {
            return false;
        };
        v.call_method(
            dispid::SSVIEW_GOTO_SLIDE,
            &[Variant::from_i32(index), Variant::from_tristate(true)],
        )
        .is_ok()
    }

    pub fn first(&mut self) -> bool {
        let Some(v) = self.ensure_view() else {
            return false;
        };
        v.call_method(dispid::SSVIEW_FIRST, &[]).is_ok()
    }

    pub fn last(&mut self) -> bool {
        let Some(v) = self.ensure_view() else {
            return false;
        };
        v.call_method(dispid::SSVIEW_LAST, &[]).is_ok()
    }

    pub fn next(&mut self) -> bool {
        let Some(v) = self.ensure_view() else {
            return false;
        };
        v.call_method(dispid::SSVIEW_NEXT, &[]).is_ok()
    }

    pub fn previous(&mut self) -> bool {
        let Some(v) = self.ensure_view() else {
            return false;
        };
        v.call_method(dispid::SSVIEW_PREVIOUS, &[]).is_ok()
    }

    pub fn set_pointer(&mut self, pointer_type: i32, color: i32) -> bool {
        let Some(v) = self.ensure_view() else {
            return false;
        };
        let _ = v.put_prop(dispid::SSVIEW_POINTER_TYPE, Variant::from_i32(pointer_type));
        if let Some(cf) = v.get_disp(dispid::SSVIEW_POINTER_COLOR) {
            let _ = cf.put_prop(dispid::COLOR_RGB, Variant::from_i32(color));
        }
        true
    }

    pub fn erase_drawing(&mut self) -> bool {
        let Some(v) = self.ensure_view() else {
            return false;
        };
        v.call_method(dispid::SSVIEW_ERASE_DRAWING, &[]).is_ok()
    }

    pub fn draw_line(&mut self, x1: i32, y1: i32, x2: i32, y2: i32) -> bool {
        let Some(v) = self.ensure_view() else {
            return false;
        };
        v.call_method(
            dispid::SSVIEW_DRAW_LINE,
            &[
                Variant::from_f32(x1 as f32),
                Variant::from_f32(y1 as f32),
                Variant::from_f32(x2 as f32),
                Variant::from_f32(y2 as f32),
            ],
        )
        .is_ok()
    }

    pub unsafe fn set_property(&mut self, idx: i32, val: *const UnitPropertyValue) -> Bool {
        if val.is_null() {
            return 0;
        }
        let Some(s) = &self.settings else {
            return 0;
        };
        let v = &*val;
        match idx {
            0 => { let _ = s.put_prop(dispid::SSS_ADVANCE_MODE, Variant::from_i32(v.int_val)); }
            1 => { let _ = s.put_prop(dispid::SSS_STARTING_SLIDE, Variant::from_i32(v.int_val)); }
            2 => { let _ = s.put_prop(dispid::SSS_ENDING_SLIDE, Variant::from_i32(v.int_val)); }
            3 => { let _ = s.put_prop(dispid::SSS_LOOP_UNTIL_STOPPED, Variant::from_tristate(v.bool_val != 0)); }
            4 => {
                if let Some(cf) = s.get_disp(dispid::SSS_POINTER_COLOR) {
                    let _ = cf.put_prop(dispid::COLOR_RGB, Variant::from_i32(v.int_val));
                }
            }
            5 => { let _ = s.put_prop(dispid::SSS_SHOW_TYPE, Variant::from_i32(v.int_val)); }
            6 => { let _ = s.put_prop(dispid::SSS_SHOW_WITH_ANIMATION, Variant::from_tristate(v.bool_val != 0)); }
            7 => { let _ = s.put_prop(dispid::SSS_SHOW_WITH_NARRATION, Variant::from_tristate(v.bool_val != 0)); }
            _ => {}
        }
        0
    }

    pub unsafe fn get_property(&self, idx: i32, val: *mut UnitPropertyValue) -> Bool {
        if val.is_null() {
            return 0;
        }
        *val = UnitPropertyValue::zeroed();
        let Some(s) = &self.settings else {
            return if (0..=7).contains(&idx) { 1 } else { 0 };
        };
        match idx {
            0 => (*val).int_val = s.get_i32(dispid::SSS_ADVANCE_MODE),
            1 => (*val).int_val = s.get_i32(dispid::SSS_STARTING_SLIDE),
            2 => (*val).int_val = s.get_i32(dispid::SSS_ENDING_SLIDE),
            3 => (*val).bool_val = tristate_to_ebool(s.get_i32(dispid::SSS_LOOP_UNTIL_STOPPED)),
            4 => {
                if let Some(cf) = s.get_disp(dispid::SSS_POINTER_COLOR) {
                    (*val).int_val = cf.get_i32(dispid::COLOR_RGB);
                }
            }
            5 => (*val).int_val = s.get_i32(dispid::SSS_SHOW_TYPE),
            6 => (*val).bool_val = tristate_to_ebool(s.get_i32(dispid::SSS_SHOW_WITH_ANIMATION)),
            7 => (*val).bool_val = tristate_to_ebool(s.get_i32(dispid::SSS_SHOW_WITH_NARRATION)),
            _ => return 0,
        }
        1
    }
}
