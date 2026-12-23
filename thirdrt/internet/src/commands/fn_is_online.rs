//! 命令 23「是否已在线」 (IsOnline)

#[edk::edk_cmd(
    name = "是否已在线",
    eg = "IsOnline",
    category = 3,
    explain = "如果当前已经存在可用的网络连接(即已连接到网络上)，返回真，否则返回假",
    os = edk::abi::OsFlag::ALL,
    symbol = "internet_fnIsOnline",
    const_name = CMD
)]
pub fn implement() -> bool {
    crate::legacy::is_online()
}
