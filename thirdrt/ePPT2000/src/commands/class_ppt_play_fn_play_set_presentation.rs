//! 命令 33「置文稿」 (SetPresentation)
//! 所属数据类型: 2「PPT播放」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "置文稿",
    eg: "SetPresentation",
    explain: "设置文稿，成功返回真，失败返回假，注意：在使用本对象的任何方法及属性前必须先使用本方法",
    owner_type: 2,
    ret: SDT_BOOL,
    symbol: "eppt2000_fnPlay_SetPresentation",
    args: [
        edk::edk_arg!("PPT文稿对象", local_type(1), ArgState::NONE, "PPT文稿对象"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        if args.len() < 2 {
            crate::com::write_bool_ret(ret, false);
            return;
        }
        let self_unit = crate::com::mdata_to_unit_ref(&args[0]);
        let pre_unit = crate::com::mdata_to_unit_ref(&args[1]);
        let pre_disp = crate::runtime::with_pre_mut(pre_unit, |pre| pre.presentation.clone()).flatten();
        let ok = match pre_disp {
            Some(disp) => crate::runtime::with_play_mut(self_unit, |play| play.set_presentation(&disp))
                .unwrap_or(false),
            None => false,
        };
        crate::com::write_bool_ret(ret, ok);
    }
}
