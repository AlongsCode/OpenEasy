//! 命令 20「取连接名称」 (GetEntryName)

#[edk::edk_cmd(
    name = "取连接名称",
    eg = "GetEntryName",
    category = 3,
    explain = "返回指定拨号连接配置的名称",
    os = edk::abi::OsFlag::ALL,
    symbol = "internet_fnGetEntryName",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "拨号网络索引", explain = "指定获取哪一个拨号网络配置信息，索引值从 0 开始，最大值为“取拨号连接数”命令的返回值减一")] arg1: i32,
) -> String {
    crate::legacy::get_entry_name(arg1)
}
