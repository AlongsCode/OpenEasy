//! 命令 19「取消息代码」 (ClientGetMsgCode)
//! 所属数据类型: 1「保密客户端」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取消息代码",
    eg: "ClientGetMsgCode",
    explain: "取得触发“处理函数”的消息代码。该方法必须在客户程序的“处理函数”中使用。返回1表示有服务器主动或意外断开与客户程序的连接，返回2表示有数据到达客户程序，返回-1表示出错",
    owner_type: 1,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_INT,
    symbol: "esslayer_fnClientGetMsgCode",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let code = unsafe { crate::client::borrow_client(args) }
        .map(|c| c.get_msg_code())
        .unwrap_or(-1);
    crate::runtime::write_i32(ret, code);
}
