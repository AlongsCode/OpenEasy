//! 命令 2「删除程序」 (RemoveProgram)

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "删除程序",
    eg: "RemoveProgram",
    explain: "删除程序中的指定程序项",
    symbol: "ewizard_fnRemoveProgram",
    args: [
        edk::edk_arg!("欲删除项类型", local_type(0)),
        edk::edk_arg!("欲删除项名称", SDT_TEXT),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::edits::queue(2, ret, args) }
}
