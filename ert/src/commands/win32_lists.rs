use crate::types::type_ids::{OWNER_CHK_LIST_BOX, OWNER_COMBO_BOX, OWNER_LIST_BOX};
#[edk::edk_cmd(
    name = "取顶端可见项目", eg = "GetTopIndex", owner_type = OWNER_COMBO_BOX, symbol = "krnln_fnCBGetTopIndex", const_name = CLASS_COMBO_BOX_FN_CB_GET_TOP_INDEX,
    explain = "返回组合框列表部分中当前最顶端可见项目的索引。0 为项目一，1 为项目二，如此类推。失败返回 -1 "
)]
pub fn class_combo_box_fn_cb_get_top_index(unit: edk::UnitRef) -> i32 { crate::types::combo_box::cb_get_top_index(unit) }

#[edk::edk_cmd(
    name = "置顶端可见项目", eg = "SetTopIndex", owner_type = OWNER_COMBO_BOX, symbol = "krnln_fnCBSetTopIndex", const_name = CLASS_COMBO_BOX_FN_CB_SET_TOP_INDEX,
    explain = "设置组合框列表部分中当前最顶端的可见项目，必要时将自动滚动组合框的列表部分。成功返回真，失败返回假"
)]
pub fn class_combo_box_fn_cb_set_top_index(
    unit: edk::UnitRef,
    #[arg(name = "项目索引", explain = "0 为项目一，1 为项目二，如此类推")] arg1: i32,
) -> bool {
    crate::types::combo_box::cb_set_top_index(unit, arg1)
}

#[edk::edk_cmd(name = "取项目数", eg = "GetCount", owner_type = OWNER_COMBO_BOX, symbol = "krnln_fnCBGetCount", const_name = CLASS_COMBO_BOX_FN_CB_GET_COUNT)]
pub fn class_combo_box_fn_cb_get_count(unit: edk::UnitRef) -> i32 { crate::types::combo_box::cb_get_count(unit) }

#[edk::edk_cmd(
    name = "取项目数值", eg = "GetItemData", owner_type = OWNER_COMBO_BOX, symbol = "krnln_fnCBGetItemData", const_name = CLASS_COMBO_BOX_FN_CB_GET_ITEM_DATA,
    explain = "返回与指定项目相关联的数值。如果指定项目不存在，将返回 -1 "
)]
pub fn class_combo_box_fn_cb_get_item_data(
    unit: edk::UnitRef,
    #[arg(name = "项目索引", explain = "0 为项目一，1 为项目二，如此类推")] arg1: i32,
) -> i32 {
    crate::types::combo_box::cb_get_item_data(unit, arg1)
}

#[edk::edk_cmd(
    name = "置项目数值", eg = "SetItemData", owner_type = OWNER_COMBO_BOX, symbol = "krnln_fnCBSetItemData", const_name = CLASS_COMBO_BOX_FN_CB_SET_ITEM_DATA,
    explain = "设置与指定项目相关联的数值。成功返回真，失败返回假"
)]
pub fn class_combo_box_fn_cb_set_item_data(
    unit: edk::UnitRef,
    #[arg(name = "项目索引", explain = "0 为项目一，1 为项目二，如此类推")] arg1: i32,
    #[arg(name = "欲置入的项目数值", explain = "该项目数值与指定项目相关联")] arg2: i32,
) -> bool {
    crate::types::combo_box::cb_set_item_data(unit, arg1, arg2)
}

#[edk::edk_cmd(
    name = "取项目文本", eg = "GetItemText", owner_type = OWNER_COMBO_BOX, symbol = "krnln_fnCBGetItemText", const_name = CLASS_COMBO_BOX_FN_CB_GET_ITEM_TEXT,
    explain = "返回指定项目的文本。如果指定项目不存在，将返回空文本"
)]
pub fn class_combo_box_fn_cb_get_item_text(
    unit: edk::UnitRef,
    #[arg(name = "项目索引", explain = "0 为项目一，1 为项目二，如此类推")] arg1: i32,
) -> String {
    crate::types::combo_box::cb_get_item_text(unit, arg1)
}

