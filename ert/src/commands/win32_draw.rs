use crate::types::type_ids::{DTP_DRAW_PANEL, OWNER_DRAW_PANEL};
use edk::abi::*;

#[edk::edk_cmd(
    name = "取设备句柄", eg = "GetHDC", owner_type = OWNER_DRAW_PANEL, level = high, symbol = "krnln_fnGetHDC", const_name = CLASS_DRAW_PANEL_FN_GET_HDC,
    explain = "如当前用户程序正在处理本画板所产生的“绘画”事件，则返回画板所对应的设备句柄（即HDC），否则返回 0"
)]
pub fn class_draw_panel_fn_get_hdc(unit: edk::UnitRef) -> edk::IntPtr { crate::types::draw_panel::dp_get_hdc(unit) }

#[edk::edk_cmd(
    name = "清除", eg = "cls", owner_type = OWNER_DRAW_PANEL, symbol = "krnln_fnClear", const_name = CLASS_DRAW_PANEL_FN_CLEAR,
    explain = "清除画板上指定区域的内容并将当前文本写出位置移动到被清除区左上角"
)]
pub fn class_draw_panel_fn_clear(
    unit: edk::UnitRef,
    #[arg(name = "清除区左上角横坐标", explain = "使用当前绘画单位，相对于画板左上角。如果被省略，默认为 0 ")] arg1: Option<i32>,
    #[arg(name = "清除区左上角纵坐标", explain = "使用当前绘画单位，相对于画板左上角。如果被省略，默认为 0 ")] arg2: Option<i32>,
    #[arg(name = "清除区宽度", explain = "使用当前绘画单位。如果被省略，默认为清除区左边到画板右边之间的宽度")] arg3: Option<i32>,
    #[arg(name = "清除区高度", explain = "使用当前绘画单位。如果被省略，默认为清除区顶边到画板底边之间的高度")] arg4: Option<i32>,
) {
    crate::types::draw_panel::dp_clear(unit, arg1, arg2, arg3, arg4);
}

#[edk::edk_cmd(
    name = "取点", eg = "GetPixel", owner_type = OWNER_DRAW_PANEL, symbol = "krnln_fnGetPixel", const_name = CLASS_DRAW_PANEL_FN_GET_PIXEL,
    explain = "返回画板上指定点的颜色值。如果失败，将返回 -1"
)]
pub fn class_draw_panel_fn_get_pixel(
    unit: edk::UnitRef,
    #[arg(name = "点横坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg1: i32,
    #[arg(name = "点纵坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg2: i32,
) -> i32 {
    crate::types::draw_panel::dp_get_pixel(unit, arg1, arg2)
}

#[edk::edk_cmd(name = "画点", eg = "SetPixel", owner_type = OWNER_DRAW_PANEL, symbol = "krnln_fnSetPixel", const_name = CLASS_DRAW_PANEL_FN_SET_PIXEL)]
pub fn class_draw_panel_fn_set_pixel(
    unit: edk::UnitRef,
    #[arg(name = "点横坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg1: i32,
    #[arg(name = "点纵坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg2: i32,
    #[arg(name = "欲画入点的颜色值")] arg3: i32,
) {
    crate::types::draw_panel::dp_set_pixel(unit, arg1, arg2, arg3);
}

#[edk::edk_cmd(
    name = "画直线", eg = "LineTo", owner_type = OWNER_DRAW_PANEL, symbol = "krnln_fnLineTo", const_name = CLASS_DRAW_PANEL_FN_LINE_TO,
    explain = "使用画笔在画板上画出一条直线"
)]
pub fn class_draw_panel_fn_line_to(
    unit: edk::UnitRef,
    #[arg(name = "起始点横坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg1: i32,
    #[arg(name = "起始点纵坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg2: i32,
    #[arg(name = "结束点横坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg3: i32,
    #[arg(name = "结束点纵坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg4: i32,
) {
    crate::types::draw_panel::dp_line_to(unit, arg1, arg2, arg3, arg4);
}

