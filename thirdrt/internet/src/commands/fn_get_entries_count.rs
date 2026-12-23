//! 命令 19「取拨号连接数」 (GetEntriesCount)

#[edk::edk_cmd(
    name = "取拨号连接数",
    eg = "GetEntriesCount",
    category = 3,
    explain = "返回用户在Windows系统中已建立的拨号连接配置数目",
    os = edk::abi::OsFlag::ALL,
    symbol = "internet_fnGetEntriesCount",
    const_name = CMD
)]
pub fn implement() -> i32 {
    crate::legacy::get_entries_count()
}
