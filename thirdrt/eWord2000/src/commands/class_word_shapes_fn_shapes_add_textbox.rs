//! 命令 30「添加文本框」 (AddTextbox)
//! 所属数据类型: 2「Word图形」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "添加文本框",
    eg: "AddTextbox",
    explain: "向文档中的指定位置添加一个文本框",
    owner_type: 2,
    ret: SDT_BOOL,
    symbol: "eword2000_fnShapes_AddTextbox",
    args: [
        edk::edk_arg!("内容", SDT_TEXT, ArgState::NONE, "文本框中的文本"),
        edk::edk_arg!("方向", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "指定文本的方向。其值可取下列 MsoTextOrientation(参阅Word开发文档)常量之一：-2、#混合方向；1、#水平；2、#向上；3、#向下；4、#远东垂直；5、#垂直；6、#远东水平旋转；", 3),
        edk::edk_arg!("左", SDT_FLOAT, ArgState::HAS_DEFAULT_VALUE, "左坐标"),
        edk::edk_arg!("顶", SDT_FLOAT, ArgState::HAS_DEFAULT_VALUE, "顶坐标"),
        edk::edk_arg!("宽", SDT_FLOAT, ArgState::HAS_DEFAULT_VALUE, "宽度", 100),
        edk::edk_arg!("高", SDT_FLOAT, ArgState::HAS_DEFAULT_VALUE, "高度", 100),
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
        let text = crate::com::arg_str(args, 1, "");
        let orient = crate::com::arg_i32(args, 2, 3);
        let left = crate::com::arg_f32(args, 3, 0.0);
        let top = crate::com::arg_f32(args, 4, 0.0);
        let w = crate::com::arg_f32(args, 5, 100.0);
        let h = crate::com::arg_f32(args, 6, 100.0);
        let ok = crate::runtime::with_shapes_mut(unit, |s| {
            s.add_textbox(&text, orient, left, top, w, h)
        })
        .unwrap_or(false);
        crate::com::write_bool_ret(ret, ok);
    }
}