#[edk::edk_cmd(
    name = "置项目文本", eg = "SetItemtext", owner_type = OWNER_COMBO_BOX, symbol = "krnln_fnCBSetItemtext", const_name = CLASS_COMBO_BOX_FN_CB_SET_ITEMTEXT,
    explain = "设置指定项目的文本。成功返回真，失败返回假"
)]
pub fn class_combo_box_fn_cb_set_itemtext(
    unit: edk::UnitRef,
    #[arg(name = "项目索引", explain = "0 为项目一，1 为项目二，如此类推")] arg1: i32,
    #[arg(name = "欲置入的项目文本")] arg2: &str,
) -> bool {
    crate::types::combo_box::cb_set_item_text(unit, arg1, arg2)
}

#[edk::edk_cmd(
    name = "加入项目", eg = "AddString", owner_type = OWNER_COMBO_BOX, symbol = "krnln_fnCBAddString", const_name = CLASS_COMBO_BOX_FN_CB_ADD_STRING,
    explain = "加入指定项目到组合框列表部分的尾部，成功返回加入后该项目所处的位置，失败返回 -1 "
)]
pub fn class_combo_box_fn_cb_add_string(
    unit: edk::UnitRef,
    #[arg(name = "欲加入项目的文本")] arg1: &str,
    #[arg(name = "与欲加入项目相关的数值", explain = "如果省略本参数，默认值为 0")] arg2: Option<i32>,
) -> i32 {
    crate::types::combo_box::cb_add_string(unit, arg1, arg2)
}

#[edk::edk_cmd(
    name = "插入项目", eg = "InsertString", owner_type = OWNER_COMBO_BOX, symbol = "krnln_fnCBInsertString", const_name = CLASS_COMBO_BOX_FN_CB_INSERT_STRING,
    explain = "插入指定项目到组合框列表部分的指定位置处，成功返回插入后该项目所处的位置，失败返回 -1 "
)]
pub fn class_combo_box_fn_cb_insert_string(
    unit: edk::UnitRef,
    #[arg(name = "欲插入的位置", explain = "0 为项目位置一，1 为项目位置二，如此类推")] arg1: i32,
    #[arg(name = "欲插入项目的文本")] arg2: &str,
    #[arg(name = "与欲插入项目相关的数值", explain = "如果省略本参数，默认值为 0")] arg3: Option<i32>,
) -> i32 {
    crate::types::combo_box::cb_insert_string(unit, arg1, arg2, arg3)
}

#[edk::edk_cmd(
    name = "删除项目", eg = "DeleteString", owner_type = OWNER_COMBO_BOX, symbol = "krnln_fnCBDeleteString", const_name = CLASS_COMBO_BOX_FN_CB_DELETE_STRING,
    explain = "删除组合框列表部分指定位置处的项目。成功返回真，失败返回假"
)]
pub fn class_combo_box_fn_cb_delete_string(
    unit: edk::UnitRef,
    #[arg(name = "项目索引", explain = "0 为项目一，1 为项目二，如此类推")] arg1: i32,
) -> bool {
    crate::types::combo_box::cb_delete_string(unit, arg1)
}

#[edk::edk_cmd(
    name = "清空", eg = "clear", owner_type = OWNER_COMBO_BOX, symbol = "krnln_fnCBClear", const_name = CLASS_COMBO_BOX_FN_CB_CLEAR,
    explain = "删除组合框列表部分中的所有项目"
)]
pub fn class_combo_box_fn_cb_clear(unit: edk::UnitRef) { crate::types::combo_box::cb_clear(unit); }

