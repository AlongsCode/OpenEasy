use edk::abi::*;
use super::OS_WL;

#[edk::edk_cmd(
    name = "相乘", eg = "mul", category = 2, state = CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), reserved = 17, symbol = "krnln_mul", const_name = MUL,
    explain = "返回两个数值的乘积，运算符号为“*”或“×”"
)]
pub fn mul(
    #[arg(name = "被乘数")] arg1: f64,
    #[arg(name = "乘数")] arg2: edk::Variadic<'_, f64>,
) -> f64 {
    let mut acc = arg1;
        for v in arg2.iter() {
            acc *= v;
        }
        acc
}

#[edk::edk_cmd(
    name = "相除", eg = "div", category = 2, state = CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), reserved = 18, symbol = "krnln_div", const_name = DIV,
    explain = "返回两个数值的商，运算符号为“/”或“÷”"
)]
pub fn div(
    #[arg(name = "被除数")] arg1: f64,
    #[arg(name = "除数")] arg2: edk::Variadic<'_, f64>,
) -> f64 {
    let mut acc = arg1;
        for d in arg2.iter() {
            if d == 0.0 {
                edk::host::report_error("除法运算中除数不能为零");
                return 0.0;
            }
            acc /= d;
        }
        acc
}

#[edk::edk_cmd(
    name = "整除", eg = "IDiv", category = 2, state = OS_WL, reserved = 33770, symbol = "krnln_fnIDiv", const_name = FN_I_DIV,
    explain = "求出两个数值的商，并返回其整数部分，运算符号为“\\”"
)]
pub fn fn_i_div(
    #[arg(name = "被除数")] arg1: f64,
    #[arg(name = "除数")] arg2: edk::Variadic<'_, f64>,
) -> f64 {
    let mut acc = arg1;
        for d in arg2.iter() {
            if d == 0.0 {
                edk::host::report_error("整除运算中除数不能为零");
                return 0.0;
            }
            acc = (acc / d).trunc();
        }
        acc
}

#[edk::edk_cmd(
    name = "求余数", eg = "mod", category = 2, state = OS_WL, reserved = 33771, symbol = "krnln_fnMod", const_name = FN_MOD,
    explain = "求出两个数值的商，并返回余数部分，运算符号为“%”或“Mod”"
)]
pub fn fn_mod(
    #[arg(name = "被除数")] arg1: f64,
    #[arg(name = "除数")] arg2: edk::Variadic<'_, f64>,
) -> f64 {
    let mut acc = arg1;
        for d in arg2.iter() {
            if d == 0.0 {
                edk::host::report_error("求余数运算中除数不能为零");
                return 0.0;
            }
            acc %= d;
        }
        acc
}

edk::edk_raw_cmd! {
    const_name: ADD, entry_name: add, name: "相加", eg: "add",
    explain: "运算符号为“+”，用途为：1、返回两个数值的和；2、将两个文本首尾连接起来，返回连接后的文本；3、将两个字节集首尾连接起来，返回连接后的字节集",
    category: 2,
    state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | OS_WL.raw() | CommandState::OS_UNIX.raw()),
    ret: SDT_ALL, reserved: 19, symbol: "krnln_add",
    args: [
        edk::edk_arg!("被加数或文本或字节集", SDT_ALL),
        edk::edk_arg!("加数或文本或字节集", SDT_ALL),
    ],
    body: |ret, args| {
    use crate::runtime::value;
            if args.is_empty() {
                value::write_null(ret);
                return;
            }
            match value::arg_type(&args[0]) {
                SDT_TEXT => {
                    let mut out = String::new();
                    for a in args {
                        if value::arg_type(a) == SDT_TEXT {
                            out.push_str(&value::read_text_lossy(a));
                        } else {
                            out.push_str(&value::format_mdata_debug(a));
                        }
                    }
                    value::write_text(ret, &out);
                }
                SDT_BIN => {
                    let mut buf = Vec::new();
                    for a in args {
                        buf.extend_from_slice(unsafe { value::read_bytes(a) });
                    }
                    value::write_bytes(ret, &buf);
                }
                _ => {
                    let mut sum = 0.0_f64;
                    for a in args {
                        sum += value::read_numeric_f64(a);
                    }
                    value::write_double(ret, sum);
                }
            }
    },
}

