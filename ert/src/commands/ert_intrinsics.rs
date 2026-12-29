use edk::abi::*;
use super::OS_WL;

edk::edk_raw_cmd! {
    const_name: IFE, entry_name: ife, name: "如果", eg: "ife",
    explain: "本命令根据提供的逻辑参数的值，来决定是否改变程序的执行位置，如果提供的逻辑参数值为真，程序继续顺序向下执行，否则跳转到左侧箭头线指向的命令处去执行",
    state: CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), reserved: 1, bitmap: (3, 2), symbol: "krnln_ife",
    args: [edk::edk_arg!("条件", SDT_BOOL, ArgState::NONE, "本条件值的结果决定下一步程序执行位置", 0, (5, 3))],
    noop,
}

edk::edk_raw_cmd! {
    const_name: EDK_KRNLN_CMD_1, entry_name: edk_krnln_cmd_1, name: "如果真", eg: "if",
    explain: "本命令根据提供的逻辑参数的值，来决定是否改变程序的执行位置，如果提供的逻辑参数值为真，程序继续顺序向下执行，否则跳转到左侧箭头线指向的命令处去执行。同“如果”命令相比，本命令没有为假时的程序部分",
    state: CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), reserved: 2, bitmap: (3, 2),
    symbol: "edk_krnln_cmd_1",
    args: [edk::edk_arg!("条件", SDT_BOOL, ArgState::NONE, "本条件值的结果决定下一步程序执行位置", 0, (5, 3))],
    noop,
}

edk::edk_raw_cmd! {
    const_name: EDK_KRNLN_CMD_2, entry_name: edk_krnln_cmd_2, name: "判断", eg: "switch",
    explain: "本命令根据提供的逻辑参数的值，来决定是否改变程序的执行位置，如果提供的逻辑参数值为真，程序继续顺序向下执行，否则跳转到下一分支处去继续判断",
    state: CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), reserved: 3, bitmap: (3, 2),
    symbol: "edk_krnln_cmd_2",
    args: [edk::edk_arg!("条件", SDT_BOOL, ArgState::NONE, "本条件值的结果决定下一步程序执行位置", 0, (5, 3))],
    noop,
}

edk::edk_raw_cmd! {
    const_name: EDK_KRNLN_CMD_3, entry_name: edk_krnln_cmd_3, name: "判断循环首", eg: "while",
    explain: "本命令根据提供的逻辑参数的值，来决定是否进入循环。如果提供的逻辑参数值为真，程序顺序执行下一条命令进入循环，否则跳转到本命令所对应的“判断循环尾”命令的下一条命令处以跳出循环",
    state: CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), reserved: 4, bitmap: (8, 3),
    symbol: "edk_krnln_cmd_3",
    args: [edk::edk_arg!("条件", SDT_BOOL, ArgState::NONE, "本条件值的结果决定下一步程序执行位置", 0, (5, 3))],
    noop,
}

edk::edk_raw_cmd! {
    const_name: WEND, entry_name: wend, name: "判断循环尾", eg: "wend",
    explain: "执行本命令将返回到对应的“判断循环首”命令处继续进行循环。",
    state: CommandState(CommandState::HIDDEN.raw() | OS_WL.raw() | CommandState::OS_UNIX.raw()), reserved: 5,
    bitmap: (11, 3), symbol: "krnln_wend",
    noop,
}

edk::edk_raw_cmd! {
    const_name: DO_WHILE, entry_name: do_while, name: "循环判断首", eg: "DoWhile",
    explain: "执行本命令后将顺序执行下一条命令进入程序循环。",
    state: CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), reserved: 6, bitmap: (8, 3),
    symbol: "krnln_DoWhile",
    noop,
}

edk::edk_raw_cmd! {
    const_name: LOOP_ITEM, entry_name: loop_item, name: "循环判断尾", eg: "loop",
    explain: "本命令根据提供的逻辑参数的值，来决定是否返回到循环首部继续进行循环。如果提供的逻辑参数值为真，程序返回到对应的“循环判断首”命令处继续进行循环，否则顺序执行下一条命令退出本程序循环。",
    state: CommandState(CommandState::HIDDEN.raw() | OS_WL.raw() | CommandState::OS_UNIX.raw()), reserved: 7,
    bitmap: (11, 3), symbol: "krnln_loop",
    args: [edk::edk_arg!("条件", SDT_BOOL, ArgState::NONE, "本条件值的结果决定下一步程序执行位置", 0, (5, 3))],
    noop,
}

