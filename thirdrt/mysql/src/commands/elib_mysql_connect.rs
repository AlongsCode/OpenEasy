//! 命令 1「连接MySql」 (mysql_connect)

#[edk::edk_cmd(
    name = "连接MySql",
    eg = "mysql_connect",
    explain = "连接到MySql服务器，返回一个MySql句柄。返回0表示连接失败，请检查该MYSQL服务器是否允许连接。有效的Mysql句柄使用完毕后需通过“断开Mysql”命令释放相关资源。",
    state = edk::abi::CommandState(edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "mysql_elib_mysql_connect",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "MySql服务器地址", explain = "本参数的作用是设置MYSQL服务器的地址。请输入您想要连接的MySql服务器的地址，如果为空或字符串\"localhost\"，则是到本地主机的一个连接")] arg1: Option<&str>,
    #[arg(name = "用户名", explain = "本参数的作用是设置您的用户名，如果为空，为当前用户")] arg2: Option<&str>,
    #[arg(name = "密码", explain = "本参数的作用是设置您的密码，如果为空，且USER表中设置了“空字段可用”属性则可以匿名登陆")] arg3: Option<&str>,
    #[arg(name = "数据库名", explain = "本参数的作用是设置您想要访问的数据库，如果为空则为默认数据库")] arg4: Option<&str>,
    #[arg(name = "端口", explain = "本参数的作用是设置您想要连接的MySql服务器的端口，如果为空则为默认端口")] arg5: Option<i32>,
) -> edk::UIntPtr {
    crate::runtime::connect(arg1, arg2, arg3, arg4, arg5)
}