#[edk::edk_cmd(
    name = "相减", eg = "sub", category = 2, state = CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), reserved = 20, symbol = "krnln_sub", const_name = SUB,
    explain = "返回两个数值的差，运算符号为“-”"
)]
pub fn sub(
    #[arg(name = "被减数")] arg1: f64,
    #[arg(name = "减数")] arg2: edk::Variadic<'_, f64>,
) -> f64 {
    let mut acc = arg1;
        for v in arg2.iter() {
            acc -= v;
        }
        acc
}

#[edk::edk_cmd(
    name = "负", eg = "neg", category = 2, state = CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), reserved = 16, symbol = "krnln_neg", const_name = NEG,
    explain = "反转一个数值的正负符号并返回反转后的值，运算符号为“-”（放在表达式首）"
)]
pub fn neg(
    #[arg(name = "数值")] arg1: f64,
) -> f64 {
    -arg1
}

#[edk::edk_cmd(
    name = "取符号", eg = "sgn", category = 2, state = OS_WL, symbol = "krnln_fnSgn", const_name = FN_SGN,
    explain = "返回一个整数，如果小于零，表明给定数值为负；如果等于零，表明给定数值为零；如果大于零，表明给定数值为正"
)]
pub fn fn_sgn(
    #[arg(name = "欲取其符号的数值")] arg1: f64,
) -> i32 {
    if arg1 > 0.0 {
            1
        } else if arg1 < 0.0 {
            -1
        } else {
            0
        }
}

#[edk::edk_cmd(
    name = "取绝对值", eg = "abs", category = 2, state = OS_WL, symbol = "krnln_fnAbs", const_name = FN_ABS,
    explain = "如果所提供数值为字节型，则将直接返回该数值"
)]
pub fn fn_abs(
    #[arg(name = "欲取其绝对值的数值")] arg1: f64,
) -> f64 {
    arg1.abs()
}

#[edk::edk_cmd(
    name = "取整", eg = "int", category = 2, state = OS_WL, symbol = "krnln_fnInt", const_name = FN_INT,
    explain = "返回一个小数的整数部分。本命令与“绝对取整”命令不相同之处为：\r\n如果给定小数为负数，则本命令返回小于或等于该小数的第一个负整数，而“绝对取整”命令则会返回大于或等于该小数的第一个负整数。例如，本命令将 -7.8 转换成 -8，而“绝对取整”命令将 -7.8 转换成 -7"
)]
pub fn fn_int(
    #[arg(name = "欲取整的小数")] arg1: f64,
) -> i32 {
    crate::runtime::value::process_double(arg1).floor() as i32
}

#[edk::edk_cmd(
    name = "绝对取整", eg = "fix", category = 2, state = OS_WL, symbol = "krnln_fnFix", const_name = FN_FIX,
    explain = "返回一个小数的整数部分。本命令与“取整”命令不相同之处为：\r\n如果给定小数为负数，则本命令返回大于或等于该小数的第一个负整数，而“取整”命令则会返回小于或等于该小数的第一个负整数。例如，本命令将 -7.8 转换成 -7，而“取整”命令将 -7.8 转换成 -8"
)]
pub fn fn_fix(
    #[arg(name = "欲取整的小数")] arg1: f64,
) -> i32 {
    crate::runtime::value::process_double(arg1).trunc() as i32
}

#[edk::edk_cmd(
    name = "四舍五入", eg = "round", category = 2, state = OS_WL, symbol = "krnln_fnRound", const_name = FN_ROUND,
    explain = "返回按照指定的方式进行四舍五入运算的结果数值"
)]
pub fn fn_round(
    #[arg(name = "欲被四舍五入的数值")] arg1: f64,
    #[arg(name = "被舍入的位置", explain = "如果大于0，表示小数点右边应保留的位数；如果等于0，表示舍入到整数；如果小于0，表示小数点左边舍入到的位置。例如：四舍五入 (1056.65, 1) 返回 1056.7； 四舍五入 (1056.65, 0) 返回 1057； 四舍五入 (1056.65, -1) 返回 1060。如果省略本参数，则默认为0")] arg2: Option<i32>,
) -> f64 {
    crate::runtime::value::round_double(arg1, arg2.unwrap_or(0))
}

