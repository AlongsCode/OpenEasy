//! Text, pinyin, byte-string search/split, and Unicode EDK command descriptors.
//!
//! Implementations and unit tests live in `src/commands/ert_text/`.

use crate::runtime::command_buffer::HostText;
use crate::runtime::{pinyin, value};
use edk::abi::*;
use super::ert_text_impl::{pinyin_ops, search_replace, slice_chr, transform_comp, unicode_ops};
use super::OS_WL;

#[edk::edk_cmd(
    name = "近似等于", eg = "like", category = 3, state = OS_WL, reserved = 33769, symbol = "krnln_fnTextLikeEqu", const_name = FN_TEXT_LIKE_EQU,
    explain = "当比较文本在被比较文本的首部被包容时返回真，否则返回假，运算符号为“?=”或“≈”"
)]
pub fn fn_text_like_equ(#[arg(name = "被比较文本")] arg1: &str, #[arg(name = "比较文本")] arg2: &str) -> bool {
    arg1.starts_with(arg2)
}

#[edk::edk_cmd(
    name = "取所有发音", eg = "GetAllPY", category = 8, state = OS_WL, symbol = "krnln_fnGetAllPY", const_name = FN_GET_ALL_PY,
    explain = "返回包含指定汉字所有拼音编码的文本数组（支持多音字），目前仅支持国标汉字。返回的数组结果可以用“复制数组”命令保存到同类型数组变量"
)]
pub fn fn_get_all_py(
    #[arg(name = "欲取其拼音的汉字", explain = "只取用文本首部的第一个汉字，如果该文本首部不为国标汉字，命令将返回一个成员数目为 0 的空文本数组")] arg1: &str,
) -> Vec<String> {
    pinyin::get_all_py(arg1)
}

#[edk::edk_cmd(
    name = "取发音数目", eg = "GetPYCount", category = 8, state = OS_WL, symbol = "krnln_fnGetPYCount", const_name = FN_GET_PY_COUNT,
    explain = "返回指定汉字的发音数目"
)]
pub fn fn_get_py_count(
    #[arg(name = "欲取其发音数目的汉字", explain = "只取用文本首部的第一个汉字，如果该文本首部不为国标汉字，命令将返回 0")] arg1: &str,
) -> i32 {
    pinyin::get_py_count(arg1)
}

edk::edk_raw_cmd! {
    const_name: FN_GET_PY, entry_name: fn_get_py, name: "取拼音", eg: "GetPY",
    explain: "返回包含指定汉字的指定拼音编码的文本。如果该指定拼音编码不存在，将返回空文本。目前仅支持国标汉字。多音字的第一个发音为常用音",
    category: 8, state: OS_WL, ret: SDT_TEXT, symbol: "krnln_fnGetPY",
    args: [
        edk::edk_arg!("欲取其拼音编码的汉字", SDT_TEXT, ArgState::NONE, "只取用文本首部的第一个汉字，如果该文本首部不为国标汉字，命令将返回一个空文本"),
        edk::edk_arg!("欲取拼音编码的索引", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "应该在 1 到该汉字的发音数目之间。汉字的发音数目可以使用“取发音数目”命令取得", 1),
    ],
    fn: pinyin_ops::fn_get_py_impl,
}

edk::edk_raw_cmd! {
    const_name: FN_GET_SM, entry_name: fn_get_sm, name: "取声母", eg: "GetSM",
    explain: "返回包含指定汉字指定拼音编码的声母部分文本。如果指定拼音编码不存在或该汉字此发音无声母，将返回空文本。目前仅支持国标汉字",
    category: 8, state: OS_WL, ret: SDT_TEXT, symbol: "krnln_fnGetSM",
    args: [
        edk::edk_arg!("欲取其拼音编码的汉字", SDT_TEXT, ArgState::NONE, "只取用文本首部的第一个汉字，如果该文本首部不为国标汉字，命令将返回一个空文本"),
        edk::edk_arg!("欲取拼音编码的索引", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "应该在 1 到该汉字的发音数目之间。汉字的发音数目可以使用“取发音数目”命令取得", 1),
    ],
    fn: pinyin_ops::fn_get_sm_impl,
}