#[edk::edk_cmd(name = "画椭圆", eg = "ellipse", owner_type = OWNER_DRAW_PANEL, symbol = "krnln_fnEllipse", const_name = CLASS_DRAW_PANEL_FN_ELLIPSE)]
pub fn class_draw_panel_fn_ellipse(
    unit: edk::UnitRef,
    #[arg(name = "椭圆左上角横坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg1: i32,
    #[arg(name = "椭圆左上角纵坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg2: i32,
    #[arg(name = "椭圆右下角横坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg3: i32,
    #[arg(name = "椭圆右下角纵坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg4: i32,
) {
    crate::types::draw_panel::dp_ellipse(unit, arg1, arg2, arg3, arg4);
}

#[edk::edk_cmd(
    name = "画弧线", eg = "ArcTo", owner_type = OWNER_DRAW_PANEL, symbol = "krnln_fnArcTo", const_name = CLASS_DRAW_PANEL_FN_ARC_TO,
    explain = "使用画笔在画板上画出一条弧线"
)]
pub fn class_draw_panel_fn_arc_to(
    unit: edk::UnitRef,
    #[arg(name = "椭圆左上角横坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg1: i32,
    #[arg(name = "椭圆左上角纵坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg2: i32,
    #[arg(name = "椭圆右下角横坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg3: i32,
    #[arg(name = "椭圆右下角纵坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg4: i32,
    #[arg(name = "弧线起始点横坐标", explain = "弧线从椭圆中心点至此起始点的直线与椭圆圆弧相交处开始绘制。使用当前绘画单位，相对于画板或打印纸左上角")] arg5: i32,
    #[arg(name = "弧线起始点纵坐标", explain = "弧线从椭圆中心点至此起始点的直线与椭圆圆弧相交处开始绘制。使用当前绘画单位，相对于画板或打印纸左上角")] arg6: i32,
    #[arg(name = "弧线终止点横坐标", explain = "弧线在椭圆中心点至此终止点的直线与椭圆圆弧相交处结束绘制。使用当前绘画单位，相对于画板或打印纸左上角")] arg7: i32,
    #[arg(name = "弧线终止点纵坐标", explain = "弧线在椭圆中心点至此终止点的直线与椭圆圆弧相交处结束绘制。使用当前绘画单位，相对于画板或打印纸左上角")] arg8: i32,
) {
    crate::types::draw_panel::dp_arc_to(unit, arg1, arg2, arg3, arg4, arg5, arg6, arg7, arg8);
}

#[edk::edk_cmd(name = "画弦", eg = "chord", owner_type = OWNER_DRAW_PANEL, symbol = "krnln_fnChord", const_name = CLASS_DRAW_PANEL_FN_CHORD)]
pub fn class_draw_panel_fn_chord(
    unit: edk::UnitRef,
    #[arg(name = "椭圆左上角横坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg1: i32,
    #[arg(name = "椭圆左上角纵坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg2: i32,
    #[arg(name = "椭圆右下角横坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg3: i32,
    #[arg(name = "椭圆右下角纵坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg4: i32,
    #[arg(name = "弧线起始点横坐标", explain = "弧线从椭圆中心点至此起始点的直线与椭圆圆弧相交处开始绘制。使用当前绘画单位，相对于画板或打印纸左上角")] arg5: i32,
    #[arg(name = "弧线起始点纵坐标", explain = "弧线从椭圆中心点至此起始点的直线与椭圆圆弧相交处开始绘制。使用当前绘画单位，相对于画板或打印纸左上角")] arg6: i32,
    #[arg(name = "弧线终止点横坐标", explain = "弧线在椭圆中心点至此终止点的直线与椭圆圆弧相交处结束绘制。使用当前绘画单位，相对于画板或打印纸左上角")] arg7: i32,
    #[arg(name = "弧线终止点纵坐标", explain = "弧线在椭圆中心点至此终止点的直线与椭圆圆弧相交处结束绘制。使用当前绘画单位，相对于画板或打印纸左上角")] arg8: i32,
) {
    crate::types::draw_panel::dp_chord(unit, arg1, arg2, arg3, arg4, arg5, arg6, arg7, arg8);
}

