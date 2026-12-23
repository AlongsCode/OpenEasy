//! 命令 0「转换到JPG」 (ConvertToJPG)

use crate::{arg, codec::Format, dispatch};
use edk::abi::*;

edk::edk_raw_cmd! {
    name: "转换到JPG",
    eg: "ConvertToJPG",
    explain: "将本库支持读取的图像文件转换为JPEG文件，支持大部分JPEG压缩选项。成功返回 1 ，失败返回一个小于等于零的数值，具体为： -1 文件不存在，-2 解码资源不足，-3 输入格式不支持或数据损坏，-4 写入失败，-6 编码资源不足，-7 编码参数错误。可读取 JPEG、BMP、TIFF、PNG、PCX 及 Photo CD 第三幅图像。",
    category: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_INT,
    symbol: "eimgconverter_ConvertToJPEG",
    args: [
        edk::edk_arg!("源文件名", SDT_TEXT, ArgState::NONE, "可以是本支持库支持的任意文件格式，用文件全名(包含路径)"),
        edk::edk_arg!("目标文件名", SDT_TEXT, ArgState::NONE, "参数值指定转换后保存到的目标文件名"),
        edk::edk_arg!("灰度还是真彩", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE, "参数值等于真为8位灰度图，等于假为24位真彩图，默认值为假"),
        edk::edk_arg!("图像品质", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "参数值在 1 到 100 之间，否则为错！默认为 75 ", 75),
        edk::edk_arg!("是否使用优化编码", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE, "同等质量的JPEG图像文件，优化编码是压缩比最好的，默认值为真", 1),
        edk::edk_arg!("是否柔化", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "参数值在 0 到 100 之间，否则为错！0 为无柔化。在压缩比很大的JPEG文件中，适当的柔化可以改善图像质量。默认值为 0 "),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    dispatch(
        ret,
        args,
        Format::Jpeg {
            gray: arg(args, 2, false),
            quality: arg(args, 3, 75),
            optimize: arg(args, 4, true),
            smooth: arg(args, 5, 0),
        },
    );
}
