//! 命令 22「添加媒体」 (AddMediaObject)
//! 所属数据类型: 1「PPT文稿」

#[edk::edk_cmd(
    name = "添加媒体",
    eg = "AddMediaObject",
    owner_type = 1,
    explain = "添加一个Windows Media支持的音频或视频文件(*.mpg,*.avi,*.mp3,*.cda...)，并且可以在幻灯片中播放。注意：本方法的返回值，不具有实际意义。保留此返回值只是为了以后扩展本方法功能用。",
    symbol = "eppt2000_fnPre_AddMediaObject",
    const_name = CMD
)]
pub fn implement(
    unit: edk::UnitRef,
    #[arg(name = "文件名", explain = "媒体文件名")] arg1: &str,
    #[arg(name = "左边", explain = "左坐标，磅为单位")] arg2: i32,
    #[arg(name = "顶边", explain = "顶坐标，磅为单位")] arg3: i32,
    #[arg(name = "宽度", explain = "宽度，磅为单位")] arg4: i32,
    #[arg(name = "高度", explain = "高度，磅为单位")] arg5: i32,
) -> bool {
    unsafe { crate::runtime::with_pre_mut(unit, |pre| pre.add_media_object(arg1, arg2, arg3, arg4, arg5)).unwrap_or(false) }
}
