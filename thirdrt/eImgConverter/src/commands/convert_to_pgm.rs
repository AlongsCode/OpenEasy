//! 命令 5「转换到PGM」 (ConvertToPGM)

use crate::{arg, codec::Format, dispatch};
use edk::abi::*;

edk::edk_raw_cmd! {
    name: "转换到PGM",
    eg: "ConvertToPGM",
    explain: "将本库支持读取的图像文件转换为PGM文件，目前支持文本模式和二进制模式。成功返回 1 ，失败返回一个小于等于零的数值，具体为： -1 文件不存在，-2 解码资源不足，-3 输入格式不支持或数据损坏，-4 写入失败，-6 编码资源不足，-7 编码参数错误。可读取 JPEG、BMP、TIFF、PNG、PCX 及 Photo CD 第三幅图像。",
    category: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_INT,
    symbol: "eimgconverter_ConvertToPGM",
    args: [
        edk::edk_arg!("源文件名", SDT_TEXT, ArgState::NONE, "可以是本支持库支持的任意文件格式，请提供文件全名(包含路径)"),
        edk::edk_arg!("目标文件名", SDT_TEXT, ArgState::NONE, "参数值指定转换后保存到的目标文件名"),
        edk::edk_arg!("保存模式", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE, "参数值为真则保存为二进制模式，为假则保存为文本模式，默认参数值为真", 1),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    dispatch(
        ret,
        args,
        Format::Pgm {
            binary: arg(args, 2, true),
        },
    );
}