edk::edk_raw_cmd! {
    const_name: FN_GET_YM, entry_name: fn_get_ym, name: "取韵母", eg: "GetYM",
    explain: "返回包含指定汉字指定拼音编码的韵母部分文本。如果指定拼音编码不存在，将返回空文本。目前仅支持国标汉字",
    category: 8, state: OS_WL, ret: SDT_TEXT, symbol: "krnln_fnGetYM",
    args: [
        edk::edk_arg!("欲取其拼音编码的汉字", SDT_TEXT, ArgState::NONE, "只取用文本首部的第一个汉字，如果该文本首部不为国标汉字，命令将返回一个空文本"),
        edk::edk_arg!("欲取拼音编码的索引", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "应该在 1 到该汉字的发音数目之间。汉字的发音数目可以使用“取发音数目”命令取得", 1),
    ],
    fn: pinyin_ops::fn_get_ym_impl,
}

edk::edk_raw_cmd! {
    const_name: FN_COMP_PY, entry_name: fn_comp_py, name: "发音比较", eg: "CompPY",
    explain: "比较两段文本的发音，如果发音相同返回真，否则返回假。对于文本中的非国标汉字部分，将仅进行简单的值比较",
    category: 8, state: OS_WL, ret: SDT_BOOL, symbol: "krnln_fnCompPY",
    args: [
        edk::edk_arg!("待比较文本一", SDT_TEXT),
        edk::edk_arg!("待比较文本二", SDT_TEXT),
        edk::edk_arg!("是否支持南方音", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE, "为真则支持南方音。如果支持南方音，比较时将认为所有相近的发音都相同。如： n 和 l、 z 和 zh、 ie 和 ue 等等", 1),
        edk::edk_arg!("是否为模糊比较", SDT_BOOL, ArgState::OPTIONAL, "本参数为真时，当待比较文本一的发音在待比较文本二的首部被包容时即认为比较通过。如果被省略，默认值为假"),
    ],
    fn: pinyin_ops::fn_comp_py_impl,
}

edk::edk_raw_cmd! {
    const_name: FN_COMP_QUICK_CODE, entry_name: fn_comp_quick_code, name: "输入字比较", eg: "CompPYCode",
    explain: "将一个拼音输入字文本与另外一个普通文本比较，如果两者相符，返回真，否则返回假",
    category: 8, state: OS_WL, ret: SDT_BOOL, symbol: "krnln_fnCompQuickCode",
    args: [
        edk::edk_arg!("待比较拼音输入字", SDT_TEXT, ArgState::NONE, "拼音输入字有以下三类：\r\n  一、首拼及全拼类： 如：“jsj”匹配“计算机”，同时“jisuanji”也匹配“计算机”。系统自动判别该输入字具体是首拼方式还是全拼方式；\r\n  二、双拼类： 如：“jisrji”匹配“计算机”，双拼编码的方案与 Windows 系统下的双拼输入法一致；\r\n  三、自动判别类： 使用此类别需在拼音输入字的首部加一个半角字符用作判别：分号 (“;”) 代表首拼及全拼类，冒号 (“:”) 代表双拼类，如既不为分号也不为冒号，则默认为首拼及全拼类。如“jsj”、“;jsj”、“;jisuanji”、“:jisrji”都匹配“计算机”。\r\n  另：书写拼音输入字时的一些规则：\r\n  一、为了匹配目标文本中的大小写英文字母，请在相应位置处使用对应的大写英文字母。如：“jsjA”匹配“计算机a”、“计算机A”；\r\n  二、为了匹配目标文本中的半角数字，请在相应位置处使用该数字。如：“jsj1”匹配“计算机1”；\r\n  三、为了匹配目标文本中的汉字符号或不知道发音的汉字，请在相应位置处使用该汉字。如：“j算j1”匹配“计算机1”；\r\n  四、拼音输入字内不能包含除了“_”以外的所有其他半角符号"),
        edk::edk_arg!("待比较普通文本", SDT_TEXT),
        edk::edk_arg!("是否支持南方音", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE, "为真则支持南方音。如果支持南方音，比较时将认为所有相近的发音都相同。如： n 和 l、 z 和 zh、 ie 和 ue 等等", 1),
        edk::edk_arg!("拼音输入字类别", SDT_INT, ArgState::OPTIONAL, "参数值可以为以下常量之一： 1、#首拼及全拼； 2、#双拼； 3、#自动判别。 如果省略本参数，默认为“#自动判别”"),
    ],
    fn: pinyin_ops::fn_comp_quick_code_impl,
}