edk::edk_raw_cmd! {
    const_name: COUNTER, entry_name: counter, name: "计次循环首", eg: "counter",
    explain: "执行本命令将把循环体内的命令重复执行指定的次数。提供的整数参数值决定将重复执行的次数",
    state: CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), reserved: 10, bitmap: (8, 3),
    symbol: "krnln_counter",
    args: [
        edk::edk_arg!("循环次数", SDT_INT, ArgState::NONE, "本数值指定执行计次循环体内所有命令的次数，必须大于等于零"),
        edk::edk_arg!("已循环次数记录变量", SDT_INT, ArgState(ArgState::OPTIONAL.raw() | ArgState::RECEIVE_VAR.raw()), "本数值型变量用作记录当前循环首已经被进入过的次数（从 1 开始），程序可以直接取用此变量中的值"),
    ],
    noop,
}

edk::edk_raw_cmd! {
    const_name: COUNTER_LOOP, entry_name: counter_loop, name: "计次循环尾", eg: "CounterLoop",
    explain: "如果计次循环的循环次数未到，执行本命令将返回到对应的“计次循环首”命令处继续进行循环，否则将顺序执行下一条命令退出本计次循环。",
    state: CommandState(CommandState::HIDDEN.raw() | OS_WL.raw() | CommandState::OS_UNIX.raw()), reserved: 11,
    bitmap: (11, 3), symbol: "krnln_CounterLoop",
    noop,
}

edk::edk_raw_cmd! {
    const_name: EDK_KRNLN_CMD_9, entry_name: edk_krnln_cmd_9, name: "变量循环首", eg: "for",
    explain: "执行本命令将利用变量对循环体内的命令进行循环执行。第一次执行此命令时将使用“变量起始值”参数初始化“循环变量”参数所指定的变量。每次（包括第一次）执行到此命令处都将判断循环变量内的值是否已经超过“变量目标值”参数所指定的值，如已超过，则跳转到对应的“变量循环尾”命令的下一条命令处继续执行，否则顺序执行下一条语句继续进行循环",
    state: CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), reserved: 8, bitmap: (8, 3),
    symbol: "edk_krnln_cmd_9",
    args: [
        edk::edk_arg!("变量起始值", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "定义循环变量的起始数值", 1),
        edk::edk_arg!("变量目标值", SDT_INT, ArgState::NONE, "定义循环变量的目标数值，在循环首部如果发现变量值已超出此目标值时将跳出循环"),
        edk::edk_arg!("变量递增值", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "每次执行到循环尾部时都将把此值加入到循环变量中去，此值可为正数或负数，如为正数则递增，为负数则递减", 1),
        edk::edk_arg!("循环变量", SDT_INT, ArgState(ArgState::OPTIONAL.raw() | ArgState::RECEIVE_VAR.raw()), "本数值型变量将用作控制循环执行次数，在循环尾部将自动递增或递减该变量内的数值。如果被省略，命令将自动使用内部临时变量"),
    ],
    noop,
}

edk::edk_raw_cmd! {
    const_name: NEXT, entry_name: next, name: "变量循环尾", eg: "next",
    explain: "将在对应的“变量循环首”命令中所指定的数值变量递增或递减指定的值后返回到循环首部继续执行",
    state: CommandState(CommandState::HIDDEN.raw() | OS_WL.raw() | CommandState::OS_UNIX.raw()), reserved: 9,
    bitmap: (11, 3), symbol: "krnln_next",
    noop,
}

edk::edk_raw_cmd! {
    const_name: EDK_KRNLN_CMD_11, entry_name: edk_krnln_cmd_11, name: "到循环尾", eg: "continue",
    explain: "本命令转移当前程序执行位置到当前所处循环体的循环尾语句处",
    state: CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), reserved: 12, bitmap: (16, 2),
    symbol: "edk_krnln_cmd_11",
    noop,
}

