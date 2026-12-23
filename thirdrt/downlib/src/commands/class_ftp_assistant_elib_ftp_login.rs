//! 命令 54「连接FTP服务器」 (FtpLogin)
//! 所属数据类型: 2「FTP辅助对象」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "连接FTP服务器",
    eg: "FtpLogin",
    explain: "连接到互联网上指定地址处的FTP服务器。成功返回真，失败返回假",
    owner_type: 2,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "downlib_elib_FtpLogin",
    args: [
        edk::edk_arg!("FTP服务器地址", SDT_TEXT, ArgState::HAS_DEFAULT_VALUE, "本参数指定FTP服务器在互联网上的地址，格式为 ftp://域名或ip/"),
        edk::edk_arg!("用户名", SDT_TEXT, ArgState::HAS_DEFAULT_VALUE, "本参数提供用作通过FTP服务器用户验证的用户名称，如果被省略，默认值为匿名用户名“anonymous”"),
        edk::edk_arg!("密码", SDT_TEXT, ArgState::HAS_DEFAULT_VALUE, "本参数提供用作通过FTP服务器用户验证的密码，如果被省略，默认值为空文本"),
        edk::edk_arg!("端口", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "本参数提供欲连接到FTP服务器上的端口号，如果被省略，默认值为标准端口 21", 21),
        edk::edk_arg!("日志回调函数", SDT_SUB_PTR, ArgState::OPTIONAL, "注册一个回调函数，系统产生日志时会调用此函数通知用户,如果为0则不能接收日志，默认为0。回调函数需要有5个参数，第一个参数（整数型），线程信息，第二个参数（文本型），消息产生的时间。第三个参数（文本型），消息的正文。第四个参数（整数型），消息类型，参见”传送常量“第五个参数（整数型），对象信息，可以通过“取对象信息”获得下载或上传对象的信息与本参数比较，从而确定本消息属于哪个对象"),
        edk::edk_arg!("超时", SDT_INT, ArgState::OPTIONAL, "登录过程中数据交互的超时时间,单位为毫秒，如果忽略则默认为2000"),
    ],
    text_defaults: [(0, "ftp://127.0.0.1/"), (1, "anonymous"), (2, "")],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::runtime::run(54, ret, args) }
}
