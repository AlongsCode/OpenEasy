//! 命令 52「输出SQL」 (SQL语句序号)

#[edk::edk_cmd(
    name = "输出SQL",
    eg = "SQL语句序号",
    explain = "SQL语句的序号",
    os = edk::abi::OsFlag::NONE,
    state = edk::abi::CommandState::HIDDEN,
    symbol = "mysql_elib_mysql_debug",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "SQL语句序号", explain = "SQL语句的序号")] arg1: i32,
    #[arg(name = "返回SQL语句", explain = "返回SQL语句")] arg2: edk::ByRef<'_, String>,
) -> bool {
    match crate::runtime::get_debug_sql(arg1) {
        Some(sql) => {
            arg2.set(sql);
            true
        }
        None => {
            arg2.set(String::new());
            false
        }
    }
}
