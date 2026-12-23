//! 命令 5「接收」 (recvfrom)
//! 所属数据类型: 0「原始套接字」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "接收",
    eg: "recvfrom",
    explain: "接收所有通过的数据包。出错返回空字节集，每次接受的最大长度为20480个字节。",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BIN,
    symbol: "erawsock_fnrecvfrom",
    args: [
        edk::edk_arg!("等待时间", SDT_INT, ArgState::OPTIONAL, "等待接收的时间范围。单位为毫秒。"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let data = crate::state::raw_recvfrom(args);
    crate::runtime::write_bin(ret, &data);
}
