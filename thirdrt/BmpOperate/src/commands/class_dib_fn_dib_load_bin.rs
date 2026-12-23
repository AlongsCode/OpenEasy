//! 命令 5「载入数据」 (LoadBin)
//! 所属数据类型: 0「位图」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "载入数据",
    eg: "LoadBin",
    explain: "从字节集或资源载入位图数据，成功返回真，失败返回假。如果失败，随后立即调用本对象的“取错误信息”命令将取得一个非空文本，该文本为失败的原因。",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "bmpoperate_fnDIBLoadBin",
    args: [
        edk::edk_arg!("位图文件数据", SDT_BIN),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let bytes = crate::abi_adapter::arg::<&[u8]>(args, 1);
    crate::abi_adapter::with_dib(ret, args, false, |dib| {
        dib.load(bytes.to_vec())?;
        Ok(true)
    });
}
