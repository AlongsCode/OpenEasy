//! 命令 24「下移」 (MoveDown)
//! 所属数据类型: 1「Word文档集」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "下移",
    eg: "MoveDown",
    explain: "将所选内容向下移动",
    owner_type: 1,
    symbol: "eword2000_fnDoc_MoveDown",
    args: [
        edk::edk_arg!("度量单位", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "移动所选内容的距离的度量单位，使用枚举常量\"度量单位\"，注意：只有以下常量可用于此参数,\"线\",\"段落\",\"屏幕窗口\",\"屏幕\"", 5),
        edk::edk_arg!("单位数", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "所选内容移动距离的单位数", 1),
        edk::edk_arg!("延伸", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "可以是 0、#移动 或 1、#延伸。如果是 0，则所选内容折叠到结束位置，并向下移动。如果是 1，则所选内容向下扩展"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        crate::com::write_null_ret(ret);
        let Some(first) = args.first() else {
            return;
        };
        let unit = crate::com::mdata_to_unit_ref(first);
        let m_unit = crate::com::arg_i32(args, 1, 5);
        let count = crate::com::arg_i32(args, 2, 1);
        let extend = crate::com::arg_i32(args, 3, 0);
        let _ = crate::runtime::with_documents_mut(unit, |d| {
            d.move_selection(crate::runtime::dispid::SEL_MOVE_DOWN, m_unit, count, extend);
        });
    }
}
