//! 数据源（DataSrc）71 条成员命令实现与组件状态查找入口。

#[cfg(windows)]
use core::ptr;

#[cfg(windows)]
use super::{ui_host, w32, DataSrcState, SharedDataSource, SharedProvider, KIND_DATA_SRC};

mod cell_style;
mod io_print;
mod table_ops;

pub(crate) use cell_style::*;
pub(crate) use io_print::*;
pub(crate) use table_ops::*;

#[cfg(windows)]
pub(super) fn resolve_ds(unit: edk::UnitRef) -> Option<(SharedDataSource, w32::HWND)> {
    unsafe {
        ui_host::with_unit_state_by_id::<DataSrcState, (SharedDataSource, w32::HWND)>(
            unit.form_id,
            unit.unit_id,
            KIND_DATA_SRC,
            |st| (st.core.clone(), st.hwnd),
        )
    }
}

#[cfg(windows)]
pub(super) fn resolve_ds_prov(
    unit: edk::UnitRef,
) -> Option<(SharedDataSource, SharedProvider, w32::HWND)> {
    let (core, hwnd) = resolve_ds(unit)?;
    let prov = core.lock().unwrap_or_else(|e| e.into_inner()).provider()?;
    Some((core, prov, hwnd))
}

#[cfg(windows)]
pub(super) fn repaint_hwnd(hwnd: w32::HWND) {
    unsafe {
        if !hwnd.is_null() && w32::IsWindow(hwnd) != 0 {
            w32::InvalidateRect(hwnd, ptr::null(), 0);
        }
    }
}
