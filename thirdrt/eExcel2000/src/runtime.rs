//! Excel2000 支持库组件窗口宿主与运行时状态（Excel程序 / Excel工作簿 / Excel图表）。
//!
//! - 纯 Win32 轻量窗口类（设计期居中绘制嵌入的 24×24 位图图标，运行期零额外开销）；
//! - 完整实现 3 类组件全部自定义属性（15 + 30 + 13 = 58 项）与 36 条命令逻辑；
//! - `Drop` 自动解绑 `IConnectionPoint` 事件订阅并释放所有 COM `IDispatch` 引用。

#![allow(dead_code)]

use core::cell::RefCell;
use core::ffi::{c_char, c_void, CStr};
use core::ptr;
use std::ffi::CString;
use std::sync::Once;

use edk::abi::*;
use edk::ui::win32 as win;

use crate::com::{
    ComDispatch, ExcelEventSubscription, ExcelEventTarget, Variant,
};

// ============================================================================
// 1. Excel Automation DISPIDs（对齐 Microsoft Office Excel 9..16 / WPS ET）
// ============================================================================

pub mod dispid {
    use crate::com::DISPID;

    // _Application
    pub const APP_LEFT: DISPID = 0x7f;
    pub const APP_TOP: DISPID = 0x7e;
    pub const APP_WIDTH: DISPID = 0x7a;
    pub const APP_HEIGHT: DISPID = 0x7b;
    pub const APP_CAPTION: DISPID = 0x8b;
    pub const APP_APPLICATION: DISPID = 0x94;
    pub const APP_QUIT: DISPID = 0x12e;
    pub const APP_ACTIVE_PRINTER: DISPID = 0x132;
    pub const APP_SEND_KEYS: DISPID = 0x17f;
    pub const APP_VERSION: DISPID = 0x188;
    pub const APP_WINDOW_STATE: DISPID = 0x18c;
    pub const APP_VISIBLE: DISPID = 0x22e;
    pub const APP_WORKBOOKS: DISPID = 0x23c;
    pub const APP_ACTIVE_WINDOW: DISPID = 0x2f7;
    pub const APP_STANDARD_FONT: DISPID = 0x39c;
    pub const APP_STANDARD_FONT_SIZE: DISPID = 0x39d;
    pub const APP_DISPLAY_FULL_SCREEN: DISPID = 0x425;
    pub const APP_ENABLE_EVENTS: DISPID = 0x4bc;
    pub const APP_RUN: DISPID = 0x103;

    // Window
    pub const WINDOW_ACTIVATE: DISPID = 0x130;
    pub const WINDOW_ZOOM: DISPID = 0x297;

    // Workbooks
    pub const BOOKS_ADD: DISPID = 0xb5;
    pub const BOOKS_CLOSE: DISPID = 0x115;
    pub const BOOKS_OPEN: DISPID = 0x2aa;

    // _Workbook
    pub const BOOK_APPLICATION: DISPID = 0x94;
    pub const BOOK_ACTIVATE: DISPID = 0x130;
    pub const BOOK_SHEETS: DISPID = 0x1e5;

    // Sheets
    pub const SHEETS_COUNT: DISPID = 0x76;
    pub const SHEETS_ITEM: DISPID = 0xaa;
    pub const SHEETS_ADD: DISPID = 0xb5;
    pub const SHEETS_PRINT_PREVIEW: DISPID = 0x119;
    pub const SHEETS_PRINT_OUT: DISPID = 0x6ec;

    // _Worksheet
    pub const SHEET_NAME: DISPID = 0x6e;
    pub const SHEET_DELETE: DISPID = 0x75;
    pub const SHEET_RANGE: DISPID = 0xc5;
    pub const SHEET_SAVE_AS: DISPID = 0x11c;
    pub const SHEET_ACTIVATE: DISPID = 0x130;
    pub const SHEET_STANDARD_HEIGHT: DISPID = 0x197;
    pub const SHEET_STANDARD_WIDTH: DISPID = 0x198;
    pub const SHEET_INDEX: DISPID = 0x1e6;
    pub const SHEET_MOVE: DISPID = 0x27d;
    pub const SHEET_CHART_OBJECTS: DISPID = 0x424;
    pub const SHEET_SET_BACKGROUND_PICTURE: DISPID = 0x4a4;
    pub const SHEET_SHAPES: DISPID = 0x561;

