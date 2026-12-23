//! 命令 10「读数据」 (rDataFromServer)
//! 所属数据类型: 0「邮槽服务器」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "读数据",
    eg: "rDataFromServer",
    explain: "只能在服务器端从邮槽中取出数据。读取成功返回真，否则返回假",
    owner_type: 0,
    ret: SDT_BOOL,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    symbol: "einterprocess_fnrDataFromServer",
    args: [
        edk::edk_arg!("数据", SDT_BIN, ArgState::RECEIVE_VAR, "从向邮槽中读出的数据"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::bridge::invoke(crate::bridge::Member::ServerRead, ret, args)
}
