use crate::types::type_ids::{DTP_PRINT_INFO, OWNER_DATA_SRC};
use edk::abi::*;

#[edk::edk_cmd(
    name = "到首记录", eg = "GoTop", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnDSGoTop", const_name = CLASS_DATA_SRC_FN_DS_GO_TOP,
    explain = "将数据源中当前记录指针移动到第一条记录上"
)]
pub fn class_data_src_fn_ds_go_top(unit: edk::UnitRef) { crate::types::data_src::ds_go_top(unit); }

#[edk::edk_cmd(
    name = "到尾记录", eg = "GoBottom", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnDSGoBottom", const_name = CLASS_DATA_SRC_FN_DS_GO_BOTTOM,
    explain = "将数据源中当前记录指针移动到最后一条记录上"
)]
pub fn class_data_src_fn_ds_go_bottom(unit: edk::UnitRef) { crate::types::data_src::ds_go_bottom(unit); }

#[edk::edk_cmd(
    name = "跳过", eg = "skip", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnDSSkip", const_name = CLASS_DATA_SRC_FN_DS_SKIP,
    explain = "将数据源中当前记录指针向前或者向后移动数条记录"
)]
pub fn class_data_src_fn_ds_skip(
    unit: edk::UnitRef,
    #[arg(name = "欲跳过的记录数", explain = "参数值如果为负数，则向前移动，否则向后移动。如果本参数被省略，默认值为 1 ，即向后移动一条记录")] arg1: Option<i32>,
) {
    crate::types::data_src::ds_skip(unit, arg1);
}

#[edk::edk_cmd(
    name = "跳到", eg = "goto", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnDSGoto", const_name = CLASS_DATA_SRC_FN_DS_GOTO,
    explain = "改变数据源中的当前记录指针到指定的记录号"
)]
pub fn class_data_src_fn_ds_goto(
    unit: edk::UnitRef,
    #[arg(name = "欲跳到的记录号", explain = "参数值所指定的记录号从 1 开始，即首记录的记录号为 1 ，依此类推")] arg1: i32,
) {
    crate::types::data_src::ds_goto(unit, arg1);
}

#[edk::edk_cmd(
    name = "取记录号", eg = "RecNO", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnDSRecNO", const_name = CLASS_DATA_SRC_FN_DS_REC_NO,
    explain = "返回数据源当前记录指针所指向记录的记录号。记录号从1开始。如果当前记录指针无效，所返回记录号为0"
)]
pub fn class_data_src_fn_ds_rec_no(unit: edk::UnitRef) -> i32 { crate::types::data_src::ds_rec_no(unit) }

#[edk::edk_cmd(
    name = "取表头行数", eg = "GetFixedRowCount", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnGetFixedRowCount", const_name = CLASS_DATA_SRC_FN_GET_FIXED_ROW_COUNT,
    explain = "返回当以表格的形式表现数据源中的数据时表头所占的行数。表头行在表格中显示时不会滚动，在打印时会自动打印在每一页的顶部"
)]
pub fn class_data_src_fn_get_fixed_row_count(unit: edk::UnitRef) -> i32 { crate::types::data_src::ds_get_fixed_row_count(unit) }

#[edk::edk_cmd(
    name = "置表头行数", eg = "SetFixedRowCount", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnSetFixedRowCount", const_name = CLASS_DATA_SRC_FN_SET_FIXED_ROW_COUNT,
    explain = "设置当以表格的形式表现数据源中的数据时表头所占的行数。表头行在表格中显示时不会滚动，在打印时会自动打印在每一页的顶部。注意如果数据源所使用的数据提供者不支持此特性，本命令将被忽略"
)]
pub fn class_data_src_fn_set_fixed_row_count(
    unit: edk::UnitRef,
    #[arg(name = "表头行数", explain = "参数值如果为-1，则自动调整由于单元格组合而产生的行格式错误。如果本参数被省略，默认值为-1")] arg1: Option<i32>,
) {
    crate::types::data_src::ds_set_fixed_row_count(unit, arg1);
}

#[edk::edk_cmd(
    name = "取表头列数", eg = "GetFixedColCount", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnGetFixedColCount", const_name = CLASS_DATA_SRC_FN_GET_FIXED_COL_COUNT,
    explain = "返回当以表格的形式表现数据源中的数据时表头所占的列数。表头列在表格中显示时不会滚动"
)]
pub fn class_data_src_fn_get_fixed_col_count(unit: edk::UnitRef) -> i32 { crate::types::data_src::ds_get_fixed_col_count(unit) }

#[edk::edk_cmd(
    name = "置表头列数", eg = "SetFixedColCount", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnSetFixedColCount", const_name = CLASS_DATA_SRC_FN_SET_FIXED_COL_COUNT,
    explain = "设置当以表格的形式表现数据源中的数据时表头所占的列数。表头列在表格中显示时不会滚动。注意如果数据源所使用的数据提供者不支持此特性，本命令将被忽略"
)]
pub fn class_data_src_fn_set_fixed_col_count(
    unit: edk::UnitRef,
    #[arg(name = "表头列数", explain = "参数值如果为-1，则自动调整由于单元格组合而产生的列格式错误。如果本参数被省略，默认值为-1")] arg1: Option<i32>,
) {
    crate::types::data_src::ds_set_fixed_col_count(unit, arg1);
}

#[edk::edk_cmd(
    name = "取行高", eg = "GetRowHeight", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnGetRowHeight", const_name = CLASS_DATA_SRC_FN_GET_ROW_HEIGHT,
    explain = "返回数据源中指定行在表现时的高度，单位为0.1毫米"
)]
pub fn class_data_src_fn_get_row_height(
    unit: edk::UnitRef,
    #[arg(name = "行号", explain = "行号从1开始")] arg1: i32,
) -> i32 {
    crate::types::data_src::ds_get_row_height(unit, arg1)
}

#[edk::edk_cmd(
    name = "置行高", eg = "SetRowHeight", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnSetRowHeight", const_name = CLASS_DATA_SRC_FN_SET_ROW_HEIGHT,
    explain = "设置数据源中数据行在表现时的高度，单位为0.1毫米。注意如果数据源所使用的数据提供者不支持此特性，本命令将被忽略"
)]
pub fn class_data_src_fn_set_row_height(
    unit: edk::UnitRef,
    #[arg(name = "行号", explain = "行号从1开始")] arg1: i32,
    #[arg(name = "行数", explain = "如果本参数被省略，默认值为1")] arg2: Option<i32>,
    #[arg(name = "高度", explain = "单位0.1毫米")] arg3: i32,
) {
    crate::types::data_src::ds_set_row_height(unit, arg1, arg2, arg3);
}

#[edk::edk_cmd(
    name = "取列宽", eg = "GetColWidth", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnGetColWidth", const_name = CLASS_DATA_SRC_FN_GET_COL_WIDTH,
    explain = "返回数据源中指定列在表现时的宽度，单位为0.1毫米"
)]
pub fn class_data_src_fn_get_col_width(
    unit: edk::UnitRef,
    #[arg(name = "列号", explain = "列号从1开始")] arg1: i32,
) -> i32 {
    crate::types::data_src::ds_get_col_width(unit, arg1)
}

