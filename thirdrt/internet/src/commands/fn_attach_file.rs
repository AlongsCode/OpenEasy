//! 命令 2「添加附件文件」 (AttachFile)

#[edk::edk_cmd(
    name = "添加附件文件",
    eg = "AttachFile",
    explain = "添加指定的文件附件到即将发送的邮件中，成功返回真，失败返回假",
    os = edk::abi::OsFlag::ALL,
    symbol = "internet_fnAttachFile",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "欲添加的附件文件")] arg1: &str,
) -> bool {
    crate::legacy::attach_file(arg1)
}