#[edk::edk_cmd(
    name = "选择", eg = "SelItem", owner_type = OWNER_COMBO_BOX, symbol = "krnln_fnCBSelItem", const_name = CLASS_COMBO_BOX_FN_CB_SEL_ITEM,
    explain = "在所有项目中寻找首部包含指定文本的项目，如找到，则选中它，并返回该项目的位置索引，否则返回 -1"
)]
pub fn class_combo_box_fn_cb_sel_item(
    unit: edk::UnitRef,
    #[arg(name = "欲选择的项目文本")] arg1: &str,
) -> i32 {
    crate::types::combo_box::cb_sel_item(unit, arg1)
}

#[edk::edk_cmd(
    name = "取顶端可见项目", eg = "GetTopIndex", owner_type = OWNER_LIST_BOX, symbol = "krnln_fnLBGetTopIndex", const_name = CLASS_LIST_BOX_FN_LB_GET_TOP_INDEX,
    explain = "返回列表框中当前最顶端可见项目的索引。0 为项目一，1 为项目二，如此类推。失败返回 -1 "
)]
pub fn class_list_box_fn_lb_get_top_index(unit: edk::UnitRef) -> i32 { crate::types::list_box::lb_get_top_index(unit) }

#[edk::edk_cmd(
    name = "置顶端可见项目", eg = "SetTopIndex", owner_type = OWNER_LIST_BOX, symbol = "krnln_fnLBSetTopIndex", const_name = CLASS_LIST_BOX_FN_LB_SET_TOP_INDEX,
    explain = "设置列表框中当前最顶端的可见项目，必要时将自动滚动列表框。成功返回真，失败返回假"
)]
pub fn class_list_box_fn_lb_set_top_index(
    unit: edk::UnitRef,
    #[arg(name = "项目索引", explain = "0 为项目一，1 为项目二，如此类推")] arg1: i32,
) -> bool {
    crate::types::list_box::lb_set_top_index(unit, arg1)
}

#[edk::edk_cmd(name = "取项目数", eg = "GetCount", owner_type = OWNER_LIST_BOX, symbol = "krnln_fnLBGetCount", const_name = CLASS_LIST_BOX_FN_LB_GET_COUNT)]
pub fn class_list_box_fn_lb_get_count(unit: edk::UnitRef) -> i32 { crate::types::list_box::lb_get_count(unit) }

#[edk::edk_cmd(
    name = "取项目数值", eg = "GetItemData", owner_type = OWNER_LIST_BOX, symbol = "krnln_fnLBGetItemData", const_name = CLASS_LIST_BOX_FN_LB_GET_ITEM_DATA,
    explain = "返回与指定项目相关联的数值。如果指定项目不存在，将返回 -1 "
)]
pub fn class_list_box_fn_lb_get_item_data(
    unit: edk::UnitRef,
    #[arg(name = "项目索引", explain = "0 为项目一，1 为项目二，如此类推")] arg1: i32,
) -> i32 {
    crate::types::list_box::lb_get_item_data(unit, arg1)
}

#[edk::edk_cmd(
    name = "置项目数值", eg = "SetItemData", owner_type = OWNER_LIST_BOX, symbol = "krnln_fnLBSetItemData", const_name = CLASS_LIST_BOX_FN_LB_SET_ITEM_DATA,
    explain = "设置与指定项目相关联的数值。成功返回真，失败返回假"
)]
pub fn class_list_box_fn_lb_set_item_data(
    unit: edk::UnitRef,
    #[arg(name = "项目索引", explain = "0 为项目一，1 为项目二，如此类推")] arg1: i32,
    #[arg(name = "欲置入的项目数值", explain = "该项目数值与指定项目相关联")] arg2: i32,
) -> bool {
    crate::types::list_box::lb_set_item_data(unit, arg1, arg2)
}