#[edk::edk_cmd(
    name = "置列宽", eg = "SetColWidth", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnSetColWidth", const_name = CLASS_DATA_SRC_FN_SET_COL_WIDTH,
    explain = "设置数据源中数据列在表现时的宽度，单位为0.1毫米。注意如果数据源所使用的数据提供者不支持此特性，本命令将被忽略"
)]
pub fn class_data_src_fn_set_col_width(
    unit: edk::UnitRef,
    #[arg(name = "列号", explain = "列号从1开始")] arg1: i32,
    #[arg(name = "列数", explain = "如果本参数被省略，默认值为1")] arg2: Option<i32>,
    #[arg(name = "宽度", explain = "单位0.1毫米")] arg3: i32,
) {
    crate::types::data_src::ds_set_col_width(unit, arg1, arg2, arg3);
}

#[edk::edk_cmd(
    name = "取类型", eg = "GetType", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnGetType", const_name = CLASS_DATA_SRC_FN_GET_TYPE,
    explain = "返回数据源中指定单元格的数据类型。返回值为以下常量值之一： 1、#文本； 2、#图片文件名； 3、#图片数据； 4、#字节集数据"
)]
pub fn class_data_src_fn_get_type(
    unit: edk::UnitRef,
    #[arg(name = "行号", explain = "行号从1开始")] arg1: i32,
    #[arg(name = "列号", explain = "列号从1开始")] arg2: i32,
) -> i32 {
    crate::types::data_src::ds_get_type(unit, arg1, arg2)
}

#[edk::edk_cmd(
    name = "置类型", eg = "SetType", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnSetType", const_name = CLASS_DATA_SRC_FN_SET_TYPE,
    explain = "设置数据源中指定单元格的数据类型。注意如果数据源所使用的数据提供者不支持此特性，本命令将被忽略"
)]
pub fn class_data_src_fn_set_type(
    unit: edk::UnitRef,
    #[arg(name = "行号", explain = "行号从1开始")] arg1: i32,
    #[arg(name = "列号", explain = "列号从1开始")] arg2: i32,
    #[arg(name = "行数", explain = "如果本参数被省略，默认值为1")] arg3: Option<i32>,
    #[arg(name = "列数", explain = "如果本参数被省略，默认值为1")] arg4: Option<i32>,
    #[arg(name = "类型", explain = "可以为以下常量值之一： 1、#文本； 2、#图片文件名； 3、#图片数据； 4、#字节集数据。如果本参数被省略，默认值为“#文本”")] arg5: Option<i32>,
) {
    crate::types::data_src::ds_set_type(unit, arg1, arg2, arg3, arg4, arg5);
}

#[edk::edk_cmd(
    name = "取文本色", eg = "GetTextColor", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnGetTextColor", const_name = CLASS_DATA_SRC_FN_GET_TEXT_COLOR,
    explain = "返回数据源中指定单元格在表现时的文本颜色"
)]
pub fn class_data_src_fn_get_text_color(
    unit: edk::UnitRef,
    #[arg(name = "行号", explain = "行号从1开始")] arg1: i32,
    #[arg(name = "列号", explain = "列号从1开始")] arg2: i32,
) -> i32 {
    crate::types::data_src::ds_get_text_color(unit, arg1, arg2)
}

#[edk::edk_cmd(
    name = "置文本色", eg = "SetTextColor", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnSetTextColor", const_name = CLASS_DATA_SRC_FN_SET_TEXT_COLOR,
    explain = "设置数据源中指定单元格在表现时的文本颜色。注意如果数据源所使用的数据提供者不支持此特性，本命令将被忽略"
)]
pub fn class_data_src_fn_set_text_color(
    unit: edk::UnitRef,
    #[arg(name = "行号", explain = "行号从1开始")] arg1: i32,
    #[arg(name = "列号", explain = "列号从1开始")] arg2: i32,
    #[arg(name = "行数", explain = "如果本参数被省略，默认值为1")] arg3: Option<i32>,
    #[arg(name = "列数", explain = "如果本参数被省略，默认值为1")] arg4: Option<i32>,
    #[arg(name = "文本颜色", explain = "如果本参数被省略，默认值为黑色")] arg5: Option<i32>,
) {
    crate::types::data_src::ds_set_text_color(unit, arg1, arg2, arg3, arg4, arg5);
}

#[edk::edk_cmd(
    name = "取背景色", eg = "GetBackground", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnGetBackground", const_name = CLASS_DATA_SRC_FN_GET_BACKGROUND,
    explain = "返回数据源中指定单元格在表现时的背景颜色"
)]
pub fn class_data_src_fn_get_background(
    unit: edk::UnitRef,
    #[arg(name = "行号", explain = "行号从1开始")] arg1: i32,
    #[arg(name = "列号", explain = "列号从1开始")] arg2: i32,
) -> i32 {
    crate::types::data_src::ds_get_background(unit, arg1, arg2)
}

#[edk::edk_cmd(
    name = "置背景色", eg = "SetBackground", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnSetBackground", const_name = CLASS_DATA_SRC_FN_SET_BACKGROUND,
    explain = "设置数据源中指定单元格在表现时的背景颜色。注意如果数据源所使用的数据提供者不支持此特性，本命令将被忽略"
)]
pub fn class_data_src_fn_set_background(
    unit: edk::UnitRef,
    #[arg(name = "行号", explain = "行号从1开始")] arg1: i32,
    #[arg(name = "列号", explain = "列号从1开始")] arg2: i32,
    #[arg(name = "行数", explain = "如果本参数被省略，默认值为1")] arg3: Option<i32>,
    #[arg(name = "列数", explain = "如果本参数被省略，默认值为1")] arg4: Option<i32>,
    #[arg(name = "背景颜色", explain = "如果本参数被省略，默认值为透明色")] arg5: Option<i32>,
) {
    crate::types::data_src::ds_set_background(unit, arg1, arg2, arg3, arg4, arg5);
}

#[edk::edk_cmd(
    name = "取字体名", eg = "GetFontName", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnGetFontName", const_name = CLASS_DATA_SRC_FN_GET_FONT_NAME,
    explain = "返回数据源中指定单元格在表现时所使用字体的名称"
)]
pub fn class_data_src_fn_get_font_name(
    unit: edk::UnitRef,
    #[arg(name = "行号", explain = "行号从1开始")] arg1: i32,
    #[arg(name = "列号", explain = "列号从1开始")] arg2: i32,
) -> String {
    crate::types::data_src::ds_get_font_name(unit, arg1, arg2)
}

