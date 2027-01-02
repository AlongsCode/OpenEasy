//! 数据源单元格数据读写、合并拆分、边框线、初始化及行列增删方法。

use edk::abi::{MDataInf, SDT_BOOL};
#[cfg(windows)]
use edk::abi::SDT_NULL;

#[cfg(windows)]
use crate::types::data_src::{
    ds_core_append_from_provider, ds_core_notify, reg_find_provider_by_hunit,
    reg_find_provider_by_unit_id, ui_host, Cell, DsNotifyKind, CELL_BIN_DATA, CELL_TEXT,
    CLR_DEFAULT, DEFAULT_EXTRA, DEFAULT_FONT_SIZE, LINE_BOX,
};

#[cfg(windows)]
use super::{repaint_hwnd, resolve_ds, resolve_ds_prov};

pub(crate) fn ds_get_text(unit: edk::UnitRef, row1: i32, col1: i32) -> String {
    #[cfg(windows)]
    {
        resolve_ds_prov(unit).map_or_else(String::new, |(_, p, _)| {
            p.lock().unwrap_or_else(|e| e.into_inner()).get_text(row1 - 1, col1 - 1)
        })
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, row1, col1);
        String::new()
    }
}

pub(crate) fn ds_set_text(unit: edk::UnitRef, row1: i32, col1: i32, text: &str) {
    #[cfg(windows)]
    if let Some((core, p, _)) = resolve_ds_prov(unit) {
        let ok = p
            .lock()
            .unwrap_or_else(|e| e.into_inner())
            .set_text(row1 - 1, col1 - 1, text);
        if ok {
            ds_core_notify(&core, DsNotifyKind::VisualChanged);
        }
    }
    #[cfg(not(windows))]
    let _ = (unit, row1, col1, text);
}

pub(crate) fn ds_get_data(unit: edk::UnitRef, row1: i32, col1: i32) -> edk::Bytes {
    #[cfg(windows)]
    {
        let v = resolve_ds_prov(unit).map_or_else(Vec::new, |(_, p, _)| {
            p.lock().unwrap_or_else(|e| e.into_inner()).get_data(row1 - 1, col1 - 1)
        });
        edk::Bytes(v)
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, row1, col1);
        edk::Bytes::new()
    }
}

pub(crate) fn ds_set_data(unit: edk::UnitRef, row1: i32, col1: i32, data: &[u8]) {
    #[cfg(windows)]
    if let Some((core, p, _)) = resolve_ds_prov(unit) {
        let ok = p
            .lock()
            .unwrap_or_else(|e| e.into_inner())
            .set_data(row1 - 1, col1 - 1, data);
        if ok {
            ds_core_notify(&core, DsNotifyKind::VisualChanged);
        }
    }
    #[cfg(not(windows))]
    let _ = (unit, row1, col1, data);
}

pub(crate) fn ds_cmb(
    unit: edk::UnitRef,
    row1: i32,
    col1: i32,
    rows: Option<i32>,
    cols: Option<i32>,
) {
    #[cfg(windows)]
    if let Some((core, p, _)) = resolve_ds_prov(unit) {
        {
            p.lock().unwrap_or_else(|e| e.into_inner()).cmb(
                row1 - 1,
                col1 - 1,
                rows.unwrap_or(1),
                cols.unwrap_or(1),
            );
        }
        ds_core_notify(&core, DsNotifyKind::VisualChanged);
    }
    #[cfg(not(windows))]
    let _ = (unit, row1, col1, rows, cols);
}

pub(crate) fn ds_split(unit: edk::UnitRef, row1: i32, col1: i32) {
    #[cfg(windows)]
    if let Some((core, p, _)) = resolve_ds_prov(unit) {
        {
            p.lock()
                .unwrap_or_else(|e| e.into_inner())
                .split(row1 - 1, col1 - 1);
        }
        ds_core_notify(&core, DsNotifyKind::VisualChanged);
    }
    #[cfg(not(windows))]
    let _ = (unit, row1, col1);
}

pub(crate) fn ds_has_cmb(unit: edk::UnitRef, row1: i32, col1: i32, dir: i32) -> bool {
    #[cfg(windows)]
    {
        resolve_ds_prov(unit).map_or(false, |(_, p, _)| {
            p.lock().unwrap_or_else(|e| e.into_inner()).has_cmb(row1 - 1, col1 - 1, dir)
        })
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, row1, col1, dir);
        false
    }
}

pub(crate) fn ds_add_line(
    unit: edk::UnitRef,
    row1: i32,
    col1: i32,
    rows: Option<i32>,
    cols: Option<i32>,
    line_type: Option<i32>,
) {
    #[cfg(windows)]
    if let Some((core, p, _)) = resolve_ds_prov(unit) {
        {
            p.lock().unwrap_or_else(|e| e.into_inner()).add_line(
                row1 - 1,
                col1 - 1,
                rows.unwrap_or(1),
                cols.unwrap_or(1),
                line_type.unwrap_or(LINE_BOX),
            );
        }
        ds_core_notify(&core, DsNotifyKind::VisualChanged);
    }
    #[cfg(not(windows))]
    let _ = (unit, row1, col1, rows, cols, line_type);
}

