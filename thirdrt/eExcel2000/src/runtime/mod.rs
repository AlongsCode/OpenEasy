//! Excel2000 支持库组件窗口宿主与运行时状态（Excel程序 / Excel工作簿 / Excel图表）。
//!
//! - 纯 Win32 轻量窗口类（设计期居中绘制嵌入的 24×24 位图图标，运行期自动隐藏）；
//! - 完整实现 3 类组件全部自定义属性（15 + 30 + 13 = 58 项）与 36 条命令逻辑；
//! - `Drop` 自动解绑 `IConnectionPoint` 事件订阅并释放所有 COM `IDispatch` 引用。

#![allow(dead_code)]

use core::ffi::c_void;
use core::ptr;

use edk::abi::*;
use edk::ui::win32 as win;

mod app;
mod charts;
pub mod dispid;
mod window;
mod workbook;
mod workbook_props;

pub use app::ExcelAppState;
pub use charts::ExcelChartsState;
pub use window::UnitKind;
pub use workbook::ExcelWorkbookState;

use window::{ensure_unit_window_class, unit_wnd_proc, UNIT_CLASS_NAME};

/// 创建 Excel 自动化对象时按序尝试的 ProgID（优先尝试 Microsoft Excel，失败后默认回退到 WPS 表格）。
pub const EXCEL_PROG_IDS: &[&str] = &["Excel.Application", "ET.Application", "Ket.Application"];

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
