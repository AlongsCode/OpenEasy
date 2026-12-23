//! 命令 16「置加密方式」 (SetEncryptStyle)
//! 所属数据类型: 1「保密客户端」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "置加密方式",
    eg: "SetEncryptStyle",
    explain: "设置数据网络传输过程中的加密方式，如果没有经过该项设置默认的加密方式为des方法",
    owner_type: 1,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    symbol: "esslayer_fnSetEncryptStyle",
    args: [
        edk::edk_arg!("加密方式", SDT_INT, ArgState::NONE, "该值为0代表采用rc4方法加密，该值为1代表采用des方法加密"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let style = crate::runtime::arg_i32(args, 1, 1);
    if let Some(c) = unsafe { crate::client::borrow_client_or_init(args) } {
        c.set_encrypt_style(style);
    }
    crate::runtime::write_null(ret);
}