#[edk::edk_cmd(
    name = "置字体名", eg = "SetFontName", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnSetFontName", const_name = CLASS_DATA_SRC_FN_SET_FONT_NAME,
    explain = "设置数据源中指定单元格在表现时所使用字体的名称。注意如果数据源所使用的数据提供者不支持此特性，本命令将被忽略"
)]
pub fn class_data_src_fn_set_font_name(
    unit: edk::UnitRef,
    #[arg(name = "行号", explain = "行号从1开始")] arg1: i32,
    #[arg(name = "列号", explain = "列号从1开始")] arg2: i32,
    #[arg(name = "行数", explain = "如果本参数被省略，默认值为1")] arg3: Option<i32>,
    #[arg(name = "列数", explain = "如果本参数被省略，默认值为1")] arg4: Option<i32>,
    #[arg(name = "字体名称", explain = "如果本参数被省略，默认值为“宋体”")] arg5: Option<&str>,
) {
    crate::types::data_src::ds_set_font_name(unit, arg1, arg2, arg3, arg4, arg5);
}

#[edk::edk_cmd(
    name = "取字体尺寸", eg = "GetFontSize", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnGetFontSize", const_name = CLASS_DATA_SRC_FN_GET_FONT_SIZE,
    explain = "返回数据源中指定单元格在表现时所使用字体的尺寸，单位为0.1毫米"
)]
pub fn class_data_src_fn_get_font_size(
    unit: edk::UnitRef,
    #[arg(name = "行号", explain = "行号从1开始")] arg1: i32,
    #[arg(name = "列号", explain = "列号从1开始")] arg2: i32,
) -> i32 {
    crate::types::data_src::ds_get_font_size(unit, arg1, arg2)
}

#[edk::edk_cmd(
    name = "置字体尺寸", eg = "SetFontSize", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnSetFontSize", const_name = CLASS_DATA_SRC_FN_SET_FONT_SIZE,
    explain = "设置数据源中指定单元格在表现时所使用字体的尺寸，单位为0.1毫米。注意如果数据源所使用的数据提供者不支持此特性，本命令将被忽略"
)]
pub fn class_data_src_fn_set_font_size(
    unit: edk::UnitRef,
    #[arg(name = "行号", explain = "行号从1开始")] arg1: i32,
    #[arg(name = "列号", explain = "列号从1开始")] arg2: i32,
    #[arg(name = "行数", explain = "如果本参数被省略，默认值为1")] arg3: Option<i32>,
    #[arg(name = "列数", explain = "如果本参数被省略，默认值为1")] arg4: Option<i32>,
    #[arg(name = "字体尺寸", explain = "如果本参数被省略，默认值为40")] arg5: Option<i32>,
) {
    crate::types::data_src::ds_set_font_size(unit, arg1, arg2, arg3, arg4, arg5);
}

#[edk::edk_cmd(
    name = "取字体属性", eg = "GetFontAttr", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnGetFontAttr", const_name = CLASS_DATA_SRC_FN_GET_FONT_ATTR,
    explain = "返回数据源中指定单元格在表现时所使用字体的属性。返回值为以下常量值之一或之和： 1、#粗体； 2、#斜体； 4、#下划线； 8、#删除线"
)]
pub fn class_data_src_fn_get_font_attr(
    unit: edk::UnitRef,
    #[arg(name = "行号", explain = "行号从1开始")] arg1: i32,
    #[arg(name = "列号", explain = "列号从1开始")] arg2: i32,
) -> i32 {
    crate::types::data_src::ds_get_font_attr(unit, arg1, arg2)
}

#[edk::edk_cmd(
    name = "置字体属性", eg = "SetFontAttr", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnSetFontAttr", const_name = CLASS_DATA_SRC_FN_SET_FONT_ATTR,
    explain = "设置数据源中指定单元格在表现时所使用字体的属性。注意如果数据源所使用的数据提供者不支持此特性，本命令将被忽略"
)]
pub fn class_data_src_fn_set_font_attr(
    unit: edk::UnitRef,
    #[arg(name = "行号", explain = "行号从1开始")] arg1: i32,
    #[arg(name = "列号", explain = "列号从1开始")] arg2: i32,
    #[arg(name = "行数", explain = "如果本参数被省略，默认值为1")] arg3: Option<i32>,
    #[arg(name = "列数", explain = "如果本参数被省略，默认值为1")] arg4: Option<i32>,
    #[arg(name = "字体属性", explain = "可以为以下常量值之一或之和： 1、#粗体； 2、#斜体； 4、#下划线； 8、#删除线。如果本参数被省略，默认值为0")] arg5: Option<i32>,
) {
    crate::types::data_src::ds_set_font_attr(unit, arg1, arg2, arg3, arg4, arg5);
}

#[edk::edk_cmd(
    name = "取边距", eg = "GetExtra", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnGetExtra", const_name = CLASS_DATA_SRC_FN_GET_EXTRA,
    explain = "返回数据源中指定单元格在表现其中数据时至其单元格边框之间的空白距离，单位为0.1毫米"
)]
pub fn class_data_src_fn_get_extra(
    unit: edk::UnitRef,
    #[arg(name = "行号", explain = "行号从1开始")] arg1: i32,
    #[arg(name = "列号", explain = "列号从1开始")] arg2: i32,
) -> i32 {
    crate::types::data_src::ds_get_extra(unit, arg1, arg2)
}

#[edk::edk_cmd(
    name = "置边距", eg = "SetExtra", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnSetExtra", const_name = CLASS_DATA_SRC_FN_SET_EXTRA,
    explain = "设置数据源中指定单元格在表现其中数据时至其单元格边框之间的空白距离，单位为0.1毫米。注意如果数据源所使用的数据提供者不支持此特性，本命令将被忽略"
)]
pub fn class_data_src_fn_set_extra(
    unit: edk::UnitRef,
    #[arg(name = "行号", explain = "行号从1开始")] arg1: i32,
    #[arg(name = "列号", explain = "列号从1开始")] arg2: i32,
    #[arg(name = "行数", explain = "如果本参数被省略，默认值为1")] arg3: Option<i32>,
    #[arg(name = "列数", explain = "如果本参数被省略，默认值为1")] arg4: Option<i32>,
    #[arg(name = "边距", explain = "如果本参数被省略，默认值为9")] arg5: Option<i32>,
) {
    crate::types::data_src::ds_set_extra(unit, arg1, arg2, arg3, arg4, arg5);
}

#[edk::edk_cmd(
    name = "取文本输入格式", eg = "GetInputType", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnGetInputType", const_name = CLASS_DATA_SRC_FN_GET_INPUT_TYPE,
    explain = "返回数据源中某文本型单元格的输入格式。当新的数据通过输入方式更新到该单元格内之前，将首先自动根据此格式转换。返回值为以下常量值之一： 0、#通常型； 1、#字节型； 2、#短整数型； 3、#整数型； 4、#长整数型； 5、#小数型； 6、#双精度小数型； 7、#逻辑型； 8、#日期时间型"
)]
pub fn class_data_src_fn_get_input_type(
    unit: edk::UnitRef,
    #[arg(name = "行号", explain = "行号从1开始")] arg1: i32,
    #[arg(name = "列号", explain = "列号从1开始")] arg2: i32,
) -> i32 {
    crate::types::data_src::ds_get_input_type(unit, arg1, arg2)
}

