//! 命令 6「置组件属性」 (SetCtrlProperty)

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "置组件属性",
    eg: "SetCtrlProperty",
    symbol: "ewizard_fnSetCtrlProperty",
    args: [
        edk::edk_arg!("组件属性名", SDT_TEXT, ArgState::NONE, "组件属性名以“窗口名.组件名.属性名”或“窗口名.属性名”格式表示，注意窗口组件包括菜单项"),
        edk::edk_arg!("属性值", SDT_ALL, ArgState::NONE, "属性值的数据类型必须与指定组件属性的数据类型一致"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::edits::queue(6, ret, args) }
}
