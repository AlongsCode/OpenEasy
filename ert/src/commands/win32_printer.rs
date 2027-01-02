use crate::types::type_ids::OWNER_PRINTER;
use edk::abi::*;

#[edk::edk_cmd(
    name = "取设备句柄", eg = "GetHDC", owner_type = OWNER_PRINTER, level = high, symbol = "krnln_fnPrtGetHDC", const_name = CLASS_PRINTER_FN_PRT_GET_HDC,
    explain = "如当前用户程序正在进行打印作业，则返回对应的打印机设备句柄（即HDC），否则返回 0"
)]
pub fn class_printer_fn_prt_get_hdc(unit: edk::UnitRef) -> edk::IntPtr { crate::types::printer::prt_get_hdc(unit) }

edk::edk_raw_cmd! {
    const_name: CLASS_PRINTER_FN_PRINT_START, entry_name: class_printer_fn_print_start, name: "开始打印", eg: "StartDoc",
    explain: "返回真表示已经成功地进入了打印作业，进入打印作业后文本写出位置将被重置为 0 。如果执行本命令时已经在打印作业中或者用户在打印设置对话框中选择了取消，返回假。进入打印后必须调用“结束打印”或者“取消打印”方法来退出打印。进入打印前易程序进行的所有打印绘画操作都将被忽略",
    owner_type: OWNER_PRINTER, ret: SDT_BOOL, symbol: "krnln_fnPrintStart",
    args: [
        edk::edk_arg!("是否调用打印设置对话框", SDT_BOOL, ArgState::OPTIONAL, "指定在进入打印之前是否先调用打印设置对话框对打印机及相关打印参数进行设置。如省略本参数，默认为真。如果参数值为假，将自动使用 Windows 系统默认打印机，但如果取 Windows 系统默认打印机失败，仍然会调用打印设置对话框"),
        edk::edk_arg!("是否显示打印状态对话框", SDT_BOOL, ArgState::OPTIONAL, "指定在打印过程中是否显示由系统自动提供的打印状态对话框。用户如果在该打印状态对话框中选择了取消打印，系统将自动中止并取消该打印作业，并置“打印被中止”属性值为真。如省略本参数，默认为真"),
        edk::edk_arg!("纸张", SDT_ALL, ArgState::OPTIONAL, "指定所使用的打印纸类型。可以为以下常量值之一： -1、自定义纸张（必须在后面参数中指定自定义纸张的大小）； 0、#默认纸； 1、#A3纸(297x420毫米)； 2、#A4纸(210x297毫米)； 3、#A5纸(148x210毫米)； 4、#B4纸(250x354毫米)； 5、#B5纸(182x257毫米)； 6、#四开(215x275毫米)； 7、#十六开(146x215毫米)； 8、#三十二开(97x151毫米)； 9、#信纸(216x279毫米)； 10、#法律用纸(216x355毫米)； 11、#行政用纸(184x266毫米)； 12、#声明(140x216毫米)； 13、#小报(279x432毫米)； 14、#笔记(216x279毫米)； 15、#帐本(432x279毫米)； 16、#对开纸(216x330毫米)。\r\n    除了以上基本类型纸张，还支持以下扩展类型，这些类型值和其所对应纸张宽度与高度（单位毫米）列表如下：\r\n      1001: 216x279\r\n      1002: 279x432\r\n      1003: 432x279\r\n      1004: 216x355\r\n      1005: 140x216\r\n      1006: 184x267\r\n      1007: 297x420\r\n      1008: 210x297\r\n      1010: 148x210\r\n      1011: 257x364\r\n      1012: 182x257\r\n      1013: 216x330\r\n      1014: 215x275\r\n      1015: 254x355\r\n      1016: 279x432\r\n      1017: 216x279\r\n      1018: 98x225\r\n      1019: 105x241\r\n      1020: 114x263\r\n      1021: 121x279\r\n      1022: 127x292\r\n      1023: 432x558\r\n      1024: 558x863\r\n      1025: 863x1117\r\n      1026: 110x220\r\n      1027: 162x229\r\n      1028: 324x458\r\n      1029: 229x324\r\n      1030: 114x162\r\n      1031: 114x229\r\n      1032: 250x353\r\n      1033: 176x250\r\n      1034: 176x125\r\n      1035: 110x230\r\n      1036: 98x190\r\n      1037: 92x165\r\n      1038: 378x279\r\n      1039: 216x305\r\n      1040: 216x330\r\n      1041: 250x353\r\n      1042: 100x148\r\n      1043: 228x279\r\n      1044: 254x279\r\n      1045: 381x279\r\n      1046: 220x220\r\n      1049: 241x305\r\n      1050: 241x381\r\n      1051: 305x457\r\n      1052: 235x322\r\n      1053: 216x279\r\n      1054: 210x297\r\n      1055: 241x305\r\n      1056: 227x356\r\n      1057: 305x487\r\n      1058: 216x322\r\n      1059: 210x330\r\n      1060: 148x210\r\n      1061: 182x257\r\n      1062: 322x445\r\n      1063: 174x235\r\n      1064: 201x276\r\n      1065: 420x594\r\n      1066: 297x420\r\n      1067: 322x445\r\n      1068: 200x148\r\n      1069: 105x148\r\n      1070: 240x332\r\n      1071: 216x277\r\n      1072: 120x235\r\n      1073: 90x205\r\n      1074: 279x216\r\n      1075: 420x297\r\n      1076: 297x210\r\n      1077: 210x148\r\n      1078: 364x257\r\n      1079: 257x182\r\n      1080: 148x100\r\n      1081: 148x200\r\n      1082: 148x105\r\n      1083: 332x240\r\n      1084: 277x216\r\n      1085: 235x120\r\n      1086: 205x90\r\n      1087: 128x182\r\n      1088: 182x128\r\n      1089: 305x279\r\n      1090: 105x235\r\n      1091: 235x105\r\n      1092: 188x260\r\n      1093: 130x184\r\n      1094: 140x203\r\n      1095: 102x165\r\n      1096: 102x176\r\n      1097: 125x176\r\n      1098: 110x208\r\n      1099: 110x220\r\n      1100: 120x230\r\n      1101: 160x230\r\n      1102: 120x309\r\n      1103: 229x324\r\n      1104: 324x458\r\n      1105: 260x188\r\n      1106: 184x130\r\n      1107: 203x140\r\n      1108: 165x102\r\n      1109: 176x102\r\n      1110: 176x125\r\n      1111: 208x110\r\n      1112: 220x110\r\n      1113: 230x120\r\n      1114: 230x160\r\n      1115: 309x120\r\n      1116: 324x229\r\n      1117: 458x324\r\n      1118: 241x140\r\n      1119: 241x93\r\n    注意如果所选择纸张得不到打印机的支持，打印机将会自动选择最接近的纸张。此外，在Windows NT/2000/XP系统下，还可以为本参数指定自定义纸张名称文本（必需已经存在，可通过“置自定义纸张类型”方法进行动态添加或修改）；在Windows 95/98/me系统下，如果为本参数提供了自定义纸张名称，则本参数被忽略。如省略本参数，默认为“#默认纸”"),
        edk::edk_arg!("纸张方向", SDT_INT, ArgState::OPTIONAL, "指定打印纸的放置方向。可以为以下常量值之一： 0、#纵向； 1、#横向。如省略本参数，默认为“#纵向”"),
        edk::edk_arg!("纸张宽度", SDT_INT, ArgState::OPTIONAL, "指定自定义纸张的宽度，单位为0.1毫米。只有当前面的“纸张”参数给定值为-1时，本参数才有作用且必须提供具体值"),
        edk::edk_arg!("纸张高度", SDT_INT, ArgState::OPTIONAL, "指定自定义纸张的高度，单位为0.1毫米。只有当前面的“纸张”参数给定值为-1时，本参数才有作用且必须提供具体值"),
    ],
    body: |ret, args| { crate::types::printer::prt_start_doc_raw(ret, args); },
}

