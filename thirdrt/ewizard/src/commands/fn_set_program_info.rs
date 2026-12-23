//! 命令 8「置程序信息」 (SetProgramInfo)

#[edk::edk_cmd(
    name = "置程序信息",
    eg = "SetProgramInfo",
    explain = "设置程序整体的相关信息",
    symbol = "ewizard_fnSetProgramInfo",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "程序名称", explain = "如果本参数被省略，则不改动此项")] arg1: Option<&str>,
    #[arg(name = "程序类型", explain = "具体值为： 1、Windows窗口程序； 2、Windows控制台程序； 3、Windows动态链接库； 4、Windows易语言模块； 5、Linux控制台程序； 6、Linux易语言模块。 如果本参数被省略，则不改动此项")] arg2: Option<i32>,
    #[arg(name = "备注", explain = "如果本参数被省略，则不改动此项")] arg3: Option<&str>,
    #[arg(name = "版本", explain = "版本文本格式为“主版本号.次版本号”，如果本参数被省略，则不改动此项")] arg4: Option<&str>,
    #[arg(name = "图标", explain = "如果本参数被省略，则不改动此项")] arg5: Option<&[u8]>,
) {
    crate::edits::info(8,&[arg1,arg2.map(|x|x.to_string()).as_deref(),arg3,arg4],arg5)
}
