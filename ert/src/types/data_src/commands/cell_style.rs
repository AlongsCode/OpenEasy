//! 数据源记录游标移动、表头行列尺寸及单元格样式/读写属性访问方法。

#[cfg(windows)]
use crate::types::data_src::{
    ds_core_go_bottom, ds_core_go_to, ds_core_go_top, ds_core_notify, ds_core_skip, DsNotifyKind,
    DEFAULT_EXTRA, DEFAULT_FONT_SIZE,
};
use crate::types::data_src::{CELL_TEXT, CLR_DEFAULT};

#[cfg(windows)]
use super::{repaint_hwnd, resolve_ds, resolve_ds_prov};

pub(crate) fn ds_go_top(unit: edk::UnitRef) {
    #[cfg(windows)]
    if let Some((core, hwnd)) = resolve_ds(unit) {
        ds_core_go_top(&core);
        repaint_hwnd(hwnd);
    }
    #[cfg(not(windows))]
    let _ = unit;
}

pub(crate) fn ds_go_bottom(unit: edk::UnitRef) {
    #[cfg(windows)]
    if let Some((core, hwnd)) = resolve_ds(unit) {
        ds_core_go_bottom(&core);
        repaint_hwnd(hwnd);
    }
    #[cfg(not(windows))]
    let _ = unit;
}

pub(crate) fn ds_skip(unit: edk::UnitRef, delta: Option<i32>) {
    #[cfg(windows)]
    if let Some((core, hwnd)) = resolve_ds(unit) {
        ds_core_skip(&core, delta.unwrap_or(1));
        repaint_hwnd(hwnd);
    }
    #[cfg(not(windows))]
    let _ = (unit, delta);
}

pub(crate) fn ds_goto(unit: edk::UnitRef, rec1: i32) {
    #[cfg(windows)]
    if let Some((core, hwnd)) = resolve_ds(unit) {
        ds_core_go_to(&core, rec1);
        repaint_hwnd(hwnd);
    }
    #[cfg(not(windows))]
    let _ = (unit, rec1);
}

pub(crate) fn ds_rec_no(unit: edk::UnitRef) -> i32 {
    #[cfg(windows)]
    {
        resolve_ds(unit).map_or(0, |(core, _)| {
            core.lock().unwrap_or_else(|e| e.into_inner()).cur_record_1based()
        })
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
        0
    }
}

pub(crate) fn ds_get_fixed_row_count(unit: edk::UnitRef) -> i32 {
    #[cfg(windows)]
    {
        resolve_ds_prov(unit).map_or(0, |(_, p, _)| {
            p.lock().unwrap_or_else(|e| e.into_inner()).get_fixed_row_count()
        })
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
        0
    }
}

pub(crate) fn ds_set_fixed_row_count(unit: edk::UnitRef, count: Option<i32>) {
    #[cfg(windows)]
    if let Some((core, p, hwnd)) = resolve_ds_prov(unit) {
        {
            p.lock()
                .unwrap_or_else(|e| e.into_inner())
                .set_fixed_row_count(count.unwrap_or(-1));
        }
        ds_core_notify(&core, DsNotifyKind::Refresh);
        repaint_hwnd(hwnd);
    }
    #[cfg(not(windows))]
    let _ = (unit, count);
}

pub(crate) fn ds_get_fixed_col_count(unit: edk::UnitRef) -> i32 {
    #[cfg(windows)]
    {
        resolve_ds_prov(unit).map_or(0, |(_, p, _)| {
            p.lock().unwrap_or_else(|e| e.into_inner()).get_fixed_col_count()
        })
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
        0
    }
}

pub(crate) fn ds_set_fixed_col_count(unit: edk::UnitRef, count: Option<i32>) {
    #[cfg(windows)]
    if let Some((core, p, hwnd)) = resolve_ds_prov(unit) {
        {
            p.lock()
                .unwrap_or_else(|e| e.into_inner())
                .set_fixed_col_count(count.unwrap_or(-1));
        }
        ds_core_notify(&core, DsNotifyKind::Refresh);
        repaint_hwnd(hwnd);
    }
    #[cfg(not(windows))]
    let _ = (unit, count);
}

pub(crate) fn ds_get_row_height(unit: edk::UnitRef, row1: i32) -> i32 {
    #[cfg(windows)]
    {
        resolve_ds_prov(unit).map_or(0, |(_, p, _)| {
            p.lock().unwrap_or_else(|e| e.into_inner()).get_row_height(row1 - 1)
        })
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, row1);
        0
    }
}

