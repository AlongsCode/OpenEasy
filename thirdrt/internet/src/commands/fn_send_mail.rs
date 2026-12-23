//! 命令 5「发送邮件」 (SendMail)

#[edk::edk_cmd(
    name = "发送邮件",
    eg = "SendMail",
    explain = "发送邮件到指定信箱，注意邮件中包含所有使用“添加附件文件”和“添加附件数据”命令添加的附件。成功返回空文本，失败返回具体错误信息文本",
    os = edk::abi::OsFlag::ALL,
    symbol = "internet_fnSendMail",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "主题")] arg1: &str,
    #[arg(name = "正文")] arg2: &str,
    #[arg(name = "收信人邮件地址", explain = "可以为地址列表并包括友好名称，示例如：“客服〈service@dywt.com.cn〉;售前〈sale@dywt.com.cn〉” 或：“service@dywt.com.cn;sale@dywt.com.cn”都可以，多地址之间用逗号或分号分隔，友好名称后的邮件地址用半角尖括号括住")] arg3: &str,
    #[arg(name = "抄送邮件地址", explain = "地址格式等同于“收信人邮件地址”，如果本参数被省略，默认为空文本")] arg4: Option<&str>,
    #[arg(name = "暗送邮件地址", explain = "地址格式等同于“收信人邮件地址”，如果本参数被省略，默认为空文本")] arg5: Option<&str>,
    #[arg(name = "发信人邮件地址", explain = "只能为单个邮件地址，可以包括友好名称，示例如：“客服〈service@dywt.com.cn〉”或“service@dywt.com.cn”")] arg6: &str,
    #[arg(name = "回复邮件地址", explain = "指定收件人回复此邮件的地址。如果被省略，默认为与发信人邮件地址相同")] arg7: Option<&str>,
) -> String {
    crate::legacy::send_mail(arg1, arg2, arg3, arg4, arg5, arg6, arg7)
}
