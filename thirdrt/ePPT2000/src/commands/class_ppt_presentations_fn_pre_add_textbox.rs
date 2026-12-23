//! 命令 26「添加文本框」 (AddTextbox)
//! 所属数据类型: 1「PPT文稿」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "添加文本框",
    eg: "AddTextbox",
    explain: "向幻灯片中添加一个文本框。注意：本方法的返回值，不具有实际意义。保留此返回值只是为了以后扩展本方法功能用。",
    owner_type: 1,
    ret: SDT_BOOL,
    symbol: "eppt2000_fnPre_AddTextbox",
    args: [
        edk::edk_arg!("文本", SDT_TEXT, ArgState::NONE, "文本框的文本"),
        edk::edk_arg!("方向", SDT_INT, ArgState::NONE, "标签中的文本方向，使用枚举常量\"文本方向\"，注意：部分常量可能无法使用"),
        edk::edk_arg!("左边", SDT_INT, ArgState::NONE, "左坐标，磅为单位"),
        edk::edk_arg!("顶边", SDT_INT, ArgState::NONE, "顶左边，磅为单位"),
        edk::edk_arg!("宽度", SDT_INT, ArgState::NONE, "宽度，磅为单位"),
        edk::edk_arg!("高度", SDT_INT, ArgState::NONE, "高度，磅为单位"),
        edk::edk_arg!("自动调整大小", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE, "是否自动调整大小以显示其完整的内容", 1),
        edk::edk_arg!("左边界距离", SDT_INT, ArgState::NONE, "以磅为单位指定从文本框左边界到包含文本的形状中内接矩形左边界的距离"),
        edk::edk_arg!("右边界距离", SDT_INT, ArgState::NONE, "以磅为单位指定从文本框右边界到包含文本的形状中内接矩形右边界的距离"),
        edk::edk_arg!("顶边界距离", SDT_INT, ArgState::NONE, "以磅为单位指定从文本框架顶端到包含文本的形状中内接矩形顶端的距离"),
        edk::edk_arg!("底边界距离", SDT_INT, ArgState::NONE, "以磅为单位指定从文本框底端到包含文本的形状中内接矩形底端的距离"),
        edk::edk_arg!("自动折行", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE, "指定文本是否自动折行以容纳于形状中", 1),
        edk::edk_arg!("水平定位类型", SDT_INT, ArgState::NONE, "指定文本的水平定位类型，使用枚举常量\"文本水平定位\""),
        edk::edk_arg!("垂直定位类型", SDT_INT, ArgState::NONE, "指定文本的垂直定位类型，使用枚举常量\"文本垂直定位\""),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        if args.len() < 15 {
            crate::com::write_bool_ret(ret, false);
            return;
        }
        let unit = crate::com::mdata_to_unit_ref(&args[0]);
        let text = crate::com::arg_str(args, 1, "");
        let orient = crate::com::arg_i32(args, 2, 1);
        let left = crate::com::arg_i32(args, 3, 0);
        let top = crate::com::arg_i32(args, 4, 0);
        let w = crate::com::arg_i32(args, 5, 100);
        let h = crate::com::arg_i32(args, 6, 100);
        let auto_size = crate::com::arg_bool(args, 7, true);
        let ml = crate::com::arg_i32(args, 8, 0);
        let mr = crate::com::arg_i32(args, 9, 0);
        let mt = crate::com::arg_i32(args, 10, 0);
        let mb = crate::com::arg_i32(args, 11, 0);
        let wrap = crate::com::arg_bool(args, 12, true);
        let ha = crate::com::arg_i32(args, 13, 1);
        let va = crate::com::arg_i32(args, 14, 1);
        let ok = crate::runtime::with_pre_mut(unit, |pre| {
            pre.add_textbox(&text, orient, left, top, w, h, auto_size, ml, mr, mt, mb, wrap, ha, va)
        })
        .unwrap_or(false);
        crate::com::write_bool_ret(ret, ok);
    }
}
