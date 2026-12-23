//! 命令 25「添加艺术字」 (AddTextEffect)
//! 所属数据类型: 1「PPT文稿」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "添加艺术字",
    eg: "AddTextEffect",
    explain: "向幻灯片中添加Office艺术字。注意：本方法的返回值，不具有实际意义。保留此返回值只是为了以后扩展本方法功能用。",
    owner_type: 1,
    ret: SDT_BOOL,
    symbol: "eppt2000_fnPre_AddTextEffect",
    args: [
        edk::edk_arg!("预设效果", SDT_INT, ArgState::NONE, "预设文本效果可为以下 MsoPresetTextEffect 常数之一(参见PowerPoint2000开发文档)，为-2 ~ 39 (无-1) 的整数型常量 "),
        edk::edk_arg!("文本", SDT_TEXT, ArgState::NONE, "艺术字的文本"),
        edk::edk_arg!("字体名称", SDT_TEXT, ArgState::HAS_DEFAULT_VALUE, "艺术字的字体名称"),
        edk::edk_arg!("字体大小", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "艺术字的字体大小", 32),
        edk::edk_arg!("加粗", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE, "艺术字是否加粗"),
        edk::edk_arg!("倾斜", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE, "艺术字是否倾斜"),
        edk::edk_arg!("左边", SDT_INT, ArgState::NONE, "左坐标，磅为单位"),
        edk::edk_arg!("顶边", SDT_INT, ArgState::NONE, "顶坐标，磅为单位"),
    ],
    text_defaults: [(2, "宋体")],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        if args.len() < 9 {
            crate::com::write_bool_ret(ret, false);
            return;
        }
        let unit = crate::com::mdata_to_unit_ref(&args[0]);
        let preset = crate::com::arg_i32(args, 1, 0);
        let text = crate::com::arg_str(args, 2, "");
        let font_name = crate::com::arg_str(args, 3, "宋体");
        let font_size = crate::com::arg_i32(args, 4, 32);
        let bold = crate::com::arg_bool(args, 5, false);
        let italic = crate::com::arg_bool(args, 6, false);
        let left = crate::com::arg_i32(args, 7, 0);
        let top = crate::com::arg_i32(args, 8, 0);
        let ok = crate::runtime::with_pre_mut(unit, |pre| {
            pre.add_text_effect(preset, &text, &font_name, font_size, bold, italic, left, top)
        })
        .unwrap_or(false);
        crate::com::write_bool_ret(ret, ok);
    }
}
