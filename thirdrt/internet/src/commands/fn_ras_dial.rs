//! 命令 22「拨号」 (RasDial)

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "拨号",
    eg: "RasDial",
    explain: "开始拨号并试图建立网络连接。成功返回真，失败返回假。注意如果“是否等待连接完毕”参数为假，则即使本命令返回真，也并不意味着马上就可以使用该网络连接，必须等到“是否已在线”命令返回真时才可以。如果“是否等待连接完毕”参数为真，则本命令会一直等待到连接操作执行完毕后才会返回。另外，建议在执行本命令前调用“是否已在线”命令查看当前是否已经连接到网络上，如果已经连接，则不需要再执行本命令",
    category: 3,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "internet_fnRasDial",
    args: [
        edk::edk_arg!("电话号码", SDT_TEXT, ArgState::NONE, "指定欲拨出的电话号码，如果欲使用已经存在的用户拨号网络配置中的电话号码，请使用“@n”格式文本，其中n为指定拨号网络配置的索引数值，从0开始。如：拨号 (“@0”, ...) 即使用第一个拨号网络配置中的电话号码拨号"),
        edk::edk_arg!("用户帐号", SDT_TEXT, ArgState::NONE, "指定用户帐号名称"),
        edk::edk_arg!("帐号密码", SDT_TEXT, ArgState::NONE, "指定用户帐号的密码"),
        edk::edk_arg!("是否等待连接完毕", SDT_BOOL, ArgState::OPTIONAL, "指定命令是否一直等到连接完毕（成功或失败）后才返回，如果本参数为真，则“状态标签”参数无效。如果本参数被省略，默认值为假"),
        edk::edk_arg!("状态标签", 0x0001000au32, ArgState::OPTIONAL, "如果提供了一个已经存在的标签型窗口组件并且“是否等待连接完毕”参数为假，拨号过程中的状态文本将即时显示到该标签上。如果本参数被省略，默认值为空"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let phone = crate::runtime::read_text(args, 0);
    let user = crate::runtime::read_text(args, 1);
    let pass = crate::runtime::read_text(args, 2);
    let wait = crate::runtime::read_bool(args, 3, false);
    let ok = crate::legacy::ras_dial(&phone, &user, &pass, wait);
    crate::runtime::write_bool(ret, ok);
}