#[edk::edk_cmd(name = "画饼", eg = "pie", owner_type = OWNER_DRAW_PANEL, symbol = "krnln_fnPie", const_name = CLASS_DRAW_PANEL_FN_PIE)]
pub fn class_draw_panel_fn_pie(
    unit: edk::UnitRef,
    #[arg(name = "椭圆左上角横坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg1: i32,
    #[arg(name = "椭圆左上角纵坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg2: i32,
    #[arg(name = "椭圆右下角横坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg3: i32,
    #[arg(name = "椭圆右下角纵坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg4: i32,
    #[arg(name = "弧线起始点横坐标", explain = "弧线从椭圆中心点至此起始点的直线与椭圆圆弧相交处开始绘制。使用当前绘画单位，相对于画板或打印纸左上角")] arg5: i32,
    #[arg(name = "弧线起始点纵坐标", explain = "弧线从椭圆中心点至此起始点的直线与椭圆圆弧相交处开始绘制。使用当前绘画单位，相对于画板或打印纸左上角")] arg6: i32,
    #[arg(name = "弧线终止点横坐标", explain = "弧线在椭圆中心点至此终止点的直线与椭圆圆弧相交处结束绘制。使用当前绘画单位，相对于画板或打印纸左上角")] arg7: i32,
    #[arg(name = "弧线终止点纵坐标", explain = "弧线在椭圆中心点至此终止点的直线与椭圆圆弧相交处结束绘制。使用当前绘画单位，相对于画板或打印纸左上角")] arg8: i32,
) {
    crate::types::draw_panel::dp_pie(unit, arg1, arg2, arg3, arg4, arg5, arg6, arg7, arg8);
}

#[edk::edk_cmd(
    name = "画矩形", eg = "DrawRect", owner_type = OWNER_DRAW_PANEL, symbol = "krnln_fnDrawRect", const_name = CLASS_DRAW_PANEL_FN_DRAW_RECT,
    explain = "使用画笔在画板上画出一个矩形，矩形的内部使用刷子填充"
)]
pub fn class_draw_panel_fn_draw_rect(
    unit: edk::UnitRef,
    #[arg(name = "矩形左上角横坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg1: i32,
    #[arg(name = "矩形左上角纵坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg2: i32,
    #[arg(name = "矩形右下角横坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg3: i32,
    #[arg(name = "矩形右下角纵坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg4: i32,
) {
    crate::types::draw_panel::dp_draw_rect(unit, arg1, arg2, arg3, arg4);
}

#[edk::edk_cmd(name = "画渐变矩形", eg = "DrawJBRect", owner_type = OWNER_DRAW_PANEL, symbol = "krnln_fnDrawJBRect", const_name = CLASS_DRAW_PANEL_FN_DRAW_JB_RECT)]
pub fn class_draw_panel_fn_draw_jb_rect(
    unit: edk::UnitRef,
    #[arg(name = "矩形区域左边")] arg1: i32,
    #[arg(name = "矩形区域顶边")] arg2: i32,
    #[arg(name = "矩形区域宽度")] arg3: i32,
    #[arg(name = "矩形区域高度")] arg4: i32,
    #[arg(name = "渐变方向", explain = "参数值可以为以下常量值之一： 1、#从上到下； 2、#从左到右； 3、从左上到右下； 4、从右上到左下； 5、从下到上； 6、从右到左； 7、从右下到左上； 8、从左下到右上。 如果本参数被省略，默认为“#从左到右”")] arg5: Option<i32>,
    #[arg(name = "首渐变颜色")] arg6: i32,
    #[arg(name = "其它渐变颜色")] arg7: edk::Variadic<'_, i32>,
) {
    let extra: Vec<i32> = arg7.iter().collect();
    crate::types::draw_panel::dp_draw_jb_rect(unit, arg1, arg2, arg3, arg4, arg5, arg6, &extra);
}

#[edk::edk_cmd(
    name = "填充矩形", eg = "FillRect", owner_type = OWNER_DRAW_PANEL, symbol = "krnln_fnFillRect", const_name = CLASS_DRAW_PANEL_FN_FILL_RECT,
    explain = "将画板上指定的矩形区域用当前刷子填充"
)]
pub fn class_draw_panel_fn_fill_rect(
    unit: edk::UnitRef,
    #[arg(name = "矩形左上角横坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg1: i32,
    #[arg(name = "矩形左上角纵坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg2: i32,
    #[arg(name = "矩形右下角横坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg3: i32,
    #[arg(name = "矩形右下角纵坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg4: i32,
) {
    crate::types::draw_panel::dp_fill_rect(unit, arg1, arg2, arg3, arg4);
}