edk::edk_raw_cmd! {
    const_name: FN_LEN, entry_name: fn_len, name: "取文本长度", eg: "len",
    explain: "取文本型数据的长度，不包含结束0",
    category: 9, state: OS_WL, ret: SDT_INT, symbol: "krnln_fnLen",
    args: [edk::edk_arg!("文本数据", SDT_TEXT, ArgState::NONE, "参数值指定欲检查其长度的文本数据")],
    fn: slice_chr::fn_len_impl,
}

#[edk::edk_cmd(
    name = "取文本左边", eg = "left", category = 9, state = OS_WL, symbol = "krnln_fnLeft", const_name = FN_LEFT,
    explain = "返回一个文本，其中包含指定文本中从左边算起指定数量的字符"
)]
pub fn fn_left(#[arg(name = "欲取其部分的文本")] arg1: &str, #[arg(name = "欲取出字符的数目")] arg2: i32) -> HostText {
    slice_chr::left_text(arg1, arg2)
}

#[edk::edk_cmd(
    name = "取文本右边", eg = "right", category = 9, state = OS_WL, symbol = "krnln_fnRight", const_name = FN_RIGHT,
    explain = "返回一个文本，其中包含指定文本中从右边算起指定数量的字符"
)]
pub fn fn_right(#[arg(name = "欲取其部分的文本")] arg1: &str, #[arg(name = "欲取出字符的数目")] arg2: i32) -> HostText {
    slice_chr::right_text(arg1, arg2)
}

edk::edk_raw_cmd! {
    const_name: FN_MID, entry_name: fn_mid_entry, name: "取文本中间", eg: "mid",
    explain: "返回一个文本，其中包含指定文本中从指定位置算起指定数量的字符",
    category: 9, state: OS_WL, ret: SDT_TEXT, symbol: "krnln_fnMid",
    args: [
        edk::edk_arg!("欲取其部分的文本", SDT_TEXT),
        edk::edk_arg!("起始取出位置", SDT_INT, ArgState::NONE, "1为首位置，2为第2个位置，如此类推"),
        edk::edk_arg!("欲取出字符的数目", SDT_INT),
    ],
    fn: slice_chr::fn_mid_impl,
}

pub fn fn_mid(arg1: &str, arg2: i32, arg3: i32) -> HostText {
    slice_chr::mid_bytes(arg1.as_bytes(), arg2, arg3)
}

edk::edk_raw_cmd! {
    const_name: FN_CHR, entry_name: fn_chr, name: "字符", eg: "chr",
    explain: "返回一个文本，其中包含有与指定字符代码相关的字符",
    category: 9, state: OS_WL, ret: SDT_TEXT, symbol: "krnln_fnChr",
    args: [edk::edk_arg!("欲取其字符的字符代码", SDT_BYTE)],
    fn: slice_chr::fn_chr_impl,
}

edk::edk_raw_cmd! {
    const_name: FN_ASC, entry_name: fn_asc, name: "取代码", eg: "asc",
    explain: "返回文本中指定位置处字符的代码。如果指定位置超出文本长度，返回0",
    category: 9, state: OS_WL, ret: SDT_INT, symbol: "krnln_fnAsc",
    args: [
        edk::edk_arg!("欲取字符代码的文本", SDT_TEXT),
        edk::edk_arg!("欲取其代码的字符位置", SDT_INT, ArgState::OPTIONAL, "1为首位置，2为第2个位置，如此类推。如果本参数被省略，默认为首位置"),
    ],
    fn: slice_chr::fn_asc_impl,
}