#[edk::edk_cmd(
    name = "求次方", eg = "pow", category = 2, state = OS_WL, symbol = "krnln_fnPow", const_name = FN_POW,
    explain = "返回指定数值的指定次方"
)]
pub fn fn_pow(
    #[arg(name = "欲求次方数值", explain = "参数值指定欲求其某次方的数值")] arg1: f64,
    #[arg(name = "次方数", explain = "参数值指定对欲求次方数值的运算指数")] arg2: f64,
) -> f64 {
    arg1.powf(arg2)
}

#[edk::edk_cmd(
    name = "求平方根", eg = "sqr", category = 2, state = OS_WL, symbol = "krnln_fnSqr", const_name = FN_SQR,
    explain = "返回指定参数的平方根"
)]
pub fn fn_sqr(
    #[arg(name = "欲求其平方根的数值", explain = "参数值如果小于零将导致计算错误")] arg1: f64,
) -> f64 {
    arg1.sqrt()
}

#[edk::edk_cmd(
    name = "求正弦", eg = "sin", category = 2, state = OS_WL, symbol = "krnln_fnSin", const_name = FN_SIN,
    explain = "返回指定角的正弦值"
)]
pub fn fn_sin(
    #[arg(name = "欲进行计算的角", explain = "所使用单位为弧度。为了将角度转换成弧度，请将角度乘以 #pi / 180。为了将弧度转换成角度，请将弧度乘以 180 / #pi。如果参数值大于等于 2 的 63 次方，或者小于等于 -2 的 63 次方，将导致计算溢出")] arg1: f64,
) -> f64 {
    arg1.sin()
}

#[edk::edk_cmd(
    name = "求余弦", eg = "cos", category = 2, state = OS_WL, symbol = "krnln_fnCos", const_name = FN_COS,
    explain = "返回指定角的余弦值"
)]
pub fn fn_cos(
    #[arg(name = "欲进行计算的角", explain = "所使用单位为弧度。为了将角度转换成弧度，请将角度乘以 #pi / 180。为了将弧度转换成角度，请将弧度乘以 180 / #pi。如果参数值大于等于 2 的 63 次方，或者小于等于 -2 的 63 次方，将导致计算溢出")] arg1: f64,
) -> f64 {
    arg1.cos()
}

#[edk::edk_cmd(
    name = "求正切", eg = "tan", category = 2, state = OS_WL, symbol = "krnln_fnTan", const_name = FN_TAN,
    explain = "返回指定角的正切值"
)]
pub fn fn_tan(
    #[arg(name = "欲进行计算的角", explain = "所使用单位为弧度。为了将角度转换成弧度，请将角度乘以 #pi / 180。为了将弧度转换成角度，请将弧度乘以 180 / #pi。如果参数值大于等于 2 的 63 次方，或者小于等于 -2 的 63 次方，将导致计算溢出")] arg1: f64,
) -> f64 {
    arg1.tan()
}

#[edk::edk_cmd(
    name = "求反正切", eg = "atn", category = 2, state = OS_WL, symbol = "krnln_fnAtn", const_name = FN_ATN,
    explain = "返回指定数的反正切值"
)]
pub fn fn_atn(
    #[arg(name = "欲求其反正切值的数值")] arg1: f64,
) -> f64 {
    arg1.atan()
}

#[edk::edk_cmd(
    name = "求自然对数", eg = "log", category = 2, state = OS_WL, symbol = "krnln_fnLog", const_name = FN_LOG,
    explain = "返回指定参数的自然对数值。自然对数是以 e 为底的对数。常量 #e 的值大约是 2.718282"
)]
pub fn fn_log(
    #[arg(name = "欲求其自然对数的数值")] arg1: f64,
) -> f64 {
    arg1.ln()
}

