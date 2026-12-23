//! 命令 9「转换到SGI」 (ConvertToSGI)

use crate::codec::{convert, Format};

#[edk::edk_cmd(
    name = "转换到SGI",
    eg = "ConvertToSGI",
    category = 0,
    explain = "将本库支持读取的图像文件转换为24位的SGI文件。成功返回 1 ，失败返回一个小于等于零的数值，具体为： -1 文件不存在，-2 解码资源不足，-3 输入格式不支持或数据损坏，-4 写入失败，-6 编码资源不足，-7 编码参数错误。目前可以读取如下源格式的图像并转换到SGI格式：标准JPEG（全部格式）、BMP（目前仅支持24位BMP）、TIFF（单页图像所有格式）、PNG（32位及32位以下）、PCX（8位和24位，RLE压缩）、PCD（取第三幅）",
    state = edk::abi::CommandState(edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "eimgconverter_ConvertToSGI",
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
    convert(source, target, Format::Sgi)
}