#[edk::edk_cmd(
    name = "画圆角矩形", eg = "RoundRect", owner_type = OWNER_DRAW_PANEL, symbol = "krnln_fnRoundRect", const_name = CLASS_DRAW_PANEL_FN_ROUND_RECT,
    explain = "使用画笔在画板上画出一个圆角矩形，圆角矩形的内部使用刷子填充"
)]
pub fn class_draw_panel_fn_round_rect(
    unit: edk::UnitRef,
    #[arg(name = "矩形左上角横坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg1: i32,
    #[arg(name = "矩形左上角纵坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg2: i32,
    #[arg(name = "矩形右下角横坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg3: i32,
    #[arg(name = "矩形右下角纵坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg4: i32,
    #[arg(name = "圆角宽度", explain = "使用当前绘画单位")] arg5: i32,
    #[arg(name = "圆角高度", explain = "使用当前绘画单位。如果省略本参数，默认与圆角宽度相等")] arg6: Option<i32>,
) {
    crate::types::draw_panel::dp_round_rect(unit, arg1, arg2, arg3, arg4, arg5, arg6);
}

#[edk::edk_cmd(
    name = "翻转矩形区", eg = "InvertRect", owner_type = OWNER_DRAW_PANEL, symbol = "krnln_fnInvertRect", const_name = CLASS_DRAW_PANEL_FN_INVERT_RECT,
    explain = "将画板上指定矩形区域的颜色翻转过来"
)]
pub fn class_draw_panel_fn_invert_rect(
    unit: edk::UnitRef,
    #[arg(name = "矩形左上角横坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg1: i32,
    #[arg(name = "矩形左上角纵坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg2: i32,
    #[arg(name = "矩形右下角横坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg3: i32,
    #[arg(name = "矩形右下角纵坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg4: i32,
) {
    crate::types::draw_panel::dp_invert_rect(unit, arg1, arg2, arg3, arg4);
}

#[edk::edk_cmd(
    name = "画多边形", eg = "polygon", owner_type = OWNER_DRAW_PANEL, symbol = "krnln_fnPolygon", const_name = CLASS_DRAW_PANEL_FN_POLYGON,
    explain = "如果所画的多边形没有闭合，将自动闭合"
)]
pub fn class_draw_panel_fn_polygon(
    unit: edk::UnitRef,
    #[arg(name = "多边形顶点", explain = "本参数数组顺序记录多边形各顶点的横向及纵向坐标值。使用当前绘画单位，相对于画板或打印纸左上角")] arg1: edk::ArrayRef<'_, i32>,
    #[arg(name = "顶点数目", explain = "本参数指定多边形顶点的总数目。如果被省略，默认为数组中所记录的顶点数目")] arg2: Option<i32>,
) {
    let coords = arg1.to_vec();
    crate::types::draw_panel::dp_polygon(unit, &coords, arg2);
}

#[edk::edk_cmd(
    name = "置写出位置", eg = "SetWritePos", owner_type = OWNER_DRAW_PANEL, symbol = "krnln_fnSetWritePos", const_name = CLASS_DRAW_PANEL_FN_SET_WRITE_POS,
    explain = "设置下次使用“写文本行”或“写出”命令输出数据时的位置"
)]
pub fn class_draw_panel_fn_set_write_pos(
    unit: edk::UnitRef,
    #[arg(name = "横向写出位置", explain = "如果本参数被省略，则使用现行横向写出位置。使用当前绘画单位，相对于画板或打印纸左上角")] arg1: Option<i32>,
    #[arg(name = "纵向写出位置", explain = "如果本参数被省略，则使用现行纵向写出位置。使用当前绘画单位，相对于画板或打印纸左上角")] arg2: Option<i32>,
) {
    crate::types::draw_panel::dp_set_write_pos(unit, arg1, arg2);
}