    // Shapes
    pub const SHAPES_ADD_PICTURE: DISPID = 0x6bb;

    // Range
    pub const RANGE_VALUE: DISPID = 0x6;
    pub const RANGE_CLEAR: DISPID = 0x6f;
    pub const RANGE_H_ALIGN: DISPID = 0x88;
    pub const RANGE_V_ALIGN: DISPID = 0x89;
    pub const RANGE_FONT: DISPID = 0x92;
    pub const RANGE_INDENT_LEVEL: DISPID = 0xc9;
    pub const RANGE_SHRINK_TO_FIT: DISPID = 0xd1;
    pub const RANGE_SELECT: DISPID = 0xeb;
    pub const RANGE_AUTO_FIT: DISPID = 0xed;
    pub const RANGE_COLUMNS: DISPID = 0xf1;
    pub const RANGE_COLUMN_WIDTH: DISPID = 0xf2;
    pub const RANGE_ROW_HEIGHT: DISPID = 0x110;
    pub const RANGE_WRAP_TEXT: DISPID = 0x114;
    pub const RANGE_MERGE: DISPID = 0x234;
    pub const RANGE_READING_ORDER: DISPID = 0x3cf;
    pub const RANGE_ADD_INDENT: DISPID = 0x427;
    pub const RANGE_BORDER_AROUND: DISPID = 0x42b;
    pub const RANGE_NUMBER_FORMAT_LOCAL: DISPID = 0x449;
    pub const RANGE_UNMERGE: DISPID = 0x568;

    // Font
    pub const FONT_BOLD: DISPID = 0x60;
    pub const FONT_COLOR: DISPID = 0x63;
    pub const FONT_ITALIC: DISPID = 0x65;
    pub const FONT_SHADOW: DISPID = 0x67;
    pub const FONT_SIZE: DISPID = 0x68;
    pub const FONT_STRIKETHROUGH: DISPID = 0x69;
    pub const FONT_UNDERLINE: DISPID = 0x6a;
    pub const FONT_NAME: DISPID = 0x6e;
    pub const FONT_SUPERSCRIPT: DISPID = 0xb2;
    pub const FONT_SUBSCRIPT: DISPID = 0xb3;

    // ChartObjects / ChartObject / _Chart / ChartTitle / Axis / AxisTitle / Series
    pub const CHART_OBJECTS_PARENT: DISPID = 0x96;
    pub const CHART_OBJECTS_ADD: DISPID = 0xb5;
    pub const CHART_OBJECT_CHART: DISPID = 0x7;
    pub const CHART_AXES: DISPID = 0x17;
    pub const CHART_HAS_TITLE: DISPID = 0x36;
    pub const CHART_SERIES_COLLECTION: DISPID = 0x44;
    pub const CHART_TITLE: DISPID = 0x51;
    pub const CHART_TYPE: DISPID = 0x578;
    pub const CHART_SET_SOURCE_DATA: DISPID = 0x585;
    pub const CHART_TITLE_TEXT: DISPID = 0x8a;
    pub const AXIS_HAS_TITLE: DISPID = 0x36;
    pub const AXIS_TITLE: DISPID = 0x52;
    pub const AXIS_TITLE_CAPTION: DISPID = 0x8b;
    pub const SERIES_NAME: DISPID = 0x6e;
    pub const SERIES_APPLY_DATA_LABELS: DISPID = 0x97;
    pub const SERIES_XVALUES: DISPID = 0x457;

    // XlAxisType & XlAxisGroup
    pub const XL_CATEGORY: i32 = 1;
    pub const XL_VALUE: i32 = 2;
    pub const XL_PRIMARY: i32 = 1;
}

/// 创建 Excel 自动化对象时按序尝试的 ProgID（Microsoft Excel 优先，自动兼容 WPS 表格）。
pub const EXCEL_PROG_IDS: &[&str] = &["Excel.Application", "ET.Application", "Ket.Application"];

// ============================================================================
// 2. 嵌入设计期位图资源 & 纯 Win32 非可视组件绘制
// ============================================================================

