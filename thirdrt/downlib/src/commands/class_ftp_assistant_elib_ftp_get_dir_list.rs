//! 命令 62「取目录列表」 (FtpGetDirList)
//! 所属数据类型: 2「FTP辅助对象」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取目录列表",
    eg: "FtpGetDirList",
    explain: "返回FTP服务器上指定目录内的所有匹配文件和子目录信息。成功返回被找到的文件和子目录的数目，失败返回 -1失败的原因有可能是FTP服务器的目录结构暂时不被支持",
    owner_type: 2,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_INT,
    symbol: "downlib_elib_FtpGetDirList",
    args: [
        edk::edk_arg!("欲列出的文件", SDT_TEXT, ArgState::OPTIONAL, "可以包含路径，可以使用多字符 (*) 和单字符 (?) 通配符来指定多重文件及目录"),
        edk::edk_arg!("存放文件名的数组变量", SDT_TEXT, ArgState(ArgState::OPTIONAL.raw() | ArgState::RECEIVE_VAR_OR_ARRAY.raw()), "提供参数数据时只能提供变量数组。在命令执行完毕后，本变量数组内被顺序填入所找到的匹配文件和子目录名称。变量数组内原有数据被全部销毁，变量数组的维数被自动调整为所找到的文件数目"),
        edk::edk_arg!("存放文件属性的数组变量", SDT_INT, ArgState(ArgState::OPTIONAL.raw() | ArgState::RECEIVE_VAR_OR_ARRAY.raw()), "当前不被支持,留做以后扩展"),
        edk::edk_arg!("存放文件尺寸的数组变量", SDT_INT64, ArgState(ArgState::OPTIONAL.raw() | ArgState::RECEIVE_VAR_OR_ARRAY.raw()), "提供参数数据时只能提供变量数组。在命令执行完毕后，本变量数组内被顺序填入所找到的匹配文件的尺寸，并与文件名数组成员一一对应"),
        edk::edk_arg!("存放文件时间的数组变量", SDT_DATE_TIME, ArgState(ArgState::OPTIONAL.raw() | ArgState::RECEIVE_VAR_OR_ARRAY.raw()), "提供参数数据时只能提供变量数组。在命令执行完毕后，本变量数组内被顺序填入所找到的匹配文件的最后修改时间，并与文件名数组成员一一对应。变量数组内原有数据被全部销毁，变量数组的维数被自动调整为所找到的文件数目"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::runtime::run(62, ret, args) }
}
