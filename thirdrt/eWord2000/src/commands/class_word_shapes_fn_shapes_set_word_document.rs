//! 命令 25「置文档」 (SetWordDocument)
//! 所属数据类型: 2「Word图形」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "置文档",
    eg: "SetWordDocument",
    explain: "设置Word文档，成功返回真，失败返回假，注意：在使用本对象的任何方法及属性前必须先使用本方法",
    owner_type: 2,
    ret: SDT_BOOL,
    symbol: "eword2000_fnShapes_SetWordDocument",
    args: [
        edk::edk_arg!("Word文档集对象", local_type(1), ArgState::NONE, "本参数提供要设置的Word文档集对象"),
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
        let docs_unit = crate::com::mdata_to_unit_ref(&args[1]);
        let doc_disp = crate::runtime::with_documents_mut(docs_unit, |d| d.document.clone()).flatten();
        let ok = match doc_disp {
            Some(disp) => crate::runtime::with_shapes_mut(self_unit, |s| s.set_word_document(&disp))
                .unwrap_or(false),
            None => false,
        };
        crate::com::write_bool_ret(ret, ok);
    }
}
