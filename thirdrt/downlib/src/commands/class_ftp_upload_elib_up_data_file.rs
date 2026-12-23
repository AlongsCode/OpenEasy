//! 命令 40「上传文件」 (UpDataFile)
//! 所属数据类型: 1「FTP上传对象」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "上传文件",
    eg: "UpDataFile",
    explain: "增加一个上传文件的任务,当前支持FTP协议。成功返回真，失败返回假",
    owner_type: 1,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "downlib_elib_UpDataFile",
    args: [
        edk::edk_arg!("配置信息", local_type(3), ArgState::NONE, "配置任务相关信息"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::runtime::run(40, ret, args) }
}
