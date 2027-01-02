//! DrawPanel member method entry helpers.

#[cfg(windows)]
use super::*;

mod media;
mod shapes;
mod text;

pub(crate) use media::*;
pub(crate) use shapes::*;
pub(crate) use text::*;

#[cfg(windows)]
unsafe fn with_draw_panel<R>(
    unit: UnitRef,
    f: impl FnOnce(&mut DrawPanelState) -> R,
) -> Option<R> {
    let hunit = ui_host::resolve_unit_handle(unit.form_id, unit.unit_id, true);
    if hunit != 0 {
        return ui_host::with_unit_state::<DrawPanelState, R>(hunit, DRAW_PANEL_KIND_TAG, f);
    }
    #[cfg(target_pointer_width = "64")]
    let raw_hwnd = ((unit.form_id as usize) | ((unit.unit_id as usize) << 32)) as Handle;
    #[cfg(target_pointer_width = "32")]
    let raw_hwnd = (unit.form_id as usize) as Handle;
    if !raw_hwnd.is_null() && w32::IsWindow(raw_hwnd) != 0 {
        let h2 = ui_host::find_hunit_by_hwnd(raw_hwnd);
        if h2 != 0 {
            return ui_host::with_unit_state::<DrawPanelState, R>(h2, DRAW_PANEL_KIND_TAG, f);
        }
    }
    None
}

#[cfg(windows)]
unsafe fn find_draw_panel_ptr_from_args(args: &[MDataInf], idx: usize) -> *mut DrawPanelState {
    let Some(slot) = crate::runtime::value::arg_at(args, idx) else {
        return ptr::null_mut();
    };
    if slot.dt_data_type == SDT_NULL {
        return ptr::null_mut();
    }
    let hunit = if slot.dt_data_type == SDT_INT
        || slot.dt_data_type == SDT_INT_PTR
        || slot.dt_data_type == SDT_PTR
    {
        let h = if slot.dt_data_type == SDT_INT {
            (slot.value.int_val as u32) as usize as Handle
        } else {
            slot.value.uintptr_val as Handle
        };
        if !h.is_null() && w32::IsWindow(h) != 0 {
            ui_host::find_hunit_by_hwnd(h)
        } else {
            0
        }
    } else {
        let u = slot.value.unit;
        ui_host::resolve_unit_handle(u.form_id, u.unit_id, true)
    };
    if hunit == 0 {
        return ptr::null_mut();
    }
    ui_host::find_unit_state_ptr(hunit, DRAW_PANEL_KIND_TAG) as *mut DrawPanelState
}
