//! 命令 10「取选择区对象」 (GetSelection)
//! 所属数据类型: 1「Word文档集」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取选择区对象",
    eg: "GetSelection",
    explain: "获取Word提供的Selection对象，与3.7版的\"对象\"兼容",
    owner_type: 1,
    ret: 0x00010030u32,
    symbol: "eword2000_fnDoc_GetSelection",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        let disp = args.first().and_then(|a| {
            crate::runtime::with_documents_mut(crate::com::mdata_to_unit_ref(a), |d| {
                d.ensure_selection()
            })
            .flatten()
        });
        crate::com::write_com_object_ret(ret, disp.as_ref());
    }
}
