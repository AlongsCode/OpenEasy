//! 命令 5「修改程序」 (ModiProgram)

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "修改程序",
    eg: "ModiProgram",
    symbol: "ewizard_fnModiProgram",
    args: [
        edk::edk_arg!("欲修改项类型", local_type(0)),
        edk::edk_arg!("欲修改项名称", SDT_TEXT),
        edk::edk_arg!("欲修改属性", local_type(1), ArgState::NONE, "合法的修改属性与与修改项类型相关，具体如下：\r\n程序集： 名称、备注、公开\r\n子程序： 名称、备注、数据类型、公开、收缩\r\n全局变量、程序集变量、局部变量、子程序参数、数据类型成员、DLL命令参数： 名称、备注、数据类型、数组类型、静态、参考、可空、公开\r\n数据类型： 名称、备注、公开\r\nDLL命令： 名称、备注、公开、DLL库文件名、DLL库命令名、数据类型\r\n窗口： 名称、备注\r\n窗口组件： 名称、备注\r\n常量或资源： 名称、备注、公开、常量或资源值\r\n"),
        edk::edk_arg!("修改值", SDT_ALL, ArgState::NONE, "修改值的数据类型必须与指定欲修改属性的数据类型一致，修改值具体所需要的数据类型请见“程序项属性”中各成员常量的解释"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::edits::queue(5, ret, args) }
}
