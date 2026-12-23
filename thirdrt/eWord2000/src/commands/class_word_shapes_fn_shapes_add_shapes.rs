//! 命令 29「添加图形」 (AddShapes)
//! 所属数据类型: 2「Word图形」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "添加图形",
    eg: "AddShapes",
    explain: "向文档中的指定位置添加一个图形",
    owner_type: 2,
    ret: SDT_BOOL,
    symbol: "eword2000_fnShapes_AddShapes",
    args: [
        edk::edk_arg!("图形类型", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "指定要创建的自选图形的类型。其值可取任意的 MsoAutoShapeType 常量(请参阅Word开发文档),可以是-2以及1~138共139个图形。", 1),
        edk::edk_arg!("左", SDT_FLOAT, ArgState::HAS_DEFAULT_VALUE, "左坐标"),
        edk::edk_arg!("顶", SDT_FLOAT, ArgState::HAS_DEFAULT_VALUE, "顶坐标"),
        edk::edk_arg!("宽", SDT_FLOAT, ArgState::HAS_DEFAULT_VALUE, "宽度", 100),
        edk::edk_arg!("高", SDT_FLOAT, ArgState::HAS_DEFAULT_VALUE, "高度", 100),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        let Some(first) = args.first() else {
            crate::com::write_bool_ret(ret, false);
            return;
        };
        let unit = crate::com::mdata_to_unit_ref(first);
        let shape_type = crate::com::arg_i32(args, 1, 1);
        let left = crate::com::arg_f32(args, 2, 0.0);
        let top = crate::com::arg_f32(args, 3, 0.0);
        let w = crate::com::arg_f32(args, 4, 100.0);
        let h = crate::com::arg_f32(args, 5, 100.0);
        let ok = crate::runtime::with_shapes_mut(unit, |s| s.add_shape(shape_type, left, top, w, h))
            .unwrap_or(false);
        crate::com::write_bool_ret(ret, ok);
    }
}