pub(crate) fn ds_set_row_height(unit: edk::UnitRef, row1: i32, count: Option<i32>, height: i32) {
    #[cfg(windows)]
    if let Some((core, p, _)) = resolve_ds_prov(unit) {
        {
            p.lock()
                .unwrap_or_else(|e| e.into_inner())
                .set_row_height(row1 - 1, count.unwrap_or(1), height);
        }
        ds_core_notify(&core, DsNotifyKind::Refresh);
    }
    #[cfg(not(windows))]
    let _ = (unit, row1, count, height);
}

pub(crate) fn ds_get_col_width(unit: edk::UnitRef, col1: i32) -> i32 {
    #[cfg(windows)]
    {
        resolve_ds_prov(unit).map_or(0, |(_, p, _)| {
            p.lock().unwrap_or_else(|e| e.into_inner()).get_col_width(col1 - 1)
        })
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, col1);
        0
    }
}

pub(crate) fn ds_set_col_width(unit: edk::UnitRef, col1: i32, count: Option<i32>, width: i32) {
    #[cfg(windows)]
    if let Some((core, p, _)) = resolve_ds_prov(unit) {
        {
            p.lock()
                .unwrap_or_else(|e| e.into_inner())
                .set_col_width(col1 - 1, count.unwrap_or(1), width);
        }
        ds_core_notify(&core, DsNotifyKind::Refresh);
    }
    #[cfg(not(windows))]
    let _ = (unit, col1, count, width);
}

pub(crate) fn ds_get_type(unit: edk::UnitRef, row1: i32, col1: i32) -> i32 {
    #[cfg(windows)]
    {
        resolve_ds_prov(unit).map_or(CELL_TEXT, |(_, p, _)| {
            p.lock().unwrap_or_else(|e| e.into_inner()).get_type(row1 - 1, col1 - 1)
        })
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, row1, col1);
        CELL_TEXT
    }
}

pub(crate) fn ds_set_type(
    unit: edk::UnitRef,
    row1: i32,
    col1: i32,
    rows: Option<i32>,
    cols: Option<i32>,
    t: Option<i32>,
) {
    #[cfg(windows)]
    if let Some((core, p, _)) = resolve_ds_prov(unit) {
        {
            p.lock().unwrap_or_else(|e| e.into_inner()).set_type(
                row1 - 1,
                col1 - 1,
                rows.unwrap_or(1),
                cols.unwrap_or(1),
                t.unwrap_or(CELL_TEXT),
            );
        }
        ds_core_notify(&core, DsNotifyKind::VisualChanged);
    }
    #[cfg(not(windows))]
    let _ = (unit, row1, col1, rows, cols, t);
}

pub(crate) fn ds_get_text_color(unit: edk::UnitRef, row1: i32, col1: i32) -> i32 {
    #[cfg(windows)]
    {
        resolve_ds_prov(unit).map_or(0, |(_, p, _)| {
            p.lock().unwrap_or_else(|e| e.into_inner()).get_text_color(row1 - 1, col1 - 1) as i32
        })
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, row1, col1);
        0
    }
}

pub(crate) fn ds_set_text_color(
    unit: edk::UnitRef,
    row1: i32,
    col1: i32,
    rows: Option<i32>,
    cols: Option<i32>,
    clr: Option<i32>,
) {
    #[cfg(windows)]
    if let Some((core, p, _)) = resolve_ds_prov(unit) {
        {
            p.lock().unwrap_or_else(|e| e.into_inner()).set_text_color(
                row1 - 1,
                col1 - 1,
                rows.unwrap_or(1),
                cols.unwrap_or(1),
                clr.unwrap_or(0) as u32,
            );
        }
        ds_core_notify(&core, DsNotifyKind::VisualChanged);
    }
    #[cfg(not(windows))]
    let _ = (unit, row1, col1, rows, cols, clr);
}

pub(crate) fn ds_get_background(unit: edk::UnitRef, row1: i32, col1: i32) -> i32 {
    #[cfg(windows)]
    {
        resolve_ds_prov(unit).map_or(CLR_DEFAULT as i32, |(_, p, _)| {
            p.lock().unwrap_or_else(|e| e.into_inner()).get_background(row1 - 1, col1 - 1) as i32
        })
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, row1, col1);
        CLR_DEFAULT as i32
    }
}

pub(crate) fn ds_set_background(
    unit: edk::UnitRef,
    row1: i32,
    col1: i32,
    rows: Option<i32>,
    cols: Option<i32>,
    clr: Option<i32>,
) {
    #[cfg(windows)]
    if let Some((core, p, _)) = resolve_ds_prov(unit) {
        {
            p.lock().unwrap_or_else(|e| e.into_inner()).set_background(
                row1 - 1,
                col1 - 1,
                rows.unwrap_or(1),
                cols.unwrap_or(1),
                clr.map_or(CLR_DEFAULT, |c| c as u32),
            );
        }
        ds_core_notify(&core, DsNotifyKind::VisualChanged);
    }
    #[cfg(not(windows))]
    let _ = (unit, row1, col1, rows, cols, clr);
}