#[edk::edk_cmd(
    name = "结束打印", eg = "EndDoc", owner_type = OWNER_PRINTER, symbol = "krnln_fnPrintEnd", const_name = CLASS_PRINTER_FN_PRINT_END,
    explain = "如果当前已经进入了打印作业，调用本命令可完成此作业。结束打印后易程序进行的后续打印绘画操作都将被忽略"
)]
pub fn class_printer_fn_print_end(unit: edk::UnitRef) { crate::types::printer::prt_end_doc(unit); }

#[edk::edk_cmd(
    name = "取消打印", eg = "AbortDoc", owner_type = OWNER_PRINTER, symbol = "krnln_fnPrintAbort", const_name = CLASS_PRINTER_FN_PRINT_ABORT,
    explain = "如果当前已经进入了打印作业，调用本命令可立即中止且取消该作业。如果操作系统的打印管理器正在处理该打印作业（打印管理器正在运行并且允许后台打印），那么该作业将被删除且使打印机不接收任何信息。如果打印管理器不是正在处理该作业（没有选用后台打印），部分或全部数据可能在此之前已发送到打印机。此时，打印机驱动程序将尽可能使打印机立即复位并终止该作业。取消打印后易程序进行的后续打印绘画操作都将被忽略"
)]
pub fn class_printer_fn_print_abort(unit: edk::UnitRef) { crate::types::printer::prt_abort_doc(unit); }

