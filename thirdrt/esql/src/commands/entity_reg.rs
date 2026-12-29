//! 槽位 34「_数据库实体注册」(SqlEntityRegister, HIDDEN)：
//! 供 `easycl` 编译器在启动期通过 `AttrSchema v2` `hook_cmd_slot` 自动登记全部 `@数据表` 结构体。

use edk::abi::*;
use edk::reflect::AttrHookRegRef;

use crate::orm::register_entity_from_hook;
use crate::runtime::write_null;

edk::edk_raw_cmd! {
    name: "_数据库实体注册",
    eg: "SqlEntityRegister",
    explain: "内部命令：由编译器启动期自动调用，收集挂载了 @数据表 的自定义数据类型元数据以供 自动迁移() 使用。",
    category: 1,
    state: CommandState(CommandState::HIDDEN.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_NULL,
    symbol: "esql_fnEntityRegister",
    args: [
        edk::edk_arg!("注册描述", SDT_PTR, ArgState::NONE, "编译器传入的 AttrHookRegistration*"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    write_null(ret);
    if let Some(arg0) = args.first() {
        if let Some(reg) = unsafe { AttrHookRegRef::from_arg(arg0) } {
            let _ = register_entity_from_hook(reg);
        }
    }
}