const BMP_EXCEL_APP: &[u8] = include_bytes!("../res/ExcelApp.bmp");
const BMP_WORKBOOKS: &[u8] = include_bytes!("../res/Workbooks.bmp");
const BMP_CHARTS: &[u8] = include_bytes!("../res/Charts.bmp");

#[derive(Copy, Clone, PartialEq, Eq)]
pub enum UnitKind {
    ExcelApp = 1,
    ExcelWorkbooks = 2,
    ExcelCharts = 3,
}

impl UnitKind {
    fn bmp_bytes(self) -> &'static [u8] {
        match self {
            UnitKind::ExcelApp => BMP_EXCEL_APP,
            UnitKind::ExcelWorkbooks => BMP_WORKBOOKS,
            UnitKind::ExcelCharts => BMP_CHARTS,
        }
    }
}

#[link(name = "gdi32")]
extern "system" {
    fn SetDIBitsToDevice(
        hdc: win::HDC,
        x_dest: i32,
        y_dest: i32,
        w: u32,
        h: u32,
        x_src: i32,
        y_src: i32,
        start_scan: u32,
        c_lines: u32,
        lpv_bits: *const c_void,
        lpbmi: *const c_void,
        color_use: u32,
    ) -> i32;
}

unsafe fn paint_unit_icon(hwnd: win::HWND, hdc: win::HDC, bmp: &'static [u8]) {
    let mut rc = win::RECT::default();
    win::GetClientRect(hwnd, &mut rc);
    let bg_color: win::COLORREF = 212u32 | (208u32 << 8) | (200u32 << 16);
    let brush = win::CreateSolidBrush(bg_color);
    if !brush.is_null() {
        win::FillRect(hdc, &rc, brush);
        win::DeleteObject(brush.cast());
    }
    // 标准 BMP 文件头 14 字节：offset 10..14 为像素偏移，offset 14.. 起为 BITMAPINFOHEADER
    if bmp.len() > 54 && bmp[0] == b'B' && bmp[1] == b'M' {
        let pixel_off = u32::from_le_bytes([bmp[10], bmp[11], bmp[12], bmp[13]]) as usize;
        let width = i32::from_le_bytes([bmp[18], bmp[19], bmp[20], bmp[21]]);
        let height = i32::from_le_bytes([bmp[22], bmp[23], bmp[24], bmp[25]]).abs();
        if pixel_off < bmp.len() && width > 0 && height > 0 {
            let x = ((rc.right - rc.left) - width) / 2;
            let y = ((rc.bottom - rc.top) - height) / 2;
            SetDIBitsToDevice(
                hdc,
                x,
                y,
                width as u32,
                height as u32,
                0,
                0,
                0,
                height as u32,
                bmp.as_ptr().add(pixel_off).cast(),
                bmp.as_ptr().add(14).cast(),
                0, // DIB_RGB_COLORS
            );
        }
    }
}

const UNIT_CLASS_NAME: &str = "_OE_eExcel2000_Unit";
static REGISTER_CLASS_ONCE: Once = Once::new();

fn ensure_unit_window_class() {
    REGISTER_CLASS_ONCE.call_once(|| unsafe {
        let cls_w = edk::ui::to_wide_nul(UNIT_CLASS_NAME);
        let hinst = win::current_module_from_addr(unit_wnd_proc as *const c_void);
        let wc = win::WNDCLASSEXW {
            cb_size: core::mem::size_of::<win::WNDCLASSEXW>() as win::UINT,
            style: win::CS_DBLCLKS | win::CS_HREDRAW | win::CS_VREDRAW,
            lpfn_wnd_proc: Some(unit_wnd_proc),
            cb_cls_extra: 0,
            cb_wnd_extra: 0,
            h_instance: hinst,
            h_icon: ptr::null_mut(),
            h_cursor: win::LoadCursorW(ptr::null_mut(), win::IDC_ARROW_ID as *const u16),
            hbr_background: ptr::null_mut(),
            lpsz_menu_name: ptr::null(),
            lpsz_class_name: cls_w.as_ptr(),
            h_icon_sm: ptr::null_mut(),
        };
        let _ = win::RegisterClassExW(&wc);
    });
}

