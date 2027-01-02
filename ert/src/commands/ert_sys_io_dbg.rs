//! 控制台 I/O、内存读写、调试与编译期辅助 EDK 命令描述符。
//!
//! 实现位于 `src/commands/ert_sys_io/`，由 `build/commands.rs` 按 `commands.tsv` 生成对应目标的符号名称。

use crate::runtime::value;
use edk::abi::*;
use super::ert_sys_io_impl::{console_io, mem_debug, process_env, write_console_stream};
use super::OS_WL;

edk::edk_raw_cmd! {
    const_name: FN_OUTPUT_DEBUG_TEXT, entry_name: fn_output_debug_text,
    name: "输出调试文本", eg: "OutputDebugText",
    explain: "使用本命令可以在 E 调试系统中的“输出”窗口内输出指定的文本行以帮助调试，该文本之前被自动加上一个星号，之后被自动加上回车换行符",
    category: 17,
    state: CommandState(CommandState::DISABLED_IN_RELEASE.raw() | CommandState::ALLOW_APPEND_NEW_ARG.raw() | OS_WL.raw() | CommandState::OS_UNIX.raw()),
    symbol: "krnln_fnOutputDebugText",
    args: [edk::edk_arg!("准备输出的调试文本信息", SDT_ALL)],
    fn: console_io::output_debug_text,
}

#[edk::edk_cmd(
    name = "暂停",
    eg = "stop",
    category = 17,
    explain = "可以在子程序中的任何地方放置此命令，使用此命令，就相当于在程序代码中设置断点",
    state = CommandState(CommandState::DISABLED_IN_RELEASE.raw() | OS_WL.raw() | CommandState::OS_UNIX.raw()),
    symbol = "krnln_fnStop",
    const_name = FN_STOP
)]
pub fn fn_stop() { process_env::stop_debugger(); }

#[edk::edk_cmd(
    name = "检查", eg = "assert", category = 17, state = CommandState(CommandState::DISABLED_IN_RELEASE.raw() | OS_WL.raw() | CommandState::OS_UNIX.raw()), symbol = "krnln_fnAssert", const_name = FN_ASSERT,
    explain = "执行本命令时，如果给定参数的条件值被计算后结果为假，易程序的执行将被暂停且警示。可以在子程序中的任何地方放置此命令，使用此命令，就相当于在程序代码中设置条件断点"
)]
pub fn fn_assert(
    #[arg(name = "被校验的条件", explain = "如果此条件不能成立，即参数值为假，易程序的执行将被暂停且警示")] arg1: bool,
) {
    if !arg1 {
            edk::host::report_error("程序检查（断言）条件为假");
        }
}

edk::edk_raw_cmd! {
    const_name: IIF, entry_name: iif, name: "选择", eg: "iif",
    explain: "根据所提供参数的值，返回两部分中的其中一个",
    category: 18, state: CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), ret: SDT_ALL, reserved: 40,
    symbol: "krnln_iif",
    args: [
        edk::edk_arg!("用作选择的逻辑值", SDT_BOOL, ArgState::NONE, "如果该值为真，将返回第一个待选择项，否则将返回第二个待选择项"),
        edk::edk_arg!("待选择项一", SDT_ALL, ArgState::NONE, "如果给定逻辑值为真，命令将返回本选择项"),
        edk::edk_arg!("待选择项二", SDT_ALL, ArgState::NONE, "如果给定逻辑值为假，命令将返回本选择项"),
    ],
    fn: mem_debug::iif_cmd,
}

edk::edk_raw_cmd! {
    const_name: CHOOSE, entry_name: choose, name: "多项选择", eg: "choose",
    explain: "从参数列表项目中选择并返回一个值",
    category: 18,
    state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | OS_WL.raw() | CommandState::OS_UNIX.raw()),
    ret: SDT_ALL, reserved: 41, symbol: "krnln_choose",
    args: [
        edk::edk_arg!("索引值", SDT_INT, ArgState::NONE, "命令会根据本索引值来返回选择项列表中的某个值。如果索引值是 1，则命令会返回列表中的第 1 个选择项。如果索引值是 2，则会返回列表中的第 2 个选择项，以此类推。如果索引值小于 1 或者大于最大可选择项，将会产生运行错误"),
        edk::edk_arg!("待选择项数据", SDT_ALL),
    ],
    fn: mem_debug::choose_cmd,
}

