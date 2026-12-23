//! 命令 19「插入幻灯片」 (InsertNewSlide)
//! 所属数据类型: 1「PPT文稿」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "插入幻灯片",
    eg: "InsertNewSlide",
    explain: "插入一张新的幻灯片。注意：本方法的返回值，不具有实际意义。保留此返回值只是为了以后扩展本方法功能用。",
    owner_type: 1,
    ret: SDT_BOOL,
    symbol: "eppt2000_fnPre_InsertNewSlide",
    args: [
        edk::edk_arg!("索引", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "要插入的位置，如果为默认值-1，则将插入到最后的位置", -1),
        edk::edk_arg!("版式", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "新插入幻灯片的样式，使用枚举常量\"幻灯版式\"", 12),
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
        let idx = crate::com::arg_i32(args, 1, -1);
        let layout = crate::com::arg_i32(args, 2, 12);
        let ok = crate::runtime::with_pre_mut(unit, |pre| pre.insert_new_slide(idx, layout))
            .unwrap_or(false);
        crate::com::write_bool_ret(ret, ok);
    }
}
