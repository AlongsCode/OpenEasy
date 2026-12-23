//! 命令 20「转到」 (GoTo)
//! 所属数据类型: 1「Word文档集」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "转到",
    eg: "GoTo",
    explain: "转到文档中的某一位置",
    owner_type: 1,
    symbol: "eword2000_fnDoc_GoTo",
    args: [
        edk::edk_arg!("项目类型", SDT_INT, ArgState::NONE, "区域或所选内容将移至的项的类型。可以取下列 WdGoToItem(参阅Word开发文档) 常量之一：-1、#标签；0、#段落；1、#页面；2、#表格；3、#线；4、#脚注；5、#尾注；6、#注解；7、#域；8、#图形；9、#对象；10、#等式；11、#标题；12、#百分比；13、#拼写错误；14、#语法错误；15、#阅读错误；"),
        edk::edk_arg!("项目位置", SDT_INT, ArgState::NONE, "区域或所选内容要移至的项。可以取下列 WdGoToDirection(参阅Word开发文档) 常量之一：1、#首；-1、#尾；2、#下一个；2、#关联；3、#上一个；1、#绝对位置；"),
        edk::edk_arg!("项数", SDT_INT, ArgState::NONE, "文档中的项数"),
        edk::edk_arg!("项名称", SDT_TEXT, ArgState::HAS_DEFAULT_VALUE, "如果 \"项目类型\" 参数是 标签、注解、域 或 对象，则本参数指定名称"),
    ],
    text_defaults: [(3, "")],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        crate::com::write_null_ret(ret);
        let Some(first) = args.first() else {
            return;
        };
        let unit = crate::com::mdata_to_unit_ref(first);
        let what = crate::com::arg_i32(args, 1, 0);
        let which = crate::com::arg_i32(args, 2, 1);
        let count = crate::com::arg_i32(args, 3, 1);
        let name = crate::com::arg_str(args, 4, "");
        let _ = crate::runtime::with_documents_mut(unit, |d| d.go_to(what, which, count, &name));
    }
}