edk::edk_raw_cmd! {
    const_name: CLASS_DRAW_PANEL_FN_PRINT, entry_name: class_draw_panel_fn_print, name: "写文本行", eg: "print",
    explain: "在当前写出位置写出指定的文本、数值、逻辑值或日期时间，并将现行写出位置调整到下行行首",
    owner_type: OWNER_DRAW_PANEL, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | CommandState::OS_WIN.raw()),
    symbol: "krnln_fnPrint",
    args: [edk::edk_arg!("欲写出数据", SDT_ALL, ArgState::OPTIONAL, "参数值只能为文本、数值、逻辑值或日期时间。如果本参数被省略，则写出一个空行")],
    body: |ret, args| {
    if !ret.is_null() {
            unsafe { *ret = MDataInf::zeroed(); }
        }
        crate::types::draw_panel::dp_text_output_raw(args, 0);
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_DRAW_PANEL_FN_S_PRINT, entry_name: class_draw_panel_fn_s_print, name: "滚动写行", eg: "sprint",
    explain: "在当前写出位置写出指定的文本、数值、逻辑值或日期时间，并将现行写出位置调整到下行行首。如果现行画板高度无法容纳当前所要写出的行，则自动向上滚动画板内容",
    owner_type: OWNER_DRAW_PANEL, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | CommandState::OS_WIN.raw()),
    symbol: "krnln_fnSPrint",
    args: [edk::edk_arg!("欲写出数据", SDT_ALL, ArgState::OPTIONAL, "参数值只能为文本、数值、逻辑值或日期时间。如果本参数被省略，则写出一个空行")],
    body: |ret, args| {
    if !ret.is_null() {
            unsafe { *ret = MDataInf::zeroed(); }
        }
        crate::types::draw_panel::dp_text_output_raw(args, 1);
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_DRAW_PANEL_FN_WRITE_DATA, entry_name: class_draw_panel_fn_write_data, name: "写出", eg: "write",
    explain: "在当前写出位置处写出指定的文本、数值、逻辑值或日期时间。自动调整现行写出位置到所写出数据的末位置",
    owner_type: OWNER_DRAW_PANEL, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | CommandState::OS_WIN.raw()),
    symbol: "krnln_fnWriteData",
    args: [edk::edk_arg!("欲写出数据", SDT_ALL, ArgState::OPTIONAL, "参数值只能为文本、数值、逻辑值或日期时间。如果本参数被省略，则写出一个空行")],
    body: |ret, args| {
    if !ret.is_null() {
            unsafe { *ret = MDataInf::zeroed(); }
        }
        crate::types::draw_panel::dp_text_output_raw(args, 2);
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_DRAW_PANEL_FN_SAY, entry_name: class_draw_panel_fn_say, name: "定位写出", eg: "say",
    explain: "在指定写出位置处写出指定的文本、数值、逻辑值或日期时间，不改变现行写出位置",
    owner_type: OWNER_DRAW_PANEL, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | CommandState::OS_WIN.raw()),
    symbol: "krnln_fnSay",
    args: [
        edk::edk_arg!("横向写出位置", SDT_INT, ArgState::OPTIONAL, "如果本参数被省略，则使用现行横向写出位置。使用当前绘画单位，相对于画板或打印纸左上角"),
        edk::edk_arg!("纵向写出位置", SDT_INT, ArgState::OPTIONAL, "如果本参数被省略，则使用现行纵向写出位置。使用当前绘画单位，相对于画板或打印纸左上角"),
        edk::edk_arg!("欲写出数据", SDT_ALL, ArgState::NONE, "参数值只能为文本、数值、逻辑值或日期时间"),
    ],
    body: |ret, args| {
    if !ret.is_null() {
            unsafe { *ret = MDataInf::zeroed(); }
        }
        crate::types::draw_panel::dp_text_output_raw(args, 3);
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_DRAW_PANEL_FN_GET_WIDTH, entry_name: class_draw_panel_fn_get_width, name: "取宽度", eg: "GetWidth",
    explain: "返回指定数据的写出宽度，使用当前绘画单位",
    owner_type: OWNER_DRAW_PANEL, ret: SDT_INT, symbol: "krnln_fnGetWidth",
    args: [edk::edk_arg!("欲取其宽度或高度的数据", SDT_ALL, ArgState::NONE, "参数值只能为文本、数值、逻辑值或日期时间")],
    body: |ret, args| { crate::types::draw_panel::dp_measure_text_raw(ret, args, true); },
}

