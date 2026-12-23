//! 命令 5「置程序」 (SetWordApp)
//! 所属数据类型: 1「Word文档集」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "置程序",
    eg: "SetWordApp",
    explain: "设置Word程序，成功返回真，失败返回假，注意：在使用本对象的任何方法及属性前必须先使用本方法",
    owner_type: 1,
    ret: SDT_BOOL,
    symbol: "eword2000_fnDoc_SetWordApp",
    args: [
        edk::edk_arg!("对象名", local_type(0), ArgState::NONE, "本参数提供要设置的Word程序对象"),
        edk::edk_arg!("是否添加文档", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE, "是否自动添加新的文档", 1),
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
        let auto_add = crate::com::arg_bool(args, 2, true);
        let app_disp = crate::runtime::with_app_mut(app_unit, |app| app.app.clone()).flatten();
        let ok = match app_disp {
            Some(disp) => crate::runtime::with_documents_mut(self_unit, |docs| {
                docs.set_word_app(&disp, auto_add)
            })
            .unwrap_or(false),
            None => false,
        };
        crate::com::write_bool_ret(ret, ok);
    }
}
