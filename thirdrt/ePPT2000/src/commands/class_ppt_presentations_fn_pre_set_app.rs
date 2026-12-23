//! 命令 5「置程序」 (SetApp)
//! 所属数据类型: 1「PPT文稿」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "置程序",
    eg: "SetApp",
    explain: "设置PowerPoint程序。成功返回\"真\"，失败返回\"假\"。注意：在使用本对象的任何方法及属性前必须先使用本方法",
    owner_type: 1,
    ret: SDT_BOOL,
    symbol: "eppt2000_fnPre_SetApp",
    args: [
        edk::edk_arg!("PPT程序对象", local_type(0), ArgState::NONE, "PPT程序对象"),
        edk::edk_arg!("新文稿", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE, "在置程序后，本对象自动新建一个文稿集(Presentations)对象，如果本参数为\"真\"，那将在文稿集的基础上新建一个文稿", 1),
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
        let app_unit = crate::com::mdata_to_unit_ref(&args[1]);
        let add_new = crate::com::arg_bool(args, 2, true);
        let app_disp = crate::runtime::with_app_mut(app_unit, |app| app.app.clone()).flatten();
        let ok = match app_disp {
            Some(disp) => crate::runtime::with_pre_mut(self_unit, |pre| pre.set_app(&disp, add_new))
                .unwrap_or(false),
            None => false,
        };
        crate::com::write_bool_ret(ret, ok);
    }
}
