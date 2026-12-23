//! 命令 47「取对象信息」 (GetFtpObjInfo)
//! 所属数据类型: 1「FTP上传对象」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取对象信息",
    eg: "GetFtpObjInfo",
    explain: "获得FTP上传对象信息,通常用于多个FTP上传对象使用相同的日志或交互回调函数时，在日志或交互回调函数中确定FTP上传对象, 如果失败返回-1",
    owner_type: 1,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_INT,
    symbol: "downlib_elib_GetFtpObjInfo",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::runtime::run(47, ret, args) }
}