edk::edk_raw_cmd! {
    const_name: IS_MISSING, entry_name: is_missing, name: "是否为空", eg: "IsMissing",
    explain: "返回一个逻辑值，指出在调用子程序时是否为指定参数提供了数据（该参数必定有“可空”标志），如未提供，返回真，否则返回假",
    category: 18, state: CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), ret: SDT_BOOL, reserved: 42,
    symbol: "krnln_IsMissing",
    args: [edk::edk_arg!("欲测试的参数变量", SDT_ALL, ArgState::RECEIVE_VAR_OR_ARRAY)],
    noop,
}

#[edk::edk_cmd(
    name = "取数据类型尺寸", eg = "GetDataTypeSize", category = 18, state = OS_WL, symbol = "krnln_fnGetDataTypeSize", const_name = FN_GET_DATA_TYPE_SIZE,
    explain = "取指定数据类型的数据尺寸，该数据类型不能为文本、字节集、库或用户自定义数据类型"
)]
pub fn fn_get_data_type_size(
    #[arg(name = "欲取其尺寸的数据类型", explain = "参数值可以为以下常量： 1、#字节型； 2、#短整数型； 3、#整数型； 4、#长整数型； 5、#小数型； 6、#双精度小数型； 7、#逻辑型； 8、#日期时间型； 9、#子程序指针型")] arg1: i32,
) -> i32 { mem_debug::get_data_type_size(arg1) }

#[edk::edk_cmd(
    name = "取颜色值", eg = "rgb", category = 18, state = OS_WL, symbol = "krnln_fnRgb", const_name = FN_RGB,
    explain = "返回一个整数，用来表示一个红绿蓝颜色值"
)]
pub fn fn_rgb(
    #[arg(name = "红色", explain = "数值范围从 0 到 255，表示颜色中的红色成份")] arg1: i32,
    #[arg(name = "绿色", explain = "数值范围从 0 到 255，表示颜色中的绿色成份")] arg2: i32,
    #[arg(name = "蓝色", explain = "数值范围从 0 到 255，表示颜色中的蓝色成份")] arg3: i32,
) -> i32 { mem_debug::rgb_color(arg1, arg2, arg3) }

edk::edk_raw_cmd! {
    const_name: FN_IS_SUB_PTR, entry_name: fn_is_sub_ptr, name: "指针是否有效", eg: "IsSubPtr",
    explain: "如果指定的子程序指针值有效并指向一个实际存在的子程序，则返回真，否则返回假",
    category: 18, state: CommandState(CommandState::HIDDEN.raw() | OS_WL.raw()), ret: SDT_BOOL,
    symbol: "krnln_fnIsSubPtr",
    args: [edk::edk_arg!("欲测试的子程序指针值", SDT_SUB_PTR)],
    fn: mem_debug::is_sub_ptr_cmd,
}

#[edk::edk_cmd(
    name = "是否为调试版", eg = "IsDebugVer", category = 17, state = CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), reserved = 44, symbol = "krnln_IsDebugVer", const_name = IS_DEBUG_VER,
    explain = "如果当前 EXE 易程序执行文件为易镜编辑环境调试运行程序时编译出来的调试版本，返回真。否则表明为发布版本，返回假"
)]
pub fn is_debug_ver() -> bool {
    edk::host::notify(NotifySys::NRS_GET_PRG_TYPE, 0, 0) == ProgramType::DEBUG_RUN_VER.raw() as usize
}

edk::edk_raw_cmd! {
    const_name: FNFPUTS, entry_name: fnfputs, name: "标准输出", eg: "fputs",
    explain: "在标准输出设备或标准错误设备上输出指定的内容，注意本命令只能在控制台程序中使用",
    category: 22, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | OS_WL.raw()),
    symbol: "krnln_fnfputs",
    args: [
        edk::edk_arg!("输出方向", SDT_INT, ArgState::OPTIONAL, "本参数提供内容所输出到的设备，可以为以下常量值之一： 1、#标准输出设备； 2、#标准错误设备。如果省略本参数，默认为“#标准输出设备”"),
        edk::edk_arg!("欲输出内容", SDT_ALL, ArgState::NONE, "本参数只能为文本、数值、逻辑值或日期时间。如果内容为文本且包含多行，可在各行之间用回车符 (即“字符 (13)”)、换行符 (即“字符 (10)”) 或回车换行符的组合 (即：“字符 (13) + 字符 (10)”) 来分隔"),
    ],
    body: |ret, args| {
    value::write_null(ret);
        let stream_id = value::arg_i32(args, 0, 1);
        let payload = if args.len() > 1 { &args[1..] } else { &[] };
        write_console_stream(stream_id == 2, payload, false);
    },
}