unsafe extern "system" fn unit_wnd_proc(
    hwnd: win::HWND,
    msg: win::UINT,
    wparam: win::WPARAM,
    lparam: win::LPARAM,
) -> win::LRESULT {
    match msg {
        win::WM_PAINT => {
            let mut ps = win::PAINTSTRUCT::default();
            let hdc = win::BeginPaint(hwnd, &mut ps);
            let ptr = edk::ui::default_registry().find_unit_by_hwnd(hwnd) as *const UnitState;
            let bmp = if !ptr.is_null() {
                (*ptr).kind().bmp_bytes()
            } else {
                BMP_EXCEL_APP
            };
            paint_unit_icon(hwnd, hdc, bmp);
            win::EndPaint(hwnd, &ps);
            0
        }
        win::WM_PRINTCLIENT => {
            let hdc = wparam as win::HDC;
            let ptr = edk::ui::default_registry().find_unit_by_hwnd(hwnd) as *const UnitState;
            let bmp = if !ptr.is_null() {
                (*ptr).kind().bmp_bytes()
            } else {
                BMP_EXCEL_APP
            };
            if !hdc.is_null() {
                paint_unit_icon(hwnd, hdc, bmp);
            }
            0
        }
        win::WM_ERASEBKGND => 1,
        win::WM_NCDESTROY => {
            if let Some(raw) = edk::ui::default_registry().unregister_by_hwnd(hwnd) {
                if !raw.is_null() {
                    let state = Box::from_raw(raw as *mut UnitState);
                    let (form_id, unit_id) = state.ids();
                    drop(state);
                    edk::host::notify_unit_destroyed(form_id, unit_id);
                }
            }
            win::DefWindowProcW(hwnd, msg, wparam, lparam)
        }
        _ => win::DefWindowProcW(hwnd, msg, wparam, lparam),
    }
}

// ============================================================================
// 3. 线程局部属性文本返回缓冲区（匹配易语言 ITF_GET_PROPERTY_DATA 约定）
// ============================================================================

thread_local! {
    static PROP_TEXT_BUF: RefCell<CString> = RefCell::new(CString::new("").unwrap());
}

fn store_prop_text(s: &str) -> *mut c_char {
    // 剔除内部 NUL 避免 CString::new 失败
    let clean: Vec<u8> = s.bytes().filter(|&b| b != 0).collect();
    let cs = CString::new(clean).unwrap_or_else(|_| CString::new("").unwrap());
    PROP_TEXT_BUF.with(|buf| {
        *buf.borrow_mut() = cs;
        buf.borrow().as_ptr() as *mut c_char
    })
}

unsafe fn read_prop_text(val: *const UnitPropertyValue) -> String {
    if val.is_null() {
        return String::new();
    }
    let p = (*val).text;
    if p.is_null() {
        String::new()
    } else {
        CStr::from_ptr(p).to_string_lossy().into_owned()
    }
}

// ============================================================================
// 4. 三类组件状态对象
// ============================================================================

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

pub struct ExcelWorkbookState {
    pub form_id: Dword,
    pub unit_id: Dword,
    pub hwnd: Handle,
    pub books: Option<ComDispatch>,
    pub book: Option<ComDispatch>,
    pub sheets: Option<ComDispatch>,
    pub sheet: Option<ComDispatch>,
    pub range: Option<ComDispatch>,
    pub range_first: String,
    pub range_last: String,
}

impl ExcelWorkbookState {
    pub fn new(form_id: Dword, unit_id: Dword, hwnd: Handle) -> Self {
        Self {
            form_id,
            unit_id,
            hwnd,
            books: None,
            book: None,
            sheets: None,
            sheet: None,
            range: None,
            range_first: String::new(),
            range_last: String::new(),
        }
    }

    pub fn clear(&mut self) {
        self.range = None;
        self.sheet = None;
        self.sheets = None;
        self.book = None;
        self.books = None;
        self.range_first.clear();
        self.range_last.clear();
    }

