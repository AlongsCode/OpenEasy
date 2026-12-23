//! 命令 9「创建」 (CreateMailslotServer)
//! 所属数据类型: 0「邮槽服务器」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "创建",
    eg: "CreateMailslotServer",
    explain: "创建成功返回真，否则返回假",
    owner_type: 0,
    ret: SDT_BOOL,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    symbol: "einterprocess_fnCreateMailslotServer",
    args: [
        edk::edk_arg!("邮槽名称", SDT_TEXT, ArgState::NONE, "欲在服务器上创建的邮槽名称"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::bridge::invoke(crate::bridge::Member::ServerCreate, ret, args)
}
