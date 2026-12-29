use super::*;

// 8. 71 Member Command Implementations (called by commands/class_data_src_*.rs)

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
pub(super) fn resolve_ds_prov(unit: edk::UnitRef) -> Option<(SharedDataSource, SharedProvider, w32::HWND)> {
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

pub(crate) fn ds_save_ds(unit: edk::UnitRef) -> edk::Bytes {
    #[cfg(windows)]
    {
        let bytes = resolve_ds_prov(unit).map_or_else(Vec::new, |(_, p, _)| {
            p.lock().unwrap_or_else(|e| e.into_inner()).save_ds()
        });
        edk::Bytes(bytes)
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
        edk::Bytes::new()
    }
}

pub(crate) fn ds_load_ds(unit: edk::UnitRef, bytes: &[u8]) -> bool {
    #[cfg(windows)]
    {
        let Some((core, p, hwnd)) = resolve_ds_prov(unit) else {
            return false;
        };
        let ok = p.lock().unwrap_or_else(|e| e.into_inner()).load_ds(bytes);
        if ok {
            ds_core_notify(&core, DsNotifyKind::Refresh);
            repaint_hwnd(hwnd);
        }
        ok
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, bytes);
        false
    }
}

pub(crate) fn ds_save_ds_file(unit: edk::UnitRef, path: &str) -> bool {
    #[cfg(windows)]
    {
        let Some((_, p, _)) = resolve_ds_prov(unit) else {
            return false;
        };
        let bytes = p.lock().unwrap_or_else(|e| e.into_inner()).save_ds();
        write_bytes_to_file(path, &bytes)
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, path);
        false
    }
}

pub(crate) fn ds_load_ds_file(unit: edk::UnitRef, path: &str) -> bool {
    #[cfg(windows)]
    {
        let Some((core, p, hwnd)) = resolve_ds_prov(unit) else {
            return false;
        };
        let Some(bytes) = read_bytes_from_file(path) else {
            return false;
        };
        let Some(table) = grd::Table::read(&bytes) else {
            return false;
        };
        let upgraded = grd::is_legacy_header(&bytes).then(|| table.to_utf8());
        if !table.apply(&mut *p.lock().unwrap_or_else(|e| e.into_inner())) {
            return false;
        }
        if let Some(upgraded) = upgraded {
            let _ = grd::save_upgrade(std::path::Path::new(path), &bytes, &upgraded);
        }
        ds_core_notify(&core, DsNotifyKind::Refresh);
        repaint_hwnd(hwnd);
        true
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, path);
        false
    }
}

pub(crate) fn ds_save_ds_cell(
    unit: edk::UnitRef,
    row1: i32,
    col1: i32,
    rows: Option<i32>,
    cols: Option<i32>,
) -> edk::Bytes {
    #[cfg(windows)]
    {
        let bytes = resolve_ds_prov(unit).map_or_else(Vec::new, |(_, p, _)| {
            p.lock().unwrap_or_else(|e| e.into_inner()).save_cells(
                row1 - 1,
                col1 - 1,
                rows.unwrap_or(1),
                cols.unwrap_or(1),
            )
        });
        edk::Bytes(bytes)
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, row1, col1, rows, cols);
        edk::Bytes::new()
    }
}

pub(crate) fn ds_load_ds_cell(
    unit: edk::UnitRef,
    row1: i32,
    col1: i32,
    bytes: &[u8],
    auto_extend: Option<bool>,
) -> bool {
    #[cfg(windows)]
    {
        let Some((core, p, hwnd)) = resolve_ds_prov(unit) else {
            return false;
        };
        let ok = p
            .lock()
            .unwrap_or_else(|e| e.into_inner())
            .load_cells(row1 - 1, col1 - 1, bytes, auto_extend.unwrap_or(true))
            .is_some();
        if ok {
            ds_core_notify(&core, DsNotifyKind::Refresh);
            repaint_hwnd(hwnd);
        }
        ok
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, row1, col1, bytes, auto_extend);
        false
    }
}

pub(crate) fn ds_save_ds_cell_file(
    unit: edk::UnitRef,
    row1: i32,
    col1: i32,
    rows: Option<i32>,
    cols: Option<i32>,
    path: &str,
) -> bool {
    #[cfg(windows)]
    {
        let Some((_, p, _)) = resolve_ds_prov(unit) else {
            return false;
        };
        let bytes = p.lock().unwrap_or_else(|e| e.into_inner()).save_cells(
            row1 - 1,
            col1 - 1,
            rows.unwrap_or(1),
            cols.unwrap_or(1),
        );
        !bytes.is_empty() && write_bytes_to_file(path, &bytes)
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, row1, col1, rows, cols, path);
        false
    }
}

