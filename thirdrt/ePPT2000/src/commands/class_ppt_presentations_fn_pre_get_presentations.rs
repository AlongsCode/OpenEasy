//! 命令 8「取文稿集对象」 (GetPresentations)
//! 所属数据类型: 1「PPT文稿」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取文稿集对象",
    eg: "GetPresentations",
    explain: "获取PowerPoint提供的Presentations对象，与3.7版的\"对象\"兼容，可交互操作",
    owner_type: 1,
    ret: 0x00010030u32,
    symbol: "eppt2000_fnPre_GetPresentations",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        let disp = args.first().and_then(|a| {
            crate::runtime::with_pre_mut(crate::com::mdata_to_unit_ref(a), |pre| pre.presentations.clone())
                .flatten()
        });
        crate::com::write_com_object_ret(ret, disp.as_ref());
    }
}
