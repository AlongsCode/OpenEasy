//! 命令 21「映射到内存」 (MapToMemory)
//! 所属数据类型: 2「内存映射文件」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "映射到内存",
    eg: "MapToMemory",
    explain: "将一个创建完毕的或已打开的内存映射文件的全部或一部分映射到进程的内存空间中。成功返回真，失败返回假",
    owner_type: 2,
    ret: SDT_BOOL,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    symbol: "einterprocess_fnMapToMemory",
    args: [
        edk::edk_arg!("起始位置", SDT_INT64, ArgState::NONE, "映射到内存的文件起始位置。注意该值一定要是系统分配内存的分配粒度。windows的分配粒度是64k，所以该值一定要是64k的倍数，否则会执行出错。起始位置的值从0开始"),
        edk::edk_arg!("大小", SDT_INT, ArgState::NONE, "映射到内存的字节数量。该值等于0代表从起始位置开始文件其余部分全部映射到内存"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::bridge::invoke(crate::bridge::Member::MapView, ret, args)
}