edk::edk_raw_cmd! {
    const_name: FN_IN_STR, entry_name: fn_in_str, name: "寻找文本", eg: "InStr",
    explain: "返回一个整数值，指定一文本在另一文本中最先出现的位置，位置值从 1 开始。如果未找到，返回-1",
    category: 9, state: OS_WL, ret: SDT_INT, symbol: "krnln_fnInStr",
    args: [
        edk::edk_arg!("被搜寻的文本", SDT_TEXT),
        edk::edk_arg!("欲寻找的文本", SDT_TEXT),
        edk::edk_arg!("起始搜寻位置", SDT_INT, ArgState::OPTIONAL, "位置值从 1 开始。如果本参数被省略，默认为 1 "),
        edk::edk_arg!("是否不区分大小写", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE, "为真不区分大小写，为假区分"),
    ],
    fn: search_replace::fn_in_str_impl,
}

edk::edk_raw_cmd! {
    const_name: FN_IN_STR_REV, entry_name: fn_in_str_rev, name: "倒找文本", eg: "InStrRev",
    explain: "返回一个整数值，指定一文本在另一文本中最后出现的位置，位置值从 1 开始。如果未找到，返回-1",
    category: 9, state: OS_WL, ret: SDT_INT, symbol: "krnln_fnInStrRev",
    args: [
        edk::edk_arg!("被搜寻的文本", SDT_TEXT),
        edk::edk_arg!("欲寻找的文本", SDT_TEXT),
        edk::edk_arg!("起始搜寻位置", SDT_INT, ArgState::OPTIONAL, "位置值从 1 开始。如果本参数被省略，默认为从被搜寻文本的尾部开始"),
        edk::edk_arg!("是否不区分大小写", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE, "为真不区分大小写，为假区分"),
    ],
    fn: search_replace::fn_in_str_rev_impl,
}

