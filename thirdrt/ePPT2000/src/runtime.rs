//! PowerPoint2000 支持库组件窗口宿主与运行时状态（PPT程序 / PPT文稿 / PPT播放）。
//!
//! - 纯 Win32 轻量窗口类（设计期居中绘制嵌入的 24×24 位图图标，运行期零额外开销）；
//! - 完整实现 3 类组件全部自定义属性（10 + 65 + 8 = 83 项）与 48 条命令逻辑；
//! - `Drop` 自动解绑 `IConnectionPoint` 事件订阅并释放所有 COM `IDispatch` 引用。

#![allow(dead_code)]

use core::cell::RefCell;
use core::ffi::{c_char, c_void, CStr};
use core::ptr;
use std::ffi::CString;
use std::sync::Once;

use edk::abi::*;
use edk::ui::win32 as win;

use crate::com::{ComDispatch, PptEventSubscription, PptEventTarget, Variant};

// ============================================================================
// 1. PowerPoint Automation DISPIDs（对齐 PowerPoint 9..16 / WPS 演示）
// ============================================================================

pub mod dispid {
    use crate::com::DISPID;

    // _Application
    pub const APP_PRESENTATIONS: DISPID = 2001;
    pub const APP_ACTIVE_WINDOW: DISPID = 2004;
    pub const APP_SLIDE_SHOW_WINDOWS: DISPID = 2006;
    pub const APP_CAPTION: DISPID = 2009;
    pub const APP_VERSION: DISPID = 2014;
    pub const APP_QUIT: DISPID = 2021;
    pub const APP_RUN: DISPID = 2022;
    pub const APP_LEFT: DISPID = 2025;
    pub const APP_TOP: DISPID = 2026;
    pub const APP_WIDTH: DISPID = 2027;
    pub const APP_HEIGHT: DISPID = 2028;
    pub const APP_WINDOW_STATE: DISPID = 2029;
    pub const APP_VISIBLE: DISPID = 2030;
    pub const APP_ACTIVATE: DISPID = 2033;

    // DocumentWindow / View
    pub const DOCWIN_VIEW: DISPID = 2004;
    pub const DOCWIN_VIEW_TYPE: DISPID = 2006;
    pub const DOCWIN_BLACK_AND_WHITE: DISPID = 2007;
    pub const VIEW_ZOOM: DISPID = 2004;

    // Presentations / _Presentation
    pub const PRES_COL_ITEM: DISPID = 0;
    pub const PRES_COL_APPLICATION: DISPID = 2001;
    pub const PRES_COL_ADD: DISPID = 2003;
    pub const PRES_COL_OPEN: DISPID = 2004;
    pub const PRES_APPLY_TEMPLATE: DISPID = 2007;
    pub const PRES_SLIDES: DISPID = 2011;
    pub const PRES_PAGE_SETUP: DISPID = 2012;
    pub const PRES_SLIDE_SHOW_SETTINGS: DISPID = 2015;
    pub const PRES_PRINT_OUT: DISPID = 2034;
    pub const PRES_SAVE_AS: DISPID = 2036;
    pub const PRES_CLOSE: DISPID = 2039;

    // Slides / _Slide / SlideRange
    pub const SLIDES_ITEM: DISPID = 0;
    pub const SLIDES_COUNT: DISPID = 11;
    pub const SLIDES_ADD: DISPID = 2004;
    pub const SLIDE_SHAPES: DISPID = 2003;
    pub const SLIDE_TRANSITION: DISPID = 2005;
    pub const SLIDE_BACKGROUND: DISPID = 2007;
    pub const SLIDE_LAYOUT: DISPID = 2014;
    pub const SLIDE_DELETE: DISPID = 2016;
    pub const SLIDE_INDEX: DISPID = 2018;
    pub const SLIDE_DISPLAY_MASTER_SHAPES: DISPID = 2020;
    pub const SLIDE_FOLLOW_MASTER_BG: DISPID = 2021;