edk::edk_raw_cmd! {
    const_name: EDK_KRNLN_CMD_12, entry_name: edk_krnln_cmd_12, name: "跳出循环", eg: "break",
    explain: "本命令转移当前程序执行位置到当前所处循环体循环尾语句的下一条语句处",
    state: CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), reserved: 13, bitmap: (17, 2),
    symbol: "edk_krnln_cmd_12",
    noop,
}

edk::edk_raw_cmd! {
    const_name: EDK_KRNLN_CMD_13, entry_name: edk_krnln_cmd_13, name: "返回", eg: "return",
    explain: "本命令转移当前程序执行位置到调用本子程序语句的下一条语句处,并可根据需要返回一个值到子程序调用处",
    state: CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), reserved: 14, bitmap: (19, 2),
    symbol: "edk_krnln_cmd_13",
    args: [edk::edk_arg!("返回到调用方的值", SDT_ALL, ArgState::OPTIONAL)],
    noop,
}

edk::edk_raw_cmd! {
    const_name: EDK_KRNLN_CMD_38, entry_name: edk_krnln_cmd_38, name: "等于",
    explain: "被比较值与比较值相同时返回真，否则返回假，运算符号为“=”或“==”",
    category: 3, state: CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), ret: SDT_BOOL, reserved: 21,
    symbol: "edk_krnln_cmd_38",
    args: [
        edk::edk_arg!("被比较值", SDT_ALL),
        edk::edk_arg!("比较值", SDT_ALL, ArgState::NONE, "比较值的数据类型必须与“被比较值”一致或者可以相互转换"),
    ],
    body: |ret, args| {
    use core::cmp::Ordering;
            use crate::runtime::value;
            let ok = args.len() >= 2 && value::compare_mdata(&args[0], &args[1]) == Some(Ordering::Equal);
            value::write_bool(ret, ok);
    },
}

edk::edk_raw_cmd! {
    const_name: EDK_KRNLN_CMD_39, entry_name: edk_krnln_cmd_39, name: "不等于",
    explain: "被比较值与比较值不相同时返回真，否则返回假，运算符号为“<>”或“!=”或“≠”",
    category: 3, state: CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), ret: SDT_BOOL, reserved: 22,
    symbol: "edk_krnln_cmd_39",
    args: [
        edk::edk_arg!("被比较值", SDT_ALL),
        edk::edk_arg!("比较值", SDT_ALL, ArgState::NONE, "比较值的数据类型必须与“被比较值”一致或者可以相互转换"),
    ],
    body: |ret, args| {
    use core::cmp::Ordering;
            use crate::runtime::value;
            let ok = args.len() >= 2 && value::compare_mdata(&args[0], &args[1]) != Some(Ordering::Equal);
            value::write_bool(ret, ok);
    },
}

edk::edk_raw_cmd! {
    const_name: EDK_KRNLN_CMD_40, entry_name: edk_krnln_cmd_40, name: "小于",
    explain: "被比较值小于比较值时返回真，否则返回假，运算符号为“<”",
    category: 3, state: CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), ret: SDT_BOOL, reserved: 23,
    symbol: "edk_krnln_cmd_40",
    args: [
        edk::edk_arg!("被比较值", SDT_ALL, ArgState::NONE, "被比较值的数据类型可以为数值型、日期时间型、文本型"),
        edk::edk_arg!("比较值", SDT_ALL, ArgState::NONE, "比较值的数据类型可以为数值型、日期时间型、文本型，且必须与“被比较值”一致或者可以相互转换"),
    ],
    body: |ret, args| {
    use core::cmp::Ordering;
            use crate::runtime::value;
            let ok = args.len() >= 2 && value::compare_mdata(&args[0], &args[1]) == Some(Ordering::Less);
            value::write_bool(ret, ok);
    },
}

edk::edk_raw_cmd! {
    const_name: EDK_KRNLN_CMD_41, entry_name: edk_krnln_cmd_41, name: "大于",
    explain: "被比较值大于比较值时返回真，否则返回假，运算符号为“>”",
    category: 3, state: CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), ret: SDT_BOOL, reserved: 24,
    symbol: "edk_krnln_cmd_41",
    args: [
        edk::edk_arg!("被比较值", SDT_ALL, ArgState::NONE, "被比较值的数据类型可以为数值型、日期时间型、文本型"),
        edk::edk_arg!("比较值", SDT_ALL, ArgState::NONE, "比较值的数据类型可以为数值型、日期时间型、文本型，且必须与“被比较值”一致或者可以相互转换"),
    ],
    body: |ret, args| {
    use core::cmp::Ordering;
            use crate::runtime::value;
            let ok = args.len() >= 2 && value::compare_mdata(&args[0], &args[1]) == Some(Ordering::Greater);
            value::write_bool(ret, ok);
    },
}