#[edk::edk_cmd(
    name = "换页", eg = "NewPage", owner_type = OWNER_PRINTER, symbol = "krnln_fnNewPage", const_name = CLASS_PRINTER_FN_NEW_PAGE,
    explain = "调用本命令使打印机完成当前页的打印，文本写出位置被重置为 0 ，并走纸到下一页左上角。如果换页成功返回真，否则将自动取消打印并返回假"
)]
pub fn class_printer_fn_new_page(unit: edk::UnitRef) -> bool { crate::types::printer::prt_new_page(unit) }

#[edk::edk_cmd(
    name = "开始下一份", eg = "NewCopy", owner_type = OWNER_PRINTER, symbol = "krnln_fnNewCopy", const_name = CLASS_PRINTER_FN_NEW_COPY,
    explain = "调用本命令后将结束在当前页上的打印作业，并将当前打印份数加一，当前页号置回到首页页号，以进入下一份拷贝的打印。如果成功返回真，失败将自动取消打印并返回假"
)]
pub fn class_printer_fn_new_copy(unit: edk::UnitRef) -> bool { crate::types::printer::prt_new_copy(unit) }

#[edk::edk_cmd(name = "画点", eg = "SetPixel", owner_type = OWNER_PRINTER, symbol = "krnln_fnPrtSetPixel", const_name = CLASS_PRINTER_FN_PRT_SET_PIXEL)]
pub fn class_printer_fn_prt_set_pixel(
    unit: edk::UnitRef,
    #[arg(name = "点横坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg1: i32,
    #[arg(name = "点纵坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg2: i32,
    #[arg(name = "欲画入点的颜色值")] arg3: i32,
) {
    crate::types::printer::prt_set_pixel(unit, arg1, arg2, arg3);
}

#[edk::edk_cmd(
    name = "画直线", eg = "LineTo", owner_type = OWNER_PRINTER, symbol = "krnln_fnPrtLineTo", const_name = CLASS_PRINTER_FN_PRT_LINE_TO,
    explain = "使用画笔在画板上画出一条直线"
)]
pub fn class_printer_fn_prt_line_to(
    unit: edk::UnitRef,
    #[arg(name = "起始点横坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg1: i32,
    #[arg(name = "起始点纵坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg2: i32,
    #[arg(name = "结束点横坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg3: i32,
    #[arg(name = "结束点纵坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg4: i32,
) {
    crate::types::printer::prt_line_to(unit, arg1, arg2, arg3, arg4);
}

#[edk::edk_cmd(name = "画椭圆", eg = "ellipse", owner_type = OWNER_PRINTER, symbol = "krnln_fnPrtEllipse", const_name = CLASS_PRINTER_FN_PRT_ELLIPSE)]
pub fn class_printer_fn_prt_ellipse(
    unit: edk::UnitRef,
    #[arg(name = "椭圆左上角横坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg1: i32,
    #[arg(name = "椭圆左上角纵坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg2: i32,
    #[arg(name = "椭圆右下角横坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg3: i32,
    #[arg(name = "椭圆右下角纵坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg4: i32,
) {
    crate::types::printer::prt_ellipse(unit, arg1, arg2, arg3, arg4);
}

#[edk::edk_cmd(
    name = "画弧线", eg = "ArcTo", owner_type = OWNER_PRINTER, symbol = "krnln_fnPrtArcTo", const_name = CLASS_PRINTER_FN_PRT_ARC_TO,
    explain = "使用画笔在画板上画出一条弧线"
)]
pub fn class_printer_fn_prt_arc_to(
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
    crate::types::printer::prt_arc_to(unit, arg1, arg2, arg3, arg4, arg5, arg6, arg7, arg8);
}

