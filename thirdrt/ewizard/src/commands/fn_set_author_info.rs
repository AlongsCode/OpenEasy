//! 命令 9「置作者信息」 (SetAuthorInfo)

#[edk::edk_cmd(
    name = "置作者信息",
    eg = "SetAuthorInfo",
    explain = "设置程序与作者相关的信息",
    symbol = "ewizard_fnSetAuthorInfo",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "作者名称", explain = "如果本参数被省略，则不改动此项")] arg1: Option<&str>,
    #[arg(name = "邮政编码", explain = "如果本参数被省略，则不改动此项")] arg2: Option<&str>,
    #[arg(name = "联系地址", explain = "如果本参数被省略，则不改动此项")] arg3: Option<&str>,
    #[arg(name = "电话", explain = "如果本参数被省略，则不改动此项")] arg4: Option<&str>,
    #[arg(name = "传真", explain = "如果本参数被省略，则不改动此项")] arg5: Option<&str>,
    #[arg(name = "电子信箱", explain = "如果本参数被省略，则不改动此项")] arg6: Option<&str>,
    #[arg(name = "主页地址", explain = "如果本参数被省略，则不改动此项")] arg7: Option<&str>,
    #[arg(name = "其它信息", explain = "如果本参数被省略，则不改动此项")] arg8: Option<&str>,
) {
    crate::edits::info(9,&[arg1,arg2,arg3,arg4,arg5,arg6,arg7,arg8],None)
}