pub(crate) fn ds_remove_line(
    unit: edk::UnitRef,
    row1: i32,
    col1: i32,
    rows: Option<i32>,
    cols: Option<i32>,
    line_type: Option<i32>,
) {
    #[cfg(windows)]
    if let Some((core, p, _)) = resolve_ds_prov(unit) {
        {
            p.lock().unwrap_or_else(|e| e.into_inner()).remove_line(
                row1 - 1,
                col1 - 1,
                rows.unwrap_or(1),
                cols.unwrap_or(1),
                line_type.unwrap_or(LINE_BOX),
            );
        }
        ds_core_notify(&core, DsNotifyKind::VisualChanged);
    }
    #[cfg(not(windows))]
    let _ = (unit, row1, col1, rows, cols, line_type);
}

pub(crate) fn ds_has_line(unit: edk::UnitRef, row1: i32, col1: i32, line_type: i32) -> bool {
    #[cfg(windows)]
    {
        resolve_ds_prov(unit).map_or(false, |(_, p, _)| {
            p.lock().unwrap_or_else(|e| e.into_inner()).has_line(row1 - 1, col1 - 1, line_type)
        })
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, row1, col1, line_type);
        false
    }
}

pub(crate) fn ds_empty_cell(
    unit: edk::UnitRef,
    row1: i32,
    col1: i32,
    rows: Option<i32>,
    cols: Option<i32>,
) {
    #[cfg(windows)]
    if let Some((core, p, _)) = resolve_ds_prov(unit) {
        {
            p.lock().unwrap_or_else(|e| e.into_inner()).empty_cells(
                row1 - 1,
                col1 - 1,
                rows.unwrap_or(1),
                cols.unwrap_or(1),
            );
        }
        ds_core_notify(&core, DsNotifyKind::VisualChanged);
    }
    #[cfg(not(windows))]
    let _ = (unit, row1, col1, rows, cols);
}

#[allow(clippy::too_many_arguments)]
pub(crate) fn ds_set_init_data(
    unit: edk::UnitRef,
    cell_type: Option<i32>,
    text_color: Option<i32>,
    back_color: Option<i32>,
    font_name: Option<&str>,
    font_size: Option<i32>,
    font_attr: Option<i32>,
    extra: Option<i32>,
    align_mode: Option<i32>,
    input_type: Option<i32>,
    add_box: Option<bool>,
) {
    #[cfg(windows)]
    if let Some((_, p, _)) = resolve_ds_prov(unit) {
        let tpl = Cell {
            cell_type: cell_type.unwrap_or(CELL_TEXT).clamp(CELL_TEXT, CELL_BIN_DATA),
            text_color: text_color.unwrap_or(0) as u32,
            back_color: back_color.map_or(CLR_DEFAULT, |c| c as u32),
            font_name: font_name.unwrap_or("宋体").to_owned(),
            font_size: font_size.unwrap_or(DEFAULT_FONT_SIZE),
            font_attr: font_attr.unwrap_or(0),
            extra: extra.unwrap_or(DEFAULT_EXTRA),
            align_mode: align_mode.unwrap_or(1),
            input_type: input_type.unwrap_or(0),
            pwd_mode: false,
            read_only: false,
            line_flags: if add_box.unwrap_or(false) { LINE_BOX } else { 0 },
            cmb_flags: 0,
            text: String::new(),
            data: Vec::new(),
        };
        p.lock().unwrap_or_else(|e| e.into_inner()).set_init_data(tpl);
    }
    #[cfg(not(windows))]
    let _ = (
        unit, cell_type, text_color, back_color, font_name, font_size, font_attr, extra,
        align_mode, input_type, add_box,
    );
}

pub(crate) fn ds_init_size(unit: edk::UnitRef, rows: Option<i32>, cols: Option<i32>) -> bool {
    #[cfg(windows)]
    {
        let Some((core, p, hwnd)) = resolve_ds_prov(unit) else {
            return false;
        };
        let ok = p
            .lock()
            .unwrap_or_else(|e| e.into_inner())
            .init_size(rows.unwrap_or(1), cols.unwrap_or(1));
        if ok {
            ds_core_notify(&core, DsNotifyKind::Refresh);
            repaint_hwnd(hwnd);
        }
        ok
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, rows, cols);
        false
    }
}

pub(crate) fn ds_get_row_count(unit: edk::UnitRef) -> i32 {
    #[cfg(windows)]
    {
        resolve_ds_prov(unit).map_or(0, |(_, p, _)| {
            p.lock().unwrap_or_else(|e| e.into_inner()).get_row_count()
        })
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
        0
    }
}