    pub fn set_excel_app(&mut self, app_disp: &ComDispatch) -> bool {
        self.clear();
        let Some(books) = app_disp.get_disp(dispid::APP_WORKBOOKS) else {
            return false;
        };
        let added_book = books.call_disp(dispid::BOOKS_ADD, &[Variant::missing()]);
        let book = added_book.or_else(|| app_disp.get_disp(dispid::APP_APPLICATION));
        let Some(book) = book else {
            self.books = Some(books);
            return false;
        };
        let sheets = book.get_disp(dispid::BOOK_SHEETS);
        let sheet = sheets
            .as_ref()
            .and_then(|s| s.get_disp_args(dispid::SHEETS_ITEM, &[Variant::from_i32(1)]));

        self.books = Some(books);
        self.book = Some(book);
        self.sheets = sheets;
        self.sheet = sheet;
        true
    }

    pub fn open(&mut self, filename: &str) -> bool {
        let Some(books) = &self.books else {
            return false;
        };
        let args = [
            Variant::from_str(filename),
            Variant::missing(),
            Variant::missing(),
            Variant::missing(),
            Variant::missing(),
            Variant::missing(),
            Variant::missing(),
            Variant::missing(),
            Variant::missing(),
            Variant::missing(),
            Variant::missing(),
            Variant::missing(),
            Variant::missing(),
        ];
        let Some(book) = books.call_disp(dispid::BOOKS_OPEN, &args) else {
            return false;
        };
        let sheets = book.get_disp(dispid::BOOK_SHEETS);
        let sheet = sheets
            .as_ref()
            .and_then(|s| s.get_disp_args(dispid::SHEETS_ITEM, &[Variant::from_i32(1)]));
        self.range = None;
        self.book = Some(book);
        self.sheets = sheets;
        self.sheet = sheet;
        true
    }

    pub fn close(&self) {
        if let Some(books) = &self.books {
            let _ = books.call_method(dispid::BOOKS_CLOSE, &[]);
        }
    }

    pub fn save_as(&self, filename: &str) {
        let target = self.sheet.as_ref().or(self.book.as_ref());
        if let Some(disp) = target {
            let args = [
                Variant::from_str(filename),
                Variant::missing(),
                Variant::missing(),
                Variant::missing(),
                Variant::missing(),
                Variant::missing(),
                Variant::missing(),
                Variant::missing(),
                Variant::missing(),
            ];
            let _ = disp.call_method(dispid::SHEET_SAVE_AS, &args);
        }
    }

    pub fn run_macro(&self, macro_name: &str, extra_args: &[Variant]) -> bool {
        let Some(book) = &self.book else {
            return false;
        };
        let Some(app) = book.get_disp(dispid::BOOK_APPLICATION) else {
            return false;
        };
        let mut call_args = Vec::with_capacity(31);
        call_args.push(Variant::from_str(macro_name));
        for a in extra_args.iter().take(20) {
            call_args.push(a.clone());
        }
        while call_args.len() < 31 {
            call_args.push(Variant::missing());
        }
        app.call_method(dispid::APP_RUN, &call_args).is_ok()
    }

    pub fn print_preview(&self) {
        if let Some(sheets) = &self.sheets {
            let _ = sheets.call_method(dispid::SHEETS_PRINT_PREVIEW, &[Variant::missing()]);
        }
    }

    #[allow(clippy::too_many_arguments)]
    pub fn print_out(
        &self,
        from: i32,
        to: i32,
        copies: i32,
        preview: bool,
        active_printer: &str,
        print_to_file: bool,
        collate: bool,
        pr_to_file_name: &str,
    ) {
        let Some(sheets) = &self.sheets else {
            return;
        };
        let v_from = if from > 0 {
            Variant::from_i32(from)
        } else {
            Variant::missing()
        };
        let v_to = if to > 0 {
            Variant::from_i32(to)
        } else {
            Variant::missing()
        };
        let v_copies = Variant::from_i32(copies.max(1));
        let v_preview = Variant::from_bool(preview);
        let v_printer = if active_printer.is_empty() {
            Variant::missing()
        } else {
            Variant::from_str(active_printer)
        };
        let v_to_file = Variant::from_bool(print_to_file);
        let v_collate = Variant::from_bool(collate);
        let v_out_name = if pr_to_file_name.is_empty() {
            Variant::missing()
        } else {
            Variant::from_str(pr_to_file_name)
        };
        let _ = sheets.call_method(
            dispid::SHEETS_PRINT_OUT,
            &[
                v_from,
                v_to,
                v_copies,
                v_preview,
                v_printer,
                v_to_file,
                v_collate,
                v_out_name,
            ],
        );
    }

