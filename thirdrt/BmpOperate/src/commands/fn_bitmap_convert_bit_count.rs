//! 命令 34「位图_转换位深度」 (Bitmap_ConvertBitCount)

use crate::bitmap::Bitmap;

#[edk::edk_cmd(
    name = "位图_转换位深度",
    eg = "Bitmap_ConvertBitCount",
    explain = "转换 BMP 字节集的位深度。可省略首个参数，失败返回空字节集。",
    level = high,
    os = edk::abi::OsFlag::ALL,
    symbol = "bmpoperate_fnBitmap_ConvertBitCount",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "DC句柄", explain = "兼容原版工程的可空参数。转换在内存中完成，此值不参与处理。")]
    _dc: Option<i32>,
    #[arg(name = "原始位图数据", explain = "未压缩的 BI_RGB BMP 文件数据")]
    data: &[u8],
    #[arg(name = "目的位深度", explain = "支持 1、4、8、16、24、32 位")]
    depth: u8,
) -> edk::Bytes {
    Bitmap::parse(data.to_vec())
        .and_then(|bitmap| {
            let depth = i16::from(depth);
            if bitmap.depth() == depth { Ok(bitmap) } else { bitmap.convert_depth(depth) }
        })
        .map(|bitmap| bitmap.into_bytes().into())
        .unwrap_or_default()
}
