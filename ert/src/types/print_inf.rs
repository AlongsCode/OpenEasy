//! 数据类型 39「打印设置信息」 (PrintInf)

use edk::abi::*;

static ELEMENTS: [LibDataTypeElement; 19] = [
    edk::edk_struct_field!("纸张类型", "Paper", SDT_INT, "本成员设置打印纸类型，可以为以下常量值之一： 0、#默认纸； 1、#A3纸(297x420毫米)； 2、#A4纸(210x297毫米)； 3、#A5纸(148x210毫米)； 4、#B4纸(250x354毫米)； 5、#B5纸(182x257毫米)； 6、#四开(215x275毫米)； 7、#十六开(146x215毫米)； 8、#三十二开(97x151毫米)； 9、#信纸(216x279毫米)； 10、#法律用纸(216x355毫米)； 11、#行政用纸(184x266毫米)； 12、#声明(140x216毫米)； 13、#小报(279x432毫米)； 14、#笔记(216x279毫米)； 15、#帐本(432x279毫米)； 16、#对开纸(216x330毫米)。\r\n    除了以上基本类型纸张，还支持以下扩展类型，这些类型值和其所对应纸张宽度与高度（单位毫米）列表如下：\r\n      1001: 216x279\r\n      1002: 279x432\r\n      1003: 432x279\r\n      1004: 216x355\r\n      1005: 140x216\r\n      1006: 184x267\r\n      1007: 297x420\r\n      1008: 210x297\r\n      1010: 148x210\r\n      1011: 257x364\r\n      1012: 182x257\r\n      1013: 216x330\r\n      1014: 215x275\r\n      1015: 254x355\r\n      1016: 279x432\r\n      1017: 216x279\r\n      1018: 98x225\r\n      1019: 105x241\r\n      1020: 114x263\r\n      1021: 121x279\r\n      1022: 127x292\r\n      1023: 432x558\r\n      1024: 558x863\r\n      1025: 863x1117\r\n      1026: 110x220\r\n      1027: 162x229\r\n      1028: 324x458\r\n      1029: 229x324\r\n      1030: 114x162\r\n      1031: 114x229\r\n      1032: 250x353\r\n      1033: 176x250\r\n      1034: 176x125\r\n      1035: 110x230\r\n      1036: 98x190\r\n      1037: 92x165\r\n      1038: 378x279\r\n      1039: 216x305\r\n      1040: 216x330\r\n      1041: 250x353\r\n      1042: 100x148\r\n      1043: 228x279\r\n      1044: 254x279\r\n      1045: 381x279\r\n      1046: 220x220\r\n      1049: 241x305\r\n      1050: 241x381\r\n      1051: 305x457\r\n      1052: 235x322\r\n      1053: 216x279\r\n      1054: 210x297\r\n      1055: 241x305\r\n      1056: 227x356\r\n      1057: 305x487\r\n      1058: 216x322\r\n      1059: 210x330\r\n      1060: 148x210\r\n      1061: 182x257\r\n      1062: 322x445\r\n      1063: 174x235\r\n      1064: 201x276\r\n      1065: 420x594\r\n      1066: 297x420\r\n      1067: 322x445\r\n      1068: 200x148\r\n      1069: 105x148\r\n      1070: 240x332\r\n      1071: 216x277\r\n      1072: 120x235\r\n      1073: 90x205\r\n      1074: 279x216\r\n      1075: 420x297\r\n      1076: 297x210\r\n      1077: 210x148\r\n      1078: 364x257\r\n      1079: 257x182\r\n      1080: 148x100\r\n      1081: 148x200\r\n      1082: 148x105\r\n      1083: 332x240\r\n      1084: 277x216\r\n      1085: 235x120\r\n      1086: 205x90\r\n      1087: 128x182\r\n      1088: 182x128\r\n      1089: 305x279\r\n      1090: 105x235\r\n      1091: 235x105\r\n      1092: 188x260\r\n      1093: 130x184\r\n      1094: 140x203\r\n      1095: 102x165\r\n      1096: 102x176\r\n      1097: 125x176\r\n      1098: 110x208\r\n      1099: 110x220\r\n      1100: 120x230\r\n      1101: 160x230\r\n      1102: 120x309\r\n      1103: 229x324\r\n      1104: 324x458\r\n      1105: 260x188\r\n      1106: 184x130\r\n      1107: 203x140\r\n      1108: 165x102\r\n      1109: 176x102\r\n      1110: 176x125\r\n      1111: 208x110\r\n      1112: 220x110\r\n      1113: 230x120\r\n      1114: 230x160\r\n      1115: 309x120\r\n      1116: 324x229\r\n      1117: 458x324\r\n      1118: 241x140\r\n      1119: 241x93\r\n    注意如果所选择纸张得不到打印机的支持，打印机将会自动选择最接近的纸张", ElementState::HAS_DEFAULT_VALUE, 0),
    edk::edk_struct_field!("纸张方向", "Orient", SDT_INT, "本成员设置打印纸的放置方向，可以为以下常量值之一： 0、#纵向； 1、#横向", ElementState::HAS_DEFAULT_VALUE, 0),
    edk::edk_struct_field!("左边距", "LeftMargin", SDT_INT, "本成员设置正文打印区到打印纸左边缘的距离，单位为0.1毫米", ElementState::HAS_DEFAULT_VALUE, 230),
    edk::edk_struct_field!("上边距", "TopMargin", SDT_INT, "本成员设置正文打印区到打印纸上边缘的距离，单位为0.1毫米", ElementState::HAS_DEFAULT_VALUE, 230),
    edk::edk_struct_field!("右边距", "RightMargin", SDT_INT, "本成员设置正文打印区到打印纸右边缘的距离，单位为0.1毫米", ElementState::HAS_DEFAULT_VALUE, 230),
    edk::edk_struct_field!("下边距", "BottomMargin", SDT_INT, "本成员设置正文打印区到打印纸下边缘的距离，单位为0.1毫米", ElementState::HAS_DEFAULT_VALUE, 230),
    edk::edk_struct_field!("页号位置", "PageNum", SDT_INT, "本成员设置是否打印页号及页号的打印位置。可以为以下常量值之一： 0、无页号；1、#上左页号； 2、#上中页号； 3、#上右页号； 4、#下左页号； 5、#下中页号； 6、#下右页号", ElementState::HAS_DEFAULT_VALUE, 0),
    edk::edk_struct_field!("打印份数", "PrintCopies", SDT_INT, "本成员设置打印时共打印的份数", ElementState::HAS_DEFAULT_VALUE, 1),
    edk::edk_struct_field!("首页打印页号", "FirstPageNum", SDT_INT, "本成员设置打印时首页的打印页号", ElementState::HAS_DEFAULT_VALUE, 1),
    edk::edk_struct_field!("是否打印到文件", "IsPrintIntoFile", SDT_BOOL, "本成员设置是否将打印数据输出到指定文件", ElementState::HAS_DEFAULT_VALUE, 0),
    edk::edk_struct_field!("打印文件名", "FileName", SDT_TEXT, "如果设置为打印到文件，本成员指定数据输出到的文件名"),
    edk::edk_struct_field!("自动填充", "AutoFill", SDT_BOOL, "本成员设置是否自动重复尾数据空行填充尾页空白。注意如果“每页打印行数”成员值大于零，本成员无效", ElementState::HAS_DEFAULT_VALUE, 0),
    edk::edk_struct_field!("自动添加表格线", "AutoAddLine", SDT_BOOL, "本成员设置打印时是否自动为单元格添加边框线", ElementState::HAS_DEFAULT_VALUE, 0),
    edk::edk_struct_field!("奇偶页方式", "PageMode", SDT_INT, "本成员可为以下常量值之一： 0、#全部页； 1、#仅打印奇数页； 2、#仅打印偶数页", ElementState::HAS_DEFAULT_VALUE, 0),
    edk::edk_struct_field!("打印范围方式", "RangeMode", SDT_INT, "本成员可为以下常量值之一： 0、#全部页； 1、#页范围； 2、#行范围", ElementState::HAS_DEFAULT_VALUE, 0),
    edk::edk_struct_field!("起始打印位置", "Begin", SDT_INT, "如果打印范围方式为“页范围”，本成员记录首页页号（页号从1开始）；如果打印范围方式为“行范围”，本成员记录首行行号；如果打印范围方式为“全部页”，本成员无效", ElementState::HAS_DEFAULT_VALUE, 1),
    edk::edk_struct_field!("结束打印位置", "End", SDT_INT, "如果打印范围方式为“页范围”，本成员记录末页页号（页号从1开始）；如果打印范围方式为“行范围”，本成员记录末行行号；如果打印范围方式为“全部页”，本成员无效。如果本成员值为 0 ，则将一直打印到所有数据行结束", ElementState::HAS_DEFAULT_VALUE, 0),
    edk::edk_struct_field!("每页打印行数", "LinesPrePage", SDT_INT, "本成员设置每页打印行数(不包含表头行),如果为0则表示根据页高自动判别", ElementState::HAS_DEFAULT_VALUE, 0),
    edk::edk_struct_field!("打印缩放比", "Scale", SDT_INT, "指定打印时所使用的缩放百分比，值为 -1、-2 或 20 到 1000 之间。其含义如下：\r\n-1：#缩放到纸宽。即自动压缩或扩张到纸张宽度打印；\r\n-2：#限定到纸宽。即：如果欲打印数据宽度超过纸张宽度，则自动压缩到纸张宽度，否则原样打印；\r\n20 - 1000：直接指定打印缩放百分比；\r\n如果指定为0，则默认为100", ElementState::HAS_DEFAULT_VALUE, 0),
];

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(39);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("打印设置信息"),
    eg_name: edk::cstr!("PrintInf"),
    explain: core::ptr::null(),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState::OS_WIN,
    unit_bmp_id: 0,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 0,
    property_begin: core::ptr::null(),
    get_interface: None,
    element_count: 19,
    element_begin: ELEMENTS.as_ptr(),
};