#[edk::edk_cmd(
    name = "标准输入", eg = "fgets", category = 22, state = OS_WL, symbol = "krnln_fnfgets", const_name = FNFGETS,
    explain = "在标准输入设备上请求输入最多包含2048个字符的一行文本，返回用户所输入的内容。注意本命令只能在控制台程序中使用"
)]
pub fn fnfgets(
    #[arg(name = "是否回显", explain = "本参数决定输入时是否显示所输入字符，为假不显示，为真显示。如果被省略，默认值为真，即回显。可以通过将本参数设置为假以输入密码等特殊信息")] arg1: Option<bool>,
) -> String {
    console_io::read_stdin_line(arg1.unwrap_or(true))
}

edk::edk_raw_cmd! {
    const_name: FN_WRITE_MEM, entry_name: fn_write_mem, name: "写到内存", eg: "WriteMem",
    explain: "将数据写出到指定的内存区域，注意调用本命令前一定要确保所提供的内存区域真实有效。本命令的最佳使用场合就是在易镜回调子程序和易镜DLL公开子程序中用作对外输出数据",
    category: 18, state: OS_WL, level: CommandLevel::HIGH, symbol: "krnln_fnWriteMem",
    args: [
        edk::edk_arg!("欲写到内存的数据", SDT_ALL, ArgState::RECEIVE_ALL_TYPE, "参数值只能为基本数据类型数据或字节数组"),
        edk::edk_arg!("内存区域指针", SDT_INT_PTR, ArgState::NONE, "本参数提供欲写向内存区域首地址的指针值"),
        edk::edk_arg!("内存区域尺寸", SDT_INT, ArgState::OPTIONAL, "本参数提供该内存区域的有效尺寸，如果欲写出数据超出此尺寸值，将被自动切除。参数值如果为 -1 ，则表示此内存区域尺寸不受限制。如果本参数被省略，则默认值为 -1"),
    ],
    fn: mem_debug::write_mem_cmd,
}

edk::edk_raw_cmd! {
    const_name: MACHINE_CODE, entry_name: machine_code, name: "置入代码", eg: "MachineCode",
    explain: "在编译后文件代码段中当前语句位置置入指定的机器指令码数据",
    category: 18, state: OS_WL, reserved: 45, level: CommandLevel::HIGH, symbol: "krnln_MachineCode",
    args: [edk::edk_arg!("代码数据", SDT_ALL, ArgState::NONE, "欲置入到代码段中的机器指令码数据，可以是字节集数据或二进制文件名文本")],
    noop,
}

edk::edk_raw_cmd! {
    const_name: CLONE_CONST_DATA, entry_name: clone_const_data, name: "复制易包常量", eg: "CloneConstData",
    explain: "本命令仅在编译易包时有效,用作根据所提供的常量数据建立返回对应的非常量数据.在对易包公开子程序以参考方式传递进来的参数变量使用文本/字节集/数组三类常量进行赋值时,都必须先使用本命令进行转换,以避免所处易包被使用卸载命令释放后导致外部程序引用到非法的常量地址",
    category: 23, state: OS_WL, ret: SDT_ALL, reserved: 46, level: CommandLevel::HIGH, symbol: "krnln_CloneConstData",
    args: [edk::edk_arg!("待复制常量数据", SDT_ALL, ArgState::NONE, "欲转换到非常量状态的常量数据")],
    fn: mem_debug::clone_const_data_cmd,
}

edk::edk_raw_cmd! {
    const_name: XCHG_VAR, entry_name: xchg_var, name: "交换变量", eg: "XchgVar",
    explain: "快速交换两个变量的内容. 本命令对于文本、字节集、自定义数据类型不会进行值数据拷贝,仅交换其指针值,因此速度要比通过赋值命令间接交换快得多.本命令要求这两个变量的数据类型必须完全一致,为编译预处理命令.",
    category: 15, state: OS_WL, reserved: 50, symbol: "krnln_XchgVar",
    args: [
        edk::edk_arg!("变量1", SDT_ALL, ArgState::RECEIVE_VAR_OR_ARRAY, "欲将其内容交换到变量2的变量1"),
        edk::edk_arg!("变量2", SDT_ALL, ArgState::RECEIVE_VAR_OR_ARRAY, "欲将其内容交换到变量1的变量2"),
    ],
    noop,
}