edk::edk_raw_cmd! {
    const_name: EDK_KRNLN_CMD_42, entry_name: edk_krnln_cmd_42, name: "小于或等于",
    explain: "被比较值小于或等于比较值时返回真，否则返回假，运算符号为“<=”或“≤”",
    category: 3, state: CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), ret: SDT_BOOL, reserved: 25,
    symbol: "edk_krnln_cmd_42",
    args: [
        edk::edk_arg!("被比较值", SDT_ALL, ArgState::NONE, "被比较值的数据类型可以为数值型、日期时间型、文本型"),
        edk::edk_arg!("比较值", SDT_ALL, ArgState::NONE, "比较值的数据类型可以为数值型、日期时间型、文本型，且必须与“被比较值”一致或者可以相互转换"),
    ],
    body: |ret, args| {
    use core::cmp::Ordering;
            use crate::runtime::value;
            let ok = args.len() >= 2
                && matches!(
                    value::compare_mdata(&args[0], &args[1]),
                    Some(Ordering::Less | Ordering::Equal)
                );
            value::write_bool(ret, ok);
    },
}

edk::edk_raw_cmd! {
    const_name: EDK_KRNLN_CMD_43, entry_name: edk_krnln_cmd_43, name: "大于或等于",
    explain: "被比较值大于或等于比较值时返回真，否则返回假，运算符号为“>=”或“≥”",
    category: 3, state: CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), ret: SDT_BOOL, reserved: 26,
    symbol: "edk_krnln_cmd_43",
    args: [
        edk::edk_arg!("被比较值", SDT_ALL, ArgState::NONE, "被比较值的数据类型可以为数值型、日期时间型、文本型"),
        edk::edk_arg!("比较值", SDT_ALL, ArgState::NONE, "比较值的数据类型可以为数值型、日期时间型、文本型，且必须与“被比较值”一致或者可以相互转换"),
    ],
    body: |ret, args| {
    use core::cmp::Ordering;
            use crate::runtime::value;
            let ok = args.len() >= 2
                && matches!(
                    value::compare_mdata(&args[0], &args[1]),
                    Some(Ordering::Greater | Ordering::Equal)
                );
            value::write_bool(ret, ok);
    },
}

#[edk::edk_cmd(
    name = "并且", eg = "and", category = 3, state = CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), reserved = 27, symbol = "edk_krnln_cmd_45", const_name = EDK_KRNLN_CMD_45,
    explain = "如果所提供的两个参数逻辑值都为真则返回真，否则返回假，运算符号为“&&”或“And”或“且”"
)]
pub fn edk_krnln_cmd_45(
    #[arg(name = "逻辑值一")] arg1: bool,
    #[arg(name = "逻辑值二")] arg2: edk::Variadic<'_, bool>,
) -> bool {
    arg1 && arg2.iter().all(|v| v)
}

#[edk::edk_cmd(
    name = "或者", eg = "or", category = 3, state = CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), reserved = 28, symbol = "edk_krnln_cmd_46", const_name = EDK_KRNLN_CMD_46,
    explain = "如果所提供的两个参数逻辑值中任意有一个为真则返回真，否则返回假，运算符号为“||”或“Or”或“或”"
)]
pub fn edk_krnln_cmd_46(
    #[arg(name = "逻辑值一")] arg1: bool,
    #[arg(name = "逻辑值二")] arg2: edk::Variadic<'_, bool>,
) -> bool {
    arg1 || arg2.iter().any(|v| v)
}

#[edk::edk_cmd(
    name = "取反", eg = "not", category = 3, state = CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), reserved = 29, symbol = "edk_krnln_cmd_47", const_name = EDK_KRNLN_CMD_47,
    explain = "如果参数值为真则返回假，如果参数值为假则返回真"
)]
pub fn edk_krnln_cmd_47(
    #[arg(name = "被反转的逻辑值")] arg1: bool,
) -> bool {
    !arg1
}

