//! 命令 15「置连接公钥」 (SetLinkPublicKey)
//! 所属数据类型: 1「保密客户端」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "置连接公钥",
    eg: "SetLinkPublicKey",
    explain: "设置客户端连接的过程中使用的公钥和公共模数，公钥和公共模数是公开的。加解密采用非对称的RSA加解密方法。服务程序掌握私钥和公共模数，这样客户端和服务器端在连接成功后立刻使用该密钥进行验证，以确认通讯的双方是否可以相互信任，如果验证不成功，立刻断开连接。客户端掌握的公钥和公共模数和服务器的私钥和公共模数是相匹配的。设置成功返回真，否则返回假",
    owner_type: 1,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "esslayer_fnSetLinkPublicKey",
    args: [
        edk::edk_arg!("公钥文本", SDT_TEXT, ArgState::NONE, "为十六进制数值文本"),
        edk::edk_arg!("公共模数", SDT_TEXT, ArgState::NONE, "为十六进制数值文本"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let pub_k = crate::runtime::arg_text_lossy(args, 1);
    let mod_k = crate::runtime::arg_text_lossy(args, 2);
    let ok = unsafe { crate::client::borrow_client_or_init(args) }
        .map(|c| c.set_public_key(&pub_k, &mod_k))
        .unwrap_or(false);
    crate::runtime::write_bool(ret, ok);
}
