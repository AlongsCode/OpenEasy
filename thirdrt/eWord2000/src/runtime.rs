//! Word2000 支持库组件窗口宿主与运行时状态（Word程序 / Word文档集 / Word图形）。
//!
//! - 纯 Win32 轻量窗口类（设计期居中绘制嵌入的 24×24 位图图标，运行期零额外开销）；
//! - 完整实现 3 类组件全部自定义属性（13 + 57 + 0 = 70 项）与 33 条命令逻辑；
//! - `Drop` 自动解绑 `IConnectionPoint` 事件订阅并释放所有 COM `IDispatch` 引用。

#![allow(dead_code)]

use core::cell::RefCell;
use core::ffi::{c_char, c_void, CStr};
use core::ptr;
use std::ffi::CString;
use std::sync::Once;

use edk::abi::*;
use edk::ui::win32 as win;

use crate::com::{ComDispatch, Variant, WordEventSubscription, WordEventTarget};

// ============================================================================
// 1. Word Automation DISPIDs（对齐 Microsoft Word 9..16 / WPS 文字）
// ============================================================================

pub mod dispid {
    use crate::com::DISPID;

    // _Application
    pub const APP_ACTIVE_WINDOW: DISPID = 4;
    pub const APP_SELECTION: DISPID = 5;
    pub const APP_DOCUMENTS: DISPID = 6;
    pub const APP_VISIBLE: DISPID = 23;
    pub const APP_VERSION: DISPID = 24;
    pub const APP_ACTIVE_PRINTER: DISPID = 66;
    pub const APP_CAPTION: DISPID = 80;
    pub const APP_LEFT: DISPID = 87;
    pub const APP_TOP: DISPID = 88;
    pub const APP_WIDTH: DISPID = 89;
    pub const APP_HEIGHT: DISPID = 90;
    pub const APP_WINDOW_STATE: DISPID = 91;
    pub const APP_OPTIONS: DISPID = 93;
    pub const APP_ACTIVATE: DISPID = 385;
    pub const APP_RUN: DISPID = 445;
    pub const APP_QUIT: DISPID = 1105;

    // Window / Pane / View / Zoom / Options
    pub const WINDOW_ACTIVE_PANE: DISPID = 1;
    pub const WINDOW_VIEW: DISPID = 14;
    pub const PANE_VIEW: DISPID = 10;
    pub const VIEW_FULL_SCREEN: DISPID = 1;
    pub const VIEW_ZOOM: DISPID = 10;
    pub const ZOOM_PERCENTAGE: DISPID = 0;
    pub const OPTIONS_DISPLAY_GRID_LINES: DISPID = 306;

    // Documents
    pub const DOCS_ITEM: DISPID = 0;
    pub const DOCS_COUNT: DISPID = 2;
    pub const DOCS_ADD: DISPID = 14;
    pub const DOCS_OPEN: DISPID = 15;
    pub const DOCS_PARENT: DISPID = 1002;

    // _Document
    pub const DOC_APPLICATION: DISPID = 1;
    pub const DOC_SHAPES: DISPID = 62;
    pub const DOC_SAVE_AS: DISPID = 102;
    pub const DOC_ACTIVATE: DISPID = 113;
    pub const DOC_PRINT_PREVIEW: DISPID = 114;
    pub const DOC_CLOSE_PRINT_PREVIEW: DISPID = 258;
    pub const DOC_PRINT_OUT: DISPID = 444;
    pub const DOC_PAGE_SETUP: DISPID = 1101;
    pub const DOC_CLOSE: DISPID = 1105;

    // Selection
    pub const SEL_TEXT: DISPID = 0;
    pub const SEL_START: DISPID = 3;
    pub const SEL_END: DISPID = 4;
    pub const SEL_FONT: DISPID = 5;
    pub const SEL_STORY_LENGTH: DISPID = 152;
    pub const SEL_GOTO: DISPID = 173;
    pub const SEL_MOVE_LEFT: DISPID = 500;
    pub const SEL_MOVE_RIGHT: DISPID = 501;
    pub const SEL_MOVE_UP: DISPID = 502;
    pub const SEL_MOVE_DOWN: DISPID = 503;
    pub const SEL_TYPE_TEXT: DISPID = 507;
    pub const SEL_TYPE_PARAGRAPH: DISPID = 512;
    pub const SEL_TYPE_BACKSPACE: DISPID = 513;
    pub const SEL_PARAGRAPH_FORMAT: DISPID = 1102;