#[edk::edk_cmd(
    name = "取项目文本", eg = "GetItemText", owner_type = OWNER_LIST_BOX, symbol = "krnln_fnLBGetItemText", const_name = CLASS_LIST_BOX_FN_LB_GET_ITEM_TEXT,
    explain = "返回指定项目的文本。如果指定项目不存在，将返回空文本"
)]
pub fn class_list_box_fn_lb_get_item_text(
    unit: edk::UnitRef,
    #[arg(name = "项目索引", explain = "0 为项目一，1 为项目二，如此类推")] arg1: i32,
) -> String {
    crate::types::list_box::lb_get_item_text(unit, arg1)
}

#[edk::edk_cmd(
    name = "置项目文本", eg = "SetItemtext", owner_type = OWNER_LIST_BOX, symbol = "krnln_fnLBSetItemtext", const_name = CLASS_LIST_BOX_FN_LB_SET_ITEMTEXT,
    explain = "设置指定项目的文本。成功返回真，失败返回假"
)]
pub fn class_list_box_fn_lb_set_itemtext(
    unit: edk::UnitRef,
    #[arg(name = "项目索引", explain = "0 为项目一，1 为项目二，如此类推")] arg1: i32,
    #[arg(name = "欲置入的项目文本")] arg2: &str,
) -> bool {
    crate::types::list_box::lb_set_item_text(unit, arg1, arg2)
}

#[edk::edk_cmd(
    name = "取已选择项目数", eg = "GetSelCount", owner_type = OWNER_LIST_BOX, symbol = "krnln_fnLBGetSelCount", const_name = CLASS_LIST_BOX_FN_LB_GET_SEL_COUNT,
    explain = "返回已被选择项目的数目"
)]
pub fn class_list_box_fn_lb_get_sel_count(unit: edk::UnitRef) -> i32 { crate::types::list_box::lb_get_sel_count(unit) }

#[edk::edk_cmd(
    name = "取所有被选择项目", eg = "GetSelItems", owner_type = OWNER_LIST_BOX, symbol = "krnln_fnLBGetSelItems", const_name = CLASS_LIST_BOX_FN_LB_GET_SEL_ITEMS,
    explain = "返回一个整数数组，內含所有当前被选择项目的位置索引。如果当前没有被选择项目，返回空数组"
)]
pub fn class_list_box_fn_lb_get_sel_items(unit: edk::UnitRef) -> Vec<i32> { crate::types::list_box::lb_get_sel_items(unit) }

#[edk::edk_cmd(
    name = "是否被选择", eg = "IsSelected", owner_type = OWNER_LIST_BOX, symbol = "krnln_fnLBIsSelected", const_name = CLASS_LIST_BOX_FN_LB_IS_SELECTED,
    explain = "如果指定项目被选择，则返回真，否则返回假"
)]
pub fn class_list_box_fn_lb_is_selected(
    unit: edk::UnitRef,
    #[arg(name = "项目索引", explain = "0 为项目一，1 为项目二，如此类推")] arg1: i32,
) -> bool {
    crate::types::list_box::lb_is_selected(unit, arg1)
}

#[edk::edk_cmd(
    name = "选择项目", eg = "select", owner_type = OWNER_LIST_BOX, symbol = "krnln_fnLBSelect", const_name = CLASS_LIST_BOX_FN_LB_SELECT,
    explain = "选择或取消选择指定项目。成功返回真，失败返回假"
)]
pub fn class_list_box_fn_lb_select(
    unit: edk::UnitRef,
    #[arg(name = "欲选择或取消选择的项目索引", explain = "0 为项目一，1 为项目二，如此类推")] arg1: i32,
    #[arg(name = "欲置入的项目选择状态", explain = "如果省略本参数或者参数值为真，则选择该项目，否则取消对该项目的选择")] arg2: Option<bool>,
) -> bool {
    crate::types::list_box::lb_select(unit, arg1, arg2)
}