edk::edk_raw_cmd! {
    const_name: FORCE_XCHG_VAR, entry_name: force_xchg_var, name: "强制交换变量", eg: "ForceXchgVar",
    explain: "快速交换两个变量的内容. 本命令对于文本、字节集、自定义数据类型不会进行值数据拷贝,仅交换其指针值,因此速度要比通过赋值命令间接交换快得多.本命令与\"交换变量\"不同的是: 本命令仅要求这两个变量的数据尺寸必须一致,但是不对数据类型进行检查,因此调用方必须确保交换后的变量能正常使用. 用户可以使用本命令进行类似强制类型转换这样的操作. 本命令为编译预处理命令.",
    category: 15, state: OS_WL, reserved: 51, symbol: "krnln_ForceXchgVar",
    args: [
        edk::edk_arg!("变量1", SDT_ALL, ArgState::RECEIVE_VAR_OR_ARRAY, "欲将其内容交换到变量2的变量1"),
        edk::edk_arg!("变量2", SDT_ALL, ArgState::RECEIVE_VAR_OR_ARRAY, "欲将其内容交换到变量1的变量2"),
    ],
    noop,
}

edk::edk_raw_cmd! {
    const_name: FN_GET_RUNTIME_DATA_TYPE, entry_name: fn_get_runtime_data_type, name: "取运行时数据类型",
    eg: "GetRuntimeDataType",
    explain: "返回所提供参数的运行时数据类型值. 注意: 如果该数据类型是在除系统核心支持库外的其它支持库中定义的,那么每一次程序启动后该数据类型值可能会发生变化(因为载入程序时重定位操作的原因),不过在程序运行过程中该值是不会变化的.除开此特例外,其它数据的数据类型在任何时候均始终是一个恒定值.",
    category: 15, state: OS_WL, ret: SDT_INT, symbol: "krnln_fnGetRuntimeDataType",
    args: [edk::edk_arg!("欲取其数据类型的数据", SDT_ALL, ArgState::NONE, "欲取其运行时数据类型的数据")],
    body: |ret, args| {
    use crate::runtime::value;
        let dt = args.first().map(|a| value::arg_type(a) as i32).unwrap_or(0);
        value::write_int(ret, dt);
    },
}

edk::edk_raw_cmd! {
    const_name: MACRO_ITEM, entry_name: macro_item, name: "宏", eg: "Macro",
    explain: "在编译程序时,通过提供一系列自定义的常量数据参数来调用系统内置或者外部提供的程序接口,获得其处理结果并将其整合进编译结果中.",
    category: 15, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | OS_WL.raw()), ret: SDT_ALL,
    reserved: 52, symbol: "krnln_Macro",
    args: [
        edk::edk_arg!("编译插件名称", SDT_TEXT, ArgState::NONE, "提供被安装到易镜系统目录的plugins子目录内的插件名称(不允许包括文件路径和后缀),譬如\"plugin1.dll\"文件,只能填入其\"plugin1\"部分,在载入该插件时系统将自动补齐其强制后缀\".dll\"."),
        edk::edk_arg!("相关常量参数", SDT_ALL, ArgState::RECEIVE_ALL_TYPE, "顺序提供被编译插件使用的所有常量参数数据"),
    ],
    noop,
}

edk::edk_raw_cmd! {
    const_name: EDK_KRNLN_CMD_673, entry_name: edk_krnln_cmd_673, name: "类自身", eg: "this",
    explain: "只能在类方法中使用本命令,用作返回存储有指向本对象自身数据指针的变量地址.",
    category: 15, state: OS_WL, ret: SDT_INT, reserved: 53, symbol: "edk_krnln_cmd_673",
    noop,
}

