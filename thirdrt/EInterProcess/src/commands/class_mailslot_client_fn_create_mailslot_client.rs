//! 命令 14「创建」 (CreateMailslotClient)
//! 所属数据类型: 1「邮槽客户机」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "创建",
    eg: "CreateMailslotClient",
    explain: "邮槽客户机只能向邮槽中写入数据，不能从中读出数据。创建成功返回真，否则返回假",
    owner_type: 1,
    ret: SDT_BOOL,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    symbol: "einterprocess_fnCreateMailslotClient",
    args: [
        edk::edk_arg!("服务器名称", SDT_TEXT, ArgState::NONE, "Linux 仅支持本机“.”或“localhost”。Windows 可指定邮槽服务器名称，也可以是局域网的域名，这时表示客户机要连接这个局域网域内的所有计算机上名称为参数2的邮槽。该参数也可以是“.”，表示连接本机上的名称为参数2的邮槽。该参数也可以是“*”，表示连接系统主域内的所有计算机上的名称为参数2的邮槽"),
        edk::edk_arg!("邮槽名称", SDT_TEXT, ArgState::NONE, "欲连接服务器上邮槽的名称"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::bridge::invoke(crate::bridge::Member::ClientCreate, ret, args)
}
