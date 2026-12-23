//! 命令 8「取文档集对象」 (GetDocuments)
//! 所属数据类型: 1「Word文档集」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取文档集对象",
    eg: "GetDocuments",
    explain: "获取Word提供的Documents对象，与3.7版的\"对象\"兼容",
    owner_type: 1,
    ret: 0x00010030u32,
    symbol: "eword2000_fnDoc_GetDocuments",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        let disp = args.first().and_then(|a| {
            crate::runtime::with_documents_mut(crate::com::mdata_to_unit_ref(a), |d| {
                d.documents.clone()
            })
            .flatten()
        });
        crate::com::write_com_object_ret(ret, disp.as_ref());
    }
}