#[edk::edk_cmd(name = "画弦", eg = "chord", owner_type = OWNER_PRINTER, symbol = "krnln_fnPrtChord", const_name = CLASS_PRINTER_FN_PRT_CHORD)]
pub fn class_printer_fn_prt_chord(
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
    crate::types::printer::prt_chord(unit, arg1, arg2, arg3, arg4, arg5, arg6, arg7, arg8);
}

#[edk::edk_cmd(name = "画饼", eg = "pie", owner_type = OWNER_PRINTER, symbol = "krnln_fnPrtPie", const_name = CLASS_PRINTER_FN_PRT_PIE)]
pub fn class_printer_fn_prt_pie(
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
    crate::types::printer::prt_pie(unit, arg1, arg2, arg3, arg4, arg5, arg6, arg7, arg8);
}

#[edk::edk_cmd(
    name = "画矩形", eg = "DrawRect", owner_type = OWNER_PRINTER, symbol = "krnln_fnPrtDrawRect", const_name = CLASS_PRINTER_FN_PRT_DRAW_RECT,
    explain = "使用画笔在画板上画出一个矩形，矩形的内部使用刷子填充"
)]
pub fn class_printer_fn_prt_draw_rect(
    unit: edk::UnitRef,
    #[arg(name = "矩形左上角横坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg1: i32,
    #[arg(name = "矩形左上角纵坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg2: i32,
    #[arg(name = "矩形右下角横坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg3: i32,
    #[arg(name = "矩形右下角纵坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg4: i32,
) {
    crate::types::printer::prt_draw_rect(unit, arg1, arg2, arg3, arg4);
}

#[edk::edk_cmd(name = "画渐变矩形", eg = "DrawJBRect", owner_type = OWNER_PRINTER, symbol = "krnln_fnPrtDrawJBRect", const_name = CLASS_PRINTER_FN_PRT_DRAW_JB_RECT)]
pub fn class_printer_fn_prt_draw_jb_rect(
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
    crate::types::printer::prt_draw_jb_rect(unit, arg1, arg2, arg3, arg4, arg5, arg6, &extra);
}

#[edk::edk_cmd(
    name = "填充矩形", eg = "FillRect", owner_type = OWNER_PRINTER, symbol = "krnln_fnPrtFillRect", const_name = CLASS_PRINTER_FN_PRT_FILL_RECT,
    explain = "将画板上指定的矩形区域用当前刷子填充"
)]
pub fn class_printer_fn_prt_fill_rect(
    unit: edk::UnitRef,
    #[arg(name = "矩形左上角横坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg1: i32,
    #[arg(name = "矩形左上角纵坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg2: i32,
    #[arg(name = "矩形右下角横坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg3: i32,
    #[arg(name = "矩形右下角纵坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg4: i32,
) {
    crate::types::printer::prt_fill_rect(unit, arg1, arg2, arg3, arg4);
}

#[edk::edk_cmd(
    name = "画圆角矩形", eg = "RoundRect", owner_type = OWNER_PRINTER, symbol = "krnln_fnPrtRoundRect", const_name = CLASS_PRINTER_FN_PRT_ROUND_RECT,
    explain = "使用画笔在画板上画出一个圆角矩形，圆角矩形的内部使用刷子填充"
)]
pub fn class_printer_fn_prt_round_rect(
    unit: edk::UnitRef,
    #[arg(name = "矩形左上角横坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg1: i32,
    #[arg(name = "矩形左上角纵坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg2: i32,
    #[arg(name = "矩形右下角横坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg3: i32,
    #[arg(name = "矩形右下角纵坐标", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg4: i32,
    #[arg(name = "圆角宽度", explain = "使用当前绘画单位")] arg5: i32,
    #[arg(name = "圆角高度", explain = "使用当前绘画单位。如果省略本参数，默认与圆角宽度相等")] arg6: Option<i32>,
) {
    crate::types::printer::prt_round_rect(unit, arg1, arg2, arg3, arg4, arg5, arg6);
}