edk::edk_raw_cmd! {
    const_name: SET, entry_name: set, name: "赋值", eg: "set",
    explain: "将指定的常数、常数集、常量、资源、对象或者变量赋于到指定的变量或变量数组中去。运算符号为“=”",
    category: 5, state: CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), reserved: 30, symbol: "krnln_set",
    args: [
        edk::edk_arg!("被赋值的变量或变量数组", SDT_ALL, ArgState::RECEIVE_VAR_OR_ARRAY),
        edk::edk_arg!("用作赋于的值或资源", SDT_ALL, ArgState::RECEIVE_ALL_TYPE),
    ],
    noop,
}

edk::edk_raw_cmd! {
    const_name: STORE, entry_name: store, name: "连续赋值", eg: "store",
    explain: "将指定的常数、常数集、常量、资源、对象或者变量赋于到一系列变量或变量数组中去",
    category: 5,
    state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | OS_WL.raw() | CommandState::OS_UNIX.raw()),
    reserved: 31, symbol: "krnln_store",
    args: [
        edk::edk_arg!("用作赋于的值或资源", SDT_ALL, ArgState::RECEIVE_ALL_TYPE),
        edk::edk_arg!("被赋值的变量或变量数组", SDT_ALL, ArgState::RECEIVE_VAR_OR_ARRAY),
    ],
    noop,
}

edk::edk_raw_cmd! {
    const_name: FN_REF, entry_name: fn_ref, name: "参考", eg: "ref",
    explain: "自3.0版易语言起已经不再支持此命令，执行后将始终返回假",
    category: 5, state: CommandState(CommandState::HIDDEN.raw() | OS_WL.raw()), ret: SDT_BOOL, symbol: "krnln_fnRef",
    args: [
        edk::edk_arg!("欲参考到其它变量的变量", SDT_ALL, ArgState::RECEIVE_VAR, "参数值不能为自定义数据类型或者数组的成员，必须为单独定义的非数组变量"),
        edk::edk_arg!("参考到的变量或变量数组", SDT_ALL, ArgState(ArgState::OPTIONAL.raw() | ArgState::RECEIVE_VAR_OR_ARRAY.raw())),
    ],
    body: |ret, _args| { crate::runtime::value::write_bool(ret, false); },
}

edk::edk_raw_cmd! {
    const_name: RE_DIM, entry_name: re_dim, name: "重定义数组", eg: "ReDim",
    explain: "本命令可以重新定义指定数组的维数及各维的上限值",
    category: 6,
    state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | OS_WL.raw() | CommandState::OS_UNIX.raw()),
    reserved: 32, symbol: "krnln_ReDim",
    args: [
        edk::edk_arg!("欲重定义的数组变量", SDT_ALL, ArgState::RECEIVE_VAR_ARRAY),
        edk::edk_arg!("是否保留以前的内容", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE),
        edk::edk_arg!("数组对应维的上限值", SDT_INT),
    ],
    body: |ret, args| {
    use crate::runtime::value;
            value::write_null(ret);
            if args.len() < 3 {
                return;
            }
            let keep_old = value::arg_bool(args, 1, false);
            let mut dims = Vec::with_capacity(args.len() - 2);
            for a in &args[2..] {
                dims.push(value::read_i32(a));
            }
            value::array_redim(&args[0], keep_old, &dims);
    },
}

edk::edk_raw_cmd! {
    const_name: GET_ARY_ELEMENT_COUNT, entry_name: get_ary_element_count, name: "取数组成员数", eg: "GetAryElementCount",
    explain: "取指定数组变量的全部成员数目，如果该变量不为数组，返回-1，因此本命令也可以用作检查指定变量是否为数组变量",
    category: 6, state: CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), ret: SDT_INT, reserved: 33,
    symbol: "krnln_GetAryElementCount",
    args: [edk::edk_arg!("欲检查的变量", SDT_ALL, ArgState::RECEIVE_VAR_OR_ARRAY, "参数值指定欲检查其成员数目的数组变量或者欲检查其是否为数组的变量")],
    body: |ret, args| {
    use crate::runtime::value;
            let Some(first) = args.first() else {
                value::write_int(ret, -1);
                return;
            };
            if !value::is_array_arg(first) {
                value::write_int(ret, -1);
                return;
            }
            let count = unsafe {
                let ary_ptr = value::read_var_array_ptr(first);
                value::parse_array_header(ary_ptr)
                    .map(|h| h.total_elems as i32)
                    .unwrap_or(0)
            };
            value::write_int(ret, count);
    },
}

