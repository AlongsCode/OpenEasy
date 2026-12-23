//! 命令 64「执行FTP命令」 (FtpRunCmd)
//! 所属数据类型: 2「FTP辅助对象」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "执行FTP命令",
    eg: "FtpRunCmd",
    explain: "执行一条FTP命令, 返回服务器返回的信息代码。如果执行失败返回0。 本命令只有通过“连接FTP服务器”命令连接到FTP服务器以后才能使用。",
    owner_type: 2,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_INT,
    level: CommandLevel::HIGH,
    symbol: "downlib_elib_FtpRunCmd",
    args: [
        edk::edk_arg!("FTP命令", SDT_TEXT, ArgState::NONE, "欲执行的FTP命令"),
        edk::edk_arg!("返回命令数据", SDT_TEXT, ArgState(ArgState::OPTIONAL.raw() | ArgState::RECEIVE_VAR.raw()), "执行FTP命令后服务器返回的命令文本，最大支持返回51200字节。"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::runtime::run(64, ret, args) }
}