    // Shapes / Shape / ShapeRange
    pub const SHAPES_ITEM: DISPID = 0;
    pub const SHAPES_ADD_PICTURE: DISPID = 15;
    pub const SHAPES_ADD_SHAPE: DISPID = 17;
    pub const SHAPES_ADD_TEXT_EFFECT: DISPID = 18;
    pub const SHAPES_ADD_TEXTBOX: DISPID = 19;
    pub const SHAPES_ADD_MEDIA_OBJECT: DISPID = 2011;
    pub const SHAPE_FILL: DISPID = 107;
    pub const SHAPE_TEXT_FRAME: DISPID = 121;
    pub const SHAPE_ANIMATION_SETTINGS: DISPID = 2006;

    // FillFormat / ColorFormat
    pub const FILL_ONE_COLOR_GRADIENT: DISPID = 11;
    pub const FILL_PATTERNED: DISPID = 12;
    pub const FILL_PRESET_GRADIENT: DISPID = 13;
    pub const FILL_PRESET_TEXTURED: DISPID = 14;
    pub const FILL_TWO_COLOR_GRADIENT: DISPID = 16;
    pub const FILL_USER_PICTURE: DISPID = 17;
    pub const FILL_BACK_COLOR: DISPID = 100;
    pub const FILL_FORE_COLOR: DISPID = 101;
    pub const FILL_TRANSPARENCY: DISPID = 111;
    pub const FILL_VISIBLE: DISPID = 113;
    pub const COLOR_RGB: DISPID = 0;

    // TextFrame / TextRange / ParagraphFormat / Font
    pub const TF_MARGIN_BOTTOM: DISPID = 100;
    pub const TF_MARGIN_LEFT: DISPID = 101;
    pub const TF_MARGIN_RIGHT: DISPID = 102;
    pub const TF_MARGIN_TOP: DISPID = 103;
    pub const TF_TEXT_RANGE: DISPID = 2004;
    pub const TF_HORIZONTAL_ANCHOR: DISPID = 2006;
    pub const TF_VERTICAL_ANCHOR: DISPID = 2007;
    pub const TF_AUTO_SIZE: DISPID = 2008;
    pub const TF_WORD_WRAP: DISPID = 2009;
    pub const TR_TEXT: DISPID = 0;
    pub const TR_FONT: DISPID = 2022;
    pub const TR_PARAGRAPH_FORMAT: DISPID = 2023;
    pub const PARA_ALIGNMENT: DISPID = 2003;
    pub const PARA_BASELINE_ALIGNMENT: DISPID = 2011;
    pub const FONT_COLOR: DISPID = 2003;
    pub const FONT_BOLD: DISPID = 2004;
    pub const FONT_ITALIC: DISPID = 2005;
    pub const FONT_EMBOSS: DISPID = 2007;
    pub const FONT_UNDERLINE: DISPID = 2008;
    pub const FONT_SUBSCRIPT: DISPID = 2009;
    pub const FONT_SUPERSCRIPT: DISPID = 2010;
    pub const FONT_BASELINE_OFFSET: DISPID = 2011;
    pub const FONT_EMBEDDED: DISPID = 2012;
    pub const FONT_EMBEDDABLE: DISPID = 2013;
    pub const FONT_SIZE: DISPID = 2014;
    pub const FONT_NAME: DISPID = 2015;
    pub const FONT_NAME_FAR_EAST: DISPID = 2016;
    pub const FONT_AUTO_ROTATE_NUMBERS: DISPID = 2018;

    // PageSetup
    pub const PAGE_FIRST_SLIDE_NUMBER: DISPID = 2003;
    pub const PAGE_SLIDE_HEIGHT: DISPID = 2004;
    pub const PAGE_SLIDE_WIDTH: DISPID = 2005;
    pub const PAGE_SLIDE_SIZE: DISPID = 2006;
    pub const PAGE_NOTES_ORIENTATION: DISPID = 2007;
    pub const PAGE_SLIDE_ORIENTATION: DISPID = 2008;

    // SlideShowTransition / SoundEffect
    pub const TRANS_ADVANCE_ON_CLICK: DISPID = 2003;
    pub const TRANS_ADVANCE_ON_TIME: DISPID = 2004;
    pub const TRANS_ADVANCE_TIME: DISPID = 2005;
    pub const TRANS_ENTRY_EFFECT: DISPID = 2006;
    pub const TRANS_HIDDEN: DISPID = 2007;
    pub const TRANS_LOOP_SOUND: DISPID = 2008;
    pub const TRANS_SOUND_EFFECT: DISPID = 2009;
    pub const TRANS_SPEED: DISPID = 2010;
    pub const SOUND_NAME: DISPID = 2003;
    pub const SOUND_TYPE: DISPID = 2004;
    pub const SOUND_IMPORT_FROM_FILE: DISPID = 2005;

