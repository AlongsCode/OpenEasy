//! 命令 10「创建」 (Create)
//! 所属数据类型: 0「位图」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "创建",
    eg: "Create",
    explain: "创建一个指定大小、位深度的位图，本对象内原有数据会被自动释放。成功返回真，失败返回假。如果失败，随后立即调用本对象的“取错误信息”命令将取得一个非空文本，该文本为失败的原因。",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "bmpoperate_fnDIBCreate",
    args: [
        edk::edk_arg!("宽度", SDT_INT, ArgState::NONE, "位图的实际宽度"),
        edk::edk_arg!("高度", SDT_INT, ArgState::NONE, "位图的实际高度"),
        edk::edk_arg!("位深度", SDT_SHORT, ArgState::NONE, "位图的颜色位深度。参看“取位深度”命令"),
        edk::edk_arg!("初始颜色", SDT_INT, ArgState::OPTIONAL, "位图的初始颜色。如果本参数被省略，则新建的位图内包含的颜色数据不会被初始化，这样可以加快创建的速度，但是在使用本位图前可能需要手动进行必要的初始化。"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let width = crate::abi_adapter::arg::<i32>(args, 1);
    let height = crate::abi_adapter::arg::<i32>(args, 2);
    let depth = crate::abi_adapter::arg::<i16>(args, 3);
    let color = crate::abi_adapter::arg::<Option<i32>>(args, 4);
    crate::abi_adapter::with_dib(ret, args, false, |dib| {
        dib.create(width, height, depth, color)?;
        Ok(true)
    });
}