edk::edk_raw_cmd! {
    const_name: U_BOUND, entry_name: u_bound, name: "取数组下标", eg: "UBound",
    explain: "返回指定数组维可用的最大下标（最小下标固定为1）。如果给定变量不为数组变量或指定维不存在，返回 0 ",
    category: 6, state: CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), ret: SDT_INT, reserved: 34,
    symbol: "krnln_UBound",
    args: [
        edk::edk_arg!("欲取某维最大下标的数组变量", SDT_ALL, ArgState::RECEIVE_VAR_OR_ARRAY),
        edk::edk_arg!("欲取其最大下标的维", SDT_INT, ArgState::OPTIONAL, "1 表示第一维，2 表示第二维，如此类推。如果省略本参数，默认值是 1"),
    ],
    body: |ret, args| {
    use crate::runtime::value;
            let Some(first) = args.first() else {
                value::write_int(ret, 0);
                return;
            };
            if !value::is_array_arg(first) {
                value::write_int(ret, 0);
                return;
            }
            let dim_1based = value::arg_i32(args, 1, 1);
            if dim_1based < 1 {
                value::write_int(ret, 0);
                return;
            }
            let bound = unsafe {
                let ary_ptr = value::read_var_array_ptr(first);
                value::parse_array_header(ary_ptr)
                    .and_then(|h| h.dims.get((dim_1based - 1) as usize).copied())
                    .unwrap_or(0)
            };
            value::write_int(ret, bound);
    },
}

edk::edk_raw_cmd! {
    const_name: COPY_ARY, entry_name: copy_ary, name: "复制数组", eg: "CopyAry",
    explain: "将数组数据复制到指定的数组变量，该数组变量内的所有数据和数组维定义信息将被全部覆盖",
    category: 6, state: CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), reserved: 35,
    symbol: "krnln_CopyAry",
    args: [
        edk::edk_arg!("复制到的数组变量", SDT_ALL, ArgState::RECEIVE_VAR_ARRAY),
        edk::edk_arg!("待复制的数组数据", SDT_ALL, ArgState::RECEIVE_ARRAY_DATA),
    ],
    body: |ret, args| {
    crate::runtime::value::write_null(ret);
            if args.len() >= 2 {
                crate::runtime::value::array_copy(&args[0], &args[1]);
            }
    },
}

edk::edk_raw_cmd! {
    const_name: ADD_ELEMENT, entry_name: add_element, name: "加入成员", eg: "AddElement",
    explain: "将数据加入到指定数组变量的尾部，并通过重新定义数组维数自动增加其成员数目。数组变量如为多维数组，加入完毕后将被转换为单维数组",
    category: 6, state: CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), reserved: 36,
    symbol: "krnln_AddElement",
    args: [
        edk::edk_arg!("欲加入成员的数组变量", SDT_ALL, ArgState::RECEIVE_VAR_ARRAY),
        edk::edk_arg!("欲加入的成员数据", SDT_ALL, ArgState::RECEIVE_ALL_TYPE, "参数值所指定成员数据的数据类型必须能够与第一个参数所指定的数组变量相匹配"),
    ],
    body: |ret, args| {
    crate::runtime::value::write_null(ret);
            if args.len() >= 2 {
                crate::runtime::value::array_add_element(&args[0], &args[1]);
            }
    },
}

edk::edk_raw_cmd! {
    const_name: INS_ELEMENT, entry_name: ins_element, name: "插入成员", eg: "InsElement",
    explain: "将数据插入到指定数组变量的指定位置，并通过重新定义数组维数自动增加其成员数目。数组变量如为多维数组，插入完毕后将被转换为单维数组",
    category: 6, state: CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), reserved: 37,
    symbol: "krnln_InsElement",
    args: [
        edk::edk_arg!("欲插入成员的数组变量", SDT_ALL, ArgState::RECEIVE_VAR_ARRAY),
        edk::edk_arg!("欲插入的位置", SDT_INT, ArgState::NONE, "位置值从 1 开始，如果小于 1 或大于第一个参数所指定数组变量的成员数目 + 1，将不会插入任何数据"),
        edk::edk_arg!("欲插入的成员数据", SDT_ALL, ArgState::RECEIVE_ALL_TYPE, "参数值所指定成员数据的数据类型必须能够与第一个参数所指定的数组变量相匹配"),
    ],
    body: |ret, args| {
    use crate::runtime::value;
            value::write_null(ret);
            if args.len() >= 3 {
                let pos = value::arg_i32(args, 1, 0);
                value::array_ins_element(&args[0], pos, &args[2]);
            }
    },
}

