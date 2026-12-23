//! 命令 0「复制程序」 (CopyProgram)

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "复制程序",
    eg: "CopyProgram",
    explain: "通过复制的方式建立指定程序项",
    symbol: "ewizard_fnCopyProgram",
    args: [
        edk::edk_arg!("欲复制项类型", local_type(0)),
        edk::edk_arg!("欲复制项名称", SDT_TEXT),
        edk::edk_arg!("新项目名称", SDT_TEXT, ArgState::NONE, "必须确保该名称合法且不重复"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::edits::queue(0, ret, args) }
}