#[edk::edk_cmd(
    name = "求反对数", eg = "exp", category = 2, state = OS_WL, symbol = "krnln_fnExp", const_name = FN_EXP,
    explain = "返回 e（自然对数的底）的某次方"
)]
pub fn fn_exp(
    #[arg(name = "欲求其反对数的数值", explain = "如果参数值超过 709.782712893，将导致计算溢出")] arg1: f64,
) -> f64 {
    arg1.exp()
}

#[edk::edk_cmd(
    name = "是否运算正确", eg = "IsCalcOK", category = 2, state = OS_WL, symbol = "krnln_fnIsCalcOK", const_name = FN_IS_CALC_OK,
    explain = "对乘、除、“求次方”、“求平方根”、“求正弦值”、“求余弦值”、“求正切值”、“求反正切值”、“求自然对数”、“求反对数”等等数学运算命令所计算出来的双精度结果数值进行校验，如果该数值正确有效，返回真。如果该数值是运算错误或运算溢出后的结果，返回假"
)]
pub fn fn_is_calc_ok(
    #[arg(name = "欲校验的计算结果")] arg1: f64,
) -> bool {
    arg1.is_finite()
}

#[edk::edk_cmd(
    name = "置随机数种子", eg = "randomize", category = 2, state = OS_WL, symbol = "krnln_fnRandomize", const_name = FN_RANDOMIZE,
    explain = "为随机数生成器初始化一个种子值，不同的种子值将导致“取随机数”命令返回不同的随机数系列"
)]
pub fn fn_randomize(
    #[arg(name = "欲置入的种子数值", explain = "如果省略本参数，将默认使用当前计算机系统的时钟值")] arg1: Option<i32>,
) {
    crate::runtime::value::seed_random(arg1);
}

#[edk::edk_cmd(
    name = "取随机数", eg = "rnd", category = 2, state = OS_WL, symbol = "krnln_fnRnd", const_name = FN_RND,
    explain = "返回一个指定范围内的随机数值。在使用本命令取一系列的随机数之前，应该先使用“置随机数种子”命令为随机数生成器初始化一个种子值"
)]
pub fn fn_rnd(
    #[arg(name = "欲取随机数的最小值", explain = "参数必须大于或等于零。本参数如果被省略，默认为 0 ")] arg1: Option<i32>,
    #[arg(name = "欲取随机数的最大值", explain = "参数必须大于或等于零。本参数如果被省略，默认为无限")] arg2: Option<i32>,
) -> i32 {
    crate::runtime::value::next_random_range(arg1.unwrap_or(0), arg2.unwrap_or(i32::MAX))
}

#[edk::edk_cmd(
    name = "位取反", eg = "bnot", category = 4, state = OS_WL, level = secondary, symbol = "krnln_fnBNot", const_name = FN_B_NOT,
    explain = "将指定数值每一个比特位的值取反后返回。"
)]
pub fn fn_b_not(
    #[arg(name = "欲取反的数值")] arg1: i32,
) -> i32 {
    !arg1
}

#[edk::edk_cmd(
    name = "位与", eg = "band", category = 4, state = OS_WL, level = secondary, symbol = "krnln_fnBAnd", const_name = FN_B_AND,
    explain = "如两个数值有某共同比特位为1，则返回值的对应位也为1，否则为0。返回计算后的结果。"
)]
pub fn fn_b_and(
    #[arg(name = "位运算数值一")] arg1: i32,
    #[arg(name = "位运算数值二")] arg2: edk::Variadic<'_, i32>,
) -> i32 {
    let mut acc = arg1;
        for v in arg2.iter() {
            acc &= v;
        }
        acc
}

#[edk::edk_cmd(
    name = "位或", eg = "bor", category = 4, state = OS_WL, level = secondary, symbol = "krnln_fnBOr", const_name = FN_B_OR,
    explain = "如两个数值中有一个数值的某一比特位不为零，则返回值的对应位就为1，否则为0。返回计算后的结果。"
)]
pub fn fn_b_or(
    #[arg(name = "位运算数值一")] arg1: i32,
    #[arg(name = "位运算数值二")] arg2: edk::Variadic<'_, i32>,
) -> i32 {
    let mut acc = arg1;
        for v in arg2.iter() {
            acc |= v;
        }
        acc
}