edk::edk_raw_cmd! {
    const_name: REMOVE_ELEMENT, entry_name: remove_element, name: "删除成员", eg: "RemoveElement",
    explain: "删除指定数组变量中的成员，并通过重新定义数组维数自动减少其成员数目。数组变量如为多维数组，删除完毕后将被转换为单维数组。返回所实际删除的成员数目",
    category: 6, state: CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), ret: SDT_INT, reserved: 38,
    symbol: "krnln_RemoveElement",
    args: [
        edk::edk_arg!("欲删除成员的数组变量", SDT_ALL, ArgState::RECEIVE_VAR_ARRAY),
        edk::edk_arg!("欲删除的位置", SDT_INT, ArgState::NONE, "位置值从 1 开始，如果小于 1 或大于第一个参数所指定数组变量的成员数目，将不会删除任何数据"),
        edk::edk_arg!("欲删除的成员数目", SDT_INT, ArgState::OPTIONAL, "本参数如果被省略，默认为 1 "),
    ],
    body: |ret, args| {
    use crate::runtime::value;
            if args.len() < 2 {
                value::write_int(ret, 0);
                return;
            }
            let pos = value::arg_i32(args, 1, 0);
            let count = value::arg_i32(args, 2, 1);
            let removed = value::array_remove_element(&args[0], pos, count);
            value::write_int(ret, removed);
    },
}

edk::edk_raw_cmd! {
    const_name: REMOVE_ALL, entry_name: remove_all, name: "清除数组", eg: "RemoveAll",
    explain: "删除指定数组变量中的所有成员，释放这些成员所占用的存储空间，重新定义该变量为单维 0 成员数组变量",
    category: 6, state: CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), reserved: 39,
    symbol: "krnln_RemoveAll",
    args: [edk::edk_arg!("欲删除成员的数组变量", SDT_ALL, ArgState::RECEIVE_VAR_ARRAY)],
    body: |ret, args| {
    crate::runtime::value::write_null(ret);
            if let Some(first) = args.first() {
                crate::runtime::value::array_remove_all(first);
            }
    },
}

edk::edk_raw_cmd! {
    const_name: FN_SORT_ARY, entry_name: fn_sort_ary, name: "数组排序", eg: "SortAry",
    explain: "对指定数值数组变量内的所有数组成员进行快速排序，不影响数组的维定义信息，排序结果存放回该数组变量",
    category: 6, state: OS_WL, symbol: "krnln_fnSortAry",
    args: [
        edk::edk_arg!("数值数组变量", SDT_ALL, ArgState::RECEIVE_VAR_ARRAY),
        edk::edk_arg!("排序方向是否为从小到大", SDT_BOOL, ArgState::OPTIONAL, "如果参数值为真，排序方向为从小到大，否则为从大到小。如果本参数被省略，默认值为真"),
    ],
    body: |ret, args| {
    use crate::runtime::value;
            value::write_null(ret);
            if let Some(first) = args.first() {
                let asc = value::arg_bool(args, 1, true);
                value::array_sort(first, asc);
            }
    },
}

edk::edk_raw_cmd! {
    const_name: FN_ZERO_ARY, entry_name: fn_zero_ary, name: "数组清零", eg: "ZeroAry",
    explain: "将指定数值数组变量内的所有成员值全部设置为零，不影响数组的维定义信息",
    category: 6, state: OS_WL, symbol: "krnln_fnZeroAry",
    args: [edk::edk_arg!("数值数组变量", SDT_ALL, ArgState::RECEIVE_VAR_ARRAY)],
    body: |ret, args| {
    crate::runtime::value::write_null(ret);
            if let Some(first) = args.first() {
                crate::runtime::value::array_zero(first);
            }
    },
}

