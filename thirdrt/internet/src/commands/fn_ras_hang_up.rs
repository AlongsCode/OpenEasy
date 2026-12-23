//! 命令 24「挂断」 (RasHangUp)

#[edk::edk_cmd(
    name = "挂断",
    eg = "RasHangUp",
    category = 3,
    explain = "挂断当前拨号网络连接。一旦不再需要拨号网络连接，就可以使用本命令将连接断开",
    os = edk::abi::OsFlag::ALL,
    symbol = "internet_fnRasHangUp",
    const_name = CMD
)]
pub fn implement() {
    crate::legacy::ras_hang_up();
}
