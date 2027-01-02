use super::*;

// 3. 14 Member Command Implementations (called by commands/class_grid_*.rs)

pub(crate) fn gd_set_caret(unit: edk::UnitRef, row1: i32, col1: i32) {
    #[cfg(windows)]
    unsafe {
        let _ = ui_host::with_unit_state_by_id::<GridState, ()>(
            unit.form_id,
            unit.unit_id,
            KIND_GRID,
            |g| g.set_caret(row1 - 1, col1 - 1, false),
        );
    }
    #[cfg(not(windows))]
    let _ = (unit, row1, col1);
}

pub(crate) fn gd_select(
    unit: edk::UnitRef,
    row1: i32,
    col1: i32,
    rows: Option<i32>,
    cols: Option<i32>,
) {
    #[cfg(windows)]
    unsafe {
        let _ = ui_host::with_unit_state_by_id::<GridState, ()>(
            unit.form_id,
            unit.unit_id,
            KIND_GRID,
            |g| g.set_selection(row1 - 1, col1 - 1, rows.unwrap_or(1), cols.unwrap_or(1), false),
        );
    }
    #[cfg(not(windows))]
    let _ = (unit, row1, col1, rows, cols);
}

pub(crate) fn gd_select_all(unit: edk::UnitRef) {
    #[cfg(windows)]
    unsafe {
        let _ = ui_host::with_unit_state_by_id::<GridState, ()>(
            unit.form_id,
            unit.unit_id,
            KIND_GRID,
            |g| g.select_all(false),
        );
    }
    #[cfg(not(windows))]
    let _ = unit;
}

pub(crate) fn gd_caret_row(unit: edk::UnitRef) -> i32 {
    #[cfg(windows)]
    unsafe {
        ui_host::with_unit_state_by_id::<GridState, i32>(
            unit.form_id,
            unit.unit_id,
            KIND_GRID,
            |g| if g.caret_row >= 0 { g.caret_row + 1 } else { 0 },
        )
        .unwrap_or(0)
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
        0
    }
}

pub(crate) fn gd_caret_col(unit: edk::UnitRef) -> i32 {
    #[cfg(windows)]
    unsafe {
        ui_host::with_unit_state_by_id::<GridState, i32>(
            unit.form_id,
            unit.unit_id,
            KIND_GRID,
            |g| if g.caret_col >= 0 { g.caret_col + 1 } else { 0 },
        )
        .unwrap_or(0)
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
        0
    }
}

pub(crate) fn gd_select_rows(unit: edk::UnitRef) -> i32 {
    #[cfg(windows)]
    unsafe {
        ui_host::with_unit_state_by_id::<GridState, i32>(
            unit.form_id,
            unit.unit_id,
            KIND_GRID,
            |g| g.sel_rows,
        )
        .unwrap_or(0)
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
        0
    }
}

pub(crate) fn gd_select_cols(unit: edk::UnitRef) -> i32 {
    #[cfg(windows)]
    unsafe {
        ui_host::with_unit_state_by_id::<GridState, i32>(
            unit.form_id,
            unit.unit_id,
            KIND_GRID,
            |g| g.sel_cols,
        )
        .unwrap_or(0)
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
        0
    }
}

pub(crate) fn gd_in_win(unit: edk::UnitRef) {
    #[cfg(windows)]
    unsafe {
        let _ = ui_host::with_unit_state_by_id::<GridState, ()>(
            unit.form_id,
            unit.unit_id,
            KIND_GRID,
            |g| g.fit_in_window(),
        );
    }
    #[cfg(not(windows))]
    let _ = unit;
}

pub(crate) fn gd_copy_all(unit: edk::UnitRef) {
    #[cfg(windows)]
    unsafe {
        let _ = ui_host::with_unit_state_by_id::<GridState, ()>(
            unit.form_id,
            unit.unit_id,
            KIND_GRID,
            |g| {
                if let Some(prov) = g.provider() {
                    let (r, c) = {
                        let p = prov.lock().unwrap_or_else(|e| e.into_inner());
                        (p.get_row_count(), p.get_col_count())
                    };
                    g.copy_range(0, 0, r, c);
                }
            },
        );
    }
    #[cfg(not(windows))]
    let _ = unit;
}

pub(crate) fn gd_copy(
    unit: edk::UnitRef,
    row1: i32,
    col1: i32,
    rows: Option<i32>,
    cols: Option<i32>,
) {
    #[cfg(windows)]
    unsafe {
        let _ = ui_host::with_unit_state_by_id::<GridState, ()>(
            unit.form_id,
            unit.unit_id,
            KIND_GRID,
            |g| {
                g.copy_range(row1 - 1, col1 - 1, rows.unwrap_or(1), cols.unwrap_or(1));
            },
        );
    }
    #[cfg(not(windows))]
    let _ = (unit, row1, col1, rows, cols);
}

pub(crate) fn gd_paste_to_caret(unit: edk::UnitRef) {
    #[cfg(windows)]
    unsafe {
        let _ = ui_host::with_unit_state_by_id::<GridState, ()>(
            unit.form_id,
            unit.unit_id,
            KIND_GRID,
            |g| {
                if g.caret_row >= 0 && g.caret_col >= 0 {
                    g.paste_at(g.caret_row, g.caret_col);
                }
            },
        );
    }
    #[cfg(not(windows))]
    let _ = unit;
}

pub(crate) fn gd_paste(unit: edk::UnitRef, row1: i32, col1: i32) {
    #[cfg(windows)]
    unsafe {
        let _ = ui_host::with_unit_state_by_id::<GridState, ()>(
            unit.form_id,
            unit.unit_id,
            KIND_GRID,
            |g| {
                g.paste_at(row1 - 1, col1 - 1);
            },
        );
    }
    #[cfg(not(windows))]
    let _ = (unit, row1, col1);
}

pub(crate) fn gd_print(
    unit: edk::UnitRef,
    show_progress: Option<bool>,
    title: Option<&str>,
) -> String {
    #[cfg(windows)]
    unsafe {
        ui_host::with_unit_state_by_id::<GridState, String>(
            unit.form_id,
            unit.unit_id,
            KIND_GRID,
            |g| g.print_grid(show_progress.unwrap_or(true), title.unwrap_or("报表")),
        )
        .unwrap_or_else(|| "无效的表格组件".to_owned())
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, show_progress, title);
        "不支持打印".to_owned()
    }
}

pub(crate) fn gd_print_preview(unit: edk::UnitRef) {
    #[cfg(windows)]
    unsafe {
        let _ = ui_host::with_unit_state_by_id::<GridState, ()>(
            unit.form_id,
            unit.unit_id,
            KIND_GRID,
            |g| g.show_print_preview(),
        );
    }
    #[cfg(not(windows))]
    let _ = unit;
}