edk::edk_raw_cmd! {
    const_name: STANDARD_TYPE_SIZE, entry_name: standard_type_size, name: "取数据类型标准尺寸", eg: "StandardTypeSize",
    explain: "编译时返回目标平台 DLL ABI 下的数据类型尺寸，单位为字节",
    category: 11, state: CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), ret: SDT_INT, reserved: 57, symbol: "krnln_StandardTypeSize",
    args: [edk::edk_arg!("类型", SDT_ALL, ArgState::NONE, "自定义数据类型名称文本常量或有固定类型的非数组变量")],
    noop,
}

edk::edk_raw_cmd! {
    const_name: GET_ADDRESS, entry_name: get_address, name: "取地址", eg: "GetAddress",
    explain: "返回变量或只读常量的存储地址",
    category: 11, state: CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), ret: SDT_PTR, reserved: 58, symbol: "krnln_GetAddress",
    args: [edk::edk_arg!("操作数", SDT_ALL, ArgState::NONE, "可取址的变量、数组或常量")],
    noop,
}

edk::edk_raw_cmd! {
    const_name: GET_DATA_ADDRESS, entry_name: get_data_address, name: "取数据地址", eg: "GetDataAddress",
    explain: "返回实际数据地址，空文本、空字节集和空数组返回零",
    category: 11, state: CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), ret: SDT_PTR, reserved: 59, symbol: "krnln_GetDataAddress",
    args: [edk::edk_arg!("操作数", SDT_ALL, ArgState::NONE, "可取址的变量、数组或常量")],
    noop,
}

edk::edk_raw_cmd! {
    const_name: GET_SUBPROGRAM_ADDRESS, entry_name: get_subprogram_address, name: "取子程序地址",
    eg: "GetSubprogramAddress",
    explain: "返回子程序指针中保存的代码入口地址",
    category: 11, state: CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), ret: SDT_PTR, reserved: 60, symbol: "krnln_GetSubprogramAddress",
    args: [edk::edk_arg!("子程序指针", SDT_SUB_PTR, ArgState::NONE, "欲获取入口地址的子程序指针")],
    noop,
}

edk::edk_raw_cmd! {
    const_name: CALL_SUBPROGRAM, entry_name: call_subprogram, name: "调用子程序", eg: "CallSubprogram",
    explain: "按实参及结果变量类型调用子程序",
    category: 11, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | OS_WL.raw() | CommandState::OS_UNIX.raw()),
    ret: SDT_BOOL, reserved: 61, symbol: "krnln_CallSubprogram",
    args: [
        edk::edk_arg!("入口地址", SDT_ALL),
        edk::edk_arg!("保留", SDT_ALL, ArgState::NONE, "请留空", 0, (0, 2)),
        edk::edk_arg!("结果", SDT_ALL, ArgState::NONE, "", 0, (0, 6)),
        edk::edk_arg!("参数", SDT_ALL, ArgState::NONE, "", 0, (0, 2)),
    ],
    noop,
}

edk::edk_raw_cmd! {
    const_name: GET_VAR_ADDRESS, entry_name: get_var_address, name: "取变量地址", eg: "GetVarAddress",
    explain: "返回指定变量的内存存储地址，语义与“取地址”一致",
    category: 11, state: OS_WL, ret: SDT_PTR, reserved: 73, level: CommandLevel::HIGH,
    symbol: "krnln_GetVarAddress",
    args: [edk::edk_arg!("变量", SDT_ALL, ArgState::RECEIVE_VAR_OR_ARRAY, "欲获取其地址的变量或数组变量")],
    noop,
}

edk::edk_raw_cmd! {
    const_name: GET_VAR_DATA_ADDR, entry_name: get_var_data_addr, name: "取变量数据地址", eg: "GetVarDataAddr",
    explain: "返回指定变量中实际数据的内存地址（空文本、空字节集和空数组返回零），语义与“取数据地址”一致",
    category: 11, state: OS_WL, ret: SDT_PTR, reserved: 74, level: CommandLevel::HIGH,
    symbol: "krnln_GetVarDataAddr",
    args: [edk::edk_arg!("变量", SDT_ALL, ArgState::RECEIVE_VAR_OR_ARRAY, "欲获取其数据地址的变量或数组变量")],
    noop,
}