pub(crate) fn ds_get_font_name(unit: edk::UnitRef, row1: i32, col1: i32) -> String {
    #[cfg(windows)]
    {
        resolve_ds_prov(unit).map_or_else(String::new, |(_, p, _)| {
            p.lock().unwrap_or_else(|e| e.into_inner()).get_font_name(row1 - 1, col1 - 1)
        })
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, row1, col1);
        String::new()
    }
}

pub(crate) fn ds_set_font_name(
    unit: edk::UnitRef,
    row1: i32,
    col1: i32,
    rows: Option<i32>,
    cols: Option<i32>,
    name: Option<&str>,
) {
    #[cfg(windows)]
    if let Some((core, p, _)) = resolve_ds_prov(unit) {
        {
            p.lock().unwrap_or_else(|e| e.into_inner()).set_font_name(
                row1 - 1,
                col1 - 1,
                rows.unwrap_or(1),
                cols.unwrap_or(1),
                name.unwrap_or("宋体"),
            );
        }
        ds_core_notify(&core, DsNotifyKind::VisualChanged);
    }
    #[cfg(not(windows))]
    let _ = (unit, row1, col1, rows, cols, name);
}

pub(crate) fn ds_get_font_size(unit: edk::UnitRef, row1: i32, col1: i32) -> i32 {
    #[cfg(windows)]
    {
        resolve_ds_prov(unit).map_or(0, |(_, p, _)| {
            p.lock().unwrap_or_else(|e| e.into_inner()).get_font_size(row1 - 1, col1 - 1)
        })
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, row1, col1);
        0
    }
}

pub(crate) fn ds_set_font_size(
    unit: edk::UnitRef,
    row1: i32,
    col1: i32,
    rows: Option<i32>,
    cols: Option<i32>,
    sz: Option<i32>,
) {
    #[cfg(windows)]
    if let Some((core, p, _)) = resolve_ds_prov(unit) {
        {
            p.lock().unwrap_or_else(|e| e.into_inner()).set_font_size(
                row1 - 1,
                col1 - 1,
                rows.unwrap_or(1),
                cols.unwrap_or(1),
                sz.unwrap_or(DEFAULT_FONT_SIZE),
            );
        }
        ds_core_notify(&core, DsNotifyKind::VisualChanged);
    }
    #[cfg(not(windows))]
    let _ = (unit, row1, col1, rows, cols, sz);
}

pub(crate) fn ds_get_font_attr(unit: edk::UnitRef, row1: i32, col1: i32) -> i32 {
    #[cfg(windows)]
    {
        resolve_ds_prov(unit).map_or(0, |(_, p, _)| {
            p.lock().unwrap_or_else(|e| e.into_inner()).get_font_attr(row1 - 1, col1 - 1)
        })
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, row1, col1);
        0
    }
}

pub(crate) fn ds_set_font_attr(
    unit: edk::UnitRef,
    row1: i32,
    col1: i32,
    rows: Option<i32>,
    cols: Option<i32>,
    attr: Option<i32>,
) {
    #[cfg(windows)]
    if let Some((core, p, _)) = resolve_ds_prov(unit) {
        {
            p.lock().unwrap_or_else(|e| e.into_inner()).set_font_attr(
                row1 - 1,
                col1 - 1,
                rows.unwrap_or(1),
                cols.unwrap_or(1),
                attr.unwrap_or(0),
            );
        }
        ds_core_notify(&core, DsNotifyKind::VisualChanged);
    }
    #[cfg(not(windows))]
    let _ = (unit, row1, col1, rows, cols, attr);
}

pub(crate) fn ds_get_extra(unit: edk::UnitRef, row1: i32, col1: i32) -> i32 {
    #[cfg(windows)]
    {
        resolve_ds_prov(unit).map_or(0, |(_, p, _)| {
            p.lock().unwrap_or_else(|e| e.into_inner()).get_extra(row1 - 1, col1 - 1)
        })
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, row1, col1);
        0
    }
}

pub(crate) fn ds_set_extra(
    unit: edk::UnitRef,
    row1: i32,
    col1: i32,
    rows: Option<i32>,
    cols: Option<i32>,
    ex: Option<i32>,
) {
    #[cfg(windows)]
    if let Some((core, p, _)) = resolve_ds_prov(unit) {
        {
            p.lock().unwrap_or_else(|e| e.into_inner()).set_extra(
                row1 - 1,
                col1 - 1,
                rows.unwrap_or(1),
                cols.unwrap_or(1),
                ex.unwrap_or(DEFAULT_EXTRA),
            );
        }
        ds_core_notify(&core, DsNotifyKind::VisualChanged);
    }
    #[cfg(not(windows))]
    let _ = (unit, row1, col1, rows, cols, ex);
}