#[edk::edk_cmd(
    name = "取焦点项目", eg = "GetCaretIndex", owner_type = OWNER_LIST_BOX, symbol = "krnln_fnLBGetCaretIndex", const_name = CLASS_LIST_BOX_FN_LB_GET_CARET_INDEX,
    explain = "本命令仅在多选列表框中使用，用作返回当前焦点项目的位置索引。如果在单选列表框中使用本命令，将返回当前被选择项目的位置索引"
)]
pub fn class_list_box_fn_lb_get_caret_index(unit: edk::UnitRef) -> i32 { crate::types::list_box::lb_get_caret_index(unit) }

#[edk::edk_cmd(
    name = "置焦点项目", eg = "SetCaretIndex", owner_type = OWNER_LIST_BOX, symbol = "krnln_fnLBSetCaretIndex", const_name = CLASS_LIST_BOX_FN_LB_SET_CARET_INDEX,
    explain = "本命令仅在多选列表框中使用，用作设置当前焦点项目。如果在单选列表框中使用本命令，将设置当前被选择项目。成功返回真，失败返回假"
)]
pub fn class_list_box_fn_lb_set_caret_index(
    unit: edk::UnitRef,
    #[arg(name = "项目索引", explain = "0 为项目一，1 为项目二，如此类推")] arg1: i32,
) -> bool {
    crate::types::list_box::lb_set_caret_index(unit, arg1)
}

#[edk::edk_cmd(
    name = "加入项目", eg = "AddString", owner_type = OWNER_LIST_BOX, symbol = "krnln_fnLBAddString", const_name = CLASS_LIST_BOX_FN_LB_ADD_STRING,
    explain = "加入指定项目到列表框的尾部，成功返回加入后该项目所处的位置，失败返回 -1 "
)]
pub fn class_list_box_fn_lb_add_string(
    unit: edk::UnitRef,
    #[arg(name = "欲加入项目的文本")] arg1: &str,
    #[arg(name = "与欲加入项目相关的数值", explain = "如果省略本参数，默认值为 0")] arg2: Option<i32>,
) -> i32 {
    crate::types::list_box::lb_add_string(unit, arg1, arg2)
}

#[edk::edk_cmd(
    name = "插入项目", eg = "InsertString", owner_type = OWNER_LIST_BOX, symbol = "krnln_fnLBInsertString", const_name = CLASS_LIST_BOX_FN_LB_INSERT_STRING,
    explain = "插入指定项目到列表框的指定位置处，成功返回插入后该项目所处的位置，失败返回 -1 "
)]
pub fn class_list_box_fn_lb_insert_string(
    unit: edk::UnitRef,
    #[arg(name = "欲插入的位置", explain = "0 为项目位置一，1 为项目位置二，如此类推")] arg1: i32,
    #[arg(name = "欲插入项目的文本")] arg2: &str,
    #[arg(name = "与欲插入项目相关的数值", explain = "如果省略本参数，默认值为 0")] arg3: Option<i32>,
) -> i32 {
    crate::types::list_box::lb_insert_string(unit, arg1, arg2, arg3)
}

#[edk::edk_cmd(
    name = "删除项目", eg = "DeleteString", owner_type = OWNER_LIST_BOX, symbol = "krnln_fnLBDeleteString", const_name = CLASS_LIST_BOX_FN_LB_DELETE_STRING,
    explain = "删除列表框指定位置处的项目。成功返回真，失败返回假"
)]
pub fn class_list_box_fn_lb_delete_string(
    unit: edk::UnitRef,
    #[arg(name = "项目索引", explain = "0 为项目一，1 为项目二，如此类推")] arg1: i32,
) -> bool {
    crate::types::list_box::lb_delete_string(unit, arg1)
}

#[edk::edk_cmd(
    name = "清空", eg = "clear", owner_type = OWNER_LIST_BOX, symbol = "krnln_fnLBClear", const_name = CLASS_LIST_BOX_FN_LB_CLEAR,
    explain = "删除列表框中的所有项目"
)]
pub fn class_list_box_fn_lb_clear(unit: edk::UnitRef) { crate::types::list_box::lb_clear(unit); }