edk::edk_raw_cmd! {
    const_name: IS_COND_MACRO_DEFINED, entry_name: is_cond_macro_defined, name: "条件宏是否存在", eg: "IsCondMacroDefined",
    explain: "  返回所指定的编译条件宏是否已经被定义.\r\n  编译条件宏在\"程序->配置->编译条件\"菜单功能中设置,所有在当前被激活编译条件中存在的条件宏均认为被定义.如果当前为编译调试版,则名称为\"_DEBUG\"和\"_调试\"的条件宏被固定认为已定义.\r\n  由于类似\"如果\"/\"如果真\"/\"判断\"之类命令的条件参数值为假时,其整个下属分支均不会被编译到目的代码中,所以将其结合本命令使用,可以支持代码语句块的条件编译.\r\n  注意最好不要在易模块中使用本命令,因为本命令所检测的条件宏不会被传递到使用了该易模块的程序中.\r\n  在所有各类程序对象(如程序集/子程序/窗口/自定义数据类型/全局变量/DLL命令/常量/资源/窗口组件/局部变量等)的注释文本首部均可以插入一或多个顺序排列的条件宏表达式来指定其是否在编译当前程序时被处理(条件宏表达式后可以跟随正常的注释文本),只有在其注释首部指定的所有条件宏表达式均返回真时该程序对象才会被编译,否则将被跳过. 此机制在编译易程序/易模块/易包时均有效.\r\n  注释首部的条件宏表达式的语法格式为:\r\n    $([!]条件宏名, ...)\r\n  条件宏表达式为以\"$\"开头的以小括号括住的用逗号字符分隔的一或多个条件宏名(不区分大小写)组成,如果其中任何一个条件宏名在当前被激活编译条件中存在,则该条件宏表达式返回真,否则返回假. 可以选择在条件宏名前加入一个\"!\"感叹号字符,此时当该条件宏在当前被激活编译条件中不存在时才返回真.",
    category: 18, state: OS_WL, ret: SDT_BOOL, reserved: 56, symbol: "krnln_IsCondMacroDefined",
    args: [edk::edk_arg!("所欲检测的条件宏名", SDT_TEXT, ArgState::NONE, "提供欲检测其是否已经被定义的条件宏名")],
    noop,
}

edk::edk_raw_cmd! {
    const_name: FN_STDOUT_LINE, entry_name: fn_stdout_line, name: "标准输出行", eg: "fputsln",
    explain: "在标准输出设备上输出指定的内容并自动在末尾换行；如果省略所有参数则输出一个空行，注意本命令只能在控制台程序中使用",
    category: 22, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | OS_WL.raw()),
    symbol: "krnln_fnStdoutLine",
    args: [edk::edk_arg!("欲输出内容", SDT_ALL, ArgState::OPTIONAL, "本参数可以为文本、数值、逻辑值、日期时间或 JSON，可追加任意多项直接拼接；如果省略则输出一个空行")],
    body: |ret, args| {
    value::write_null(ret);
        write_console_stream(false, args, true);
    },
}

edk::edk_raw_cmd! {
    const_name: FN_STDERR_LINE, entry_name: fn_stderr_line, name: "标准错误行", eg: "ferrln",
    explain: "在标准错误设备上输出指定的内容并自动在末尾换行；如果省略所有参数则输出一个空行，注意本命令只能在控制台程序中使用",
    category: 22, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | OS_WL.raw()),
    symbol: "krnln_fnStderrLine",
    args: [edk::edk_arg!("欲输出内容", SDT_ALL, ArgState::OPTIONAL, "本参数可以为文本、数值、逻辑值、日期时间或 JSON，可追加任意多项直接拼接；如果省略则输出一个空行")],
    body: |ret, args| {
    value::write_null(ret);
        write_console_stream(true, args, true);
    },
}

edk::edk_raw_cmd! {
    const_name: FN_ALLOC_MEM, entry_name: fn_alloc_mem, name: "申请内存", eg: "AllocMem",
    explain: "向运行时系统申请指定大小的内存区域。执行成功返回申请到的内存首地址，失败返回 0。由本命令申请的内存必须通过“释放内存”命令释放。",
    category: 18, state: OS_WL, ret: SDT_INT_PTR, level: CommandLevel::HIGH, symbol: "krnln_fnAllocMem",
    args: [
        edk::edk_arg!("欲申请的内存字节数", SDT_INT, ArgState::NONE, "指定欲申请的内存字节数，必须大于 0"),
        edk::edk_arg!("是否清零", SDT_BOOL, ArgState::OPTIONAL, "如果本参数为“真”，则将申请到的内存区域全部以 0 填充。如果省略本参数，默认为“假”。"),
    ],
    fn: mem_debug::fn_alloc_mem_impl,
}

