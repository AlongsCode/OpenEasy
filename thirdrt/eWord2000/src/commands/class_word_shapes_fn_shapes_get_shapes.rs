//! 命令 27「取图形对象」 (GetShapes)
//! 所属数据类型: 2「Word图形」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取图形对象",
    eg: "GetShapes",
    explain: "获取Word提供的Shapes对象，与3.7版的\"对象\"兼容",
    owner_type: 2,
    ret: 0x00010030u32,
    symbol: "eword2000_fnShapes_GetShapes",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        let disp = args.first().and_then(|a| {
            crate::runtime::with_shapes_mut(crate::com::mdata_to_unit_ref(a), |s| s.shapes.clone())
                .flatten()
        });
        crate::com::write_com_object_ret(ret, disp.as_ref());
    }
}
