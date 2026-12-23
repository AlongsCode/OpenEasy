//! 命令 14「打开」 (Open)
//! 所属数据类型: 1「PPT文稿」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "打开",
    eg: "Open",
    explain: "打开一个PowerPoint2000支持打开的文件",
    owner_type: 1,
    ret: SDT_BOOL,
    symbol: "eppt2000_fnPre_Open",
    args: [
        edk::edk_arg!("文件名", SDT_TEXT, ArgState::NONE, "要打开的文件的完整文件名，PowerPoint所支持打开的文件，请参见PowerPoint应用程序 \"文件/打开\"菜单命令"),
        edk::edk_arg!("只读方式", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE, "是否以只读方式打开文件"),
        edk::edk_arg!("无标题方式", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE, "该参数为\"真\"时，将以无标题方式打开文件，此时相当于创建该文件的一份副本。如果该参数为\"假\"，则将该文件名自动定为演示文稿的标题"),
        edk::edk_arg!("可见打开", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE, "该参数为\"真\"时，将在可见窗口中打开文件。设为\"假\"将隐藏打开的演示文稿", 1),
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
        let read_only = crate::com::arg_bool(args, 2, false);
        let untitled = crate::com::arg_bool(args, 3, false);
        let with_window = crate::com::arg_bool(args, 4, true);
        let ok = crate::runtime::with_pre_mut(unit, |pre| {
            pre.open(&file, read_only, untitled, with_window)
        })
        .unwrap_or(false);
        crate::com::write_bool_ret(ret, ok);
    }
}
