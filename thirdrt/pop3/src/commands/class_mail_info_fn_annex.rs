//! 命令 9「取附件」 (GetAttachment)
//! 所属数据类型: 0「邮件信息」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取附件",
    eg: "GetAttachment",
    owner_type: 0,
    state: CommandState(CommandState::RETURN_ARRAY.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: local_type(1),
    symbol: "pop3_fnAnnex",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::dispatch(9, ret, args) }
}