#[edk::edk_cmd(
    name = "选择", eg = "SelItem", owner_type = OWNER_LIST_BOX, symbol = "krnln_fnLBSelItem", const_name = CLASS_LIST_BOX_FN_LB_SEL_ITEM,
    explain = "在所有项目中寻找首部包含指定文本的项目，如找到，则选中它，并返回该项目的位置索引，否则返回 -1 。本命令仅在单选列表框中使用，如果在多选列表框中使用，将返回 -1 "
)]
pub fn class_list_box_fn_lb_sel_item(
    unit: edk::UnitRef,
    #[arg(name = "欲选择的项目文本")] arg1: &str,
) -> i32 {
    crate::types::list_box::lb_sel_item(unit, arg1)
}

#[edk::edk_cmd(
    name = "取顶端可见项目", eg = "GetTopIndex", owner_type = OWNER_CHK_LIST_BOX, symbol = "krnln_GetTopIndex", const_name = CLASS_CHK_LIST_BOX_GET_TOP_INDEX,
    explain = "返回列表框中当前最顶端可见项目的索引。0 为项目一，1 为项目二，如此类推。失败返回 -1 "
)]
pub fn class_chk_list_box_get_top_index(unit: edk::UnitRef) -> i32 { crate::types::list_box::lb_get_top_index(unit) }

#[edk::edk_cmd(
    name = "置顶端可见项目", eg = "SetTopIndex", owner_type = OWNER_CHK_LIST_BOX, symbol = "krnln_SetTopIndex", const_name = CLASS_CHK_LIST_BOX_SET_TOP_INDEX,
    explain = "设置列表框中当前最顶端的可见项目，必要时将自动滚动列表框。成功返回真，失败返回假"
)]
pub fn class_chk_list_box_set_top_index(
    unit: edk::UnitRef,
    #[arg(name = "项目索引", explain = "0 为项目一，1 为项目二，如此类推")] arg1: i32,
) -> bool {
    crate::types::list_box::lb_set_top_index(unit, arg1)
}

#[edk::edk_cmd(name = "取项目数", eg = "GetCount", owner_type = OWNER_CHK_LIST_BOX, symbol = "krnln_GetCount", const_name = CLASS_CHK_LIST_BOX_GET_COUNT)]
pub fn class_chk_list_box_get_count(unit: edk::UnitRef) -> i32 { crate::types::list_box::lb_get_count(unit) }

#[edk::edk_cmd(
    name = "取项目数值", eg = "GetItemData", owner_type = OWNER_CHK_LIST_BOX, symbol = "krnln_GetItemData", const_name = CLASS_CHK_LIST_BOX_GET_ITEM_DATA,
    explain = "返回与指定项目相关联的数值。如果指定项目不存在，将返回 -1 "
)]
pub fn class_chk_list_box_get_item_data(
    unit: edk::UnitRef,
    #[arg(name = "项目索引", explain = "0 为项目一，1 为项目二，如此类推")] arg1: i32,
) -> i32 {
    crate::types::list_box::lb_get_item_data(unit, arg1)
}

#[edk::edk_cmd(
    name = "置项目数值", eg = "SetItemData", owner_type = OWNER_CHK_LIST_BOX, symbol = "krnln_SetItemData", const_name = CLASS_CHK_LIST_BOX_SET_ITEM_DATA,
    explain = "设置与指定项目相关联的数值。成功返回真，失败返回假"
)]
pub fn class_chk_list_box_set_item_data(
    unit: edk::UnitRef,
    #[arg(name = "项目索引", explain = "0 为项目一，1 为项目二，如此类推")] arg1: i32,
    #[arg(name = "欲置入的项目数值", explain = "该项目数值与指定项目相关联")] arg2: i32,
) -> bool {
    crate::types::list_box::lb_set_item_data(unit, arg1, arg2)
}

