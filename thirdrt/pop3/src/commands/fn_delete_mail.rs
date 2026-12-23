//! 命令 24「删除邮件」 (DeleteMail)

#[edk::edk_cmd(
    name = "删除邮件",
    eg = "DeleteMail",
    explain = "将服务器上某封邮件标记为删除",
    state = edk::abi::CommandState(edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "pop3_fnDeleteMail",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "第几封", explain = "表示删除第几封邮件。")] arg1: i32
) -> bool {
    crate::client::delete(arg1)
}
