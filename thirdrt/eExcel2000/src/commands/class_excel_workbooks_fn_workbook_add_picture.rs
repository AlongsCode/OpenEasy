//! 命令 24「添加图片」 (AddPicture)
//! 所属数据类型: 1「Excel工作簿」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "添加图片",
    eg: "AddPicture",
    explain: "添加一幅硬盘中的图片文件",
    owner_type: 1,
    symbol: "eexcel2000_fnWorkbook_AddPicture",
    args: [
        edk::edk_arg!("文件名", SDT_TEXT, ArgState::NONE, "要创建的 OLE 对象的源文件名"),
        edk::edk_arg!("链接到文件", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE, "若指定为真，就建立图片与其源文件之间的链接。若指定为假，就使图片成为与其源文件的相互独立的复制品"),
        edk::edk_arg!("全部保存", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE, "若为真，则将链接图片和插入图片的文档全部保存；若为假，则只在文档中保存链接信息。如果链接到文件为假，则本参数必须为真", 1),
        edk::edk_arg!("左坐标", SDT_FLOAT, ArgState::NONE, "以磅为单位给出图片左坐标"),
        edk::edk_arg!("顶坐标", SDT_FLOAT, ArgState::NONE, "以磅为单位给出图片顶坐标"),
        edk::edk_arg!("宽度", SDT_FLOAT, ArgState::NONE, "以磅为单位给出图片的宽度"),
        edk::edk_arg!("高度", SDT_FLOAT, ArgState::NONE, "以磅为单位给出图片的高度"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        crate::com::write_null_ret(ret);
        if args.len() < 8 {
            return;
        }
        let unit = crate::com::mdata_to_unit_ref(&args[0]);
        let filename = crate::com::mdata_to_str(&args[1]);
        let link_to_file = args[2].value.bool_val != 0;
        let save_with_doc = args[3].value.bool_val != 0;
        let left = args[4].value.float_val;
        let top = args[5].value.float_val;
        let width = args[6].value.float_val;
        let height = args[7].value.float_val;
        let _ = crate::runtime::with_workbook_mut(unit, |wb| {
            wb.add_picture(&filename, link_to_file, save_with_doc, left, top, width, height);
        });
    }
}