#[edk::edk_cmd(
    name = "位异或", eg = "bxor", category = 4, state = OS_WL, level = secondary, symbol = "krnln_fnBXor", const_name = FN_B_XOR,
    explain = "如两个数值对应比特位的值不相等，则返回值的对应位就为1，否则为0。返回计算后的结果。"
)]
pub fn fn_b_xor(
    #[arg(name = "位运算数值一")] arg1: i32,
    #[arg(name = "位运算数值二")] arg2: edk::Variadic<'_, i32>,
) -> i32 {
    let mut acc = arg1;
        for v in arg2.iter() {
            acc ^= v;
        }
        acc
}

edk::edk_raw_cmd! {
    const_name: FN_VAL, entry_name: fn_val, name: "到数值", eg: "val",
    explain: "返回包含于文本内的数值，文本中是一个适当类型的数值，支持全角书写方式。本命令也可用作将其他类型的数据转换为双精度小数",
    category: 11, state: OS_WL, ret: SDT_DOUBLE, symbol: "krnln_fnVal",
    args: [edk::edk_arg!("待转换的文本或数值", SDT_ALL)],
    body: |ret, args| {
    use crate::runtime::value;
            value::write_double(ret, value::arg_f64(args, 0, 0.0));
    },
}

edk::edk_raw_cmd! {
    const_name: FN_U_NUM, entry_name: fn_u_num, name: "数值到大写", eg: "UNum",
    explain: "将数值转换为简体或繁体的大写形式，返回转换后的文本",
    category: 11, state: OS_WL, ret: SDT_TEXT, symbol: "krnln_fnUNum",
    args: [
        edk::edk_arg!("欲转换形式的数值", SDT_DOUBLE),
        edk::edk_arg!("是否转换为简体", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE, "如果参数值为假，则转换为繁体"),
    ],
    body: |ret, args| {
    use crate::runtime::value;
            let s = value::num_to_chinese_text(value::arg_f64(args, 0, 0.0), value::arg_bool(args, 1, false));
            value::write_text(ret, &s);
    },
}

edk::edk_raw_cmd! {
    const_name: FN_NUM_TO_RMB, entry_name: fn_num_to_rmb, name: "数值到金额", eg: "NumToRMB",
    explain: "将数值转换为金额的简体或繁体大写形式，返回转换后的文本",
    category: 11, state: OS_WL, ret: SDT_TEXT, symbol: "krnln_fnNumToRMB",
    args: [
        edk::edk_arg!("欲转换形式的数值", SDT_DOUBLE),
        edk::edk_arg!("是否转换为简体", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE, "如果参数值为假，则转换为繁体"),
    ],
    body: |ret, args| {
    use crate::runtime::value;
            let s = value::num_to_rmb_text(value::arg_f64(args, 0, 0.0), value::arg_bool(args, 1, false));
            value::write_text(ret, &s);
    },
}

edk::edk_raw_cmd! {
    const_name: FN_NUM_TO_TEXT, entry_name: fn_num_to_text, name: "数值到格式文本", eg: "NumToText",
    explain: "返回一个文本，代表指定数值被格式转换后的结果",
    category: 11, state: OS_WL, ret: SDT_TEXT, symbol: "krnln_fnNumToText",
    args: [
        edk::edk_arg!("欲转换为文本的数值", SDT_DOUBLE),
        edk::edk_arg!("小数保留位数", SDT_INT, ArgState::OPTIONAL, "如果大于0，表示小数点右边应四舍五入保留的位数；如果等于0，表示舍入到整数；如果小于0，表示小数点左边舍入到的位置。例如：数值到格式文本 (1056.65, 1, 假) 返回 “1056.7”； 数值到格式文本 (1056.65, 0, 假) 返回 “1057”； 数值到格式文本 (1056.65, -1, 假) 返回 “1060”。如果省略本参数，则默认为保留所有实际存在的小数位"),
        edk::edk_arg!("是否进行千分位分隔", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE, "如果参数值为真，数值文本的每个千分位上都将被自动插入一个逗号进行分隔"),
    ],
    body: |ret, args| {
    use crate::runtime::value;
            let val = value::arg_f64(args, 0, 0.0);
            let dec = if value::is_empty_arg(args, 1) {
                None
            } else {
                Some(value::arg_i32(args, 1, 0))
            };
            let use_comma = value::arg_bool(args, 2, false);
            let s = value::format_num_to_text(val, dec, use_comma);
            value::write_text(ret, &s);
    },
}

