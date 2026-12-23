//! 命令 4「清除所有附件」 (EmptyAttachment)

#[edk::edk_cmd(
    name = "清除所有附件",
    eg = "EmptyAttachment",
    explain = "清除所有使用“添加附件文件”和“添加附件数据”命令添加到即将发送邮件中的附件数据",
    os = edk::abi::OsFlag::ALL,
    symbol = "internet_fnEmptyAttachment",
    const_name = CMD
)]
pub fn implement() {
    crate::legacy::empty_attachment();
}
