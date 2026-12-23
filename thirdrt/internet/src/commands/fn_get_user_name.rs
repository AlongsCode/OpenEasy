//! 命令 21「取用户帐号」 (GetUserName)

#[edk::edk_cmd(
    name = "取用户帐号",
    eg = "GetUserName",
    category = 3,
    explain = "返回指定拨号连接配置所使用的用户帐号名称",
    os = edk::abi::OsFlag::ALL,
    symbol = "internet_fnGetUserName",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "拨号网络索引", explain = "指定获取哪一个拨号网络配置信息，索引值从 0 开始，最大值为“取拨号连接数”命令的返回值减一")] arg1: i32,
) -> String {
    crate::legacy::get_user_name(arg1)
}
