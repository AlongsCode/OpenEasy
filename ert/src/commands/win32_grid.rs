use crate::types::type_ids::OWNER_GRID;
#[edk::edk_cmd(name = "置光标", eg = "SetCaret", owner_type = OWNER_GRID, symbol = "krnln_fnGDSetCaret", const_name = CLASS_GRID_FN_GD_SET_CARET)]
pub fn class_grid_fn_gd_set_caret(
    unit: edk::UnitRef,
    #[arg(name = "行号", explain = "行号从1开始")] arg1: i32,
    #[arg(name = "列号", explain = "列号从1开始")] arg2: i32,
) {
    crate::types::grid::gd_set_caret(unit, arg1, arg2);
}

#[edk::edk_cmd(name = "选择", eg = "Select", owner_type = OWNER_GRID, symbol = "krnln_fnGDSelect", const_name = CLASS_GRID_FN_GD_SELECT)]
pub fn class_grid_fn_gd_select(
    unit: edk::UnitRef,
    #[arg(name = "行号", explain = "行号从1开始")] arg1: i32,
    #[arg(name = "列号", explain = "列号从1开始")] arg2: i32,
    #[arg(name = "行数", explain = "如果本参数被省略，默认值为1")] arg3: Option<i32>,
    #[arg(name = "列数", explain = "如果本参数被省略，默认值为1")] arg4: Option<i32>,
) {
    crate::types::grid::gd_select(unit, arg1, arg2, arg3, arg4);
}

#[edk::edk_cmd(name = "全部选择", eg = "SelectAll", owner_type = OWNER_GRID, symbol = "krnln_fnGDSelectAll", const_name = CLASS_GRID_FN_GD_SELECT_ALL)]
pub fn class_grid_fn_gd_select_all(unit: edk::UnitRef) { crate::types::grid::gd_select_all(unit); }

#[edk::edk_cmd(name = "取光标行号", eg = "CaretRow", owner_type = OWNER_GRID, symbol = "krnln_fnGDCaretRow", const_name = CLASS_GRID_FN_GD_CARET_ROW)]
pub fn class_grid_fn_gd_caret_row(unit: edk::UnitRef) -> i32 { crate::types::grid::gd_caret_row(unit) }

#[edk::edk_cmd(name = "取光标列号", eg = "CaretCol", owner_type = OWNER_GRID, symbol = "krnln_fnGDCaretCol", const_name = CLASS_GRID_FN_GD_CARET_COL)]
pub fn class_grid_fn_gd_caret_col(unit: edk::UnitRef) -> i32 { crate::types::grid::gd_caret_col(unit) }

#[edk::edk_cmd(
    name = "取选择行数", eg = "SelectRows", owner_type = OWNER_GRID, symbol = "krnln_fnGDSelectRows", const_name = CLASS_GRID_FN_GD_SELECT_ROWS,
    explain = "被选择的行区域起始于光标所在行"
)]
pub fn class_grid_fn_gd_select_rows(unit: edk::UnitRef) -> i32 { crate::types::grid::gd_select_rows(unit) }

#[edk::edk_cmd(
    name = "取选择列数", eg = "SelectCols", owner_type = OWNER_GRID, symbol = "krnln_fnGDSelectCols", const_name = CLASS_GRID_FN_GD_SELECT_COLS,
    explain = "被选择的列区域起始于光标所在列"
)]
pub fn class_grid_fn_gd_select_cols(unit: edk::UnitRef) -> i32 { crate::types::grid::gd_select_cols(unit) }

#[edk::edk_cmd(
    name = "等宽缩放", eg = "InWin", owner_type = OWNER_GRID, symbol = "krnln_fnGDInWin", const_name = CLASS_GRID_FN_GD_IN_WIN,
    explain = "将表格内容缩放到与表格窗口等宽显示"
)]
pub fn class_grid_fn_gd_in_win(unit: edk::UnitRef) { crate::types::grid::gd_in_win(unit); }

#[edk::edk_cmd(
    name = "全部复制", eg = "CopyAll", owner_type = OWNER_GRID, symbol = "krnln_fnGDCopyAll", const_name = CLASS_GRID_FN_GD_COPY_ALL,
    explain = "复制所有表格数据到剪贴板"
)]
pub fn class_grid_fn_gd_copy_all(unit: edk::UnitRef) { crate::types::grid::gd_copy_all(unit); }

#[edk::edk_cmd(
    name = "复制", eg = "Copy", owner_type = OWNER_GRID, symbol = "krnln_fnGDCopy", const_name = CLASS_GRID_FN_GD_COPY,
    explain = "复制指定区域表格数据到剪贴板"
)]
pub fn class_grid_fn_gd_copy(
    unit: edk::UnitRef,
    #[arg(name = "行号", explain = "行号从1开始")] arg1: i32,
    #[arg(name = "列号", explain = "列号从1开始")] arg2: i32,
    #[arg(name = "行数", explain = "如果本参数被省略，默认值为1")] arg3: Option<i32>,
    #[arg(name = "列数", explain = "如果本参数被省略，默认值为1")] arg4: Option<i32>,
) {
    crate::types::grid::gd_copy(unit, arg1, arg2, arg3, arg4);
}

#[edk::edk_cmd(
    name = "粘贴到光标处", eg = "PasteToCaret", owner_type = OWNER_GRID, symbol = "krnln_fnGDPasteToCaret", const_name = CLASS_GRID_FN_GD_PASTE_TO_CARET,
    explain = "粘贴剪贴板中的表格数据到当前光标处"
)]
pub fn class_grid_fn_gd_paste_to_caret(unit: edk::UnitRef) { crate::types::grid::gd_paste_to_caret(unit); }

#[edk::edk_cmd(
    name = "粘贴", eg = "Paste", owner_type = OWNER_GRID, symbol = "krnln_fnGDPaste", const_name = CLASS_GRID_FN_GD_PASTE,
    explain = "粘贴剪贴板中的表格数据到指定位置"
)]
pub fn class_grid_fn_gd_paste(
    unit: edk::UnitRef,
    #[arg(name = "行号", explain = "行号从1开始")] arg1: i32,
    #[arg(name = "列号", explain = "列号从1开始")] arg2: i32,
) {
    crate::types::grid::gd_paste(unit, arg1, arg2);
}

#[edk::edk_cmd(
    name = "打印", eg = "Print", owner_type = OWNER_GRID, symbol = "krnln_fnGDPrint", const_name = CLASS_GRID_FN_GD_PRINT,
    explain = "打印表格数据到打印机。注意欲设置打印份数等打印设置信息请到与表格相连接的数据源中设置。成功返回空文本，失败(不包含操作者中断打印)返回非空错误文本"
)]
pub fn class_grid_fn_gd_print(
    unit: edk::UnitRef,
    #[arg(name = "是否显示进度框", explain = "指定在打印的同时是否显示打印进度框，操作者可以在进度框内中止打印。如果本参数被省略，默认值为真")] arg1: Option<bool>,
    #[arg(name = "打印作业标题", explain = "本参数指定打印时显示在打印机状态窗口中的文档名称。如果参数被省略，默认值为“报表”")] arg2: Option<&str>,
) -> String {
    crate::types::grid::gd_print(unit, arg1, arg2)
}

#[edk::edk_cmd(name = "打印预览", eg = "PrintPreview", owner_type = OWNER_GRID, symbol = "krnln_fnGDPrintPreview", const_name = CLASS_GRID_FN_GD_PRINT_PREVIEW)]
pub fn class_grid_fn_gd_print_preview(unit: edk::UnitRef) { crate::types::grid::gd_print_preview(unit); }
