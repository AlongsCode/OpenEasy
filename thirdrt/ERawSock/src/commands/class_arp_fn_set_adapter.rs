//! 命令 11「配置网络适配器」 (SetAdapter)
//! 所属数据类型: 1「ARP协议」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "配置网络适配器",
    eg: "SetAdapter",
    explain: "设置网络适配器的属性。成功返回真；失败返回假。",
    owner_type: 1,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "erawsock_fnSetAdapter",
    args: [
        edk::edk_arg!("网卡模式", SDT_INT, ArgState::OPTIONAL, "可以为以下常量值之一：1、直接模式； 2、混杂模式（此模式可以监听所有流过本地主机的数据报）。"),
        edk::edk_arg!("缓冲区大小", SDT_INT, ArgState::OPTIONAL, "设置网卡接收数据包的缓冲区大小。"),
        edk::edk_arg!("等待时间", SDT_INT, ArgState::OPTIONAL, "设置接收一个数据报后的等待时间。单位为毫秒。"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let ok = crate::state::arp_set_adapter(args);
    crate::runtime::write_bool(ret, ok);
}