#[edk::edk_cmd(name = "画多边形", eg = "polygon", owner_type = OWNER_PRINTER, symbol = "krnln_fnPrtPolygon", const_name = CLASS_PRINTER_FN_PRT_POLYGON)]
pub fn class_printer_fn_prt_polygon(
    unit: edk::UnitRef,
    #[arg(name = "多边形顶点", explain = "本参数数组顺序记录多边形各顶点的横向及纵向坐标值。使用当前绘画单位，相对于画板或打印纸左上角")] arg1: edk::ArrayRef<'_, i32>,
    #[arg(name = "顶点数目", explain = "本参数指定多边形顶点的总数目。如果被省略，默认为数组中所记录的顶点数目")] arg2: Option<i32>,
) {
    let coords = arg1.to_vec();
    crate::types::printer::prt_polygon(unit, &coords, arg2);
}

#[edk::edk_cmd(
    name = "置写出位置", eg = "SetWritePos", owner_type = OWNER_PRINTER, symbol = "krnln_fnPrtSetWritePos", const_name = CLASS_PRINTER_FN_PRT_SET_WRITE_POS,
    explain = "设置下次使用“写文本行”或“写出”命令输出数据时的位置"
)]
pub fn class_printer_fn_prt_set_write_pos(
    unit: edk::UnitRef,
    #[arg(name = "横向写出位置", explain = "如果本参数被省略，则使用现行横向写出位置。使用当前绘画单位，相对于画板或打印纸左上角")] arg1: Option<i32>,
    #[arg(name = "纵向写出位置", explain = "如果本参数被省略，则使用现行纵向写出位置。使用当前绘画单位，相对于画板或打印纸左上角")] arg2: Option<i32>,
) {
    crate::types::printer::prt_set_write_pos(unit, arg1, arg2);
}

edk::edk_raw_cmd! {
    const_name: CLASS_PRINTER_FN_PRT_PRINT, entry_name: class_printer_fn_prt_print, name: "写文本行", eg: "print",
    explain: "在当前写出位置写出指定的文本、数值、逻辑值或日期时间，并将现行写出位置调整到下行行首。支持自动换页",
    owner_type: OWNER_PRINTER, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | CommandState::OS_WIN.raw()),
    symbol: "krnln_fnPrtPrint",
    args: [edk::edk_arg!("欲写出数据", SDT_ALL, ArgState::OPTIONAL, "参数值只能为文本、数值、逻辑值或日期时间。如果本参数被省略，则写出一个空行")],
    body: |ret, args| {
    if !ret.is_null() {
            unsafe { *ret = MDataInf::zeroed(); }
        }
        crate::types::printer::prt_text_output_raw(args, 0);
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_PRINTER_FN_PRT_WRITE_DATA, entry_name: class_printer_fn_prt_write_data, name: "写出", eg: "write",
    explain: "在当前写出位置处写出指定的文本、数值、逻辑值或日期时间。自动调整现行写出位置到所写出数据的末位置",
    owner_type: OWNER_PRINTER, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | CommandState::OS_WIN.raw()),
    symbol: "krnln_fnPrtWriteData",
    args: [edk::edk_arg!("欲写出数据", SDT_ALL, ArgState::OPTIONAL, "参数值只能为文本、数值、逻辑值或日期时间。如果本参数被省略，则写出一个空行")],
    body: |ret, args| {
    if !ret.is_null() {
            unsafe { *ret = MDataInf::zeroed(); }
        }
        crate::types::printer::prt_text_output_raw(args, 1);
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_PRINTER_FN_PRT_SAY, entry_name: class_printer_fn_prt_say, name: "定位写出", eg: "say",
    explain: "在指定写出位置处写出指定的文本、数值、逻辑值或日期时间，不改变现行写出位置",
    owner_type: OWNER_PRINTER, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | CommandState::OS_WIN.raw()),
    symbol: "krnln_fnPrtSay",
    args: [
        edk::edk_arg!("横向写出位置", SDT_INT, ArgState::OPTIONAL, "如果本参数被省略，则使用现行横向写出位置。使用当前绘画单位，相对于画板或打印纸左上角"),
        edk::edk_arg!("纵向写出位置", SDT_INT, ArgState::OPTIONAL, "如果本参数被省略，则使用现行纵向写出位置。使用当前绘画单位，相对于画板或打印纸左上角"),
        edk::edk_arg!("欲写出数据", SDT_ALL, ArgState::NONE, "参数值只能为文本、数值、逻辑值或日期时间"),
    ],
    body: |ret, args| {
    if !ret.is_null() {
            unsafe { *ret = MDataInf::zeroed(); }
        }
        crate::types::printer::prt_text_output_raw(args, 2);
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_PRINTER_FN_PRT_GET_WIDTH, entry_name: class_printer_fn_prt_get_width, name: "取宽度",
    eg: "GetWidth",
    explain: "返回指定数据的写出宽度，使用当前绘画单位。如果调用本命令时尚未进入打印，将返回 0 ",
    owner_type: OWNER_PRINTER, ret: SDT_INT, symbol: "krnln_fnPrtGetWidth",
    args: [edk::edk_arg!("欲取其宽度或高度的数据", SDT_ALL, ArgState::NONE, "参数值只能为文本、数值、逻辑值或日期时间")],
    body: |ret, args| { crate::types::printer::prt_measure_text_raw(ret, args, true); },
}

