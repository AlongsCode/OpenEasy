//! 命令 18「输入文本」 (KeyboardInput)
//! 所属数据类型: 1「Word文档集」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "输入文本",
    eg: "KeyboardInput",
    explain: "插入指定的文本，或者输入键盘命令",
    owner_type: 1,
    symbol: "eword2000_fnDoc_KeyboardInput",
    args: [
        edk::edk_arg!("输入类型", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "输入的类型，为以下常量值之一：0、输入字符(后面的文本参数起作用)；1、输入回车；2、输入BackSpace"),
        edk::edk_arg!("输入内容", SDT_TEXT, ArgState::HAS_DEFAULT_VALUE, "如果输入类型等于0，那本参数为实际输入的文本内容"),
    ],
    text_defaults: [(1, "")],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        crate::com::write_null_ret(ret);
        let Some(first) = args.first() else {
            return;
        };
        let unit = crate::com::mdata_to_unit_ref(first);
        let kind = crate::com::arg_i32(args, 1, 0);
        let text = crate::com::arg_str(args, 2, "");
        let _ = crate::runtime::with_documents_mut(unit, |d| d.keyboard_input(kind, &text));
    }
}
