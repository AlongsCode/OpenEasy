//! 命令 16「打印」 (PrintOut)
//! 所属数据类型: 1「Word文档集」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "打印",
    eg: "PrintOut",
    explain: "可用此方法打印全部或部分指定文档。此方法的参数与“文件”菜单中“打印”对话框中的选项相对应",
    owner_type: 1,
    level: CommandLevel::HIGH,
    symbol: "eword2000_fnDoc_PrintOut",
    args: [
        edk::edk_arg!("运行宏", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE, "如果此参数为真，则 Microsoft Word 在打印文档的同时继续运行宏", 1),
        edk::edk_arg!("文件追加", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE, "如果该参数为真，则将指定文档添至由输出文件参数所指定的文件中。如果为假，则覆盖输出文件所指定文件的内容"),
        edk::edk_arg!("页面范围", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "页面范围。可为下列WdPrintOutRange常量之一：0、#打印全部文档；1、#打印选择区域；2、#打印当前页；3、#指定范围打印；4、#打印多页行列；"),
        edk::edk_arg!("输出文件名", SDT_TEXT, ArgState::HAS_DEFAULT_VALUE, "如果打印到文件的值为真，则用此参数指定输出文件的路径及文件名"),
        edk::edk_arg!("起始页", SDT_TEXT, ArgState::HAS_DEFAULT_VALUE, "当页面范围参数被设置为3、#指定范围打印时，用此参数指定起始页码"),
        edk::edk_arg!("结束页", SDT_TEXT, ArgState::HAS_DEFAULT_VALUE, "当页面范围参数被设置为3、#指定范围打印时，用此参数指定结束页码"),
        edk::edk_arg!("打印项目", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "指定要打印的项目。可为下列WdPrintOutItem常量之一：0、#文档内容；1、#文档属性；2、#批注；3、#样式；4、#自动图文集词条；5、#按键指定方案；6、#包裹；"),
        edk::edk_arg!("打印份数", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "要打印的份数", 1),
        edk::edk_arg!("打印页码", SDT_TEXT, ArgState::NONE, "要打印的页码和页码范围，以逗号分隔各项。例如，“2, 6-10”表示打印第 2 页和第 6 至 10 页。"),
        edk::edk_arg!("页面类型", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "要打印的页面类型。可为下列WdPrintOutPages常量之一：0、#所有页；1、#只有奇数页；2、#只有偶数页；"),
        edk::edk_arg!("打印到文件", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE, "如该参数值为真，则将打印指令发送到文件。请确保由输出文件参数指定了文件名"),
        edk::edk_arg!("副本", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE, "在打印文档的多份副本时，若此参数为真，则打印完一份副本之后再打印下一份副本"),
        edk::edk_arg!("水平页数", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "在一页纸中水平放置的页数。可以是 1、2、3 或 4。", 1),
        edk::edk_arg!("垂直页数", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "Word 在一页纸中垂直放置的页数。可以是 1、2、3 或 4。", 1),
        edk::edk_arg!("缩放宽度", SDT_INT, ArgState::NONE, "指定 Word 将待打印页面缩放到的宽度，以缇为单位（20 缇 = 1 磅；72 磅 = 1 英寸）"),
        edk::edk_arg!("缩放高度", SDT_INT, ArgState::NONE, "指定 Word 将待打印页面缩放到的高度，以缇为单位（20 缇 = 1 磅；72 磅 = 1 英寸）"),
    ],
    text_defaults: [(3, ""), (4, "1"), (5, "1")],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        crate::com::write_null_ret(ret);
        let Some(first) = args.first() else {
            return;
        };
        let unit = crate::com::mdata_to_unit_ref(first);
        let background = crate::com::arg_bool(args, 1, true);
        let append = crate::com::arg_bool(args, 2, false);
        let range = crate::com::arg_i32(args, 3, 0);
        let output_file = crate::com::arg_str(args, 4, "");
        let from = crate::com::arg_str(args, 5, "1");
        let to = crate::com::arg_str(args, 6, "1");
        let item = crate::com::arg_i32(args, 7, 0);
        let copies = crate::com::arg_i32(args, 8, 1);
        let pages = crate::com::arg_str(args, 9, "");
        let page_type = crate::com::arg_i32(args, 10, 0);
        let print_to_file = crate::com::arg_bool(args, 11, false);
        let collate = crate::com::arg_bool(args, 12, false);
        let zoom_col = crate::com::arg_i32(args, 13, 1);
        let zoom_row = crate::com::arg_i32(args, 14, 1);
        let zoom_w = crate::com::arg_i32(args, 15, 0);
        let zoom_h = crate::com::arg_i32(args, 16, 0);
        let _ = crate::runtime::with_documents_mut(unit, |d| {
            d.print_out(
                background,
                append,
                range,
                &output_file,
                &from,
                &to,
                item,
                copies,
                &pages,
                page_type,
                print_to_file,
                collate,
                zoom_col,
                zoom_row,
                zoom_w,
                zoom_h,
            );
        });
    }
}
