//! 命令 4「载入文件」 (LoadBmpFile)
//! 所属数据类型: 0「位图」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "载入文件",
    eg: "LoadBmpFile",
    explain: "从bmp文件载入位图数据，成功返回真，失败返回假。如果失败，随后立即调用本对象的“取错误信息”命令将取得一个非空文本，该文本为失败的原因。",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "bmpoperate_fnDIBLoadFile",
    args: [
        edk::edk_arg!("位图文件名", SDT_TEXT),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let name = crate::abi_adapter::arg::<&str>(args, 1);
    crate::abi_adapter::with_dib(ret, args, false, |dib| {
        let bytes = std::fs::read(name).map_err(|_| "无法读取 BMP 文件")?;
        dib.load(bytes)?;
        Ok(true)
    });
}
