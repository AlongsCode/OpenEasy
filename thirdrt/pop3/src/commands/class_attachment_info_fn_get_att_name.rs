//! 命令 28「取名称」 (GetName)
//! 所属数据类型: 1「附件信息」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取名称",
    eg: "GetName",
    explain: "此命令取出的名称用作文件名将嵌入式附件保存到磁盘上。包含超文本内容中的图片等（注：必需将它们放在同一个目录下）",
    owner_type: 1,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_TEXT,
    symbol: "pop3_fnGetAttName",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::dispatch(28, ret, args) }
}
