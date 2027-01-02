//! `CommonDlg` 成员命令实现（`[233] 通用对话框.打开` / `open`）。

use edk::abi::*;

#[cfg(windows)]
use crate::runtime::ui_common::w32;
#[cfg(windows)]
use crate::runtime::ui_host;

#[cfg(windows)]
use super::dialog::run_common_dlg_modal;
#[cfg(windows)]
use super::unit::CommonDlgState;
#[cfg(windows)]
use super::COMMON_DLG_KIND_TAG;

#[cfg(windows)]
unsafe fn with_common_dlg_state<R>(
    unit: UnitRef,
    f: impl FnOnce(&mut CommonDlgState) -> R,
) -> Option<R> {
    let hunit = ui_host::resolve_unit_handle(unit.form_id, unit.unit_id, true);
    if hunit != 0 {
        return ui_host::with_unit_state::<CommonDlgState, R>(hunit, COMMON_DLG_KIND_TAG, f);
    }
    #[cfg(target_pointer_width = "64")]
    let raw_hwnd = ((unit.form_id as usize) | ((unit.unit_id as usize) << 32)) as Handle;
    #[cfg(target_pointer_width = "32")]
    let raw_hwnd = (unit.form_id as usize) as Handle;
    if !raw_hwnd.is_null() && w32::IsWindow(raw_hwnd) != 0 {
        let h2 = ui_host::find_hunit_by_hwnd(raw_hwnd);
        if h2 != 0 {
            return ui_host::with_unit_state::<CommonDlgState, R>(h2, COMMON_DLG_KIND_TAG, f);
        }
    }
    None
}

pub(crate) fn common_dlg_open(unit: UnitRef) -> bool {
    #[cfg(windows)]
    unsafe {
        let snapshot = with_common_dlg_state(unit, |st| {
            (st.resolve_owner_hwnd(), st.props.clone())
        });
        let Some((owner, mut local_props)) = snapshot else {
            return false;
        };
        let ok = run_common_dlg_modal(owner, &mut local_props);
        if ok {
            let _ = with_common_dlg_state(unit, |st| {
                st.props.file_name = local_props.file_name;
                st.props.font_color = local_props.font_color;
                st.props.font_bold = local_props.font_bold;
                st.props.font_italic = local_props.font_italic;
                st.props.strike_out = local_props.strike_out;
                st.props.underline = local_props.underline;
                st.props.font_name = local_props.font_name;
                st.props.font_size = local_props.font_size;
            });
        }
        ok
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
        false
    }
}
