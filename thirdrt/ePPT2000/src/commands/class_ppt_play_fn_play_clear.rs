//! 命令 34「释放」 (Release)
//! 所属数据类型: 2「PPT播放」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "释放",
    eg: "Release",
    explain: "将本对象释放，注意：下次使用的时候需要再次使用\"置文稿\"方法",
    owner_type: 2,
    symbol: "eppt2000_fnPlay_Clear",
    args: [
        edk::edk_arg!("PPT文稿对象", local_type(1), ArgState::NONE, "PPT文稿对象"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        crate::com::write_null_ret(ret);
        if let Some(first) = args.first() {
            let _ = crate::runtime::with_play_mut(crate::com::mdata_to_unit_ref(first), |p| p.clear());
        }
    }
}
