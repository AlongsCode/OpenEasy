//! 「Excel图表」组件运行时状态、图表创建与属性读写。

use edk::abi::*;

use crate::com::{ComDispatch, Variant};

use super::dispid;
use super::window::{read_prop_text, store_prop_text};

pub struct ExcelChartsState {
    pub form_id: Dword,
    pub unit_id: Dword,
    pub hwnd: Handle,
    pub chart_objects: Option<ComDispatch>,
    pub chart_object: Option<ComDispatch>,
    pub chart: Option<ComDispatch>,
    pub chart_type: i32,
    pub plot_by: i32,
    pub left: f64,
    pub top: f64,
    pub width: f64,
    pub height: f64,
    pub title: String,
    pub x_title: String,
    pub y_title: String,
    pub y_first: String,
    pub y_last: String,
    pub x_first: String,
    pub x_last: String,
}

impl ExcelChartsState {
    pub fn new(form_id: Dword, unit_id: Dword, hwnd: Handle) -> Self {
        Self {
            form_id,
            unit_id,
            hwnd,
            chart_objects: None,
            chart_object: None,
            chart: None,
            chart_type: 0,
            plot_by: 0,
            left: 0.0,
            top: 0.0,
            width: 0.0,
            height: 0.0,
            title: String::new(),
            x_title: String::new(),
            y_title: String::new(),
            y_first: String::new(),
            y_last: String::new(),
            x_first: String::new(),
            x_last: String::new(),
        }
    }

    pub fn clear(&mut self) {
        self.chart = None;
        self.chart_object = None;
        self.chart_objects = None;
    }

    pub fn set_sheet(&mut self, sheet_disp: &ComDispatch) -> bool {
        self.clear();
        let Some(objs) = sheet_disp.call_disp(dispid::SHEET_CHART_OBJECTS, &[Variant::missing()])
        else {
            return false;
        };
        self.chart_objects = Some(objs);
        true
    }

    pub fn set_series(&self, id: i32, name: &str, data_labels: i32) -> bool {
        let Some(chart) = &self.chart else {
            return false;
        };
        let Some(series) =
            chart.call_disp(dispid::CHART_SERIES_COLLECTION, &[Variant::from_i32(id)])
        else {
            return false;
        };
        let _ = series.put_prop(dispid::SERIES_NAME, Variant::from_str(name));
        let _ = series.call_method(
            dispid::SERIES_APPLY_DATA_LABELS,
            &[
                Variant::from_i32(data_labels),
                Variant::missing(),
                Variant::missing(),
                Variant::missing(),
            ],
        );
        true
    }