#[edk::edk_cmd(
    name = "取十六进制文本", eg = "GetHexText", category = 11, state = OS_WL, symbol = "krnln_fnHex", const_name = FN_HEX,
    explain = "返回一个文本，代表指定数值的十六进制形式"
)]
pub fn fn_hex(
    #[arg(name = "欲取进制文本的数值")] arg1: i32,
) -> String {
    format!("{:X}", arg1 as u32)
}

#[edk::edk_cmd(
    name = "取八进制文本", eg = "GetOctText", category = 11, state = OS_WL, symbol = "krnln_fnOct", const_name = FN_OCT,
    explain = "返回一个文本，代表指定数值的八进制形式"
)]
pub fn fn_oct(
    #[arg(name = "欲取进制文本的数值")] arg1: i32,
) -> String {
    format!("{:o}", arg1 as u32)
}

edk::edk_raw_cmd! {
    const_name: FN_TO_BYTE, entry_name: fn_to_byte, name: "到字节", eg: "ToByte",
    explain: "返回包含于文本内的字节值，文本中是一个适当类型的数值，支持全角书写方式。本命令也可用作将其他类型的数据转换为字节",
    category: 11, state: OS_WL, ret: SDT_BYTE, symbol: "krnln_fnToByte",
    args: [edk::edk_arg!("待转换的文本或数值", SDT_ALL)],
    body: |ret, args| {
    use crate::runtime::value;
            value::write_byte(ret, value::arg_i64(args, 0, 0) as u8);
    },
}

edk::edk_raw_cmd! {
    const_name: FN_TO_SHORT, entry_name: fn_to_short, name: "到短整数", eg: "ToShort",
    explain: "返回包含于文本内的短整数值，文本中是一个适当类型的数值，支持全角书写方式。本命令也可用作将其他类型的数据转换为短整数",
    category: 11, state: OS_WL, ret: SDT_SHORT, symbol: "krnln_fnToShort",
    args: [edk::edk_arg!("待转换的文本或数值", SDT_ALL)],
    body: |ret, args| {
    use crate::runtime::value;
            value::write_short(ret, value::arg_i64(args, 0, 0) as i16);
    },
}

edk::edk_raw_cmd! {
    const_name: FN_TO_INT, entry_name: fn_to_int, name: "到整数", eg: "ToInt",
    explain: "返回包含于文本内的整数值，文本中是一个适当类型的数值，支持全角书写方式。本命令也可用作将其他类型的数据转换为整数",
    category: 11, state: OS_WL, ret: SDT_INT, symbol: "krnln_fnToInt",
    args: [edk::edk_arg!("待转换的文本或数值", SDT_ALL)],
    body: |ret, args| {
    use crate::runtime::value;
            value::write_int(ret, value::arg_i64(args, 0, 0) as i32);
    },
}

edk::edk_raw_cmd! {
    const_name: FN_TO_LONG, entry_name: fn_to_long, name: "到长整数", eg: "ToLong",
    explain: "返回包含于文本内的长整数值，文本中是一个适当类型的数值，支持全角书写方式。本命令也可用作将其他类型的数据转换为长整数",
    category: 11, state: OS_WL, ret: SDT_INT64, symbol: "krnln_fnToLong",
    args: [edk::edk_arg!("待转换的文本或数值", SDT_ALL)],
    body: |ret, args| {
    use crate::runtime::value;
            value::write_int64(ret, value::arg_i64(args, 0, 0));
    },
}

edk::edk_raw_cmd! {
    const_name: FN_TO_FLOAT, entry_name: fn_to_float, name: "到小数", eg: "ToFloat",
    explain: "返回包含于文本内的小数值，文本中是一个适当类型的数值，支持全角书写方式。本命令也可用作将其他类型的数据转换为小数",
    category: 11, state: OS_WL, ret: SDT_FLOAT, symbol: "krnln_fnToFloat",
    args: [edk::edk_arg!("待转换的文本或数值", SDT_ALL)],
    body: |ret, args| {
    use crate::runtime::value;
            value::write_float(ret, value::arg_f64(args, 0, 0.0) as f32);
    },
}

