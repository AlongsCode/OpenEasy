//! 命令 9「取文档对象」 (GetDocument)
//! 所属数据类型: 1「Word文档集」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取文档对象",
    eg: "GetDocument",
    explain: "获取Word提供的Document对象，与3.7版的\"对象\"兼容",
    owner_type: 1,
    ret: 0x00010030u32,
    symbol: "eword2000_fnDoc_GetDocument",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        let disp = args.first().and_then(|a| {
            crate::runtime::with_documents_mut(crate::com::mdata_to_unit_ref(a), |d| {
                d.document.clone()
            })
            .flatten()
        });
        crate::com::write_com_object_ret(ret, disp.as_ref());
    }
}