#[edk::edk_cmd(
    name = "取项目文本", eg = "GetItemText", owner_type = OWNER_CHK_LIST_BOX, symbol = "krnln_GetItemText", const_name = CLASS_CHK_LIST_BOX_GET_ITEM_TEXT,
    explain = "返回指定项目的文本。如果指定项目不存在，将返回空文本"
)]
pub fn class_chk_list_box_get_item_text(
    unit: edk::UnitRef,
    #[arg(name = "项目索引", explain = "0 为项目一，1 为项目二，如此类推")] arg1: i32,
) -> String {
    crate::types::list_box::lb_get_item_text(unit, arg1)
}

#[edk::edk_cmd(
    name = "置项目文本", eg = "SetItemtext", owner_type = OWNER_CHK_LIST_BOX, symbol = "krnln_fnCLBSetItemtext", const_name = CLASS_CHK_LIST_BOX_FN_CLB_SET_ITEMTEXT,
    explain = "设置指定项目的文本。成功返回真，失败返回假"
)]
pub fn class_chk_list_box_fn_clb_set_itemtext(
    unit: edk::UnitRef,
    #[arg(name = "项目索引", explain = "0 为项目一，1 为项目二，如此类推")] arg1: i32,
    #[arg(name = "欲置入的项目文本")] arg2: &str,
) -> bool {
    crate::types::chk_list_box::clb_set_item_text(unit, arg1, arg2)
}

#[edk::edk_cmd(
    name = "加入项目", eg = "AddString", owner_type = OWNER_CHK_LIST_BOX, symbol = "krnln_AddString", const_name = CLASS_CHK_LIST_BOX_ADD_STRING,
    explain = "加入指定项目到列表框的尾部，成功返回加入后该项目所处的位置，失败返回 -1 "
)]
pub fn class_chk_list_box_add_string(
    unit: edk::UnitRef,
    #[arg(name = "欲加入项目的文本")] arg1: &str,
    #[arg(name = "与欲加入项目相关的数值", explain = "如果省略本参数，默认值为 0")] arg2: Option<i32>,
) -> i32 {
    crate::types::list_box::lb_add_string(unit, arg1, arg2)
}

#[edk::edk_cmd(
    name = "插入项目", eg = "InsertString", owner_type = OWNER_CHK_LIST_BOX, symbol = "krnln_InsertString", const_name = CLASS_CHK_LIST_BOX_INSERT_STRING,
    explain = "插入指定项目到列表框的指定位置处，成功返回插入后该项目所处的位置，失败返回 -1 "
)]
pub fn class_chk_list_box_insert_string(
    unit: edk::UnitRef,
    #[arg(name = "欲插入的位置", explain = "0 为项目位置一，1 为项目位置二，如此类推")] arg1: i32,
    #[arg(name = "欲插入项目的文本")] arg2: &str,
    #[arg(name = "与欲插入项目相关的数值", explain = "如果省略本参数，默认值为 0")] arg3: Option<i32>,
) -> i32 {
    crate::types::list_box::lb_insert_string(unit, arg1, arg2, arg3)
}

#[edk::edk_cmd(
    name = "删除项目", eg = "DeleteString", owner_type = OWNER_CHK_LIST_BOX, symbol = "krnln_DeleteString", const_name = CLASS_CHK_LIST_BOX_DELETE_STRING,
    explain = "删除列表框指定位置处的项目。成功返回真，失败返回假"
)]
pub fn class_chk_list_box_delete_string(
    unit: edk::UnitRef,
    #[arg(name = "项目索引", explain = "0 为项目一，1 为项目二，如此类推")] arg1: i32,
) -> bool {
    crate::types::list_box::lb_delete_string(unit, arg1)
}

#[edk::edk_cmd(
    name = "清空", eg = "clear", owner_type = OWNER_CHK_LIST_BOX, symbol = "krnln_clear", const_name = CLASS_CHK_LIST_BOX_CLEAR,
    explain = "删除列表框中的所有项目"
)]
pub fn class_chk_list_box_clear(unit: edk::UnitRef) { crate::types::list_box::lb_clear(unit); }

