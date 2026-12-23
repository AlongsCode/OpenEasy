//! 命令 45「到MYSQL文本」 (mysql_type)

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "到MYSQL文本",
    eg: "mysql_type",
    explain: "从易语言中的数据类型转换到可以被MYSQL识别的文本。可以将易语言中的时间，逻辑型到MYSQL中相应数据类型，转换成功返回MYSQL可以识别的文本，失败返回空文本",
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_TEXT,
    symbol: "mysql_elib_mysql_type",
    args: [
        edk::edk_arg!("易语言类型数据", SDT_ALL, ArgState::NONE, "本参数是易语言中时间日期型或逻辑型的数据"),
        edk::edk_arg!("时间类型", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "本参数是要转换到MYSQL的时间与日期类的类型常量，如#MYSQL日期，#MYSQL时间， #MYSQL日期与时间型，#MYSQL年份型等。注意:当“易语言类型数据”为日期时间型时，本参数有效", 12),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::runtime::raw_to_mysql_text(ret, args);
}
