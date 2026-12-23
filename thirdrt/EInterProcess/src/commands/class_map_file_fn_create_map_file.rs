//! 命令 19「创建映射文件」 (CreateMapFile)
//! 所属数据类型: 2「内存映射文件」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "创建映射文件",
    eg: "CreateMapFile",
    explain: "创建内存映射文件。执行成功返回真，否则返回假",
    owner_type: 2,
    ret: SDT_BOOL,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    symbol: "einterprocess_fnCreateMapFile",
    args: [
        edk::edk_arg!("文件名称", SDT_TEXT, ArgState::NONE, "欲创建内存映射文件的文件全路径名称"),
        edk::edk_arg!("是否创建", SDT_BOOL, ArgState::NONE, "是打开一个已经存在的文件还是创建一个新文件。真代表创建新文件，已有同名文件会被清空。假代表打开已有文件并保留其内容"),
        edk::edk_arg!("文件大小", SDT_INT64, ArgState::NONE, "欲创建内存映射文件的文件大小。如果是打开一个已经存在的文件，可以指定该值为0，表示创建的内存映射文件大小和文件本身大小是一致的"),
        edk::edk_arg!("名称", SDT_TEXT, ArgState::OPTIONAL, "创建内存映射文件的名称，该参数可以为空，表示创建一个没有名称的内存映射文件。其他进程可以通过该名称打开内存映射文件"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::bridge::invoke(crate::bridge::Member::MapCreate, ret, args)
}
