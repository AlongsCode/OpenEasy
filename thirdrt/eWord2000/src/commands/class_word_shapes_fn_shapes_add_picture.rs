//! 命令 28「添加图片」 (AddPicture)
//! 所属数据类型: 2「Word图形」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "添加图片",
    eg: "AddPicture",
    explain: "向文档中的指定位置添加一张图片",
    owner_type: 2,
    ret: SDT_BOOL,
    symbol: "eword2000_fnShapes_AddPicture",
    args: [
        edk::edk_arg!("图片文件名", SDT_TEXT, ArgState::NONE, "指定要添加图片的文件名"),
        edk::edk_arg!("链接到文件", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE, "如果此属性设置为真，则将 OLE 对象与创建该对象的文件链接。如果设置为假，则令该 OLE 对象成为该文件的独立副本。默认值为假"),
        edk::edk_arg!("文档中存储", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE, "如果此属性为真，则将链接的图片与文档全部保存。默认值为假", 1),
        edk::edk_arg!("左", SDT_FLOAT, ArgState::HAS_DEFAULT_VALUE, "左坐标"),
        edk::edk_arg!("顶", SDT_FLOAT, ArgState::HAS_DEFAULT_VALUE, "顶坐标"),
        edk::edk_arg!("宽度", SDT_FLOAT, ArgState::HAS_DEFAULT_VALUE, "宽度", 100),
        edk::edk_arg!("高度", SDT_FLOAT, ArgState::HAS_DEFAULT_VALUE, "高度", 100),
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
        let link = crate::com::arg_bool(args, 2, false);
        let save = crate::com::arg_bool(args, 3, true);
        let left = crate::com::arg_f32(args, 4, 0.0);
        let top = crate::com::arg_f32(args, 5, 0.0);
        let w = crate::com::arg_f32(args, 6, 100.0);
        let h = crate::com::arg_f32(args, 7, 100.0);
        let ok = crate::runtime::with_shapes_mut(unit, |s| {
            s.add_picture(&file, link, save, left, top, w, h)
        })
        .unwrap_or(false);
        crate::com::write_bool_ret(ret, ok);
    }
}