edk::edk_raw_cmd! {
    const_name: CLASS_PRINTER_FN_PRT_GET_HEIGHT, entry_name: class_printer_fn_prt_get_height, name: "取高度",
    eg: "GetHeight",
    explain: "返回指定数据的写出高度，使用当前绘画单位。如果调用本命令时尚未进入打印，将返回 0 ",
    owner_type: OWNER_PRINTER, ret: SDT_INT, symbol: "krnln_fnPrtGetHeight",
    args: [edk::edk_arg!("欲取其宽度或高度的数据", SDT_ALL, ArgState::NONE, "参数值只能为文本、数值、逻辑值或日期时间")],
    body: |ret, args| { crate::types::printer::prt_measure_text_raw(ret, args, false); },
}

#[edk::edk_cmd(name = "画图片", eg = "DrawPic", owner_type = OWNER_PRINTER, symbol = "krnln_fnPrtDrawPic", const_name = CLASS_PRINTER_FN_PRT_DRAW_PIC)]
pub fn class_printer_fn_prt_draw_pic(
    unit: edk::UnitRef,
    #[arg(name = "图片号", explain = "参数值必须为调用“载入图片”命令所返回的图片号")] arg1: edk::IntPtr,
    #[arg(name = "图片左边画出位置", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg2: i32,
    #[arg(name = "图片顶边画出位置", explain = "使用当前绘画单位，相对于画板或打印纸左上角")] arg3: i32,
    #[arg(name = "图片画出宽度", explain = "如果本参数被省略，则使用图片本身的宽度。使用当前绘画单位")] arg4: Option<i32>,
    #[arg(name = "图片画出高度", explain = "如果本参数被省略，则使用图片本身的高度。使用当前绘画单位")] arg5: Option<i32>,
    #[arg(name = "图片画出方法", explain = "本参数定义在将图像绘制到对象（画板 / 打印机）上时对图像执行的位操作。对“图标”类型图片无效。可以为以下常量值之一或者其它自定义操作码：\r\n   1、#拷贝； 2、#翻转拷贝； 3、#位异或； 4、#位或； 5、#位与\r\n本参数也可以指定透明色，但必须是负颜色数值。如：\r\n   画板1.画图片 (图片号, 0, 0, , , －取颜色值 (255, 255, 255))\r\n   此语句的作用就是在画板上画出图片中除白色外的所有颜色。\r\n如果省略本参数，默认为“#拷贝”")] arg6: Option<i32>,
    #[arg(name = "是否支持透明图片", explain = "指定当使用打印机打印具有透明色的png图片时,是否支持图片像素混合.某些打印机不支持图像混合特性,此时打印具有透明色的png图片就必须把本参数设置为假,不然图片无法打印.如果本参数被省略，则默认为假.")] arg7: Option<bool>,
) {
    crate::types::printer::prt_draw_pic(unit, arg1, arg2, arg3, arg4, arg5, arg6, arg7);
}

#[edk::edk_cmd(
    name = "取图片宽度", eg = "GetPicWidth", owner_type = OWNER_PRINTER, symbol = "krnln_fnPrtGetPicWidth", const_name = CLASS_PRINTER_FN_PRT_GET_PIC_WIDTH,
    explain = "返回指定图片的宽度。如果调用本命令时尚未进入打印，使用像素点为单位，否则使用当前绘画单位"
)]
pub fn class_printer_fn_prt_get_pic_width(
    unit: edk::UnitRef,
    #[arg(name = "图片号", explain = "参数值必须为调用“载入图片”命令所返回的图片号")] arg1: edk::IntPtr,
) -> i32 {
    crate::types::printer::prt_measure_pic(unit, arg1, true)
}