    pub fn add_chart(&mut self) -> bool {
        let Some(chart_objects) = &self.chart_objects else {
            return false;
        };
        let Some(parent_sheet) = chart_objects.get_disp(dispid::CHART_OBJECTS_PARENT) else {
            return false;
        };
        let Some(chart_obj) = chart_objects.call_disp(
            dispid::CHART_OBJECTS_ADD,
            &[
                Variant::from_f64(self.left),
                Variant::from_f64(self.top),
                Variant::from_f64(self.width),
                Variant::from_f64(self.height),
            ],
        ) else {
            return false;
        };
        let Some(chart) = chart_obj.get_disp(dispid::CHART_OBJECT_CHART) else {
            self.chart_object = Some(chart_obj);
            return false;
        };

        // 设置 Y 轴数据源与图表类型
        if let Some(y_range) = parent_sheet.get_disp_args(
            dispid::SHEET_RANGE,
            &[
                Variant::from_str(&self.y_first),
                Variant::from_str(&self.y_last),
            ],
        ) {
            let _ = chart.put_prop(dispid::CHART_TYPE, Variant::from_i32(self.chart_type));
            let _ = chart.call_method(
                dispid::CHART_SET_SOURCE_DATA,
                &[
                    Variant::from_dispatch(&y_range),
                    Variant::from_i32(self.plot_by),
                ],
            );
        }

        // 设置 X 轴数据区域
        if !self.x_first.is_empty() || !self.x_last.is_empty() {
            if let Some(x_range) = parent_sheet.get_disp_args(
                dispid::SHEET_RANGE,
                &[
                    Variant::from_str(&self.x_first),
                    Variant::from_str(&self.x_last),
                ],
            ) {
                if let Some(series1) =
                    chart.call_disp(dispid::CHART_SERIES_COLLECTION, &[Variant::from_i32(1)])
                {
                    let _ = series1
                        .put_prop(dispid::SERIES_XVALUES, Variant::from_dispatch(&x_range));
                }
            }
        }

        // 主标题
        if !self.title.is_empty() {
            let _ = chart.put_prop(dispid::CHART_HAS_TITLE, Variant::from_bool(true));
            if let Some(ct) = chart.get_disp(dispid::CHART_TITLE) {
                let _ = ct.put_prop(dispid::CHART_TITLE_TEXT, Variant::from_str(&self.title));
            }
        }

        // X 轴标题
        if !self.x_title.is_empty() {
            if let Some(axis) = chart.call_disp(
                dispid::CHART_AXES,
                &[
                    Variant::from_i32(dispid::XL_CATEGORY),
                    Variant::from_i32(dispid::XL_PRIMARY),
                ],
            ) {
                let _ = axis.put_prop(dispid::AXIS_HAS_TITLE, Variant::from_bool(true));
                if let Some(at) = axis.get_disp(dispid::AXIS_TITLE) {
                    let _ =
                        at.put_prop(dispid::AXIS_TITLE_CAPTION, Variant::from_str(&self.x_title));
                }
            }
        }

        // Y 轴标题
        if !self.y_title.is_empty() {
            if let Some(axis) = chart.call_disp(
                dispid::CHART_AXES,
                &[
                    Variant::from_i32(dispid::XL_VALUE),
                    Variant::from_i32(dispid::XL_PRIMARY),
                ],
            ) {
                let _ = axis.put_prop(dispid::AXIS_HAS_TITLE, Variant::from_bool(true));
                if let Some(at) = axis.get_disp(dispid::AXIS_TITLE) {
                    let _ =
                        at.put_prop(dispid::AXIS_TITLE_CAPTION, Variant::from_str(&self.y_title));
                }
            }
        }

        self.chart_object = Some(chart_obj);
        self.chart = Some(chart);
        true
    }

    pub unsafe fn set_property(&mut self, idx: i32, val: *const UnitPropertyValue) -> Bool {
        if val.is_null() {
            return 0;
        }
        let v = &*val;
        match idx {
            0 => self.chart_type = v.int_val,
            1 => self.title = read_prop_text(val),
            2 => self.x_title = read_prop_text(val),
            3 => self.y_title = read_prop_text(val),
            4 => self.left = v.double_val,
            5 => self.top = v.double_val,
            6 => self.width = v.double_val,
            7 => self.height = v.double_val,
            8 => self.plot_by = v.int_val,
            9 => self.y_first = read_prop_text(val),
            10 => self.y_last = read_prop_text(val),
            11 => self.x_first = read_prop_text(val),
            12 => self.x_last = read_prop_text(val),
            _ => {}
        }
        0
    }

    pub unsafe fn get_property(&self, idx: i32, val: *mut UnitPropertyValue) -> Bool {
        if val.is_null() {
            return 0;
        }
        *val = UnitPropertyValue::zeroed();
        match idx {
            0 => (*val).int_val = self.chart_type,
            1 => (*val).text = store_prop_text(&self.title),
            2 => (*val).text = store_prop_text(&self.x_title),
            3 => (*val).text = store_prop_text(&self.y_title),
            4 => (*val).double_val = self.left,
            5 => (*val).double_val = self.top,
            6 => (*val).double_val = self.width,
            7 => (*val).double_val = self.height,
            8 => (*val).int_val = self.plot_by,
            9 => (*val).text = store_prop_text(&self.y_first),
            10 => (*val).text = store_prop_text(&self.y_last),
            11 => (*val).text = store_prop_text(&self.x_first),
            12 => (*val).text = store_prop_text(&self.x_last),
            _ => return 0,
        }
        1
    }
}