#[edk::edk_cmd(
    name = "到大写", eg = "UCase", category = 9, state = OS_WL, symbol = "krnln_fnUCase", const_name = FN_U_CASE,
    explain = "将文本中的小写英文字母变换为大写，返回变换后的结果文本"
)]
pub fn fn_u_case(#[arg(name = "欲变换的文本")] arg1: &str) -> HostText { transform_comp::u_case(arg1) }

#[edk::edk_cmd(
    name = "到小写", eg = "LCase", category = 9, state = OS_WL, symbol = "krnln_fnLCase", const_name = FN_L_CASE,
    explain = "将文本中的大写英文字母变换为小写，返回变换后的结果文本"
)]
pub fn fn_l_case(#[arg(name = "欲变换的文本")] arg1: &str) -> HostText { transform_comp::l_case(arg1) }

#[edk::edk_cmd(
    name = "到全角", eg = "QJCase", category = 9, state = OS_WL, symbol = "krnln_fnQJCase", const_name = FN_QJ_CASE,
    explain = "将文本中的半角字母、空格或数字变换为全角，返回变换后的结果文本"
)]
pub fn fn_qj_case(#[arg(name = "欲变换的文本")] arg1: &str) -> String { value::to_fullwidth(arg1) }

#[edk::edk_cmd(
    name = "到半角", eg = "BJCase", category = 9, state = OS_WL, symbol = "krnln_fnBJCase", const_name = FN_BJ_CASE,
    explain = "将文本中的全角字母、空格或数字变换为半角，返回变换后的结果文本"
)]
pub fn fn_bj_case(#[arg(name = "欲变换的文本")] arg1: &str) -> String { value::to_halfwidth(arg1) }

edk::edk_raw_cmd! {
    const_name: FN_STR, entry_name: fn_str, name: "到文本", eg: "str",
    explain: "返回一个文本，代表指定数值、逻辑值或日期时间被转换后的结果。如果为文本数据，将被直接返回",
    category: 9, state: OS_WL, ret: SDT_TEXT, symbol: "krnln_fnStr",
    args: [edk::edk_arg!("待转换的数据", SDT_ALL, ArgState::RECEIVE_ALL_TYPE, "参数值只能为数值、逻辑值、字节集、日期时间或数值型数组")],
    fn: transform_comp::fn_str_impl,
}

#[edk::edk_cmd(
    name = "删首空", eg = "LTrim", category = 9, state = OS_WL, symbol = "krnln_fnLTrim", const_name = FN_L_TRIM,
    explain = "返回一个文本，其中包含被删除了首部全角或半角空格的指定文本"
)]
pub fn fn_l_trim(#[arg(name = "欲删除空格的文本")] arg1: &str) -> String { transform_comp::l_trim(arg1) }

#[edk::edk_cmd(
    name = "删尾空", eg = "RTrim", category = 9, state = OS_WL, symbol = "krnln_fnRTrim", const_name = FN_R_TRIM,
    explain = "返回一个文本，其中包含被删除了尾部全角或半角空格的指定文本"
)]
pub fn fn_r_trim(#[arg(name = "欲删除空格的文本")] arg1: &str) -> String { transform_comp::r_trim(arg1) }

#[edk::edk_cmd(
    name = "删首尾空", eg = "trim", category = 9, state = OS_WL, symbol = "krnln_fnTrim", const_name = FN_TRIM,
    explain = "返回一个文本，其中包含被删除了首部及尾部全角或半角空格的指定文本"
)]
pub fn fn_trim(#[arg(name = "欲删除空格的文本")] arg1: &str) -> String { transform_comp::trim(arg1) }

#[edk::edk_cmd(
    name = "删全部空", eg = "TrimAll", category = 9, state = OS_WL, symbol = "krnln_fnTrimAll", const_name = FN_TRIM_ALL,
    explain = "返回一个文本，其中包含被删除了所有全角或半角空格的指定文本"
)]
pub fn fn_trim_all(#[arg(name = "欲删除空格的文本")] arg1: &str) -> HostText { transform_comp::trim_all(arg1) }

#[edk::edk_cmd(
    name = "文本替换", eg = "ReplaceText", category = 9, state = OS_WL, symbol = "krnln_fnReplaceText", const_name = FN_REPLACE_TEXT,
    explain = "将指定文本的某一部分用其它的文本替换"
)]
pub fn fn_replace_text(
    #[arg(name = "欲被替换的文本")] arg1: &str,
    #[arg(name = "起始替换位置", explain = "替换的起始位置，1为首位置，2为第2个位置，如此类推")] arg2: i32,
    #[arg(name = "替换长度")] arg3: i32,
    #[arg(name = "用作替换的文本", explain = "如果本参数被省略，则删除文本中的指定部分")] arg4: Option<&str>,
) -> String {
    search_replace::replace_text(arg1, arg2, arg3, arg4)
}

edk::edk_raw_cmd! {
    const_name: FN_RP_SUB_TEXT, entry_name: fn_rp_sub_text, name: "子文本替换", eg: "RpSubText",
    explain: "返回一个文本，该文本中指定的子文本已被替换成另一子文本，并且替换发生的次数也是被指定的",
    category: 9, state: OS_WL, ret: SDT_TEXT, symbol: "krnln_fnRpSubText",
    args: [
        edk::edk_arg!("欲被替换的文本", SDT_TEXT),
        edk::edk_arg!("欲被替换的子文本", SDT_TEXT),
        edk::edk_arg!("用作替换的子文本", SDT_TEXT, ArgState::OPTIONAL, "如果本参数被省略，默认为空文本"),
        edk::edk_arg!("进行替换的起始位置", SDT_INT, ArgState::OPTIONAL, "参数值指定被替换子文本的起始搜索位置。如果省略，默认从 1 开始"),
        edk::edk_arg!("替换进行的次数", SDT_INT, ArgState::OPTIONAL, "参数值指定对子文本进行替换的次数。如果省略，默认进行所有可能的替换"),
        edk::edk_arg!("是否区分大小写", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE, "为真区分大小写，为假不区分", 1),
    ],
    fn: search_replace::fn_rp_sub_text_impl,
}

