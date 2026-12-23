//! 命令 3「添加附件数据」 (AttachData)

#[edk::edk_cmd(
    name = "添加附件数据",
    eg = "AttachData",
    explain = "添加附件数据到即将发送的邮件中，成功返回真，失败返回假",
    os = edk::abi::OsFlag::ALL,
    symbol = "internet_fnAttachData",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "欲添加的附件数据")] arg1: &[u8],
    #[arg(name = "附件标题")] arg2: &str,
) -> bool {
    crate::legacy::attach_data(arg1, arg2)
}