pub(crate) fn ds_get_input_type(unit: edk::UnitRef, row1: i32, col1: i32) -> i32 {
    #[cfg(windows)]
    {
        resolve_ds_prov(unit).map_or(0, |(_, p, _)| {
            p.lock().unwrap_or_else(|e| e.into_inner()).get_input_type(row1 - 1, col1 - 1)
        })
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, row1, col1);
        0
    }
}

pub(crate) fn ds_set_input_type(
    unit: edk::UnitRef,
    row1: i32,
    col1: i32,
    rows: Option<i32>,
    cols: Option<i32>,
    it: Option<i32>,
) {
    #[cfg(windows)]
    if let Some((core, p, _)) = resolve_ds_prov(unit) {
        {
            p.lock().unwrap_or_else(|e| e.into_inner()).set_input_type(
                row1 - 1,
                col1 - 1,
                rows.unwrap_or(1),
                cols.unwrap_or(1),
                it.unwrap_or(0),
            );
        }
        ds_core_notify(&core, DsNotifyKind::VisualChanged);
    }
    #[cfg(not(windows))]
    let _ = (unit, row1, col1, rows, cols, it);
}

pub(crate) fn ds_get_align_mode(unit: edk::UnitRef, row1: i32, col1: i32) -> i32 {
    #[cfg(windows)]
    {
        resolve_ds_prov(unit).map_or(1, |(_, p, _)| {
            p.lock().unwrap_or_else(|e| e.into_inner()).get_align_mode(row1 - 1, col1 - 1)
        })
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, row1, col1);
        1
    }
}

pub(crate) fn ds_set_align_mode(
    unit: edk::UnitRef,
    row1: i32,
    col1: i32,
    rows: Option<i32>,
    cols: Option<i32>,
    am: Option<i32>,
) {
    #[cfg(windows)]
    if let Some((core, p, _)) = resolve_ds_prov(unit) {
        {
            p.lock().unwrap_or_else(|e| e.into_inner()).set_align_mode(
                row1 - 1,
                col1 - 1,
                rows.unwrap_or(1),
                cols.unwrap_or(1),
                am.unwrap_or(1),
            );
        }
        ds_core_notify(&core, DsNotifyKind::VisualChanged);
    }
    #[cfg(not(windows))]
    let _ = (unit, row1, col1, rows, cols, am);
}

pub(crate) fn ds_get_pwd_mode(unit: edk::UnitRef, row1: i32, col1: i32) -> bool {
    #[cfg(windows)]
    {
        resolve_ds_prov(unit).map_or(false, |(_, p, _)| {
            p.lock().unwrap_or_else(|e| e.into_inner()).get_pwd_mode(row1 - 1, col1 - 1)
        })
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, row1, col1);
        false
    }
}

pub(crate) fn ds_set_pwd_mode(
    unit: edk::UnitRef,
    row1: i32,
    col1: i32,
    rows: Option<i32>,
    cols: Option<i32>,
    v: bool,
) {
    #[cfg(windows)]
    if let Some((core, p, _)) = resolve_ds_prov(unit) {
        {
            p.lock().unwrap_or_else(|e| e.into_inner()).set_pwd_mode(
                row1 - 1,
                col1 - 1,
                rows.unwrap_or(1),
                cols.unwrap_or(1),
                v,
            );
        }
        ds_core_notify(&core, DsNotifyKind::VisualChanged);
    }
    #[cfg(not(windows))]
    let _ = (unit, row1, col1, rows, cols, v);
}

pub(crate) fn ds_get_read_only(unit: edk::UnitRef, row1: i32, col1: i32) -> bool {
    #[cfg(windows)]
    {
        resolve_ds_prov(unit).map_or(false, |(_, p, _)| {
            p.lock().unwrap_or_else(|e| e.into_inner()).get_read_only(row1 - 1, col1 - 1)
        })
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, row1, col1);
        false
    }
}

pub(crate) fn ds_set_read_only(
    unit: edk::UnitRef,
    row1: i32,
    col1: i32,
    rows: Option<i32>,
    cols: Option<i32>,
    v: bool,
) {
    #[cfg(windows)]
    if let Some((core, p, _)) = resolve_ds_prov(unit) {
        {
            p.lock().unwrap_or_else(|e| e.into_inner()).set_read_only(
                row1 - 1,
                col1 - 1,
                rows.unwrap_or(1),
                cols.unwrap_or(1),
                v,
            );
        }
        ds_core_notify(&core, DsNotifyKind::VisualChanged);
    }
    #[cfg(not(windows))]
    let _ = (unit, row1, col1, rows, cols, v);
}