edk::edk_raw_cmd! {
    const_name: CLASS_DRAW_PANEL_FN_GET_HEIGHT, entry_name: class_draw_panel_fn_get_height, name: "取高度",
    eg: "GetHeight",
    explain: "返回指定数据的写出高度，使用当前绘画单位",
    owner_type: OWNER_DRAW_PANEL, ret: SDT_INT, symbol: "krnln_fnGetHeight",
    args: [edk::edk_arg!("欲取其宽度或高度的数据", SDT_ALL, ArgState::NONE, "参数值只能为文本、数值、逻辑值或日期时间")],
    body: |ret, args| { crate::types::draw_panel::dp_measure_text_raw(ret, args, false); },
}

#[edk::edk_cmd(name = "画图片", eg = "DrawPic", owner_type = OWNER_DRAW_PANEL, symbol = "krnln_fnDrawPic", const_name = CLASS_DRAW_PANEL_FN_DRAW_PIC)]
pub fn class_draw_panel_fn_draw_pic(
    unit: edk::UnitRef,
    #[arg(name = "图片号", explain = "参数值必须为调用“载入图片”命令所返回的图片号")] arg1: edk::IntPtr,
    #[arg(name = "图片左边画出位置", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg2: i32,
    #[arg(name = "图片顶边画出位置", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg3: i32,
    #[arg(name = "图片画出宽度", explain = "如果本参数被省略，则使用图片本身的宽度。使用当前绘画单位")] arg4: Option<i32>,
    #[arg(name = "图片画出高度", explain = "如果本参数被省略，则使用图片本身的高度。使用当前绘画单位")] arg5: Option<i32>,
    #[arg(name = "图片画出方法", explain = "本参数定义在将图像绘制到对象（画板 / 打印机）上时对图像执行的位操作。对“图标”类型图片无效。可以为以下常量值之一或者其它自定义操作码：\r\n   1、#拷贝； 2、#翻转拷贝； 3、#位异或； 4、#位或； 5、#位与\r\n本参数也可以指定透明色，但必须是负颜色数值。如：\r\n   画板1.画图片 (图片号, 0, 0, , , －取颜色值 (255, 255, 255))\r\n   此语句的作用就是在画板上画出图片中除白色外的所有颜色。\r\n如果省略本参数，默认为“#拷贝”")] arg6: Option<i32>,
) {
    crate::types::draw_panel::dp_draw_pic(unit, arg1, arg2, arg3, arg4, arg5, arg6);
}

#[edk::edk_cmd(
    name = "取图片宽度", eg = "GetPicWidth", owner_type = OWNER_DRAW_PANEL, symbol = "krnln_fnGetPicWidth", const_name = CLASS_DRAW_PANEL_FN_GET_PIC_WIDTH,
    explain = "返回指定图片的宽度，使用当前绘画单位"
)]
pub fn class_draw_panel_fn_get_pic_width(
    unit: edk::UnitRef,
    #[arg(name = "图片号", explain = "参数值必须为调用“载入图片”命令所返回的图片号")] arg1: edk::IntPtr,
) -> i32 {
    crate::types::draw_panel::dp_measure_pic(unit, arg1, true)
}

#[edk::edk_cmd(
    name = "取图片高度", eg = "GetPicHeight", owner_type = OWNER_DRAW_PANEL, symbol = "krnln_fnGetPicHeight", const_name = CLASS_DRAW_PANEL_FN_GET_PIC_HEIGHT,
    explain = "返回指定图片的高度，使用当前绘画单位"
)]
pub fn class_draw_panel_fn_get_pic_height(
    unit: edk::UnitRef,
    #[arg(name = "图片号", explain = "参数值必须为调用“载入图片”命令所返回的图片号")] arg1: edk::IntPtr,
) -> i32 {
    crate::types::draw_panel::dp_measure_pic(unit, arg1, false)
}

