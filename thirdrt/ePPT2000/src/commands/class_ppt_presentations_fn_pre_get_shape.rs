//! 命令 13「取图形对象」 (GetShape)
//! 所属数据类型: 1「PPT文稿」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取图形对象",
    eg: "GetShape",
    explain: "获取PowerPoint提供的Shape对象，与3.7版的\"对象\"兼容，可交互操作",
    owner_type: 1,
    ret: 0x00010030u32,
    symbol: "eppt2000_fnPre_GetShape",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        let disp = args.first().and_then(|a| {
            crate::runtime::with_pre_mut(crate::com::mdata_to_unit_ref(a), |pre| pre.shape.clone())
                .flatten()
        });
        crate::com::write_com_object_ret(ret, disp.as_ref());
    }
}