#[edk::edk_cmd(
    name = "置文本输入格式", eg = "SetInputType", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnSetInputType", const_name = CLASS_DATA_SRC_FN_SET_INPUT_TYPE,
    explain = "设置数据源中某文本型单元格的输入格式。当新的数据通过输入方式更新到该单元格内之前，将首先自动根据此格式转换。注意如果数据源所使用的数据提供者不支持此特性，本命令将被忽略"
)]
pub fn class_data_src_fn_set_input_type(
    unit: edk::UnitRef,
    #[arg(name = "行号", explain = "行号从1开始")] arg1: i32,
    #[arg(name = "列号", explain = "列号从1开始")] arg2: i32,
    #[arg(name = "行数", explain = "如果本参数被省略，默认值为1")] arg3: Option<i32>,
    #[arg(name = "列数", explain = "如果本参数被省略，默认值为1")] arg4: Option<i32>,
    #[arg(name = "输入格式", explain = "可以为以下常量值之一： 0、#通常型； 1、#字节型； 2、#短整数型； 3、#整数型； 4、#长整数型； 5、#小数型； 6、#双精度小数型； 7、#逻辑型； 8、#日期时间型。 如果本参数被省略，默认值为“#通常型”")] arg5: Option<i32>,
) {
    crate::types::data_src::ds_set_input_type(unit, arg1, arg2, arg3, arg4, arg5);
}

#[edk::edk_cmd(
    name = "取对齐方式", eg = "GetAlignMode", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnGetAlignMode", const_name = CLASS_DATA_SRC_FN_GET_ALIGN_MODE,
    explain = "返回数据源中指定单元格在表现时所使用的对齐方式。返回值为以下常量值之一： 1、#上左； 2、#上中； 3、#上右； 4、#中左； 5、#中中； 6、#中右； 7、#下左； 8、#下中； 9、#下右；  10、#缩放图片； 11、#居中图片； 12、#缩放居中图片； 13、#平铺图片； 14、#缩放平铺图片"
)]
pub fn class_data_src_fn_get_align_mode(
    unit: edk::UnitRef,
    #[arg(name = "行号", explain = "行号从1开始")] arg1: i32,
    #[arg(name = "列号", explain = "列号从1开始")] arg2: i32,
) -> i32 {
    crate::types::data_src::ds_get_align_mode(unit, arg1, arg2)
}

#[edk::edk_cmd(
    name = "置对齐方式", eg = "SetAlignMode", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnSetAlignMode", const_name = CLASS_DATA_SRC_FN_SET_ALIGN_MODE,
    explain = "设置数据源中指定单元格在表现时所使用的对齐方式。注意如果数据源所使用的数据提供者不支持某些属性，该属性将被忽略"
)]
pub fn class_data_src_fn_set_align_mode(
    unit: edk::UnitRef,
    #[arg(name = "行号", explain = "行号从1开始")] arg1: i32,
    #[arg(name = "列号", explain = "列号从1开始")] arg2: i32,
    #[arg(name = "行数", explain = "如果本参数被省略，默认值为1")] arg3: Option<i32>,
    #[arg(name = "列数", explain = "如果本参数被省略，默认值为1")] arg4: Option<i32>,
    #[arg(name = "对齐方式", explain = "可以为以下常量值之一：1、#上左； 2、#上中； 3、#上右； 4、#中左； 5、#中中； 6、#中右； 7、#下左； 8、#下中； 9、#下右； 10、#缩放图片； 11、#居中图片； 12、#缩放居中图片； 13、#平铺图片； 14、#缩放平铺图片。 其中 10 到 14 对齐方式仅对图片型单元格有效。如果本参数被省略，默认值为“#上左”")] arg5: Option<i32>,
) {
    crate::types::data_src::ds_set_align_mode(unit, arg1, arg2, arg3, arg4, arg5);
}

#[edk::edk_cmd(
    name = "取密码方式", eg = "GetPwdMode", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnGetPwdMode", const_name = CLASS_DATA_SRC_FN_GET_PWD_MODE,
    explain = "返回数据源中指定单元格在表现时是否使用密码方式"
)]
pub fn class_data_src_fn_get_pwd_mode(
    unit: edk::UnitRef,
    #[arg(name = "行号", explain = "行号从1开始")] arg1: i32,
    #[arg(name = "列号", explain = "列号从1开始")] arg2: i32,
) -> bool {
    crate::types::data_src::ds_get_pwd_mode(unit, arg1, arg2)
}

#[edk::edk_cmd(
    name = "置密码方式", eg = "SetPwdMode", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnSetPwdMode", const_name = CLASS_DATA_SRC_FN_SET_PWD_MODE,
    explain = "如设置值为真，则数据源中指定单元格在表现时以密码字符呈现。注意如果数据源所使用的数据提供者不支持此特性，本命令将被忽略"
)]
pub fn class_data_src_fn_set_pwd_mode(
    unit: edk::UnitRef,
    #[arg(name = "行号", explain = "行号从1开始")] arg1: i32,
    #[arg(name = "列号", explain = "列号从1开始")] arg2: i32,
    #[arg(name = "行数", explain = "如果本参数被省略，默认值为1")] arg3: Option<i32>,
    #[arg(name = "列数", explain = "如果本参数被省略，默认值为1")] arg4: Option<i32>,
    #[arg(name = "设置值")] arg5: bool,
) {
    crate::types::data_src::ds_set_pwd_mode(unit, arg1, arg2, arg3, arg4, arg5);
}

#[edk::edk_cmd(
    name = "取文本", eg = "GetText", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnGetText", const_name = CLASS_DATA_SRC_FN_GET_TEXT,
    explain = "返回数据源中指定单元格的文本内容"
)]
pub fn class_data_src_fn_get_text(
    unit: edk::UnitRef,
    #[arg(name = "行号", explain = "行号从1开始")] arg1: i32,
    #[arg(name = "列号", explain = "列号从1开始")] arg2: i32,
) -> String {
    crate::types::data_src::ds_get_text(unit, arg1, arg2)
}

#[edk::edk_cmd(
    name = "置文本", eg = "SetText", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnSetText", const_name = CLASS_DATA_SRC_FN_SET_TEXT,
    explain = "设置数据源中指定单元格的文本内容，注意该单元格类型必须为“#文本”或“#图片文件名”"
)]
pub fn class_data_src_fn_set_text(
    unit: edk::UnitRef,
    #[arg(name = "行号", explain = "行号从1开始")] arg1: i32,
    #[arg(name = "列号", explain = "列号从1开始")] arg2: i32,
    #[arg(name = "文本或图片文件名")] arg3: &str,
) {
    crate::types::data_src::ds_set_text(unit, arg1, arg2, arg3);
}