    // _ParagraphFormat
    pub const PARA_ALIGNMENT: DISPID = 101;

    // _Font
    pub const FONT_BOLD: DISPID = 130;
    pub const FONT_ITALIC: DISPID = 131;
    pub const FONT_HIDDEN: DISPID = 132;
    pub const FONT_SMALL_CAPS: DISPID = 133;
    pub const FONT_ALL_CAPS: DISPID = 134;
    pub const FONT_STRIKE_THROUGH: DISPID = 135;
    pub const FONT_DOUBLE_STRIKE_THROUGH: DISPID = 136;
    pub const FONT_SUBSCRIPT: DISPID = 138;
    pub const FONT_SUPERSCRIPT: DISPID = 139;
    pub const FONT_UNDERLINE: DISPID = 140;
    pub const FONT_SIZE: DISPID = 141;
    pub const FONT_NAME: DISPID = 142;
    pub const FONT_POSITION: DISPID = 143;
    pub const FONT_SPACING: DISPID = 144;
    pub const FONT_SCALING: DISPID = 145;
    pub const FONT_SHADOW: DISPID = 146;
    pub const FONT_OUTLINE: DISPID = 147;
    pub const FONT_EMBOSS: DISPID = 148;
    pub const FONT_KERNING: DISPID = 149;
    pub const FONT_ENGRAVE: DISPID = 150;
    pub const FONT_ANIMATION: DISPID = 151;
    pub const FONT_EMPHASIS_MARK: DISPID = 154;
    pub const FONT_NAME_FAR_EAST: DISPID = 156;
    pub const FONT_COLOR: DISPID = 159;
    pub const FONT_UNDERLINE_COLOR: DISPID = 166;

    // PageSetup
    pub const PAGE_TOP_MARGIN: DISPID = 100;
    pub const PAGE_BOTTOM_MARGIN: DISPID = 101;
    pub const PAGE_LEFT_MARGIN: DISPID = 102;
    pub const PAGE_RIGHT_MARGIN: DISPID = 103;
    pub const PAGE_GUTTER: DISPID = 104;
    pub const PAGE_WIDTH: DISPID = 105;
    pub const PAGE_HEIGHT: DISPID = 106;
    pub const PAGE_ORIENTATION: DISPID = 107;
    pub const PAGE_FIRST_PAGE_TRAY: DISPID = 108;
    pub const PAGE_OTHER_PAGES_TRAY: DISPID = 109;
    pub const PAGE_VERTICAL_ALIGNMENT: DISPID = 110;
    pub const PAGE_MIRROR_MARGINS: DISPID = 111;
    pub const PAGE_HEADER_DISTANCE: DISPID = 112;
    pub const PAGE_FOOTER_DISTANCE: DISPID = 113;
    pub const PAGE_SECTION_START: DISPID = 114;
    pub const PAGE_PAPER_SIZE: DISPID = 120;
    pub const PAGE_TWO_PAGES_ON_ONE: DISPID = 121;
    pub const PAGE_CHARS_LINE: DISPID = 123;
    pub const PAGE_LINES_PAGE: DISPID = 124;
    pub const PAGE_GUTTER_STYLE: DISPID = 129;
    pub const PAGE_SECTION_DIRECTION: DISPID = 130;
    pub const PAGE_LAYOUT_MODE: DISPID = 131;
    pub const PAGE_GUTTER_POS: DISPID = 1222;

    // Shapes / Shape
    pub const SHAPES_ADD_PICTURE: DISPID = 15;
    pub const SHAPES_ADD_SHAPE: DISPID = 17;
    pub const SHAPES_ADD_TEXT_EFFECT: DISPID = 18;
    pub const SHAPES_ADD_TEXTBOX: DISPID = 19;
    pub const SHAPES_APPLICATION: DISPID = 8000;
    pub const SHAPE_SELECT: DISPID = 21;
}

