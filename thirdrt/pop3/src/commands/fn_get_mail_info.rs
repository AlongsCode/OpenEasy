//! 命令 12「获取邮件信息」 (GetMailInfo)

#[edk::edk_cmd(
    name = "获取邮件信息",
    eg = "GetMailInfo",
    explain = "获取目前服务器上邮件的个数和大小。",
    state = edk::abi::CommandState(edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "pop3_fnGetMailInfo",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "个数", explain = "返回邮件的个数。")] arg1: edk::ByRef<'_, i32>,
    #[arg(name = "大小", explain = "返回邮件的总的大小，单位为字节。")] arg2: edk::ByRef<'_, i32>,
) -> bool {
    let Some((n, total)) = crate::client::status() else {
        return false;
    };
    arg1.set(n);
    arg2.set(total);
    true
}