#[edk::edk_cmd(
    name = "取数据", eg = "GetData", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnDSGetData", const_name = CLASS_DATA_SRC_FN_DS_GET_DATA,
    explain = "返回数据源中指定单元格的图片或字节集数据内容"
)]
pub fn class_data_src_fn_ds_get_data(
    unit: edk::UnitRef,
    #[arg(name = "行号", explain = "行号从1开始")] arg1: i32,
    #[arg(name = "列号", explain = "列号从1开始")] arg2: i32,
) -> edk::Bytes {
    crate::types::data_src::ds_get_data(unit, arg1, arg2)
}

#[edk::edk_cmd(
    name = "置数据", eg = "SetData", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnDSSetData", const_name = CLASS_DATA_SRC_FN_DS_SET_DATA,
    explain = "设置数据源中指定单元格的图片或字节集数据内容，注意该单元格类型必须为“#图片数据”或“#字节集数据”"
)]
pub fn class_data_src_fn_ds_set_data(
    unit: edk::UnitRef,
    #[arg(name = "行号", explain = "行号从1开始")] arg1: i32,
    #[arg(name = "列号", explain = "列号从1开始")] arg2: i32,
    #[arg(name = "数据")] arg3: &[u8],
) {
    crate::types::data_src::ds_set_data(unit, arg1, arg2, arg3);
}

#[edk::edk_cmd(
    name = "合并", eg = "Cmb", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnCmb", const_name = CLASS_DATA_SRC_FN_CMB,
    explain = "组合数据源中指定范围内的单元格，使之以一个单元格的形式表现。注意如果数据源所使用的数据提供者不支持此特性，本命令将被忽略"
)]
pub fn class_data_src_fn_cmb(
    unit: edk::UnitRef,
    #[arg(name = "行号", explain = "行号从1开始")] arg1: i32,
    #[arg(name = "列号", explain = "列号从1开始")] arg2: i32,
    #[arg(name = "行数", explain = "如果本参数被省略，默认值为1")] arg3: Option<i32>,
    #[arg(name = "列数", explain = "如果本参数被省略，默认值为1")] arg4: Option<i32>,
) {
    crate::types::data_src::ds_cmb(unit, arg1, arg2, arg3, arg4);
}

#[edk::edk_cmd(
    name = "分解", eg = "Split", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnDSSplit", const_name = CLASS_DATA_SRC_FN_DS_SPLIT,
    explain = "分解数据源中指定的已经组合的单元格，行列参数指向被组合单元格内的任何一个单元格即可。注意如果数据源所使用的数据提供者不支持此特性，本命令将被忽略"
)]
pub fn class_data_src_fn_ds_split(
    unit: edk::UnitRef,
    #[arg(name = "行号", explain = "行号从1开始")] arg1: i32,
    #[arg(name = "列号", explain = "列号从1开始")] arg2: i32,
) {
    crate::types::data_src::ds_split(unit, arg1, arg2);
}

#[edk::edk_cmd(
    name = "是否被合并", eg = "HasCmb", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnHasCmb", const_name = CLASS_DATA_SRC_FN_HAS_CMB,
    explain = "如果数据源中指定单元格与周边指定单元格有组合关系，返回真，否则返回假"
)]
pub fn class_data_src_fn_has_cmb(
    unit: edk::UnitRef,
    #[arg(name = "行号", explain = "行号从1开始")] arg1: i32,
    #[arg(name = "列号", explain = "列号从1开始")] arg2: i32,
    #[arg(name = "周边单元格", explain = "可以为以下常量值之一： 1、#左单元格； 2、#上单元格； 3、#右单元格； 4、#下单元格")] arg3: i32,
) -> bool {
    crate::types::data_src::ds_has_cmb(unit, arg1, arg2, arg3)
}

#[edk::edk_cmd(
    name = "加线条", eg = "AddLine", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnAddLine", const_name = CLASS_DATA_SRC_FN_ADD_LINE,
    explain = "为数据源中指定范围内单元格添加线条。注意如果数据源所使用的数据提供者不支持此特性，本命令将被忽略"
)]
pub fn class_data_src_fn_add_line(
    unit: edk::UnitRef,
    #[arg(name = "行号", explain = "行号从1开始")] arg1: i32,
    #[arg(name = "列号", explain = "列号从1开始")] arg2: i32,
    #[arg(name = "行数", explain = "如果本参数被省略，默认值为1")] arg3: Option<i32>,
    #[arg(name = "列数", explain = "如果本参数被省略，默认值为1")] arg4: Option<i32>,
    #[arg(name = "线条类型", explain = "可以为以下常量值之一或之和：1、#左边框； 2、#上边框； 4、#右边框； 8、#下边框； 16、#水平线； 32、#垂直线； 64、#单斜线； 128、#双斜线； 256、#交叉线。 如果本参数被省略，默认值为“#左边框 + #上边框 + #右边框 + #下边框”")] arg5: Option<i32>,
) {
    crate::types::data_src::ds_add_line(unit, arg1, arg2, arg3, arg4, arg5);
}

#[edk::edk_cmd(
    name = "删线条", eg = "RemoveLine", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnRemoveLine", const_name = CLASS_DATA_SRC_FN_REMOVE_LINE,
    explain = "将数据源中指定范围内单元格内的线条去除。注意如果数据源所使用的数据提供者不支持此特性，本命令将被忽略"
)]
pub fn class_data_src_fn_remove_line(
    unit: edk::UnitRef,
    #[arg(name = "行号", explain = "行号从1开始")] arg1: i32,
    #[arg(name = "列号", explain = "列号从1开始")] arg2: i32,
    #[arg(name = "行数", explain = "如果本参数被省略，默认值为1")] arg3: Option<i32>,
    #[arg(name = "列数", explain = "如果本参数被省略，默认值为1")] arg4: Option<i32>,
    #[arg(name = "线条类型", explain = "可以为以下常量值之一或之和：1、#左边框； 2、#上边框； 4、#右边框； 8、#下边框； 16、#水平线； 32、#垂直线； 64、#单斜线； 128、#双斜线； 256、#交叉线。 如果本参数被省略，默认值为“#左边框 + #上边框 + #右边框 + #下边框”")] arg5: Option<i32>,
) {
    crate::types::data_src::ds_remove_line(unit, arg1, arg2, arg3, arg4, arg5);
}

#[edk::edk_cmd(
    name = "是否有线条", eg = "HasLine", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnHasLine", const_name = CLASS_DATA_SRC_FN_HAS_LINE,
    explain = "如果数据源中指定单元格有指定线条，返回真，否则返回假"
)]
pub fn class_data_src_fn_has_line(
    unit: edk::UnitRef,
    #[arg(name = "行号", explain = "行号从1开始")] arg1: i32,
    #[arg(name = "列号", explain = "列号从1开始")] arg2: i32,
    #[arg(name = "线条类型", explain = "可以为以下常量值之一或之和：1、#左边框； 2、#上边框； 4、#右边框； 8、#下边框； 64、#单斜线； 128、#双斜线； 256、#交叉线")] arg3: i32,
) -> bool {
    crate::types::data_src::ds_has_line(unit, arg1, arg2, arg3)
}

