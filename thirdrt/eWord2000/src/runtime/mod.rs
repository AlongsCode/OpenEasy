//! Word2000 支持库组件窗口宿主与运行时状态（Word程序 / Word文档集 / Word图形）。
//!
//! - 纯 Win32 轻量窗口类（设计期居中绘制嵌入的 24×24 位图图标，运行期自动隐藏）；
//! - 完整实现 3 类组件全部自定义属性（13 + 57 + 0 = 70 项）与 33 条命令逻辑；
//! - `Drop` 自动解绑 `IConnectionPoint` 事件订阅并释放所有 COM `IDispatch` 引用。

#![allow(dead_code)]

use core::ffi::c_void;
use core::ptr;

use edk::abi::*;
use edk::ui::win32 as win;

mod app;
pub mod dispid;
mod documents;
mod documents_props;
mod shapes;
mod window;

pub use app::WordAppState;
pub use documents::WordDocumentsState;
pub use shapes::WordShapesState;
pub use window::UnitKind;

use window::{ensure_unit_window_class, unit_wnd_proc, UNIT_CLASS_NAME};

/// 创建 Word 自动化对象时按序尝试的 ProgID（优先尝试 Microsoft Word，失败后默认回退到 WPS 文字）。
pub const WORD_PROG_IDS: &[&str] = &["Word.Application", "KWPS.Application", "Kwps.Application"];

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