#[edk::edk_cmd(
    name = "左移", eg = "shl", category = 4, state = OS_WL, level = secondary, symbol = "krnln_fnSHL", const_name = FN_SHL,
    explain = "将某整数的数据位左移指定位数，返回移动后的结果"
)]
pub fn fn_shl(
    #[arg(name = "欲移动的整数")] arg1: i32,
    #[arg(name = "欲移动的位数")] arg2: i32,
) -> i32 {
    if !(0..32).contains(&arg2) {
            0
        } else {
            ((arg1 as u32) << (arg2 as u32)) as i32
        }
}

#[edk::edk_cmd(
    name = "右移", eg = "shr", category = 4, state = OS_WL, level = secondary, symbol = "krnln_fnSHR", const_name = FN_SHR,
    explain = "将某整数的数据位右移指定位数，返回移动后的结果"
)]
pub fn fn_shr(
    #[arg(name = "欲移动的整数")] arg1: i32,
    #[arg(name = "欲移动的位数")] arg2: i32,
) -> i32 {
    if !(0..32).contains(&arg2) {
            0
        } else {
            ((arg1 as u32) >> (arg2 as u32)) as i32
        }
}

#[edk::edk_cmd(
    name = "合并整数", eg = "MakeLong", category = 4, state = OS_WL, level = secondary, symbol = "krnln_fnMAKELONG", const_name = FN_MAKELONG,
    explain = "将第一个整数的低16位放置到结果整数的低16位，将第二个整数的低16位放置到结果整数的高16位，以此合并成一个整数，并返回合并后的结果"
)]
pub fn fn_makelong(
    #[arg(name = "用作合并的整数1")] arg1: i32,
    #[arg(name = "用作合并的整数2")] arg2: i32,
) -> i32 {
    (((arg1 as u32) & 0xFFFF) | (((arg2 as u32) & 0xFFFF) << 16)) as i32
}

#[edk::edk_cmd(
    name = "合并短整数", eg = "MakeWord", category = 4, state = OS_WL, level = secondary, symbol = "krnln_fnMAKEWORD", const_name = FN_MAKEWORD,
    explain = "将第一个整数的低8位放置到结果短整数的低8位，将第二个整数的低8位放置到结果短整数的高8位，以此合并成一个短整数，并返回合并后的结果"
)]
pub fn fn_makeword(
    #[arg(name = "用作合并的整数1")] arg1: i32,
    #[arg(name = "用作合并的整数2")] arg2: i32,
) -> i16 {
    (((arg1 as u32) & 0xFF) | (((arg2 as u32) & 0xFF) << 8)) as i16
}

#[edk::edk_cmd(
    name = "二进制", eg = "binary", category = 11, state = OS_WL, reserved = 48, symbol = "krnln_binary", const_name = BINARY,
    explain = "计算返回所指定二进制文本常量对应的整数值. 本命令在编译时被直接预处理为整数型参量值,不影响程序执行效率."
)]
pub fn binary(
    #[arg(name = "二进制文本常量", explain = "本参数指定欲转换为整数的二进制文本常量")] arg1: &str,
) -> i32 {
    crate::runtime::value::parse_binary_i32(arg1)
}

#[edk::edk_cmd(
    name = "指针到平台整数", eg = "PointerToPlatformInt", category = 11, state = OS_WL, symbol = "krnln_fnPointerToPlatformInt", const_name = FN_POINTER_TO_PLATFORM_INT,
    explain = "读取地址处的一个平台整数，地址为零时返回零"
)]
pub fn fn_pointer_to_platform_int(
    #[arg(name = "地址", explain = "可读内存的地址")] arg1: edk::UIntPtr,
) -> edk::IntPtr {
    if arg1.0 == 0 {
            edk::IntPtr(0)
        } else {
            edk::IntPtr(unsafe { core::ptr::read_unaligned(arg1.0 as *const isize) })
        }
}
