//! 命令 15「写数据」 (wDataToClient)
//! 所属数据类型: 1「邮槽客户机」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "写数据",
    eg: "wDataToClient",
    explain: "只能在客户机端向邮槽中写入数据。注意写入的数据长度有限制，最大的长度为424字节，如果通讯数据的长度太大，最好选用“命名管道”。写入成功返回真，否则返回假",
    owner_type: 1,
    ret: SDT_BOOL,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    symbol: "einterprocess_fnwDataToClient",
    args: [
        edk::edk_arg!("数据", SDT_BIN, ArgState::NONE, "欲向邮槽中写入的数据，数据长度不得超过424字节，否则出错"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::bridge::invoke(crate::bridge::Member::ClientWrite, ret, args)
}
