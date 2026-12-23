//! 命令 15「保存」 (SaveAs)
//! 所属数据类型: 1「PPT文稿」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "保存",
    eg: "SaveAs",
    explain: "用一个新的文件名来保存当前文档",
    owner_type: 1,
    ret: SDT_BOOL,
    symbol: "eppt2000_fnPre_SaveAs",
    args: [
        edk::edk_arg!("文件名", SDT_TEXT, ArgState::NONE, "指定文件的存盘名称。如果不指定路径名则 PowerPoint 将文件存于当前文件夹"),
        edk::edk_arg!("格式", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "指定文件的保存格式，使用枚举常量中的\"PPT格式\"", 11),
        edk::edk_arg!("嵌入字体", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE, "该参数指定是否在保存的演示文稿中嵌入 TrueType 字体"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        if args.len() < 2 {
            crate::com::write_bool_ret(ret, false);
            return;
        }
        let unit = crate::com::mdata_to_unit_ref(&args[0]);
        let file = crate::com::arg_str(args, 1, "");
        let format = crate::com::arg_i32(args, 2, 11);
        let embed = crate::com::arg_bool(args, 3, false);
        let ok = crate::runtime::with_pre_mut(unit, |pre| pre.save_as(&file, format, embed))
            .unwrap_or(false);
        crate::com::write_bool_ret(ret, ok);
    }
}
