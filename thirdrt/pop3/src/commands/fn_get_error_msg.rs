//! 命令 15「取邮件错误信息」 (GetMailErrorMsg)

#[edk::edk_cmd(
    name = "取邮件错误信息",
    eg = "GetMailErrorMsg",
    explain = "取到最后一次的错误信息。",
    state = edk::abi::CommandState(edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "pop3_fnGetErrorMsg",
    const_name = CMD
)]
pub fn implement() -> String {
    crate::client::last()
}
