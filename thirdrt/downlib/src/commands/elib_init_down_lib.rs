//! 命令 0「网络通讯设置」 (InitDownLib)

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "网络通讯设置",
    eg: "InitDownLib",
    explain: "初始化下载支持库，进行基本设置.",
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "downlib_elib_Init_Down_Lib",
    args: [
        edk::edk_arg!("写入文件大小", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "本参数指定每次写入文件的指定大小，默认为20480, 注意:如果待下载文件的总长度小于此值，那么将不能使用多个线程下载", 20480),
        edk::edk_arg!("重连时间", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "出错时连接服务器间隔时间，默认为0"),
        edk::edk_arg!("重连次数", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "出错时重复连接服务器次数，默认为0"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::runtime::run(0, ret, args) }
}