    // AnimationSettings / PlaySettings
    pub const ANI_DIM_COLOR: DISPID = 2003;
    pub const ANI_SOUND_EFFECT: DISPID = 2004;
    pub const ANI_ENTRY_EFFECT: DISPID = 2005;
    pub const ANI_AFTER_EFFECT: DISPID = 2006;
    pub const ANI_ORDER: DISPID = 2007;
    pub const ANI_ADVANCE_MODE: DISPID = 2008;
    pub const ANI_ADVANCE_TIME: DISPID = 2009;
    pub const ANI_PLAY_SETTINGS: DISPID = 2010;
    pub const ANI_TEXT_LEVEL_EFFECT: DISPID = 2011;
    pub const ANI_TEXT_UNIT_EFFECT: DISPID = 2012;
    pub const ANI_ANIMATE: DISPID = 2013;
    pub const ANI_ANIMATE_BACKGROUND: DISPID = 2014;
    pub const ANI_ANIMATE_TEXT_REVERSE: DISPID = 2015;
    pub const ANI_CHART_UNIT_EFFECT: DISPID = 2016;
    pub const PLAYSET_HIDE_NOT_PLAYING: DISPID = 2004;
    pub const PLAYSET_LOOP_UNTIL_STOPPED: DISPID = 2005;
    pub const PLAYSET_PLAY_ON_ENTRY: DISPID = 2006;
    pub const PLAYSET_REWIND_MOVIE: DISPID = 2007;
    pub const PLAYSET_PAUSE_ANIMATION: DISPID = 2008;
    pub const PLAYSET_STOP_AFTER_SLIDES: DISPID = 2009;

    // SlideShowSettings / SlideShowWindows / SlideShowWindow / SlideShowView
    pub const SSS_APPLICATION: DISPID = 2001;
    pub const SSS_POINTER_COLOR: DISPID = 2003;
    pub const SSS_STARTING_SLIDE: DISPID = 2005;
    pub const SSS_ENDING_SLIDE: DISPID = 2006;
    pub const SSS_ADVANCE_MODE: DISPID = 2007;
    pub const SSS_RUN: DISPID = 2008;
    pub const SSS_LOOP_UNTIL_STOPPED: DISPID = 2009;
    pub const SSS_SHOW_TYPE: DISPID = 2010;
    pub const SSS_SHOW_WITH_NARRATION: DISPID = 2011;
    pub const SSS_SHOW_WITH_ANIMATION: DISPID = 2012;
    pub const SSWINS_ITEM: DISPID = 0;
    pub const SSWIN_VIEW: DISPID = 2003;
    pub const SSVIEW_POINTER_TYPE: DISPID = 2005;
    pub const SSVIEW_POINTER_COLOR: DISPID = 2012;
    pub const SSVIEW_DRAW_LINE: DISPID = 2015;
    pub const SSVIEW_ERASE_DRAWING: DISPID = 2016;
    pub const SSVIEW_FIRST: DISPID = 2017;
    pub const SSVIEW_LAST: DISPID = 2018;
    pub const SSVIEW_NEXT: DISPID = 2019;
    pub const SSVIEW_PREVIOUS: DISPID = 2020;
    pub const SSVIEW_GOTO_SLIDE: DISPID = 2021;
    pub const SSVIEW_EXIT: DISPID = 2025;
}

/// 创建 PowerPoint 自动化对象时按序尝试的 ProgID（Microsoft PowerPoint 优先，自动兼容 WPS 演示）。
pub const PPT_PROG_IDS: &[&str] = &[
    "PowerPoint.Application",
    "WPP.Application",
    "Kwpp.Application",
];

// ============================================================================
// 2. 嵌入设计期位图资源 & 纯 Win32 非可视组件绘制
// ============================================================================

