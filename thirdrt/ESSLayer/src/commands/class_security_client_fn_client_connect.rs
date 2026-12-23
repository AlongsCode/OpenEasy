//! 命令 17「连接」 (ClientConnect)
//! 所属数据类型: 1「保密客户端」

use edk::abi::*;

const ARGS: [ArgInfo; 4] = [
    edk::edk_arg!("服务器地址", SDT_TEXT, ArgState::NONE, "本参数是欲连接的服务器的IP地址，也可以是服务器的域名或者是内网的计算机名"),
    edk::edk_arg!("端口", SDT_INT, ArgState::NONE, "待连接服务器的端口"),
    edk::edk_arg!("处理函数", SDT_SUB_PTR, ArgState::NONE, "本参数作为客户程序的事件触发方法，如果有默认事件产生，系统将自动调用的该函数。例如服务器发送数据到客户端，或者是服务器主动或意外断开与客户端的连接，系统都会自动执行该方法。此处理函数可以没有参数，或有一个整数型参数，见下一个参数的说明。"),
    edk::edk_arg!("处理函数参数", SDT_INT, ArgState::OPTIONAL, "如果提供了本参数，则处理函数必须接收一个整数型参数，此参数值将被传递到处理函数中。"),
];

edk::edk_raw_cmd! {
    name: "连接",
    eg: "ClientConnect",
    explain: "连接到保密服务器，成功真，失败返回假",
    owner_type: 1,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "esslayer_fnClientConnect",
    args: [ARGS[0], ARGS[1], ARGS[2], ARGS[3]],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let host = crate::runtime::arg_text_lossy(args, 1);
    let port = crate::runtime::arg_i32(args, 2, -1);
    let cb = crate::runtime::arg_sub_ptr(args, 3);
    let user_param = crate::runtime::arg_opt_i32(args, 4);
    let ok = unsafe { crate::client::borrow_client_or_init(args) }
        .map(|c| c.connect(&host, port, cb, user_param))
        .unwrap_or(false);
    crate::runtime::write_bool(ret, ok);
}

pub mod asynchronous {
    use super::*;
    use crate::runtime::{arg_i32, arg_opt_i32, arg_sub_ptr, arg_text_lossy};

    edk::edk_raw_cmd! {
        name: "协程连接",
        eg: "ClientConnectAsync",
        explain: "等待连接和握手完成，成功返回真。失败由 .尝试 或 @可错误 处理。收发及断线事件沿用连接命令的处理函数。",
        owner_type: 1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()
            | CommandState::ASYNC.raw() | CommandState::FALLIBLE.raw()),
        ret: SDT_BOOL,
        symbol: "esslayer_fnClientConnectAsync",
        args: [
            ARGS[0], ARGS[1], ARGS[2], ARGS[3],
            edk::edk_arg!("超时毫秒", SDT_INT, ArgState::OPTIONAL, "连接和握手共用的时限。省略或非正数时，连接和握手各限 15 秒。"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(out) = (unsafe { ret.as_mut() }) else {
            return;
        };
        *out = MDataInf::zeroed();
        out.dt_data_type = SDT_INT64;
        let Some(task) = edk::host::AsyncTask::new("保密客户端.协程连接") else {
            return;
        };
        out.value.int64_val = task.id();
        let Some(client) = (unsafe { crate::client::borrow_client_or_init(args) }) else {
            return task.fail(400, "无效的保密客户端");
        };
        client.connect_async(
            &arg_text_lossy(args, 1),
            arg_i32(args, 2, -1),
            arg_sub_ptr(args, 3),
            arg_opt_i32(args, 4),
            arg_i32(args, 5, 0),
            task,
        );
    }
}