edk::edk_raw_cmd! {
    const_name: CLASS_DRAW_PANEL_FN_COPY, entry_name: class_draw_panel_fn_copy, name: "复制", eg: "copy",
    explain: "将源画板（本命令的调用画板对象）中指定区域的内容快速复制到目的画板中的指定位置，使用源和目的画板各自的当前绘画单位。如果源画板当前不可视，其“自动重画”属性必须为真",
    owner_type: OWNER_DRAW_PANEL, symbol: "krnln_fnCopy",
    args: [
        edk::edk_arg!("欲复制区域的左边", SDT_INT, ArgState::OPTIONAL, "如果本参数被省略，默认值为 0 。使用源画板的当前绘画单位"),
        edk::edk_arg!("欲复制区域的顶边", SDT_INT, ArgState::OPTIONAL, "如果本参数被省略，默认值为 0 。使用源画板的当前绘画单位"),
        edk::edk_arg!("欲复制区域的宽度", SDT_INT, ArgState::OPTIONAL, "如果本参数被省略，默认等同于源画板的宽度。使用源画板的当前绘画单位"),
        edk::edk_arg!("欲复制区域的高度", SDT_INT, ArgState::OPTIONAL, "如果本参数被省略，默认等同于源画板的高度。使用源画板的当前绘画单位"),
        edk::edk_arg!("复制到的目的画板", DTP_DRAW_PANEL, ArgState::OPTIONAL, "如果本参数被省略，默认为复制到源画板对象"),
        edk::edk_arg!("欲复制到位置左边", SDT_INT, ArgState::OPTIONAL, "如果本参数被省略，默认值为 0 。使用目的画板的当前绘画单位"),
        edk::edk_arg!("欲复制到位置顶边", SDT_INT, ArgState::OPTIONAL, "如果本参数被省略，默认值为 0 。使用目的画板的当前绘画单位"),
        edk::edk_arg!("复制方法", SDT_INT, ArgState::OPTIONAL, "本参数定义在将画板内容复制到目的画板上时对图像执行的位操作。可以为以下常量值之一或者其它自定义操作码：\r\n   1、#拷贝； 2、#翻转拷贝； 3、#位异或； 4、#位或； 5、#位与。 \r\n如果省略本参数，默认为“#拷贝”"),
    ],
    body: |ret, args| {
    if !ret.is_null() {
            unsafe { *ret = MDataInf::zeroed(); }
        }
        crate::types::draw_panel::dp_copy_raw(args);
    },
}

#[edk::edk_cmd(
    name = "取图片", eg = "GetPic", owner_type = OWNER_DRAW_PANEL, symbol = "krnln_fnGetPic", const_name = CLASS_DRAW_PANEL_FN_GET_PIC,
    explain = "返回画板上所有现有显示内容的图片数据。如果失败，返回空字节集"
)]
pub fn class_draw_panel_fn_get_pic(
    unit: edk::UnitRef,
    #[arg(name = "输出宽度", explain = "指定图片的输出宽度。如果小于0，参数值指定的是最终图片输出宽度相对于所取得图片宽度的百分比（最小为10%）；如果等于0，则按图片原宽度输出；如果大于0，指定输出图片的绝对宽度。如果本参数被省略，默认值为0")] arg1: Option<i32>,
    #[arg(name = "输出高度", explain = "指定图片的输出高度。如果小于0，参数值指定的是最终图片输出高度相对于所取得图片高度的百分比（最小为10%）；如果等于0，则按图片原高度输出；如果大于0，指定输出图片的绝对高度。如果本参数被省略，默认值为0")] arg2: Option<i32>,
) -> edk::Bytes {
    crate::types::draw_panel::dp_get_pic(unit, arg1, arg2)
}

#[edk::edk_cmd(
    name = "单位转换", eg = "UnitCnv", owner_type = OWNER_DRAW_PANEL, symbol = "krnln_fnDrawPanelCnvUnit", const_name = CLASS_DRAW_PANEL_FN_DRAW_PANEL_CNV_UNIT,
    explain = "将像素单位座标值转换到当前绘画单位，或将当前绘画单位座标值转换到像素单位"
)]
pub fn class_draw_panel_fn_draw_panel_cnv_unit(
    unit: edk::UnitRef,
    #[arg(name = "欲转换的座标值", explain = "提供欲转换的横向或纵向座标值")] arg1: i32,
    #[arg(name = "欲转换座标值的类型", explain = "可以为以下常量值之一： 1：#横向绘画单位； 2：#纵向绘画单位； 3：#横向像素单位； 4：#纵向像素单位。 根据所提供的类型值，将进行相反的单位转换，即将绘画单位转换到像素单位，将像素单位转换到绘画单位")] arg2: i32,
) -> i32 {
    crate::types::draw_panel::dp_cnv_unit(unit, arg1, arg2)
}