#[edk::edk_cmd(
    name = "取空白文本", eg = "space", category = 9, state = OS_WL, symbol = "krnln_fnSpace", const_name = FN_SPACE,
    explain = "返回具有指定数目半角空格的文本"
)]
pub fn fn_space(#[arg(name = "重复次数")] arg1: i32) -> HostText {
    HostText::filled(arg1.max(0) as usize, b' ')
}

#[edk::edk_cmd(
    name = "取重复文本", eg = "string", category = 9, state = OS_WL, symbol = "krnln_fnString", const_name = FN_STRING,
    explain = "返回一个文本，其中包含指定次数的文本重复结果"
)]
pub fn fn_string(
    #[arg(name = "重复次数")] arg1: i32,
    #[arg(name = "待重复文本", explain = "该文本将用于建立返回的文本。如果为空，将返回一个空文本")] arg2: &str,
) -> HostText {
    HostText::repeat(arg2.as_bytes(), arg1)
}

edk::edk_raw_cmd! {
    const_name: FN_STR_COMP, entry_name: fn_str_comp, name: "文本比较", eg: "StrComp",
    explain: "按无符号字节顺序比较两个文本，遇到首个不同字节或文本结束符即停止。小于、等于、大于时分别返回 -1、0、1。不区分大小写时只忽略英文字母 A 到 Z 的大小写。",
    category: 9, state: OS_WL, ret: SDT_INT, symbol: "krnln_fnStrComp",
    args: [
        edk::edk_arg!("待比较文本一", SDT_TEXT),
        edk::edk_arg!("待比较文本二", SDT_TEXT),
        edk::edk_arg!("是否区分大小写", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE, "为真区分大小写，为假不区分", 1),
    ],
    fn: transform_comp::fn_str_comp_impl,
}

edk::edk_raw_cmd! {
    const_name: FN_SPLIT, entry_name: fn_split, name: "分割文本", eg: "split",
    explain: "将指定文本进行分割，返回分割后的一维文本数组",
    category: 9, state: CommandState(OS_WL.raw() | CommandState::RETURN_ARRAY.raw()), ret: SDT_TEXT, symbol: "krnln_fnSplit",
    args: [
        edk::edk_arg!("待分割文本", SDT_TEXT, ArgState::NONE, "如果参数值是一个长度为零的文本，则返回一个空数组，即没有任何成员的数组"),
        edk::edk_arg!("用作分割的文本", SDT_TEXT, ArgState::DEFAULT_VALUE_EMPTY, "参数值用于标识子文本边界。如果被省略，则默认使用半角逗号字符作为分隔符。如果是一个长度为零的文本，则返回的数组仅包含一个成员，即完整的“待分割文本”"),
        edk::edk_arg!("要返回的子文本数目", SDT_INT, ArgState::DEFAULT_VALUE_EMPTY, "如果被省略，则默认返回所有的子文本"),
    ],
    fn: search_replace::fn_split_impl,
}

#[edk::edk_cmd(
    name = "文本到UTF8", eg = "StrToUTF8", category = 9, state = OS_WL, symbol = "krnln_fnStrToUTF8", const_name = FN_STR_TO_UTF8,
    explain = "将所指定文本转换到UTF8格式后返回,注意所返回UTF8文本数据包括结束零字符."
)]
pub fn fn_str_to_utf8(#[arg(name = "待转换的文本", explain = "提供待转换到UTF8格式的文本")] arg1: &str) -> &[u8] {
    arg1.as_bytes()
}

#[edk::edk_cmd(
    name = "UTF8到文本", eg = "UTF8ToStr", category = 9, state = OS_WL, symbol = "krnln_fnUTF8ToStr", const_name = FN_UTF8_TO_STR,
    explain = "将所指定UTF8文本数据转换到通常文本后返回"
)]
pub fn fn_utf8_to_str(#[arg(name = "待转换的UTF8文本数据", explain = "提供待转换到通常文本的UTF8文本数据")] arg1: &[u8]) -> HostText {
    unicode_ops::utf8_to_str(arg1)
}

