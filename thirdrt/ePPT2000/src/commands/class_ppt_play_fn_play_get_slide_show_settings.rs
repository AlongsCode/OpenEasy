//! 命令 35「取播放设置对象」 (GetSlideShowSettings)
//! 所属数据类型: 2「PPT播放」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取播放设置对象",
    eg: "GetSlideShowSettings",
    explain: "获取PowerPoint提供的SlideShowSettings对象，与3.7版的\"对象\"兼容，可交互操作",
    owner_type: 2,
    ret: 0x00010030u32,
    symbol: "eppt2000_fnPlay_GetSlideShowSettings",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        let disp = args.first().and_then(|a| {
            crate::runtime::with_play_mut(crate::com::mdata_to_unit_ref(a), |p| p.settings.clone())
                .flatten()
        });
        crate::com::write_com_object_ret(ret, disp.as_ref());
    }
}
