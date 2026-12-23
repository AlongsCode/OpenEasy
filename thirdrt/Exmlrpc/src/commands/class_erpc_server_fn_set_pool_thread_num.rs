//! 命令 3「置线程池大小」 (SetPoolThreadNum)
//! 所属数据类型: 0「远程服务」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "置线程池大小",
    eg: "SetPoolThreadNum",
    explain: "设置每一个线程池内的线程数量的最大值和最小值，该项设置必须在服务器启动之前设置。服务系统拥有四个线程池，一个接收线程池一个发送线程池还有两个处理线程池，该方法是设置每一个线程池内的允许线程数量。由于线程池内的线程数量是可以随环境的变化而增加或减少的，所以该方法也就是设置线程池内的线程数量的变化区间，系统会根据该设置取最优化的值。如果不进行该项设置，系统将采用默认的设置，即最小线程数量为5，最大线程数量为20。线程数量的最小值不能小于1。设置成功返回真，失败返回假",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "exmlrpc_fnSetPoolThreadNum",
    args: [
        edk::edk_arg!("最小线程数", SDT_INT, ArgState::NONE, "线程池内的线程数量的最小值"),
        edk::edk_arg!("最大线程数", SDT_INT, ArgState::NONE, "线程池内的线程数量的最大值"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let min_t = crate::runtime::arg_i32(args, 1, 5);
    let max_t = crate::runtime::arg_i32(args, 2, 20);
    let ok = unsafe {
        crate::server::borrow_server_or_init(args)
            .map(|srv| srv.set_pool_thread_num(min_t, max_t))
            .unwrap_or(false)
    };
    crate::runtime::write_bool(ret, ok);
}