#[edk::edk_cmd(
    name = "取图片高度", eg = "GetPicHeight", owner_type = OWNER_PRINTER, symbol = "krnln_fnPrtGetPicHeight", const_name = CLASS_PRINTER_FN_PRT_GET_PIC_HEIGHT,
    explain = "返回指定图片的高度。如果调用本命令时尚未进入打印，使用像素点为单位，否则使用当前绘画单位"
)]
pub fn class_printer_fn_prt_get_pic_height(
    unit: edk::UnitRef,
    #[arg(name = "图片号", explain = "参数值必须为调用“载入图片”命令所返回的图片号")] arg1: edk::IntPtr,
) -> i32 {
    crate::types::printer::prt_measure_pic(unit, arg1, false)
}

#[edk::edk_cmd(
    name = "置自定义纸张类型", eg = "SetCustomPaperType", owner_type = OWNER_PRINTER, level = high, symbol = "krnln_fnPrtSetCustomPaperType", const_name = CLASS_PRINTER_FN_PRT_SET_CUSTOM_PAPER_TYPE,
    explain = "添加或修改自定义纸张类型。本方法仅在Windows NT/2000/XP下有效，且要求具有打印机驱动的完全控制权限。注意：太小或太大的纸张大小和页边距，可能不被特定的打印所支持。本方法所设置的自定义纸张类型，可用于“开始打印()”的第三个参数“纸张类型”。添加或修改后的自定义纸张类型可以在“当前默认打印机驱动所属计算机”的“开始-设置-打印机和传真-文件-服务器属性”中看到（仅限Windows NT/2000/XP系统）。"
)]
pub fn class_printer_fn_prt_set_custom_paper_type(
    unit: edk::UnitRef,
    #[arg(name = "自定义纸张类型名称")] arg1: &str,
    #[arg(name = "纸张宽度", explain = "单位为 0.1 毫米")] arg2: i32,
    #[arg(name = "纸张高度", explain = "单位为 0.1 毫米")] arg3: i32,
    #[arg(name = "上边距", explain = "单位为 0.1 毫米。如果本参数被省略，默认为0。")] arg4: Option<i32>,
    #[arg(name = "下边距", explain = "单位为 0.1 毫米。如果本参数被省略，默认为0。")] arg5: Option<i32>,
    #[arg(name = "左边距", explain = "单位为 0.1 毫米。如果本参数被省略，默认为0。")] arg6: Option<i32>,
    #[arg(name = "右边距", explain = "单位为 0.1 毫米。如果本参数被省略，默认为0。")] arg7: Option<i32>,
) -> bool {
    crate::types::printer::prt_set_custom_paper_type(
        unit, arg1, arg2, arg3, arg4, arg5, arg6, arg7,
    )
}

#[edk::edk_cmd(
    name = "删除自定义纸张类型", eg = "DeleteCustomPaperType", owner_type = OWNER_PRINTER, level = high, symbol = "krnln_fnPrtDeleteCustomPaperType", const_name = CLASS_PRINTER_FN_PRT_DELETE_CUSTOM_PAPER_TYPE,
    explain = "删除指定自定义纸张类型。本方法仅在Windows NT/2000/XP下有效，且要求具有打印机驱动的完全控制权限。"
)]
pub fn class_printer_fn_prt_delete_custom_paper_type(
    unit: edk::UnitRef,
    #[arg(name = "自定义纸张类型名称")] arg1: &str,
) -> bool {
    crate::types::printer::prt_delete_custom_paper_type(unit, arg1)
}

