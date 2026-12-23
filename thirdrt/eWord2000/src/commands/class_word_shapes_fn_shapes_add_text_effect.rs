//! 命令 31「添加艺术字」 (AddTextEffect)
//! 所属数据类型: 2「Word图形」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "添加艺术字",
    eg: "AddTextEffect",
    explain: "向文档中的指定位置添加一个Word艺术字",
    owner_type: 2,
    ret: SDT_BOOL,
    symbol: "eword2000_fnShapes_AddTextEffect",
    args: [
        edk::edk_arg!("内容", SDT_TEXT, ArgState::NONE, "艺术字的内容"),
        edk::edk_arg!("PresetTextEffect", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "预设的文本效果。其值可取MsoPresetTextEffect(参阅Word开发文档) 常量,为-2及0~29共31个文本效果"),
        edk::edk_arg!("字体名", SDT_TEXT, ArgState::HAS_DEFAULT_VALUE, "字体的名称，默认为宋体"),
        edk::edk_arg!("字体大小", SDT_FLOAT, ArgState::HAS_DEFAULT_VALUE, "字体的大小，默认为36号", 36),
        edk::edk_arg!("粗细", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE, "字体的粗细,默认为细"),
        edk::edk_arg!("倾斜", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE, "字体的倾斜，默认为不倾斜"),
        edk::edk_arg!("左", SDT_FLOAT, ArgState::HAS_DEFAULT_VALUE, "左坐标"),
        edk::edk_arg!("顶", SDT_FLOAT, ArgState::HAS_DEFAULT_VALUE, "顶坐标"),
    ],
    text_defaults: [(2, "宋体")],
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
        let preset = crate::com::arg_i32(args, 2, 0);
        let font_name = crate::com::arg_str(args, 3, "宋体");
        let font_size = crate::com::arg_f32(args, 4, 36.0);
        let bold = crate::com::arg_bool(args, 5, false);
        let italic = crate::com::arg_bool(args, 6, false);
        let left = crate::com::arg_f32(args, 7, 0.0);
        let top = crate::com::arg_f32(args, 8, 0.0);
        let ok = crate::runtime::with_shapes_mut(unit, |s| {
            s.add_text_effect(&text, preset, &font_name, font_size, bold, italic, left, top)
        })
        .unwrap_or(false);
        crate::com::write_bool_ret(ret, ok);
    }
}
