//! 槽位 320「_gRPC钩子注册」 (`GrpcHookRegister`, HIDDEN — EDK `AttrSchema` v2 `hook_cmd_slot` 启动期免注册回调)。
//!
//! 编译器在 `@easy_register_attr_hooks` 阶段为每个标注 `@gRPC方法` 的子程序调用本槽位，
//! 传入静态 `AttrHookRegistration*`，自动将其注册进全局 HTTP/2 gRPC 路由表。

use edk::abi::*;
use edk::reflect::AttrHookRegRef;

use crate::grpc::{global_grpc_method_count, register_grpc_hook};
use crate::runtime::write_i32;

edk::edk_raw_cmd! {
    name: "_gRPC钩子注册",
    eg: "GrpcHookRegister",
    explain: "内部命令：供 easycl 编译器在启动期根据 @gRPC服务 / @gRPC方法 扩展属性自动注册 gRPC 处理器。",
    category: 2,
    state: CommandState(CommandState::HIDDEN.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_INT,
    symbol: "internet_fnGrpcHookRegister",
    args: [
        edk::edk_arg!("注册描述", SDT_PTR, ArgState::NONE, "编译器传入的 AttrHookRegistration 指针"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let Some(arg0) = args.first() else {
        write_i32(ret, 0);
        return;
    };
    let Some(reg) = (unsafe { AttrHookRegRef::from_arg(arg0) }) else {
        write_i32(ret, 0);
        return;
    };
    match register_grpc_hook(reg) {
        Ok(_) => write_i32(ret, global_grpc_method_count() as i32),
        Err(_) => write_i32(ret, 0),
    }
}