#[edk::edk_cmd(
    name = "取自定义纸张大小", eg = "GetCustomPaperType", owner_type = OWNER_PRINTER, level = high, symbol = "krnln_fnPrtGetCustomPaperTypeSize", const_name = CLASS_PRINTER_FN_PRT_GET_CUSTOM_PAPER_TYPE_SIZE,
    explain = "取指定自定义纸张类型的纸张大小及边距，并写入后面的六个参数中。如果指定的自定义纸张类型不存在，返回“假”。本方法仅在Windows NT/2000/XP下有效，且要求具有打印机驱动的完全控制权限。"
)]
pub fn class_printer_fn_prt_get_custom_paper_type_size(
    unit: edk::UnitRef,
    #[arg(name = "自定义纸张类型名称")] arg1: &str,
    #[arg(name = "纸张宽度", explain = "单位为 0.1 毫米")] arg2: Option<edk::ByRef<'_, i32>>,
    #[arg(name = "纸张高度", explain = "单位为 0.1 毫米")] arg3: Option<edk::ByRef<'_, i32>>,
    #[arg(name = "上边距", explain = "单位为 0.1 毫米")] arg4: Option<edk::ByRef<'_, i32>>,
    #[arg(name = "下边距", explain = "单位为 0.1 毫米")] arg5: Option<edk::ByRef<'_, i32>>,
    #[arg(name = "左边距", explain = "单位为 0.1 毫米")] arg6: Option<edk::ByRef<'_, i32>>,
    #[arg(name = "右边距", explain = "单位为 0.1 毫米")] arg7: Option<edk::ByRef<'_, i32>>,
) -> bool {
    if let Some(ref r) = arg2 { r.set(0); }
    if let Some(ref r) = arg3 { r.set(0); }
    if let Some(ref r) = arg4 { r.set(0); }
    if let Some(ref r) = arg5 { r.set(0); }
    if let Some(ref r) = arg6 { r.set(0); }
    if let Some(ref r) = arg7 { r.set(0); }
    if let Some((w, h, top, bottom, left, right)) =
        crate::types::printer::prt_get_custom_paper_type_size(unit, arg1)
    {
        if let Some(ref r) = arg2 { r.set(w); }
        if let Some(ref r) = arg3 { r.set(h); }
        if let Some(ref r) = arg4 { r.set(top); }
        if let Some(ref r) = arg5 { r.set(bottom); }
        if let Some(ref r) = arg6 { r.set(left); }
        if let Some(ref r) = arg7 { r.set(right); }
        true
    } else {
        false
    }
}

#[edk::edk_cmd(
    name = "取所有纸张类型", eg = "SetCustomPaperType", owner_type = OWNER_PRINTER, level = high, symbol = "krnln_fnPrtGetCustomPaperTypes", const_name = CLASS_PRINTER_FN_PRT_GET_CUSTOM_PAPER_TYPES,
    explain = "取当前默认打印机所支持的所有纸张类型（包括系统定义纸张类型和自定义纸张类型），返回一维文本数组，其中存放了的各纸张类型的名称。本方法仅在Windows NT/2000/XP下有效。"
)]
pub fn class_printer_fn_prt_get_custom_paper_types(unit: edk::UnitRef) -> Vec<String> { crate::types::printer::prt_get_custom_paper_types(unit) }

#[edk::edk_cmd(
    name = "单位转换", eg = "UnitCnv", owner_type = OWNER_PRINTER, symbol = "krnln_fnPrinterUnitCnv", const_name = CLASS_PRINTER_FN_PRINTER_UNIT_CNV,
    explain = "将像素单位座标值转换到当前绘画单位，或将当前绘画单位座标值转换到像素单位。注意在执行本方法之前，必须已经开始打印"
)]
pub fn class_printer_fn_printer_unit_cnv(
    unit: edk::UnitRef,
    #[arg(name = "欲转换的座标值", explain = "提供欲转换的横向或纵向座标值")] arg1: i32,
    #[arg(name = "欲转换座标值的类型", explain = "可以为以下常量值之一： 1：#横向绘画单位； 2：#纵向绘画单位； 3：#横向像素单位； 4：#纵向像素单位。 根据所提供的类型值，将进行相反的单位转换，即将绘画单位转换到像素单位，将像素单位转换到绘画单位")] arg2: i32,
) -> i32 {
    crate::types::printer::prt_unit_cnv(unit, arg1, arg2)
}

#[edk::edk_cmd(
    name = "取设备名称", eg = "GetPrinterDeviceName", owner_type = OWNER_PRINTER, level = high, symbol = "krnln_fnPrinterGetDeviceName", const_name = CLASS_PRINTER_FN_PRINTER_GET_DEVICE_NAME,
    explain = "如果已经开始打印，则返回当前打印机设备的名称"
)]
pub fn class_printer_fn_printer_get_device_name(unit: edk::UnitRef) -> String { crate::types::printer::prt_get_device_name(unit) }