#[edk::edk_cmd(
    name = "清除", eg = "EmptyCell", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnEmptyCell", const_name = CLASS_DATA_SRC_FN_EMPTY_CELL,
    explain = "清除数据源中指定范围内单元格内容为空文本"
)]
pub fn class_data_src_fn_empty_cell(
    unit: edk::UnitRef,
    #[arg(name = "行号", explain = "行号从1开始")] arg1: i32,
    #[arg(name = "列号", explain = "列号从1开始")] arg2: i32,
    #[arg(name = "行数", explain = "如果本参数被省略，默认值为1")] arg3: Option<i32>,
    #[arg(name = "列数", explain = "如果本参数被省略，默认值为1")] arg4: Option<i32>,
) {
    crate::types::data_src::ds_empty_cell(unit, arg1, arg2, arg3, arg4);
}

#[edk::edk_cmd(
    name = "置初始属性", eg = "SetInitData", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnSetInitData", const_name = CLASS_DATA_SRC_FN_SET_INIT_DATA,
    explain = "设置在数据源中初始或者添加新单元格时默认的单元格初始属性"
)]
pub fn class_data_src_fn_set_init_data(
    unit: edk::UnitRef,
    #[arg(name = "类型", explain = "可以为以下常量值之一： 1、#文本； 2、#图片文件名； 3、#图片数据； 4、#字节集数据。如果本参数被省略，默认值为“#文本”")] arg1: Option<i32>,
    #[arg(name = "文本颜色", explain = "如果本参数被省略，默认值为黑色")] arg2: Option<i32>,
    #[arg(name = "背景颜色", explain = "如果本参数被省略，默认值为透明色")] arg3: Option<i32>,
    #[arg(name = "字体名称", explain = "如果本参数被省略，默认值为“宋体”")] arg4: Option<&str>,
    #[arg(name = "字体尺寸", explain = "如果本参数被省略，默认值为40")] arg5: Option<i32>,
    #[arg(name = "字体属性", explain = "可以为以下常量值之一或之和： 1、#粗体； 2、#斜体； 4、#下划线； 8、#删除线。如果本参数被省略，默认值为0")] arg6: Option<i32>,
    #[arg(name = "边距", explain = "如果本参数被省略，默认值为9")] arg7: Option<i32>,
    #[arg(name = "对齐方式", explain = "可以为以下常量值之一：1、#上左； 2、#上中； 3、#上右； 4、#中左； 5、#中中； 6、#中右； 7、#下左； 8、#下中； 9、#下右； 10、#缩放图片； 11、#居中图片； 12、#缩放居中图片； 13、#平铺图片； 14、#缩放平铺图片。 其中 10 到 14 对齐方式仅对图片型单元格有效。如果本参数被省略，默认值为“#上左”")] arg8: Option<i32>,
    #[arg(name = "输入格式", explain = "可以为以下常量值之一： 0、#通常型； 1、#字节型； 2、#短整数型； 3、#整数型； 4、#长整数型； 5、#小数型； 6、#双精度小数型； 7、#逻辑型； 8、#日期时间型。 如果本参数被省略，默认值为“#通常型”")] arg9: Option<i32>,
    #[arg(name = "添加边框线", explain = "指定是否在单元格周围添加边框线。如果本参数被省略，默认值为假")] arg10: Option<bool>,
) {
    crate::types::data_src::ds_set_init_data(unit, arg1, arg2, arg3, arg4, arg5, arg6, arg7, arg8, arg9, arg10);
}

#[edk::edk_cmd(
    name = "初始尺寸", eg = "InitSize", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnInitSize", const_name = CLASS_DATA_SRC_FN_INIT_SIZE,
    explain = "初始数据源中数据的行列数，注意数据源中所有原有数据将被清除。注意某些数据提供者可能不支持此方法。成功返回真，失败返回假"
)]
pub fn class_data_src_fn_init_size(
    unit: edk::UnitRef,
    #[arg(name = "行数", explain = "如果本参数被省略，默认值为1")] arg1: Option<i32>,
    #[arg(name = "列数", explain = "如果本参数被省略，默认值为1")] arg2: Option<i32>,
) -> bool {
    crate::types::data_src::ds_init_size(unit, arg1, arg2)
}

#[edk::edk_cmd(
    name = "取行数", eg = "GetRowCount", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnGetRowCount", const_name = CLASS_DATA_SRC_FN_GET_ROW_COUNT,
    explain = "返回数据源中现行数据行数"
)]
pub fn class_data_src_fn_get_row_count(unit: edk::UnitRef) -> i32 { crate::types::data_src::ds_get_row_count(unit) }

#[edk::edk_cmd(
    name = "取列数", eg = "GetColCount", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnGetColCount", const_name = CLASS_DATA_SRC_FN_GET_COL_COUNT,
    explain = "返回数据源中现行数据列数"
)]
pub fn class_data_src_fn_get_col_count(unit: edk::UnitRef) -> i32 { crate::types::data_src::ds_get_col_count(unit) }

#[edk::edk_cmd(
    name = "插入行", eg = "InsertRow", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnInsertRow", const_name = CLASS_DATA_SRC_FN_INSERT_ROW,
    explain = "在数据源中指定位置处插入新数据行。注意某些数据提供者可能不支持在中间插入行。成功返回真，失败返回假"
)]
pub fn class_data_src_fn_insert_row(
    unit: edk::UnitRef,
    #[arg(name = "行号", explain = "行号从1开始")] arg1: i32,
    #[arg(name = "行数", explain = "如果本参数被省略，默认值为1")] arg2: Option<i32>,
) -> bool {
    crate::types::data_src::ds_insert_row(unit, arg1, arg2)
}

#[edk::edk_cmd(
    name = "添加行", eg = "AppendRow", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnAppendRow", const_name = CLASS_DATA_SRC_FN_APPEND_ROW,
    explain = "在数据源中最后一行后插入新数据行。成功返回真，失败返回假"
)]
pub fn class_data_src_fn_append_row(
    unit: edk::UnitRef,
    #[arg(name = "行数", explain = "如果本参数被省略，默认值为1")] arg1: Option<i32>,
) -> bool {
    crate::types::data_src::ds_append_row(unit, arg1)
}

#[edk::edk_cmd(
    name = "删除行", eg = "RemoveRow", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnRemoveRow", const_name = CLASS_DATA_SRC_FN_REMOVE_ROW,
    explain = "在数据源中指定位置处删除数据行。成功返回真，失败返回假"
)]
pub fn class_data_src_fn_remove_row(
    unit: edk::UnitRef,
    #[arg(name = "行号", explain = "行号从1开始")] arg1: i32,
    #[arg(name = "行数", explain = "如果本参数被省略，默认值为1")] arg2: Option<i32>,
) -> bool {
    crate::types::data_src::ds_remove_row(unit, arg1, arg2)
}