const BMP_PPT_APP: &[u8] = include_bytes!("../res/PPTApp.bmp");
const BMP_PPT_PRE: &[u8] = include_bytes!("../res/PPTPresentations.bmp");
const BMP_PPT_PLAY: &[u8] = include_bytes!("../res/PPTPlay.bmp");

#[derive(Copy, Clone, PartialEq, Eq)]
pub enum UnitKind {
    PptApp = 1,
    PptPresentations = 2,
    PptPlay = 3,
}

impl UnitKind {
    fn bmp_bytes(self) -> &'static [u8] {
        match self {
            UnitKind::PptApp => BMP_PPT_APP,
            UnitKind::PptPresentations => BMP_PPT_PRE,
            UnitKind::PptPlay => BMP_PPT_PLAY,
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

const UNIT_CLASS_NAME: &str = "_OE_ePPT2000_Unit";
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
                BMP_PPT_APP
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
                BMP_PPT_APP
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

#[inline]
fn tristate_to_ebool(v: i32) -> i32 {
    if v != 0 { 1 } else { 0 }
}

// ============================================================================
// 4. 三类组件状态对象
// ============================================================================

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

pub struct PptPresentationsState {
    pub form_id: Dword,
    pub unit_id: Dword,
    pub hwnd: Handle,
    pub presentations: Option<ComDispatch>,
    pub presentation: Option<ComDispatch>,
    pub slides: Option<ComDispatch>,
    pub slide: Option<ComDispatch>,
    pub shapes: Option<ComDispatch>,
    pub shape: Option<ComDispatch>,
}

impl PptPresentationsState {
    pub fn new(form_id: Dword, unit_id: Dword, hwnd: Handle) -> Self {
        Self {
            form_id,
            unit_id,
            hwnd,
            presentations: None,
            presentation: None,
            slides: None,
            slide: None,
            shapes: None,
            shape: None,
        }
    }

    pub fn clear(&mut self) {
        self.shape = None;
        self.shapes = None;
        self.slide = None;
        self.slides = None;
        self.presentation = None;
        self.presentations = None;
    }

    fn ensure_presentation(&mut self) -> Option<ComDispatch> {
        if let Some(p) = &self.presentation {
            return Some(p.clone());
        }
        let pres_col = self.presentations.as_ref()?;
        let p = pres_col.call_disp(dispid::PRES_COL_ITEM, &[Variant::from_i32(1)])?;
        self.presentation = Some(p.clone());
        Some(p)
    }

    fn ensure_slides(&mut self) -> Option<ComDispatch> {
        if let Some(s) = &self.slides {
            return Some(s.clone());
        }
        let pre = self.ensure_presentation()?;
        let s = pre.get_disp(dispid::PRES_SLIDES)?;
        self.slides = Some(s.clone());
        Some(s)
    }

    fn ensure_slide(&mut self) -> Option<ComDispatch> {
        if let Some(s) = &self.slide {
            return Some(s.clone());
        }
        let slides = self.ensure_slides()?;
        let s = slides.call_disp(dispid::SLIDES_ITEM, &[Variant::from_i32(1)])?;
        self.slide = Some(s.clone());
        Some(s)
    }

    fn ensure_shapes(&mut self) -> Option<ComDispatch> {
        let slide = self.ensure_slide()?;
        let shapes = slide.get_disp(dispid::SLIDE_SHAPES)?;
        self.shapes = Some(shapes.clone());
        Some(shapes)
    }

    fn ensure_shape(&mut self) -> Option<ComDispatch> {
        if let Some(sh) = &self.shape {
            return Some(sh.clone());
        }
        let shapes = self.ensure_shapes()?;
        let sh = shapes.call_disp(dispid::SHAPES_ITEM, &[Variant::from_i32(1)])?;
        self.shape = Some(sh.clone());
        Some(sh)
    }

    pub fn set_app(&mut self, app_disp: &ComDispatch, add_new: bool) -> bool {
        self.clear();
        let Some(pres_col) = app_disp.get_disp(dispid::APP_PRESENTATIONS) else {
            return false;
        };
        let pre = if add_new {
            let Some(p) = pres_col.call_disp(dispid::PRES_COL_ADD, &[Variant::from_tristate(true)])
            else {
                self.presentations = Some(pres_col);
                return false;
            };
            Some(p)
        } else {
            None
        };
        self.presentations = Some(pres_col);
        self.presentation = pre;
        true
    }

    pub fn run_macro(&self, macro_name: &str, extra_args: &[Variant]) -> bool {
        let Some(pres_col) = &self.presentations else {
            return false;
        };
        let Some(app) = pres_col.get_disp(dispid::PRES_COL_APPLICATION) else {
            return false;
        };
        let mut items = Vec::with_capacity(extra_args.len().min(20));
        for a in extra_args.iter().take(20) {
            items.push(a.clone());
        }
        let Some(sa) = Variant::from_variant_safearray(&items) else {
            return false;
        };
        app.call_method(dispid::APP_RUN, &[Variant::from_str(macro_name), sa])
            .is_ok()
    }

    pub fn open(&mut self, file: &str, read_only: bool, untitled: bool, with_window: bool) -> bool {
        let Some(pres_col) = &self.presentations else {
            return false;
        };
        let Some(pre) = pres_col.call_disp(
            dispid::PRES_COL_OPEN,
            &[
                Variant::from_str(file),
                Variant::from_tristate(read_only),
                Variant::from_tristate(untitled),
                Variant::from_tristate(with_window),
            ],
        ) else {
            return false;
        };
        self.shape = None;
        self.shapes = None;
        self.slide = None;
        self.slides = None;
        self.presentation = Some(pre);
        true
    }

    pub fn save_as(&self, file: &str, format: i32, embed_fonts: bool) -> bool {
        let Some(pre) = &self.presentation else {
            return false;
        };
        pre.call_method(
            dispid::PRES_SAVE_AS,
            &[
                Variant::from_str(file),
                Variant::from_i32(format),
                Variant::from_tristate(embed_fonts),
            ],
        )
        .is_ok()
    }

    pub fn close(&mut self) -> bool {
        let Some(pre) = self.presentation.take() else {
            return false;
        };
        self.shape = None;
        self.shapes = None;
        self.slide = None;
        self.slides = None;
        pre.call_method(dispid::PRES_CLOSE, &[]).is_ok()
    }

    pub fn print_out(
        &self,
        from: i32,
        to: i32,
        print_to_file: &str,
        copies: i32,
        collate: bool,
    ) -> bool {
        let Some(pre) = &self.presentation else {
            return false;
        };
        pre.call_method(
            dispid::PRES_PRINT_OUT,
            &[
                Variant::from_i32(from),
                Variant::from_i32(to),
                Variant::from_str(print_to_file),
                Variant::from_i32(copies.max(1)),
                Variant::from_tristate(collate),
            ],
        )
        .is_ok()
    }

    pub fn apply_template(&self, template_name: &str) -> bool {
        let Some(pre) = &self.presentation else {
            return false;
        };
        pre.call_method(dispid::PRES_APPLY_TEMPLATE, &[Variant::from_str(template_name)])
            .is_ok()
    }

    pub fn insert_new_slide(&mut self, index: i32, layout: i32) -> bool {
        let Some(slides) = self.ensure_slides() else {
            return false;
        };
        let actual_idx = if index == -1 {
            slides.get_i32(dispid::SLIDES_COUNT) + 1
        } else {
            index
        };
        let Some(slide) = slides.call_disp(
            dispid::SLIDES_ADD,
            &[Variant::from_i32(actual_idx), Variant::from_i32(layout)],
        ) else {
            return false;
        };
        self.shape = None;
        self.shapes = None;
        self.slide = Some(slide);
        true
    }

    pub fn delete_slide(&mut self, index: i32) -> bool {
        let Some(slides) = self.ensure_slides() else {
            return false;
        };
        let Some(sr) = slides.call_disp(dispid::SLIDES_ITEM, &[Variant::from_i32(index)]) else {
            return false;
        };
        self.shape = None;
        self.shapes = None;
        self.slide = None;
        sr.call_method(dispid::SLIDE_DELETE, &[]).is_ok()
    }

    pub fn delete_all_slides(&mut self) -> bool {
        let Some(slides) = self.ensure_slides() else {
            return false;
        };
        self.shape = None;
        self.shapes = None;
        self.slide = None;
        let mut safety = 0;
        loop {
            let count = slides.get_i32(dispid::SLIDES_COUNT);
            if count <= 0 || safety > 100_000 {
                break;
            }
            safety += 1;
            let Some(sr) = slides.call_disp(dispid::SLIDES_ITEM, &[Variant::from_i32(count)]) else {
                return false;
            };
            if sr.call_method(dispid::SLIDE_DELETE, &[]).is_err() {
                return false;
            }
        }
        true
    }

    pub fn add_media_object(
        &mut self,
        file: &str,
        left: i32,
        top: i32,
        width: i32,
        height: i32,
    ) -> bool {
        let Some(shapes) = self.ensure_shapes() else {
            return false;
        };
        let Some(sh) = shapes.call_disp(
            dispid::SHAPES_ADD_MEDIA_OBJECT,
            &[
                Variant::from_str(file),
                Variant::from_f32(left as f32),
                Variant::from_f32(top as f32),
                Variant::from_f32(width as f32),
                Variant::from_f32(height as f32),
            ],
        ) else {
            return false;
        };
        self.shape = Some(sh);
        true
    }

    #[allow(clippy::too_many_arguments)]
    pub fn add_picture(
        &mut self,
        file: &str,
        link: bool,
        save: bool,
        left: i32,
        top: i32,
        width: i32,
        height: i32,
    ) -> bool {
        let Some(shapes) = self.ensure_shapes() else {
            return false;
        };
        let Some(sh) = shapes.call_disp(
            dispid::SHAPES_ADD_PICTURE,
            &[
                Variant::from_str(file),
                Variant::from_tristate(link),
                Variant::from_tristate(save),
                Variant::from_f32(left as f32),
                Variant::from_f32(top as f32),
                Variant::from_f32(width as f32),
                Variant::from_f32(height as f32),
            ],
        ) else {
            return false;
        };
        self.shape = Some(sh);
        true
    }

    pub fn add_shape(
        &mut self,
        shape_type: i32,
        left: i32,
        top: i32,
        width: i32,
        height: i32,
    ) -> bool {
        let Some(shapes) = self.ensure_shapes() else {
            return false;
        };
        let Some(sh) = shapes.call_disp(
            dispid::SHAPES_ADD_SHAPE,
            &[
                Variant::from_i32(shape_type),
                Variant::from_f32(left as f32),
                Variant::from_f32(top as f32),
                Variant::from_f32(width as f32),
                Variant::from_f32(height as f32),
            ],
        ) else {
            return false;
        };
        self.shape = Some(sh);
        true
    }

    #[allow(clippy::too_many_arguments)]
    pub fn add_text_effect(
        &mut self,
        preset: i32,
        text: &str,
        font_name: &str,
        font_size: i32,
        bold: bool,
        italic: bool,
        left: i32,
        top: i32,
    ) -> bool {
        let Some(shapes) = self.ensure_shapes() else {
            return false;
        };
        let Some(sh) = shapes.call_disp(
            dispid::SHAPES_ADD_TEXT_EFFECT,
            &[
                Variant::from_i32(preset),
                Variant::from_str(text),
                Variant::from_str(font_name),
                Variant::from_f32(font_size as f32),
                Variant::from_tristate(bold),
                Variant::from_tristate(italic),
                Variant::from_f32(left as f32),
                Variant::from_f32(top as f32),
            ],
        ) else {
            return false;
        };
        self.shape = Some(sh);
        true
    }

    #[allow(clippy::too_many_arguments)]
    pub fn add_textbox(
        &mut self,
        text: &str,
        orient: i32,
        left: i32,
        top: i32,
        width: i32,
        height: i32,
        auto_size: bool,
        margin_left: i32,
        margin_right: i32,
        margin_top: i32,
        margin_bottom: i32,
        word_wrap: bool,
        h_anchor: i32,
        v_anchor: i32,
    ) -> bool {
        let Some(shapes) = self.ensure_shapes() else {
            return false;
        };
        let Some(sh) = shapes.call_disp(
            dispid::SHAPES_ADD_TEXTBOX,
            &[
                Variant::from_i32(orient),
                Variant::from_f32(left as f32),
                Variant::from_f32(top as f32),
                Variant::from_f32(width as f32),
                Variant::from_f32(height as f32),
            ],
        ) else {
            return false;
        };
        let Some(tf) = sh.get_disp(dispid::SHAPE_TEXT_FRAME) else {
            self.shape = Some(sh);
            return false;
        };
        let Some(tr) = tf.get_disp(dispid::TF_TEXT_RANGE) else {
            self.shape = Some(sh);
            return false;
        };
        let _ = tr.put_prop(dispid::TR_TEXT, Variant::from_str(text));
        let _ = tf.put_prop(dispid::TF_AUTO_SIZE, Variant::from_i32(if auto_size { 1 } else { 0 }));
        let _ = tf.put_prop(dispid::TF_MARGIN_LEFT, Variant::from_f32(margin_left as f32));
        let _ = tf.put_prop(dispid::TF_MARGIN_RIGHT, Variant::from_f32(margin_right as f32));
        let _ = tf.put_prop(dispid::TF_MARGIN_TOP, Variant::from_f32(margin_top as f32));
        let _ = tf.put_prop(dispid::TF_MARGIN_BOTTOM, Variant::from_f32(margin_bottom as f32));
        let _ = tf.put_prop(dispid::TF_WORD_WRAP, Variant::from_tristate(word_wrap));
        let _ = tf.put_prop(dispid::TF_HORIZONTAL_ANCHOR, Variant::from_i32(h_anchor));
        let _ = tf.put_prop(dispid::TF_VERTICAL_ANCHOR, Variant::from_i32(v_anchor));
        self.shape = Some(sh);
        true
    }

    fn prepare_slide_bg_fill(&mut self, display_master_shapes: bool) -> Option<ComDispatch> {
        let slide = self.ensure_slide()?;
        let slides = self.ensure_slides()?;
        let idx = slide.get_i32(dispid::SLIDE_INDEX);
        let sr = slides.call_disp(dispid::SLIDES_ITEM, &[Variant::from_i32(idx)])?;
        let _ = sr.put_prop(dispid::SLIDE_FOLLOW_MASTER_BG, Variant::from_tristate(false));
        let _ = sr.put_prop(
            dispid::SLIDE_DISPLAY_MASTER_SHAPES,
            Variant::from_tristate(display_master_shapes),
        );
        let bg = sr.get_disp(dispid::SLIDE_BACKGROUND)?;
        let fill = bg.get_disp(dispid::SHAPE_FILL)?;
        let _ = fill.put_prop(dispid::FILL_VISIBLE, Variant::from_tristate(true));
        let _ = fill.put_prop(dispid::FILL_TRANSPARENCY, Variant::from_f32(0.0));
        Some(fill)
    }

    pub fn add_solid_bkg(&mut self, color: i32, style: i32, variant: i32, degree: f32) -> bool {
        let Some(fill) = self.prepare_slide_bg_fill(false) else {
            return false;
        };
        let Some(fc) = fill.get_disp(dispid::FILL_FORE_COLOR) else {
            return false;
        };
        let _ = fc.put_prop(dispid::COLOR_RGB, Variant::from_i32(color));
        fill.call_method(
            dispid::FILL_ONE_COLOR_GRADIENT,
            &[
                Variant::from_i32(style),
                Variant::from_i32(variant),
                Variant::from_f32(degree),
            ],
        )
        .is_ok()
    }

    pub fn add_two_color_gradient_bkg(
        &mut self,
        style: i32,
        color1: i32,
        color2: i32,
        variant: i32,
    ) -> bool {
        let Some(fill) = self.prepare_slide_bg_fill(true) else {
            return false;
        };
        let Some(bc) = fill.get_disp(dispid::FILL_BACK_COLOR) else {
            return false;
        };
        let _ = bc.put_prop(dispid::COLOR_RGB, Variant::from_i32(color1));
        let Some(fc) = fill.get_disp(dispid::FILL_FORE_COLOR) else {
            return false;
        };
        let _ = fc.put_prop(dispid::COLOR_RGB, Variant::from_i32(color2));
        fill.call_method(
            dispid::FILL_TWO_COLOR_GRADIENT,
            &[Variant::from_i32(style), Variant::from_i32(variant)],
        )
        .is_ok()
    }

    pub fn add_preset_gradient_bkg(&mut self, style: i32, preset: i32, variant: i32) -> bool {
        let Some(fill) = self.prepare_slide_bg_fill(true) else {
            return false;
        };
        // PowerPoint FillFormat.PresetGradient(Style, Variant, PresetGradientType)
        fill.call_method(
            dispid::FILL_PRESET_GRADIENT,
            &[
                Variant::from_i32(style),
                Variant::from_i32(variant),
                Variant::from_i32(preset),
            ],
        )
        .is_ok()
    }

    pub fn add_patterned_bkg(&mut self, pattern: i32) -> bool {
        let Some(fill) = self.prepare_slide_bg_fill(true) else {
            return false;
        };
        fill.call_method(dispid::FILL_PATTERNED, &[Variant::from_i32(pattern)])
            .is_ok()
    }

    pub fn add_preset_textured_bkg(&mut self, texture: i32) -> bool {
        let Some(fill) = self.prepare_slide_bg_fill(true) else {
            return false;
        };
        fill.call_method(dispid::FILL_PRESET_TEXTURED, &[Variant::from_i32(texture)])
            .is_ok()
    }

    pub fn add_picture_bkg(&mut self, file: &str) -> bool {
        let Some(fill) = self.prepare_slide_bg_fill(true) else {
            return false;
        };
        fill.call_method(dispid::FILL_USER_PICTURE, &[Variant::from_str(file)])
            .is_ok()
    }

    fn current_shape_text_range(&mut self) -> Option<ComDispatch> {
        let sh = self.ensure_shape()?;
        let tf = sh.get_disp(dispid::SHAPE_TEXT_FRAME)?;
        tf.get_disp(dispid::TF_TEXT_RANGE)
    }

    fn active_doc_window(&self) -> Option<ComDispatch> {
        let pres_col = self.presentations.as_ref()?;
        let app = pres_col.get_disp(dispid::PRES_COL_APPLICATION)?;
        app.get_disp(dispid::APP_ACTIVE_WINDOW)
    }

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

pub enum UnitState {
    PptApp(PptAppState),
    PptPresentations(PptPresentationsState),
    PptPlay(PptPlayState),
}

impl UnitState {
    pub fn kind(&self) -> UnitKind {
        match self {
            UnitState::PptApp(_) => UnitKind::PptApp,
            UnitState::PptPresentations(_) => UnitKind::PptPresentations,
            UnitState::PptPlay(_) => UnitKind::PptPlay,
        }
    }

    pub fn ids(&self) -> (Dword, Dword) {
        match self {
            UnitState::PptApp(s) => (s.form_id, s.unit_id),
            UnitState::PptPresentations(s) => (s.form_id, s.unit_id),
            UnitState::PptPlay(s) => (s.form_id, s.unit_id),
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
        UnitKind::PptApp => UnitState::PptApp(PptAppState::new(form_id, unit_id, hwnd)),
        UnitKind::PptPresentations => {
            UnitState::PptPresentations(PptPresentationsState::new(form_id, unit_id, hwnd))
        }
        UnitKind::PptPlay => UnitState::PptPlay(PptPlayState::new(form_id, unit_id, hwnd)),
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

pub unsafe fn with_app_mut<R>(unit: UnitRef, f: impl FnOnce(&mut PptAppState) -> R) -> Option<R> {
    let p = find_state_by_unit_ref(unit);
    if p.is_null() {
        return None;
    }
    match &mut *p {
        UnitState::PptApp(s) => Some(f(s)),
        _ => None,
    }
}

pub unsafe fn with_pre_mut<R>(
    unit: UnitRef,
    f: impl FnOnce(&mut PptPresentationsState) -> R,
) -> Option<R> {
    let p = find_state_by_unit_ref(unit);
    if p.is_null() {
        return None;
    }
    match &mut *p {
        UnitState::PptPresentations(s) => Some(f(s)),
        _ => None,
    }
}

pub unsafe fn with_play_mut<R>(unit: UnitRef, f: impl FnOnce(&mut PptPlayState) -> R) -> Option<R> {
    let p = find_state_by_unit_ref(unit);
    if p.is_null() {
        return None;
    }
    match &mut *p {
        UnitState::PptPlay(s) => Some(f(s)),
        _ => None,
    }
}
