//! 命令 3「转换到PNG」 (ConvertToPNG)

use crate::{arg, codec::Format, dispatch};
use edk::abi::*;

edk::edk_raw_cmd! {
    name: "转换到PNG",
    eg: "ConvertToPNG",
    explain: "将本库支持读取的图像文件转换为24位的PNG文件。成功返回 1 ，失败返回一个小于等于零的数值，具体为： -1 文件不存在，-2 解码资源不足，-3 输入格式不支持或数据损坏，-4 写入失败，-6 编码资源不足，-7 编码参数错误。目前可以读取如下源格式的图像并转换到PNG格式：标准JPEG（全部格式）、BMP（目前仅支持24位BMP）、TIFF（单页图像所有格式）、PNG（32位及32位以下）、PCX（8位和24位，RLE压缩）、PCD（取第三幅）",
    category: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_INT,
    symbol: "eimgconverter_ConvertToPNG",
    args: [
        edk::edk_arg!("源文件名", SDT_TEXT, ArgState::NONE, "可以是本支持库支持的任意文件格式，请提供文件全名(包含路径)"),
        edk::edk_arg!("目标文件名", SDT_TEXT, ArgState::NONE, "参数值指定转换后保存到的目标文件名"),
        edk::edk_arg!("目标文件的颜色位数", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "该参数目前只能为数值 24 (目前仅支持 24 位颜色)", 24),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    dispatch(
        ret,
        args,
        Format::Png {
            depth: arg(args, 2, 24),
        },
    );
}