pub(crate) fn ds_get_col_count(unit: edk::UnitRef) -> i32 {
    #[cfg(windows)]
    {
        resolve_ds_prov(unit).map_or(0, |(_, p, _)| {
            p.lock().unwrap_or_else(|e| e.into_inner()).get_col_count()
        })
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
        0
    }
}

pub(crate) fn ds_insert_row(unit: edk::UnitRef, row1: i32, count: Option<i32>) -> bool {
    #[cfg(windows)]
    {
        let Some((core, p, hwnd)) = resolve_ds_prov(unit) else {
            return false;
        };
        let ok = p
            .lock()
            .unwrap_or_else(|e| e.into_inner())
            .insert_row(row1 - 1, count.unwrap_or(1));
        if ok {
            ds_core_notify(&core, DsNotifyKind::Refresh);
            repaint_hwnd(hwnd);
        }
        ok
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, row1, count);
        false
    }
}

pub(crate) fn ds_append_row(unit: edk::UnitRef, count: Option<i32>) -> bool {
    #[cfg(windows)]
    {
        let Some((core, p, hwnd)) = resolve_ds_prov(unit) else {
            return false;
        };
        let ok = p
            .lock()
            .unwrap_or_else(|e| e.into_inner())
            .append_row(count.unwrap_or(1));
        if ok {
            ds_core_notify(&core, DsNotifyKind::Refresh);
            repaint_hwnd(hwnd);
        }
        ok
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, count);
        false
    }
}

pub(crate) fn ds_remove_row(unit: edk::UnitRef, row1: i32, count: Option<i32>) -> bool {
    #[cfg(windows)]
    {
        let Some((core, p, hwnd)) = resolve_ds_prov(unit) else {
            return false;
        };
        let ok = p
            .lock()
            .unwrap_or_else(|e| e.into_inner())
            .remove_row(row1 - 1, count.unwrap_or(1));
        if ok {
            ds_core_notify(&core, DsNotifyKind::Refresh);
            repaint_hwnd(hwnd);
        }
        ok
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, row1, count);
        false
    }
}

pub(crate) fn ds_insert_col(unit: edk::UnitRef, col1: i32, count: Option<i32>) -> bool {
    #[cfg(windows)]
    {
        let Some((core, p, hwnd)) = resolve_ds_prov(unit) else {
            return false;
        };
        let ok = p
            .lock()
            .unwrap_or_else(|e| e.into_inner())
            .insert_col(col1 - 1, count.unwrap_or(1));
        if ok {
            ds_core_notify(&core, DsNotifyKind::Refresh);
            repaint_hwnd(hwnd);
        }
        ok
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, col1, count);
        false
    }
}

pub(crate) fn ds_remove_col(unit: edk::UnitRef, col1: i32, count: Option<i32>) -> bool {
    #[cfg(windows)]
    {
        let Some((core, p, hwnd)) = resolve_ds_prov(unit) else {
            return false;
        };
        let ok = p
            .lock()
            .unwrap_or_else(|e| e.into_inner())
            .remove_col(col1 - 1, count.unwrap_or(1));
        if ok {
            ds_core_notify(&core, DsNotifyKind::Refresh);
            repaint_hwnd(hwnd);
        }
        ok
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, col1, count);
        false
    }
}

pub(crate) fn ds_append_raw(ret: *mut MDataInf, args: &[MDataInf]) {
    if ret.is_null() {
        return;
    }
    unsafe {
        (*ret).dt_data_type = SDT_BOOL;
        (*ret).value.bool_val = 0;
    }
    #[cfg(windows)]
    {
        if args.len() < 2 {
            return;
        }
        let unit = unsafe { args[0].value.unit };
        let Some((core, hwnd)) = resolve_ds(edk::UnitRef {
            form_id: unit.form_id,
            unit_id: unit.unit_id,
        }) else {
            return;
        };
        let src_unit = unsafe { args[1].value.unit };
        let mut src = reg_find_provider_by_unit_id(src_unit.form_id, src_unit.unit_id);
        if src.is_none() {
            let h = ui_host::resolve_unit_handle(src_unit.form_id, src_unit.unit_id, false);
            src = reg_find_provider_by_hunit(h);
        }
        let Some(src) = src else { return };
        let start1 = if args.len() >= 3 && args[2].dt_data_type != SDT_NULL {
            unsafe { args[2].value.int_val }
        } else {
            1
        };
        let cnt = if args.len() >= 4 && args[3].dt_data_type != SDT_NULL {
            unsafe { args[3].value.int_val }
        } else {
            -1
        };
        if ds_core_append_from_provider(&core, &src, start1 - 1, cnt) {
            repaint_hwnd(hwnd);
            unsafe {
                (*ret).value.bool_val = 1;
            }
        }
    }
    #[cfg(not(windows))]
    let _ = args;
}
