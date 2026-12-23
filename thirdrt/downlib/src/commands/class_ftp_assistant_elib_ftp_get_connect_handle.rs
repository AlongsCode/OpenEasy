//! 命令 65「取连接句柄」 (FtpGetConnectHandle)
//! 所属数据类型: 2「FTP辅助对象」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取连接句柄",
    eg: "FtpGetConnectHandle",
    explain: "返回与FTP服务器的连接句柄。返回的句柄可以作为参数传给FTP上传对象或采用FTP的下载对象。这样做可以是FTP上传或下载操作基于同一个连接完成，成功返回连接句柄，失败返回-1",
    owner_type: 2,
    state: CommandState(CommandState::HIDDEN.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_INT,
    symbol: "downlib_elib_FtpGetConnectHandle",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::runtime::run(65, ret, args) }
}