/// 创建 Word 自动化对象时按序尝试的 ProgID（Microsoft Word 优先，自动兼容 WPS 文字）。
pub const WORD_PROG_IDS: &[&str] = &["Word.Application", "KWPS.Application", "Kwps.Application"];

// ============================================================================
// 2. 嵌入设计期位图资源 & 纯 Win32 非可视组件绘制
// ============================================================================

const BMP_WORD_APP: &[u8] = include_bytes!("../res/WordApp.bmp");
const BMP_WORD_DOCUMENTS: &[u8] = include_bytes!("../res/WordDocuments.bmp");
const BMP_WORD_SHAPES: &[u8] = include_bytes!("../res/WordShapes.bmp");

#[derive(Copy, Clone, PartialEq, Eq)]
pub enum UnitKind {
    WordApp = 1,
    WordDocuments = 2,
    WordShapes = 3,
}

impl UnitKind {
    fn bmp_bytes(self) -> &'static [u8] {
        match self {
            UnitKind::WordApp => BMP_WORD_APP,
            UnitKind::WordDocuments => BMP_WORD_DOCUMENTS,
            UnitKind::WordShapes => BMP_WORD_SHAPES,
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
                0,
            );
        }
    }
}

const UNIT_CLASS_NAME: &str = "_OE_eWord2000_Unit";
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
                BMP_WORD_APP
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
                BMP_WORD_APP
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
// 3. 线程局部属性文本返回缓冲区
// ============================================================================

thread_local! {
    static PROP_TEXT_BUF: RefCell<CString> = RefCell::new(CString::new("").unwrap());
}