edk::edk_raw_cmd! {
    const_name: FN_FREE_MEM, entry_name: fn_free_mem, name: "释放内存", eg: "FreeMem",
    explain: "释放由“申请内存”或“文本拷贝到指针”所获取的内存区域。内存区域被释放后，不允许再进行读写操作。",
    category: 18, state: OS_WL, ret: SDT_NULL, level: CommandLevel::HIGH, symbol: "krnln_fnFreeMem",
    args: [
        edk::edk_arg!("欲释放的内存地址", SDT_INT_PTR, ArgState::NONE, "本参数应当是“申请内存”或“文本拷贝到指针”命令的返回值。"),
    ],
    fn: mem_debug::fn_free_mem_impl,
}

edk::edk_raw_cmd! {
    const_name: FN_TRACE, entry_name: fn_trace, name: "调试输出", eg: "Trace",
    explain: "向调试输出窗口输出一行调试文本，可接受任意多个基本类型参数及数组，各参数之间以“ | ”间隔。",
    category: 17,
    state: CommandState(
        OS_WL.raw()
            | CommandState::DISABLED_IN_RELEASE.raw()
            | CommandState::ALLOW_APPEND_NEW_ARG.raw()
    ),
    ret: SDT_NULL,
    level: CommandLevel::SIMPLE,
    symbol: "krnln_fnTrace",
    args: [
        edk::edk_arg!(
            "欲输出值",
            SDT_ALL,
            ArgState(ArgState::DEFAULT_VALUE_EMPTY.raw() | ArgState::RECEIVE_ALL_TYPE.raw()),
            "对于非“文本型”参数，将自动转换为文本。本参数可接受任意基本类型及数组。"
        ),
    ],
    fn: mem_debug::fn_trace_impl,
}

edk::edk_raw_cmd! {
    const_name: FN_VERIFY, entry_name: fn_verify, name: "验证", eg: "Verify",
    explain: "在调试版中验证参数值是否为“零值”，如果是“零值”则暂停并警示；在发布版中仍会计算参数表达式但忽略检查。",
    category: 17,
    state: CommandState(OS_WL.raw() | CommandState::ALLOW_APPEND_NEW_ARG.raw()),
    ret: SDT_NULL,
    level: CommandLevel::SIMPLE,
    symbol: "krnln_fnVerify",
    args: [
        edk::edk_arg!(
            "欲检查值",
            SDT_ALL,
            ArgState(ArgState::DEFAULT_VALUE_EMPTY.raw() | ArgState::RECEIVE_ALL_TYPE.raw()),
            "可以为普通数值、变量、命令/方法调用等。即使在非调试版本中，参数表达式也会被正常求值。"
        ),
    ],
    fn: mem_debug::fn_verify_impl,
}

edk::edk_raw_cmd! {
    const_name: FN_READ_MEM, entry_name: fn_read_mem, name: "读自内存", eg: "ReadMem",
    explain: "从指定的内存区域读取数据到目标变量或数组中（支持基本类型、字节数组、字节集以及自定义数据类型结构体及其数组）。成功返回真，失败返回假。注意调用本命令前一定要确保所提供的内存区域真实有效。",
    category: 18, state: OS_WL, ret: SDT_BOOL, reserved: 72, level: CommandLevel::HIGH,
    symbol: "krnln_fnReadMem",
    args: [
        edk::edk_arg!("内存区域指针", SDT_INT_PTR, ArgState::NONE, "本参数提供欲读取内存区域首地址的指针值"),
        edk::edk_arg!("目标变量", SDT_ALL, ArgState::RECEIVE_VAR_OR_ARRAY, "本参数提供用于接收所读入数据的变量或数组变量"),
        edk::edk_arg!("内存区域尺寸", SDT_INT, ArgState::OPTIONAL, "本参数提供该内存区域的有效尺寸，读取长度不会超过此尺寸值。参数值如果为 -1 ，则表示此内存区域尺寸不受限制。如果本参数被省略，则默认值为 -1", -1),
    ],
    fn: mem_debug::fn_read_mem_impl,
}