pub(crate) fn ds_load_ds_cell_file(
    unit: edk::UnitRef,
    row1: i32,
    col1: i32,
    path: &str,
    auto_extend: Option<bool>,
) -> bool {
    #[cfg(windows)]
    {
        let Some((core, p, hwnd)) = resolve_ds_prov(unit) else {
            return false;
        };
        let Some(bytes) = read_bytes_from_file(path) else {
            return false;
        };
        let ok = p
            .lock()
            .unwrap_or_else(|e| e.into_inner())
            .load_cells(row1 - 1, col1 - 1, &bytes, auto_extend.unwrap_or(true))
            .is_some();
        if ok {
            ds_core_notify(&core, DsNotifyKind::Refresh);
            repaint_hwnd(hwnd);
        }
        ok
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, row1, col1, path, auto_extend);
        false
    }
}

pub(crate) fn ds_refresh(unit: edk::UnitRef) {
    #[cfg(windows)]
    if let Some((core, hwnd)) = resolve_ds(unit) {
        ds_core_notify(&core, DsNotifyKind::Refresh);
        repaint_hwnd(hwnd);
    }
    #[cfg(not(windows))]
    let _ = unit;
}

pub(crate) fn ds_save_change(unit: edk::UnitRef) {
    #[cfg(windows)]
    if let Some((core, _)) = resolve_ds(unit) {
        ds_core_notify(&core, DsNotifyKind::SaveChange);
    }
    #[cfg(not(windows))]
    let _ = unit;
}

pub(crate) fn ds_setup_printer(unit: edk::UnitRef) -> bool {
    #[cfg(windows)]
    unsafe {
        let Some((_, p, hwnd)) = resolve_ds_prov(unit) else {
            return false;
        };
        let (lm, tm, rm, bm) = {
            let g = p.lock().unwrap_or_else(|e| e.into_inner());
            let pi = &g.base().print_info;
            (pi.left_margin, pi.top_margin, pi.right_margin, pi.bottom_margin)
        };
        let mut psd: ds_w32::PAGESETUPDLGW = core::mem::zeroed();
        psd.lStructSize = size_of::<ds_w32::PAGESETUPDLGW>() as u32;
        psd.hwndOwner = if !hwnd.is_null() {
            w32::GetAncestor(hwnd, ds_w32::GA_ROOT)
        } else {
            ds_w32::GetActiveWindow()
        };
        psd.Flags = ds_w32::PSD_INHUNDREDTHSOFMILLIMETERS | ds_w32::PSD_MARGINS;
        psd.rtMargin = w32::RECT {
            left: lm * 10,
            top: tm * 10,
            right: rm * 10,
            bottom: bm * 10,
        };
        if ds_w32::call_page_setup_dlg_w(&mut psd) == 0 {
            return false;
        }
        {
            let mut g = p.lock().unwrap_or_else(|e| e.into_inner());
            let pi = &mut g.base_mut().print_info;
            pi.left_margin = psd.rtMargin.left / 10;
            pi.top_margin = psd.rtMargin.top / 10;
            pi.right_margin = psd.rtMargin.right / 10;
            pi.bottom_margin = psd.rtMargin.bottom / 10;
            if !psd.hDevMode.is_null() {
                let dm_ptr = w32::GlobalLock(psd.hDevMode) as *const ds_w32::DEVMODEW_PREFIX;
                if !dm_ptr.is_null() {
                    let dm = &*dm_ptr;
                    if (dm.dmFields & ds_w32::DM_ORIENTATION) != 0 {
                        pi.orient = if dm.dmOrientation == ds_w32::DMORIENT_LANDSCAPE {
                            1
                        } else {
                            0
                        };
                    }
                    if (dm.dmFields & ds_w32::DM_COPIES) != 0 && dm.dmCopies >= 1 {
                        pi.print_copies = dm.dmCopies as i32;
                    }
                    if (dm.dmFields & ds_w32::DM_PAPERSIZE) != 0 {
                        match dm.dmPaperSize {
                            ds_w32::DMPAPER_A3 => pi.paper = 1,
                            ds_w32::DMPAPER_A4 => pi.paper = 2,
                            ds_w32::DMPAPER_A5 => pi.paper = 3,
                            ds_w32::DMPAPER_B4 => pi.paper = 4,
                            ds_w32::DMPAPER_B5 => pi.paper = 5,
                            ds_w32::DMPAPER_LETTER => pi.paper = 9,
                            ds_w32::DMPAPER_LEGAL => pi.paper = 10,
                            ds_w32::DMPAPER_EXECUTIVE => pi.paper = 11,
                            ds_w32::DMPAPER_STATEMENT => pi.paper = 12,
                            ds_w32::DMPAPER_TABLOID => pi.paper = 13,
                            ds_w32::DMPAPER_NOTE => pi.paper = 14,
                            ds_w32::DMPAPER_LEDGER => pi.paper = 15,
                            ds_w32::DMPAPER_FOLIO => pi.paper = 16,
                            _ => {}
                        }
                    }
                    w32::GlobalUnlock(psd.hDevMode);
                }
                w32::GlobalFree(psd.hDevMode);
            }
            if !psd.hDevNames.is_null() {
                w32::GlobalFree(psd.hDevNames);
            }
        }
        true
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
        false
    }
}