fn store_prop_text(s: &str) -> *mut c_char {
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

pub struct WordDocumentsState {
    pub form_id: Dword,
    pub unit_id: Dword,
    pub hwnd: Handle,
    pub documents: Option<ComDispatch>,
    pub document: Option<ComDispatch>,
    pub page_setup: Option<ComDispatch>,
    pub selection: Option<ComDispatch>,
    pub font: Option<ComDispatch>,
}

impl WordDocumentsState {
    pub fn new(form_id: Dword, unit_id: Dword, hwnd: Handle) -> Self {
        Self {
            form_id,
            unit_id,
            hwnd,
            documents: None,
            document: None,
            page_setup: None,
            selection: None,
            font: None,
        }
    }

    pub fn clear(&mut self) {
        self.font = None;
        self.selection = None;
        self.page_setup = None;
        self.document = None;
        self.documents = None;
    }

    pub fn ensure_selection(&mut self) -> Option<ComDispatch> {
        if let Some(sel) = &self.selection {
            return Some(sel.clone());
        }
        let docs = self.documents.as_ref()?;
        let app = docs.get_disp(dispid::DOCS_PARENT)?;
        let sel = app.get_disp(dispid::APP_SELECTION)?;
        self.selection = Some(sel.clone());
        Some(sel)
    }

    fn ensure_font(&mut self) -> Option<ComDispatch> {
        if let Some(f) = &self.font {
            return Some(f.clone());
        }
        let sel = self.ensure_selection()?;
        let f = sel.get_disp(dispid::SEL_FONT)?;
        self.font = Some(f.clone());
        Some(f)
    }

    fn ensure_page_setup(&mut self) -> Option<ComDispatch> {
        if let Some(ps) = &self.page_setup {
            return Some(ps.clone());
        }
        let doc = self.document.as_ref()?;
        let ps = doc.get_disp(dispid::DOC_PAGE_SETUP)?;
        self.page_setup = Some(ps.clone());
        Some(ps)
    }

    pub fn set_word_app(&mut self, app_disp: &ComDispatch, auto_add_doc: bool) -> bool {
        self.clear();
        let Some(docs) = app_disp.get_disp(dispid::APP_DOCUMENTS) else {
            return false;
        };
        let doc = if auto_add_doc {
            docs.call_disp(
                dispid::DOCS_ADD,
                &[
                    Variant::missing(),
                    Variant::missing(),
                    Variant::missing(),
                    Variant::missing(),
                ],
            )
        } else {
            None
        };
        self.documents = Some(docs);
        self.document = doc;
        if auto_add_doc {
            if self.document.is_none() {
                return false;
            }
            let _ = self.ensure_selection();
        }
        true
    }

    pub fn add_document(&mut self) -> bool {
        let Some(docs) = &self.documents else {
            return false;
        };
        let Some(doc) = docs.call_disp(
            dispid::DOCS_ADD,
            &[
                Variant::missing(),
                Variant::missing(),
                Variant::missing(),
                Variant::missing(),
            ],
        ) else {
            return false;
        };
        self.page_setup = None;
        self.font = None;
        self.selection = None;
        self.document = Some(doc);
        let _ = self.ensure_selection();
        true
    }

    pub fn open(&mut self, filename: &str) -> bool {
        let Some(docs) = &self.documents else {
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
        ];
        let Some(doc) = docs.call_disp(dispid::DOCS_OPEN, &args) else {
            return false;
        };
        self.page_setup = None;
        self.font = None;
        self.selection = None;
        self.document = Some(doc);
        let _ = self.ensure_selection();
        true
    }

    pub fn close(&mut self) -> bool {
        let Some(doc) = self.document.take() else {
            return false;
        };
        self.page_setup = None;
        self.font = None;
        self.selection = None;
        doc.call_method(
            dispid::DOC_CLOSE,
            &[Variant::missing(), Variant::missing(), Variant::missing()],
        )
        .is_ok()
    }

    pub fn save_as(&self, filename: &str) {
        if let Some(doc) = &self.document {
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
            ];
            let _ = doc.call_method(dispid::DOC_SAVE_AS, &args);
        }
    }

    pub fn run_macro(&self, macro_name: &str, extra_args: &[Variant]) -> bool {
        let app = self
            .document
            .as_ref()
            .and_then(|d| d.get_disp(dispid::DOC_APPLICATION))
            .or_else(|| {
                self.documents
                    .as_ref()
                    .and_then(|ds| ds.get_disp(dispid::DOCS_PARENT))
            });
        let Some(app) = app else {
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
        if let Some(doc) = &self.document {
            let _ = doc.call_method(dispid::DOC_PRINT_PREVIEW, &[]);
        }
    }

    pub fn close_print_preview(&self) {
        if let Some(doc) = &self.document {
            let _ = doc.call_method(dispid::DOC_CLOSE_PRINT_PREVIEW, &[]);
        }
    }

    pub fn activate_doc(&self) {
        if let Some(doc) = &self.document {
            let _ = doc.call_method(dispid::DOC_ACTIVATE, &[]);
        }
    }

    #[allow(clippy::too_many_arguments)]
    pub fn print_out(
        &self,
        background: bool,
        append: bool,
        range: i32,
        output_file_name: &str,
        from: &str,
        to: &str,
        item: i32,
        copies: i32,
        pages: &str,
        page_type: i32,
        print_to_file: bool,
        collate: bool,
        zoom_col: i32,
        zoom_row: i32,
        zoom_width: i32,
        zoom_height: i32,
    ) {
        let Some(doc) = &self.document else {
            return;
        };
        let opt_str = |s: &str| {
            if s.is_empty() {
                Variant::missing()
            } else {
                Variant::from_str(s)
            }
        };
        let args = [
            Variant::from_bool(background),
            Variant::from_bool(append),
            Variant::from_i32(range),
            opt_str(output_file_name),
            opt_str(from),
            opt_str(to),
            Variant::from_i32(item),
            Variant::from_i32(copies.max(1)),
            opt_str(pages),
            Variant::from_i32(page_type),
            Variant::from_bool(print_to_file),
            Variant::from_bool(collate),
            Variant::missing(), // ActivePrinterMacGX
            Variant::missing(), // ManualDuplexPrint
            Variant::from_i32(zoom_col),
            Variant::from_i32(zoom_row),
            Variant::from_i32(zoom_width),
            Variant::from_i32(zoom_height),
        ];
        let _ = doc.call_method(dispid::DOC_PRINT_OUT, &args);
    }

    pub fn keyboard_input(&mut self, kind: i32, text: &str) {
        let Some(sel) = self.ensure_selection() else {
            return;
        };
        match kind {
            0 => {
                let _ = sel.call_method(dispid::SEL_TYPE_TEXT, &[Variant::from_str(text)]);
            }
            1 => {
                let _ = sel.call_method(dispid::SEL_TYPE_PARAGRAPH, &[]);
            }
            2 => {
                let _ = sel.call_method(dispid::SEL_TYPE_BACKSPACE, &[]);
            }
            _ => {}
        }
    }

    pub fn select_all(&mut self) {
        let Some(sel) = self.ensure_selection() else {
            return;
        };
        let _ = sel.put_prop(dispid::SEL_START, Variant::from_i32(0));
        let len = sel.get_i32(dispid::SEL_STORY_LENGTH);
        let _ = sel.put_prop(dispid::SEL_END, Variant::from_i32(len));
    }

    pub fn go_to(&mut self, what: i32, which: i32, count: i32, name: &str) {
        let Some(sel) = self.ensure_selection() else {
            return;
        };
        let v_name = if name.is_empty() {
            Variant::missing()
        } else {
            Variant::from_str(name)
        };
        let _ = sel.call_method(
            dispid::SEL_GOTO,
            &[
                Variant::from_i32(what),
                Variant::from_i32(which),
                Variant::from_i32(count),
                v_name,
            ],
        );
    }

    pub fn move_selection(&mut self, dir_dispid: crate::com::DISPID, unit: i32, count: i32, extend: i32) {
        let Some(sel) = self.ensure_selection() else {
            return;
        };
        let _ = sel.call_method(
            dir_dispid,
            &[
                Variant::from_i32(unit),
                Variant::from_i32(count),
                Variant::from_i32(extend),
            ],
        );
    }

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

pub struct WordShapesState {
    pub form_id: Dword,
    pub unit_id: Dword,
    pub hwnd: Handle,
    pub shapes: Option<ComDispatch>,
}

impl WordShapesState {
    pub fn new(form_id: Dword, unit_id: Dword, hwnd: Handle) -> Self {
        Self {
            form_id,
            unit_id,
            hwnd,
            shapes: None,
        }
    }

    pub fn clear(&mut self) {
        self.shapes = None;
    }

    pub fn set_word_document(&mut self, doc_disp: &ComDispatch) -> bool {
        self.clear();
        let Some(shapes) = doc_disp.get_disp(dispid::DOC_SHAPES) else {
            return false;
        };
        self.shapes = Some(shapes);
        true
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
    ) -> bool {
        let Some(shapes) = &self.shapes else {
            return false;
        };
        shapes
            .call_method(
                dispid::SHAPES_ADD_PICTURE,
                &[
                    Variant::from_str(filename),
                    Variant::from_bool(link_to_file),
                    Variant::from_bool(save_with_doc),
                    Variant::from_f32(left),
                    Variant::from_f32(top),
                    Variant::from_f32(width),
                    Variant::from_f32(height),
                    Variant::missing(),
                ],
            )
            .is_ok()
    }

    pub fn add_shape(&self, shape_type: i32, left: f32, top: f32, width: f32, height: f32) -> bool {
        let Some(shapes) = &self.shapes else {
            return false;
        };
        shapes
            .call_method(
                dispid::SHAPES_ADD_SHAPE,
                &[
                    Variant::from_i32(shape_type),
                    Variant::from_f32(left),
                    Variant::from_f32(top),
                    Variant::from_f32(width),
                    Variant::from_f32(height),
                    Variant::missing(),
                ],
            )
            .is_ok()
    }

    pub fn add_textbox(
        &self,
        text: &str,
        orientation: i32,
        left: f32,
        top: f32,
        width: f32,
        height: f32,
    ) -> bool {
        let Some(shapes) = &self.shapes else {
            return false;
        };
        let Some(shape) = shapes.call_disp(
            dispid::SHAPES_ADD_TEXTBOX,
            &[
                Variant::from_i32(orientation),
                Variant::from_f32(left),
                Variant::from_f32(top),
                Variant::from_f32(width),
                Variant::from_f32(height),
                Variant::missing(),
            ],
        ) else {
            return false;
        };
        if !text.is_empty() {
            let _ = shape.call_method(dispid::SHAPE_SELECT, &[Variant::missing()]);
            if let Some(app) = shapes.get_disp(dispid::SHAPES_APPLICATION) {
                if let Some(sel) = app.get_disp(dispid::APP_SELECTION) {
                    let _ = sel.put_prop(dispid::SEL_TEXT, Variant::from_str(text));
                }
            }
        }
        true
    }

    #[allow(clippy::too_many_arguments)]
    pub fn add_text_effect(
        &self,
        text: &str,
        preset: i32,
        font_name: &str,
        font_size: f32,
        bold: bool,
        italic: bool,
        left: f32,
        top: f32,
    ) -> bool {
        let Some(shapes) = &self.shapes else {
            return false;
        };
        // 注意：Word Shapes.AddTextEffect 第 1 参为 PresetTextEffect，第 2 参为 Text
        shapes
            .call_method(
                dispid::SHAPES_ADD_TEXT_EFFECT,
                &[
                    Variant::from_i32(preset),
                    Variant::from_str(text),
                    Variant::from_str(font_name),
                    Variant::from_f32(font_size),
                    Variant::from_i32(if bold { -1 } else { 0 }),
                    Variant::from_i32(if italic { -1 } else { 0 }),
                    Variant::from_f32(left),
                    Variant::from_f32(top),
                    Variant::missing(),
                ],
            )
            .is_ok()
    }
}

pub enum UnitState {
    WordApp(WordAppState),
    WordDocuments(WordDocumentsState),
    WordShapes(WordShapesState),
}

impl UnitState {
    pub fn kind(&self) -> UnitKind {
        match self {
            UnitState::WordApp(_) => UnitKind::WordApp,
            UnitState::WordDocuments(_) => UnitKind::WordDocuments,
            UnitState::WordShapes(_) => UnitKind::WordShapes,
        }
    }

    pub fn ids(&self) -> (Dword, Dword) {
        match self {
            UnitState::WordApp(s) => (s.form_id, s.unit_id),
            UnitState::WordDocuments(s) => (s.form_id, s.unit_id),
            UnitState::WordShapes(s) => (s.form_id, s.unit_id),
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
        UnitKind::WordApp => UnitState::WordApp(WordAppState::new(form_id, unit_id, hwnd)),
        UnitKind::WordDocuments => {
            UnitState::WordDocuments(WordDocumentsState::new(form_id, unit_id, hwnd))
        }
        UnitKind::WordShapes => UnitState::WordShapes(WordShapesState::new(form_id, unit_id, hwnd)),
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

pub unsafe fn with_app_mut<R>(unit: UnitRef, f: impl FnOnce(&mut WordAppState) -> R) -> Option<R> {
    let p = find_state_by_unit_ref(unit);
    if p.is_null() {
        return None;
    }
    match &mut *p {
        UnitState::WordApp(s) => Some(f(s)),
        _ => None,
    }
}

pub unsafe fn with_documents_mut<R>(
    unit: UnitRef,
    f: impl FnOnce(&mut WordDocumentsState) -> R,
) -> Option<R> {
    let p = find_state_by_unit_ref(unit);
    if p.is_null() {
        return None;
    }
    match &mut *p {
        UnitState::WordDocuments(s) => Some(f(s)),
        _ => None,
    }
}

pub unsafe fn with_shapes_mut<R>(
    unit: UnitRef,
    f: impl FnOnce(&mut WordShapesState) -> R,
) -> Option<R> {
    let p = find_state_by_unit_ref(unit);
    if p.is_null() {
        return None;
    }
    match &mut *p {
        UnitState::WordShapes(s) => Some(f(s)),
        _ => None,
    }
}