    pub fn activate_sheet(&self) {
        if let Some(sheet) = &self.sheet {
            let _ = sheet.call_method(dispid::SHEET_ACTIVATE, &[]);
        }
    }

    pub fn activate_book(&self) {
        if let Some(book) = &self.book {
            let _ = book.call_method(dispid::BOOK_ACTIVATE, &[]);
        }
    }

    pub fn add_sheet(&self) {
        if let Some(sheets) = &self.sheets {
            let _ = sheets.call_method(
                dispid::SHEETS_ADD,
                &[
                    Variant::missing(),
                    Variant::missing(),
                    Variant::from_i32(1),
                    Variant::missing(),
                ],
            );
        }
    }

    pub fn delete_sheet(&self) {
        if let Some(sheet) = &self.sheet {
            let _ = sheet.call_method(dispid::SHEET_DELETE, &[]);
        }
    }

    pub fn move_sheet_after(&self, target_key: Variant) {
        let (Some(sheet), Some(sheets)) = (&self.sheet, &self.sheets) else {
            return;
        };
        let Some(target) = sheets.get_disp_args(dispid::SHEETS_ITEM, &[target_key]) else {
            return;
        };
        let _ = sheet.call_method(
            dispid::SHEET_MOVE,
            &[Variant::missing(), Variant::from_dispatch(&target)],
        );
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
    ) {
        let Some(sheet) = &self.sheet else {
            return;
        };
        let Some(shapes) = sheet.get_disp(dispid::SHEET_SHAPES) else {
            return;
        };
        let _ = shapes.call_method(
            dispid::SHAPES_ADD_PICTURE,
            &[
                Variant::from_str(filename),
                Variant::from_i32(if link_to_file { -1 } else { 0 }),
                Variant::from_i32(if save_with_doc { -1 } else { 0 }),
                Variant::from_f32(left),
                Variant::from_f32(top),
                Variant::from_f32(width),
                Variant::from_f32(height),
            ],
        );
    }

    pub fn clear_range(&self) {
        if let Some(range) = &self.range {
            let _ = range.call_method(dispid::RANGE_CLEAR, &[]);
        }
    }

    pub fn merge_range(&self) {
        if let Some(range) = &self.range {
            let _ = range.call_method(dispid::RANGE_MERGE, &[Variant::missing()]);
        }
    }

    pub fn unmerge_range(&self) {
        if let Some(range) = &self.range {
            let _ = range.call_method(dispid::RANGE_UNMERGE, &[]);
        }
    }

    pub fn select_range(&self) {
        if let Some(range) = &self.range {
            let _ = range.call_method(dispid::RANGE_SELECT, &[]);
        }
    }

    pub fn auto_fit(&self) {
        if let Some(range) = &self.range {
            if let Some(cols) = range.get_disp(dispid::RANGE_COLUMNS) {
                let _ = cols.call_method(dispid::RANGE_AUTO_FIT, &[]);
            }
        }
    }

    pub fn border_around(&self, line_style: i32, weight: i32, rgb_color: i32) {
        if let Some(range) = &self.range {
            let _ = range.call_method(
                dispid::RANGE_BORDER_AROUND,
                &[
                    Variant::from_i32(line_style),
                    Variant::from_i32(weight),
                    Variant::missing(),
                    Variant::from_i32(rgb_color),
                ],
            );
        }
    }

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
                // 内容：优先按原版取首单元格 (range_first, range_first) 的值，若未设则回退 self.range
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

pub enum UnitState {
    ExcelApp(ExcelAppState),
    ExcelWorkbooks(ExcelWorkbookState),
    ExcelCharts(ExcelChartsState),
}

impl UnitState {
    pub fn kind(&self) -> UnitKind {
        match self {
            UnitState::ExcelApp(_) => UnitKind::ExcelApp,
            UnitState::ExcelWorkbooks(_) => UnitKind::ExcelWorkbooks,
            UnitState::ExcelCharts(_) => UnitKind::ExcelCharts,
        }
    }

