//! 命令 25「复位邮件」 (ResetMail)

#[edk::edk_cmd(
    name = "复位邮件",
    eg = "ResetMail",
    explain = "将服务器上标记为删除的邮件标记为未删除",
    state = edk::abi::CommandState(edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "pop3_fnResetMail",
    const_name = CMD
)]
pub fn implement() -> bool {
    crate::client::reset()
}