#[edk::edk_cmd(
    name = "插入列", eg = "InsertCol", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnInsertCol", const_name = CLASS_DATA_SRC_FN_INSERT_COL,
    explain = "在数据源中指定位置处插入新数据列。成功返回真，失败返回假"
)]
pub fn class_data_src_fn_insert_col(
    unit: edk::UnitRef,
    #[arg(name = "列号", explain = "列号从1开始")] arg1: i32,
    #[arg(name = "列数", explain = "如果本参数被省略，默认值为1")] arg2: Option<i32>,
) -> bool {
    crate::types::data_src::ds_insert_col(unit, arg1, arg2)
}

#[edk::edk_cmd(
    name = "删除列", eg = "RemoveCol", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnRemoveCol", const_name = CLASS_DATA_SRC_FN_REMOVE_COL,
    explain = "在数据源中指定位置处删除数据列。成功返回真，失败返回假"
)]
pub fn class_data_src_fn_remove_col(
    unit: edk::UnitRef,
    #[arg(name = "列号", explain = "列号从1开始")] arg1: i32,
    #[arg(name = "列数", explain = "如果本参数被省略，默认值为1")] arg2: Option<i32>,
) -> bool {
    crate::types::data_src::ds_remove_col(unit, arg1, arg2)
}

edk::edk_raw_cmd! {
    const_name: CLASS_DATA_SRC_FN_DS_APPEND, entry_name: class_data_src_fn_ds_append, name: "添加", eg: "Append",
    explain: "将指定其它数据源或者数据提供者中的数据添加到本数据源的尾部。成功返回真，失败返回假",
    owner_type: OWNER_DATA_SRC, ret: SDT_BOOL, symbol: "krnln_fnDSAppend",
    args: [
        edk::edk_arg!("数据源或数据提供者", SDT_ALL, ArgState::NONE, "本参数指定欲添加其数据到数据源中的其它数据源或数据提供者"),
        edk::edk_arg!("首行行号", SDT_INT, ArgState::OPTIONAL, "指定欲添加数据首行的行号。如果本参数被省略，默认值为1"),
        edk::edk_arg!("欲添加行数", SDT_INT, ArgState::OPTIONAL, "指定欲添加数据行的行数。如果参数值为-1，则添加首行后的所有数据行。如果本参数被省略，默认值为-1"),
    ],
    body: |ret, args| { crate::types::data_src::ds_append_raw(ret, args); },
}

#[edk::edk_cmd(
    name = "存到字节集", eg = "SaveDS", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnSaveDS", const_name = CLASS_DATA_SRC_FN_SAVE_DS,
    explain = "将数据源中所有现有数据保存在字节集中返回。如果失败，将返回空字节集。"
)]
pub fn class_data_src_fn_save_ds(unit: edk::UnitRef) -> edk::Bytes { crate::types::data_src::ds_save_ds(unit) }

#[edk::edk_cmd(
    name = "从字节集读", eg = "LoadDS", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnLoadDS", const_name = CLASS_DATA_SRC_FN_LOAD_DS,
    explain = "将指定字节集内的数据源数据写入到数据源中，数据源内所有原有数据将被清除。成功返回真，失败返回假"
)]
pub fn class_data_src_fn_load_ds(
    unit: edk::UnitRef,
    #[arg(name = "数据源数据")] arg1: &[u8],
) -> bool {
    crate::types::data_src::ds_load_ds(unit, arg1)
}

#[edk::edk_cmd(
    name = "存到文件", eg = "SaveDSFile", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnSaveDSFile", const_name = CLASS_DATA_SRC_FN_SAVE_DS_FILE,
    explain = "将数据源中所有现有数据保存到指定文件中。成功返回真，失败返回假"
)]
pub fn class_data_src_fn_save_ds_file(
    unit: edk::UnitRef,
    #[arg(name = "数据源数据文件名")] arg1: &str,
) -> bool {
    crate::types::data_src::ds_save_ds_file(unit, arg1)
}

#[edk::edk_cmd(
    name = "从文件读", eg = "LoadDSFile", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnLoadDSFile", const_name = CLASS_DATA_SRC_FN_LOAD_DS_FILE,
    explain = "将指定文件内的数据源数据写入到数据源中，数据源内所有原有数据将被清除。成功返回真，失败返回假"
)]
pub fn class_data_src_fn_load_ds_file(
    unit: edk::UnitRef,
    #[arg(name = "数据源数据文件名")] arg1: &str,
) -> bool {
    crate::types::data_src::ds_load_ds_file(unit, arg1)
}

#[edk::edk_cmd(
    name = "单元格到字节集", eg = "SaveDSCell", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnSaveDSCell", const_name = CLASS_DATA_SRC_FN_SAVE_DS_CELL,
    explain = "将数据源中指定范围内单元格数据保存在字节集中返回。如果失败，将返回空字节集"
)]
pub fn class_data_src_fn_save_ds_cell(
    unit: edk::UnitRef,
    #[arg(name = "行号", explain = "行号从1开始")] arg1: i32,
    #[arg(name = "列号", explain = "列号从1开始")] arg2: i32,
    #[arg(name = "行数", explain = "如果本参数被省略，默认值为1")] arg3: Option<i32>,
    #[arg(name = "列数", explain = "如果本参数被省略，默认值为1")] arg4: Option<i32>,
) -> edk::Bytes {
    crate::types::data_src::ds_save_ds_cell(unit, arg1, arg2, arg3, arg4)
}

#[edk::edk_cmd(
    name = "字节集到单元格", eg = "LoadDSCell", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnLoadDSCell", const_name = CLASS_DATA_SRC_FN_LOAD_DS_CELL,
    explain = "将指定字节集内的单元格数据写入到数据源中指定位置。成功返回真，失败返回假"
)]
pub fn class_data_src_fn_load_ds_cell(
    unit: edk::UnitRef,
    #[arg(name = "行号", explain = "行号从1开始")] arg1: i32,
    #[arg(name = "列号", explain = "列号从1开始")] arg2: i32,
    #[arg(name = "单元格数据")] arg3: &[u8],
    #[arg(name = "自动扩展", explain = "本参数指定如果数据源内的数据行列数无法容纳即将读入的数据，是否自动扩展。如果本参数被省略，默认值为真")] arg4: Option<bool>,
) -> bool {
    crate::types::data_src::ds_load_ds_cell(unit, arg1, arg2, arg3, arg4)
}

