//! 命令 23「添加图片」 (AddPicture)
//! 所属数据类型: 1「PPT文稿」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "添加图片",
    eg: "AddPicture",
    explain: "向幻灯片中添加一张PowerPoint支持的图形/图象文件(*.jpg,*.bmp,*.png,*.emf/wmf,*.gif,*.eps,*.pcx,*.pcd,*.tiff...)，具体支持的格式列表请参见PowerPoint应用程序 \"插入/图片/来自文件\" 菜单命令。注意：本方法的返回值，不具有实际意义。保留此返回值只是为了以后扩展本方法功能用。",
    owner_type: 1,
    ret: SDT_BOOL,
    symbol: "eppt2000_fnPre_AddPicture",
    args: [
        edk::edk_arg!("文件名", SDT_TEXT, ArgState::NONE, "图片文件名"),
        edk::edk_arg!("链接到文件", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE, "如果设该参数为\"真\"会将图片链接到创建它的文件；如果该参数为\"假\"则将图片制成该文件的一个独立副本"),
        edk::edk_arg!("保存图片", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE, "如果设该参数为\"真\"会将链接的图片与插入到的文档全部保存；如果设该参数为\"假\"则仅保存该文档中的链接信息。如果\"链接到文件\"为\"假\"则此参数必须为\"真\"", 1),
        edk::edk_arg!("左边", SDT_INT, ArgState::NONE, "左坐标，磅为单位"),
        edk::edk_arg!("顶边", SDT_INT, ArgState::NONE, "顶坐标，磅为单位"),
        edk::edk_arg!("宽度", SDT_INT, ArgState::NONE, "宽度，磅为单位"),
        edk::edk_arg!("高度", SDT_INT, ArgState::NONE, "高度，磅为单位"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        if args.len() < 8 {
            crate::com::write_bool_ret(ret, false);
            return;
        }
        let unit = crate::com::mdata_to_unit_ref(&args[0]);
        let file = crate::com::arg_str(args, 1, "");
        let link = crate::com::arg_bool(args, 2, false);
        let save = crate::com::arg_bool(args, 3, true);
        let left = crate::com::arg_i32(args, 4, 0);
        let top = crate::com::arg_i32(args, 5, 0);
        let w = crate::com::arg_i32(args, 6, 100);
        let h = crate::com::arg_i32(args, 7, 100);
        let ok = crate::runtime::with_pre_mut(unit, |pre| {
            pre.add_picture(&file, link, save, left, top, w, h)
        })
        .unwrap_or(false);
        crate::com::write_bool_ret(ret, ok);
    }
}