    pub fn ids(&self) -> (Dword, Dword) {
        match self {
            UnitState::ExcelApp(s) => (s.form_id, s.unit_id),
            UnitState::ExcelWorkbooks(s) => (s.form_id, s.unit_id),
            UnitState::ExcelCharts(s) => (s.form_id, s.unit_id),
        }
    }
}

// ============================================================================
// 5. 统一组件创建、销毁与状态查找
// ============================================================================

#[allow(clippy::too_many_arguments)]
pub unsafe fn create_unit_window(
    kind: UnitKind,
    style: Dword,
    parent: Handle,
    id: u32,
    x: i32,
    y: i32,
    cx: i32,
    cy: i32,
    form_id: Dword,
    unit_id: Dword,
    in_design_mode: Bool,
) -> HUnit {
    ensure_unit_window_class();
    let cls_w = edk::ui::to_wide_nul(UNIT_CLASS_NAME);
    let empty_w = edk::ui::to_wide_nul("");
    let hinst = win::current_module_from_addr(unit_wnd_proc as *const c_void);

    let mut win_style = style | win::WS_CHILD | win::WS_CLIPSIBLINGS | win::WS_BORDER;
    if in_design_mode == 0 {
        win_style &= !win::WS_VISIBLE;
    }

    let hwnd = win::CreateWindowExW(
        0,
        cls_w.as_ptr(),
        empty_w.as_ptr(),
        win_style,
        x,
        y,
        cx.max(24),
        cy.max(24),
        parent,
        id as usize as Handle,
        hinst,
        ptr::null_mut(),
    );
    if hwnd.is_null() {
        return 0;
    }

    let state = match kind {
        UnitKind::ExcelApp => UnitState::ExcelApp(ExcelAppState::new(form_id, unit_id, hwnd)),
        UnitKind::ExcelWorkbooks => {
            UnitState::ExcelWorkbooks(ExcelWorkbookState::new(form_id, unit_id, hwnd))
        }
        UnitKind::ExcelCharts => {
            UnitState::ExcelCharts(ExcelChartsState::new(form_id, unit_id, hwnd))
        }
    };
    let raw_state = Box::into_raw(Box::new(state));
    let hunit = edk::ui::wrap_hwnd_or_fallback_with_id(
        hwnd,
        raw_state.cast(),
        kind as u32,
        form_id,
        unit_id,
    );
    if hunit == 0 {
        drop(Box::from_raw(raw_state));
        win::DestroyWindow(hwnd);
        return 0;
    }
    hunit
}

pub unsafe fn find_state_by_hunit(hunit: HUnit) -> *mut UnitState {
    edk::ui::find_unit(hunit) as *mut UnitState
}

pub unsafe fn find_state_by_unit_ref(unit: UnitRef) -> *mut UnitState {
    let hwnd = edk::ui::resolve_unit_hwnd(unit);
    if hwnd.is_null() {
        return ptr::null_mut();
    }
    edk::ui::default_registry().find_unit_by_hwnd(hwnd) as *mut UnitState
}

pub unsafe fn with_app_mut<R>(unit: UnitRef, f: impl FnOnce(&mut ExcelAppState) -> R) -> Option<R> {
    let p = find_state_by_unit_ref(unit);
    if p.is_null() {
        return None;
    }
    match &mut *p {
        UnitState::ExcelApp(s) => Some(f(s)),
        _ => None,
    }
}

pub unsafe fn with_workbook_mut<R>(
    unit: UnitRef,
    f: impl FnOnce(&mut ExcelWorkbookState) -> R,
) -> Option<R> {
    let p = find_state_by_unit_ref(unit);
    if p.is_null() {
        return None;
    }
    match &mut *p {
        UnitState::ExcelWorkbooks(s) => Some(f(s)),
        _ => None,
    }
}

pub unsafe fn with_charts_mut<R>(
    unit: UnitRef,
    f: impl FnOnce(&mut ExcelChartsState) -> R,
) -> Option<R> {
    let p = find_state_by_unit_ref(unit);
    if p.is_null() {
        return None;
    }
    match &mut *p {
        UnitState::ExcelCharts(s) => Some(f(s)),
        _ => None,
    }
}
