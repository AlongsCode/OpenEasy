//! 命令 4「置压缩解压UTF8字符集」 (SetUTF8Zip)

#[edk::edk_cmd(
    name = "置压缩解压UTF8字符集",
    eg = "SetUTF8Zip",
    category = 0,
    explain = "设置压缩解压时包内文件名所采用的文本字符集是否为UTF8格式,默认为非UTF8格式.本选项为全局选项,设置后将影响到后续所有的压缩解压操作.",
    os = edk::abi::OsFlag::ALL,
    symbol = "ecompress_fnSetAsUTF8",
    const_name = CMD
)]
pub fn implement(
    #[arg(
        name = "是否采用UTF8格式",
        explain = "本参数指定在进行压缩解压操作时,所采用的文本字符集是否为UTF8格式."
    )]
    arg1: bool,
) {
    crate::archive::set_utf8(arg1);
}
