//! 命令 0「创建」 (Create)
//! 所属数据类型: 0「Excel程序」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "创建",
    eg: "Create",
    explain: "创建Excel程序对象，本对象原有内容将被释放。成功返回真，否则返回假。注意：在本支持库的任何操作前，必须要先使用本方法创建",
    owner_type: 0,
    ret: SDT_BOOL,
    symbol: "eexcel2000_fnApp_Create",
    args: [
        edk::edk_arg!(
            "错误文本",
            SDT_TEXT,
            ArgState(ArgState::RECEIVE_VAR.raw() | ArgState::DEFAULT_VALUE_EMPTY.raw()),
            "如果创建失败，将通过此参数返回错误文本"
        ),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        if args.is_empty() {
            crate::com::write_bool_ret(ret, false);
            return;
        }
        let unit = crate::com::mdata_to_unit_ref(&args[0]);
        let res = crate::runtime::with_app_mut(unit, |app| app.create());
        let (ok, err_msg) = match res {
            Some(Ok(())) => (true, String::new()),
            Some(Err(e)) => (false, e),
            None => (false, "未找到有效的 Excel程序 组件实例".to_owned()),
        };
        if args.len() > 1 {
            crate::com::mdata_write_ref_text(&args[1], &err_msg);
        }
        crate::com::write_bool_ret(ret, ok);
    }
}
