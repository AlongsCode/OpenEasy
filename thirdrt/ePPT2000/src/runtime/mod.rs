//! PowerPoint2000 支持库组件窗口宿主与运行时状态（PPT程序 / PPT文稿 / PPT播放）。
//!
//! - 纯 Win32 轻量窗口类（设计期居中绘制嵌入的 24×24 位图图标，运行期自动隐藏）；
//! - 完整实现 3 类组件全部自定义属性（10 + 65 + 8 = 83 项）与 48 条命令逻辑；
//! - `Drop` 自动解绑 `IConnectionPoint` 事件订阅并释放所有 COM `IDispatch` 引用。

#![allow(dead_code)]

use core::ffi::c_void;
use core::ptr;

use edk::abi::*;
use edk::ui::win32 as win;

mod app;
pub mod dispid;
mod play;
mod presentations;
mod presentations_props;
mod window;

pub use app::PptAppState;
pub use play::PptPlayState;
pub use presentations::PptPresentationsState;
pub use window::UnitKind;

use window::{ensure_unit_window_class, unit_wnd_proc, UNIT_CLASS_NAME};

/// 创建 PowerPoint 自动化对象时按序尝试的 ProgID（优先尝试 Microsoft PowerPoint，失败后默认回退到 WPS 演示）。
pub const PPT_PROG_IDS: &[&str] = &[
    "PowerPoint.Application",
    "WPP.Application",
    "Kwpp.Application",
];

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
