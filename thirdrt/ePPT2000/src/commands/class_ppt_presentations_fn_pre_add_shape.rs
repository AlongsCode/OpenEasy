//! 命令 24「添加图形」 (AddShape)
//! 所属数据类型: 1「PPT文稿」

#[edk::edk_cmd(
    name = "添加图形",
    eg = "AddShape",
    owner_type = 1,
    explain = "向幻灯片中添加一个自选图形，目前PowerPoint支持近100多种图形。注意：本方法的返回值，不具有实际意义。保留此返回值只是为了以后扩展本方法功能用。",
    symbol = "eppt2000_fnPre_AddShape",
    const_name = CMD
)]
pub fn implement(
    unit: edk::UnitRef,
    #[arg(name = "类型", explain = "指定要创建的自选图形的类型，可为MsoAutoShapeType常数之一(可参见PowerPoint2000开发文档)，数字范围为-2 ~ 138 (无0和-1)，共140种")] arg1: i32,
    #[arg(name = "左边", explain = "左坐标，磅为单位")] arg2: i32,
    #[arg(name = "顶边", explain = "顶坐标，磅为单位")] arg3: i32,
    #[arg(name = "宽度", explain = "宽度，磅为单位")] arg4: i32,
    #[arg(name = "高度", explain = "高度，磅为单位")] arg5: i32,
) -> bool {
    unsafe { crate::runtime::with_pre_mut(unit, |pre| pre.add_shape(arg1, arg2, arg3, arg4, arg5)).unwrap_or(false) }
}
