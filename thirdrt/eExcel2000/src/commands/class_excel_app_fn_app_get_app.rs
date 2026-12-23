//! 命令 2「取程序对象」 (GetApp)
//! 所属数据类型: 0「Excel程序」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取程序对象",
    eg: "GetApp",
    explain: "获取Excel提供的Application对象。与易语言“对象”数据类型兼容，可交互操作",
    owner_type: 0,
    ret: 0x00010030u32,
    symbol: "eexcel2000_fnApp_GetApp",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        let disp = args
            .first()
            .and_then(|a| crate::runtime::with_app_mut(crate::com::mdata_to_unit_ref(a), |s| s.app.clone()))
            .flatten();
        crate::com::write_com_object_ret(ret, disp.as_ref());
    }
}