pub(crate) fn ds_get_print_inf_raw(ret: *mut MDataInf, args: &[MDataInf]) {
    if ret.is_null() {
        return;
    }
    #[cfg(windows)]
    let pi = if !args.is_empty() {
        let u = unsafe { args[0].value.unit };
        resolve_ds_prov(edk::UnitRef {
            form_id: u.form_id,
            unit_id: u.unit_id,
        })
        .map(|(_, p, _)| p.lock().unwrap_or_else(|e| e.into_inner()).base().print_info.clone())
        .unwrap_or_default()
    } else {
        PrintInfo::default()
    };
    #[cfg(not(windows))]
    let pi = {
        let _ = args;
        PrintInfo::default()
    };

    let abi = pi.to_abi_alloc();
    let dst = edk::host::alloc(size_of::<PrintInfAbi>()) as *mut PrintInfAbi;
    unsafe {
        (*ret).dt_data_type = TYPE_PRINT_INF;
        if dst.is_null() {
            (*ret).value.compound_data = ptr::null_mut();
        } else {
            ptr::write(dst, abi);
            (*ret).value.compound_data = dst as *mut c_void;
        }
    }
}

pub(crate) fn ds_set_print_inf_raw(ret: *mut MDataInf, args: &[MDataInf]) {
    if ret.is_null() {
        return;
    }
    unsafe {
        (*ret).dt_data_type = SDT_BOOL;
        (*ret).value.bool_val = 0;
    }
    #[cfg(windows)]
    unsafe {
        if args.len() < 2 {
            return;
        }
        let u = args[0].value.unit;
        let Some((_, p, _)) = resolve_ds_prov(edk::UnitRef {
            form_id: u.form_id,
            unit_id: u.unit_id,
        }) else {
            return;
        };
        let slot = &args[1];
        if slot.dt_data_type == SDT_NULL {
            return;
        }
        let ptr_abi: *const PrintInfAbi = if (slot.dt_data_type & DT_IS_VAR) != 0 {
            let pp = slot.value.pp_compound_data;
            if pp.is_null() || (*pp).is_null() {
                return;
            }
            (*pp) as *const PrintInfAbi
        } else {
            slot.value.compound_data as *const PrintInfAbi
        };
        if ptr_abi.is_null() {
            return;
        }
        let ok = p
            .lock()
            .unwrap_or_else(|e| e.into_inner())
            .base_mut()
            .print_info
            .validate_and_apply(&*ptr_abi);
        (*ret).value.bool_val = if ok { 1 } else { 0 };
    }
    #[cfg(not(windows))]
    let _ = args;
}

pub(crate) fn ds_get_page_width(unit: edk::UnitRef) -> i32 {
    #[cfg(windows)]
    {
        resolve_ds_prov(unit)
            .map(|(_, p, _)| p.lock().unwrap_or_else(|e| e.into_inner()).base().print_info.page_width())
            .unwrap_or_else(|| PrintInfo::default().page_width())
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
        PrintInfo::default().page_width()
    }
}

pub(crate) fn ds_get_page_height(unit: edk::UnitRef) -> i32 {
    #[cfg(windows)]
    {
        resolve_ds_prov(unit)
            .map(|(_, p, _)| p.lock().unwrap_or_else(|e| e.into_inner()).base().print_info.page_height())
            .unwrap_or_else(|| PrintInfo::default().page_height())
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
        PrintInfo::default().page_height()
    }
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