#[edk::edk_cmd(
    name = "选择", eg = "SelItem", owner_type = OWNER_CHK_LIST_BOX, symbol = "krnln_SelItem", const_name = CLASS_CHK_LIST_BOX_SEL_ITEM,
    explain = "在所有项目中寻找首部包含指定文本的项目，如找到，则选中它，并返回该项目的位置索引，否则返回 -1"
)]
pub fn class_chk_list_box_sel_item(
    unit: edk::UnitRef,
    #[arg(name = "欲选择的项目文本")] arg1: &str,
) -> i32 {
    crate::types::list_box::lb_sel_item(unit, arg1)
}

#[edk::edk_cmd(
    name = "是否被选中", eg = "IsChecked", owner_type = OWNER_CHK_LIST_BOX, symbol = "krnln_fnCLBIsChecked", const_name = CLASS_CHK_LIST_BOX_FN_CLB_IS_CHECKED,
    explain = "如果与指定项目对应的选择框被选中，则返回真，否则返回假"
)]
pub fn class_chk_list_box_fn_clb_is_checked(
    unit: edk::UnitRef,
    #[arg(name = "项目索引", explain = "0 为项目一，1 为项目二，如此类推")] arg1: i32,
) -> bool {
    crate::types::chk_list_box::clb_is_checked(unit, arg1)
}

#[edk::edk_cmd(
    name = "选中项目", eg = "SetCheck", owner_type = OWNER_CHK_LIST_BOX, symbol = "krnln_fnCLBSetCheck", const_name = CLASS_CHK_LIST_BOX_FN_CLB_SET_CHECK,
    explain = "选中或取消选中与指定项目对应的选择框。成功返回真，失败返回假"
)]
pub fn class_chk_list_box_fn_clb_set_check(
    unit: edk::UnitRef,
    #[arg(name = "欲选择或取消选择的项目索引", explain = "0 为项目一，1 为项目二，如此类推")] arg1: i32,
    #[arg(name = "欲置入的项目选择状态", explain = "如果省略本参数或者参数值为真，则选择该项目，否则取消对该项目的选择")] arg2: Option<bool>,
) -> bool {
    crate::types::chk_list_box::clb_set_check(unit, arg1, arg2)
}

#[edk::edk_cmd(
    name = "是否被允许", eg = "IsEnabled", owner_type = OWNER_CHK_LIST_BOX, symbol = "krnln_fnCLBIsEnabled", const_name = CLASS_CHK_LIST_BOX_FN_CLB_IS_ENABLED,
    explain = "如果与指定项目对应的选择框被允许操作，则返回真，否则返回假"
)]
pub fn class_chk_list_box_fn_clb_is_enabled(
    unit: edk::UnitRef,
    #[arg(name = "项目索引", explain = "0 为项目一，1 为项目二，如此类推")] arg1: i32,
) -> bool {
    crate::types::chk_list_box::clb_is_enabled(unit, arg1)
}

#[edk::edk_cmd(
    name = "允许", eg = "enable", owner_type = OWNER_CHK_LIST_BOX, symbol = "krnln_fnCLBEnable", const_name = CLASS_CHK_LIST_BOX_FN_CLB_ENABLE,
    explain = "允许或禁止对指定项目进行选择操作。成功返回真，失败返回假"
)]
pub fn class_chk_list_box_fn_clb_enable(
    unit: edk::UnitRef,
    #[arg(name = "欲允许或禁止操作的项目索引", explain = "0 为项目一，1 为项目二，如此类推")] arg1: i32,
    #[arg(name = "允许或禁止", explain = "如果省略本参数或者参数值为真，则允许该项目，否则禁止对该项目进行选中操作")] arg2: Option<bool>,
) -> bool {
    crate::types::chk_list_box::clb_enable(unit, arg1, arg2)
}
