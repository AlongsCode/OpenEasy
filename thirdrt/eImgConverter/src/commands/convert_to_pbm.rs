//! 命令 6「转换到PBM」 (ConvertToPBM)

use crate::codec::{convert, Format};

#[edk::edk_cmd(
    name = "转换到PBM",
    eg = "ConvertToPBM",
    category = 0,
    explain = "将本库支持读取的图像文件转换为PBM文件，目前支持文本模式。成功返回 1 ，失败返回一个小于等于零的数值，具体为： -1 文件不存在，-2 解码资源不足，-3 输入格式不支持或数据损坏，-4 写入失败，-6 编码资源不足，-7 编码参数错误。可读取 JPEG、BMP、TIFF、PNG、PCX 及 Photo CD 第三幅图像。",
    state = edk::abi::CommandState(edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "eimgconverter_ConvertToPBM",
    const_name = CMD
)]
pub fn implement(
    #[arg(
        name = "源文件名",
        explain = "可以是本支持库支持的任意文件格式，请提供文件全名(包含路径)"
    )]
    source: &str,
    #[arg(name = "目标文件名", explain = "参数值指定转换后保存到的目标文件名")] target: &str,
) -> i32 {
    convert(source, target, Format::Pbm)
}