#[edk::edk_cmd(
    name = "文本到UTF16", eg = "StrToUTF16", category = 9, state = OS_WL, symbol = "krnln_fnStrToUTF16", const_name = FN_STR_TO_UTF16,
    explain = "将所指定文本转换到UTF16格式后返回,注意所返回UTF16文本数据包括结束零字符."
)]
pub fn fn_str_to_utf16(#[arg(name = "待转换的文本", explain = "提供待转换到UTF16格式的文本")] arg1: &str) -> edk::Bytes {
    unicode_ops::str_to_utf16(arg1)
}

#[edk::edk_cmd(
    name = "UTF16到文本", eg = "UTF16ToStr", category = 9, state = OS_WL, symbol = "krnln_fnUTF16ToStr", const_name = FN_UTF16_TO_STR,
    explain = "将所指定UTF16文本数据转换到通常文本后返回"
)]
pub fn fn_utf16_to_str(#[arg(name = "待转换的UTF16文本数据", explain = "提供待转换到通常文本的UTF16文本数据")] arg1: &[u8]) -> String {
    unicode_ops::utf16_to_str(arg1)
}

#[edk::edk_cmd(
    name = "取码点", eg = "codePointAt", category = 9, state = OS_WL, symbol = "krnln_fnCodePointAt", const_name = FN_CODE_POINT_AT,
    explain = "按 Unicode 字符位置返回文本中指定位置处字符的 Unicode 码点（正整数型，范围 0..0x10FFFF）。位置从 1 开始；超出字符数或小于 1 返回 0。"
)]
pub fn fn_code_point_at(
    #[arg(name = "欲取码点的文本")] arg1: &str,
    #[arg(name = "欲取其码点的字符位置", explain = "按 Unicode 字符计数，1 为首字符，2 为第 2 个字符，省略默认为 1")] arg2: Option<i32>,
) -> u32 {
    unicode_ops::code_point_at(arg1, arg2)
}

#[edk::edk_cmd(
    name = "码点字符", eg = "fromCodePoint", category = 9, state = OS_WL, symbol = "krnln_fnFromCodePoint", const_name = FN_FROM_CODE_POINT,
    explain = "将指定的 Unicode 码点（正整数型，0x1..0x10FFFF，不含 UTF-16 代理区）编码为对应的 UTF-8 文本返回；码点为 0 或非法时返回空文本。"
)]
pub fn fn_from_code_point(
    #[arg(name = "Unicode码点", explain = "欲转换的 Unicode 标量码点，如 0x4E2D 对应“中”，0x1F600 对应“😀”")] arg1: u32,
) -> HostText {
    unicode_ops::from_code_point(arg1)
}

#[edk::edk_cmd(
    name = "取字符数", eg = "charLen", category = 9, state = OS_WL, symbol = "krnln_fnCharLen", const_name = FN_CHAR_LEN,
    explain = "返回文本中 Unicode 字符（码点）的数量，与按字节计数的“取文本长度”区分。例如“中A😀”返回 3。"
)]
pub fn fn_char_len(#[arg(name = "文本数据")] arg1: &str) -> i32 { unicode_ops::char_len(arg1) }

#[edk::edk_cmd(
    name = "取字符中间", eg = "charMid", category = 9, state = OS_WL, symbol = "krnln_fnCharMid", const_name = FN_CHAR_MID,
    explain = "按 Unicode 字符位置与数量从文本中间截取子文本，不会切碎多字节 UTF-8 字符。"
)]
pub fn fn_char_mid(
    #[arg(name = "欲取其部分的文本")] arg1: &str,
    #[arg(name = "起始字符位置", explain = "按 Unicode 字符计数，1 为首字符")] arg2: i32,
    #[arg(name = "欲取出字符的数目")] arg3: i32,
) -> HostText {
    unicode_ops::char_mid(arg1, arg2, arg3)
}