#[edk::edk_cmd(
    name = "单元格到文件", eg = "SaveDSCellFile", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnSaveDSCellFile", const_name = CLASS_DATA_SRC_FN_SAVE_DS_CELL_FILE,
    explain = "将数据源中指定范围内单元格数据保存到指定文件中。成功返回真，失败返回假"
)]
pub fn class_data_src_fn_save_ds_cell_file(
    unit: edk::UnitRef,
    #[arg(name = "行号", explain = "行号从1开始")] arg1: i32,
    #[arg(name = "列号", explain = "列号从1开始")] arg2: i32,
    #[arg(name = "行数", explain = "如果本参数被省略，默认值为1")] arg3: Option<i32>,
    #[arg(name = "列数", explain = "如果本参数被省略，默认值为1")] arg4: Option<i32>,
    #[arg(name = "数据源数据文件名")] arg5: &str,
) -> bool {
    crate::types::data_src::ds_save_ds_cell_file(unit, arg1, arg2, arg3, arg4, arg5)
}

#[edk::edk_cmd(
    name = "文件到单元格", eg = "LoadDSCellFile", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnLoadDSCellFile", const_name = CLASS_DATA_SRC_FN_LOAD_DS_CELL_FILE,
    explain = "将指定文件内的单元格数据写入到数据源中指定位置。成功返回真，失败返回假"
)]
pub fn class_data_src_fn_load_ds_cell_file(
    unit: edk::UnitRef,
    #[arg(name = "行号", explain = "行号从1开始")] arg1: i32,
    #[arg(name = "列号", explain = "列号从1开始")] arg2: i32,
    #[arg(name = "单元格数据文件名")] arg3: &str,
    #[arg(name = "自动扩展", explain = "本参数指定如果数据源内的数据行列数无法容纳即将读入的数据，是否自动扩展。如果本参数被省略，默认值为真")] arg4: Option<bool>,
) -> bool {
    crate::types::data_src::ds_load_ds_cell_file(unit, arg1, arg2, arg3, arg4)
}

#[edk::edk_cmd(
    name = "刷新", eg = "Refrush", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnRefrush", const_name = CLASS_DATA_SRC_FN_REFRUSH,
    explain = "通知所有基于本数据源的数据处理者，使其自动从数据源重新获取并显示数据"
)]
pub fn class_data_src_fn_refrush(unit: edk::UnitRef) { crate::types::data_src::ds_refresh(unit); }

#[edk::edk_cmd(
    name = "保存更改", eg = "SaveChange", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnSaveChange", const_name = CLASS_DATA_SRC_FN_SAVE_CHANGE,
    explain = "通知所有基于本数据源的数据处理者，使其自动将处理或更改后的数据写回到数据源中"
)]
pub fn class_data_src_fn_save_change(unit: edk::UnitRef) { crate::types::data_src::ds_save_change(unit); }

#[edk::edk_cmd(
    name = "打印设置", eg = "SetupPrinter", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnSetupPrinter", const_name = CLASS_DATA_SRC_FN_SETUP_PRINTER,
    explain = "调用对话框设置数据的打印配置信息。当操作者按确认按钮退出对话框时返回真，否则返回假"
)]
pub fn class_data_src_fn_setup_printer(unit: edk::UnitRef) -> bool { crate::types::data_src::ds_setup_printer(unit) }

edk::edk_raw_cmd! {
    const_name: CLASS_DATA_SRC_FN_GET_PRINT_INF, entry_name: class_data_src_fn_get_print_inf, name: "取打印设置",
    eg: "GetPrintInf",
    explain: "返回打印数据源数据时所将使用的设置信息",
    owner_type: OWNER_DATA_SRC, ret: DTP_PRINT_INFO, symbol: "krnln_fnGetPrintInf",
    body: |ret, args| { crate::types::data_src::ds_get_print_inf_raw(ret, args); },
}

edk::edk_raw_cmd! {
    const_name: CLASS_DATA_SRC_FN_SET_PRINT_INF, entry_name: class_data_src_fn_set_print_inf, name: "置打印设置",
    eg: "SetPrintInf",
    explain: "设置打印数据源数据时所将使用的设置信息。成功返回真，失败返回假",
    owner_type: OWNER_DATA_SRC, ret: SDT_BOOL, symbol: "krnln_fnSetPrintInf",
    args: [edk::edk_arg!("打印设置信息", DTP_PRINT_INFO)],
    body: |ret, args| { crate::types::data_src::ds_set_print_inf_raw(ret, args); },
}

#[edk::edk_cmd(
    name = "取打印页宽", eg = "GetPageWidth", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnGetPageWidth", const_name = CLASS_DATA_SRC_FN_GET_PAGE_WIDTH,
    explain = "返回打印数据源数据时所将使用打印纸的正文区域宽度，单位为0.1毫米。注意：1、此宽度不包含页边距；2、“打印设置”命令执行后，如果操作者改变了纸张类型，此值将自动改变"
)]
pub fn class_data_src_fn_get_page_width(unit: edk::UnitRef) -> i32 { crate::types::data_src::ds_get_page_width(unit) }

#[edk::edk_cmd(
    name = "取打印页高", eg = "GetPageHeight", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnGetPageHeight", const_name = CLASS_DATA_SRC_FN_GET_PAGE_HEIGHT,
    explain = "返回打印数据源数据时所将使用打印纸的正文区域高度，单位为0.1毫米。注意：1、此宽度不包含页边距；2、“打印设置”命令执行后，如果操作者改变了纸张类型，此值将自动改变"
)]
pub fn class_data_src_fn_get_page_height(unit: edk::UnitRef) -> i32 { crate::types::data_src::ds_get_page_height(unit) }

#[edk::edk_cmd(
    name = "取只读方式", eg = "GetReadOnly", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnDSGetReadOnly", const_name = CLASS_DATA_SRC_FN_DS_GET_READ_ONLY,
    explain = "返回数据源中指定单元格在表现时是否只读"
)]
pub fn class_data_src_fn_ds_get_read_only(
    unit: edk::UnitRef,
    #[arg(name = "行号", explain = "行号从1开始")] arg1: i32,
    #[arg(name = "列号", explain = "列号从1开始")] arg2: i32,
) -> bool {
    crate::types::data_src::ds_get_read_only(unit, arg1, arg2)
}

#[edk::edk_cmd(
    name = "置只读方式", eg = "SetReadOnly", owner_type = OWNER_DATA_SRC, symbol = "krnln_fnDSSetReadOnly", const_name = CLASS_DATA_SRC_FN_DS_SET_READ_ONLY,
    explain = "如设置值为真，则数据源中指定单元格在表现时只能读取而不能写入。注意： 1、如果数据处理者不支持此特性，则本属性无效； 2、如果数据提供者不支持此特性，本命令将被忽略"
)]
pub fn class_data_src_fn_ds_set_read_only(
    unit: edk::UnitRef,
    #[arg(name = "行号", explain = "行号从1开始")] arg1: i32,
    #[arg(name = "列号", explain = "列号从1开始")] arg2: i32,
    #[arg(name = "行数", explain = "如果本参数被省略，默认值为1")] arg3: Option<i32>,
    #[arg(name = "列数", explain = "如果本参数被省略，默认值为1")] arg4: Option<i32>,
    #[arg(name = "设置值")] arg5: bool,
) {
    crate::types::data_src::ds_set_read_only(unit, arg1, arg2, arg3, arg4, arg5);
}
