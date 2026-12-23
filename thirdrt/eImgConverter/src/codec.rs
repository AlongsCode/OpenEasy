use crate::legacy;
use image::codecs::pnm::{PnmEncoder, PnmSubtype, SampleEncoding};
use image::{
    DynamicImage, ExtendedColorType, ImageDecoder, ImageEncoder, ImageError, ImageFormat,
    ImageReader, RgbImage,
};
use std::fs::File;
use std::io::{BufRead, BufReader, BufWriter, Read, Seek, Write};
use std::path::Path;

#[derive(Clone, Copy)]
pub enum Format {
    Jpeg {
        gray: bool,
        quality: i32,
        optimize: bool,
        smooth: i32,
    },
    Bmp,
    Tiff {
        gray: bool,
    },
    Png {
        depth: i32,
    },
    Ppm {
        binary: bool,
    },
    Pgm {
        binary: bool,
    },
    Pbm,
    Pcx,
    Pic,
    Sgi,
}

const RESOURCE: i32 = -2;
const BAD_IMAGE: i32 = -3;
const WRITE: i32 = -4;
const ENCODE_RESOURCE: i32 = -6;
const BAD_PARAM: i32 = -7;

pub fn convert(source: &str, target: &str, format: Format) -> i32 {
    match format {
        Format::Jpeg {
            quality, smooth, ..
        } if !(1..=100).contains(&quality) || !(0..=100).contains(&smooth) => return BAD_PARAM,
        Format::Png { depth } if depth != 24 => return BAD_PARAM,
        _ => {}
    }
    convert_file(Path::new(source), Path::new(target), format).map_or_else(|e| e, |_| 1)
}

fn convert_file(source: &Path, target: &Path, format: Format) -> Result<(), i32> {
    let image = decode(source)?;
    // Publish only a complete output, including for in-place conversions.
    let parent = target
        .parent()
        .filter(|p| !p.as_os_str().is_empty())
        .unwrap_or(Path::new("."));
    let mut temp = tempfile::NamedTempFile::new_in(parent).map_err(|_| WRITE)?;
    {
        let mut out = BufWriter::new(temp.as_file_mut());
        encode(image, format, &mut out)?;
        out.flush().map_err(|_| WRITE)?;
    }
    temp.persist(target).map_err(|_| WRITE)?;
    Ok(())
}

fn decode_error(err: ImageError) -> i32 {
    if matches!(err, ImageError::Limits(_)) {
        RESOURCE
    } else {
        BAD_IMAGE
    }
}

fn check_size(width: u32, height: u32) -> Result<(), i32> {
    if width == 0 || height == 0 {
        return Err(BAD_IMAGE);
    }
    // Keep the RGB buffer within the image crate's default 512 MiB decode budget.
    if u64::from(width) * u64::from(height) > (512 << 20) / 3 {
        return Err(RESOURCE);
    }
    Ok(())
}

fn decode(path: &Path) -> Result<RgbImage, i32> {
    let mut input = BufReader::new(File::open(path).map_err(|_| -1)?);
    let head = input.fill_buf().map_err(|_| BAD_IMAGE)?;
    if head.starts_with(&[10]) {
        let mut pcx = pcx::Reader::new(input).map_err(|_| BAD_IMAGE)?;
        let (w, h) = pcx.dimensions();
        check_size(w.into(), h.into())?;
        let mut rgb = RgbImage::new(w.into(), h.into());
        pcx.read_rgb_pixels(&mut rgb).map_err(|_| BAD_IMAGE)?;
        return Ok(rgb);
    }
    if head.get(2048..2051) == Some(b"PCD") {
        return legacy::photo_cd(input).map_err(|_| BAD_IMAGE);
    }
    let kind = image::guess_format(head).map_err(decode_error)?;
    if !matches!(
        kind,
        ImageFormat::Jpeg | ImageFormat::Png | ImageFormat::Bmp | ImageFormat::Tiff
    ) {
        return Err(BAD_IMAGE);
    }
    match decode_standard(&mut input, kind) {
        Err(BAD_IMAGE) if kind == ImageFormat::Tiff => {
            // The original library writes indexed TIFF even for its grayscale option.
            input.rewind().map_err(|_| BAD_IMAGE)?;
            decode_palette_tiff(input)
        }
        result => result,
    }
}

fn decode_standard(input: &mut BufReader<File>, kind: ImageFormat) -> Result<RgbImage, i32> {
    let decoder = ImageReader::with_format(input, kind)
        .into_decoder()
        .map_err(decode_error)?;
    let (w, h) = decoder.dimensions();
    check_size(w, h)?;
    if decoder.total_bytes() > 512 << 20 {
        return Err(RESOURCE);
    }
    DynamicImage::from_decoder(decoder)
        .map(DynamicImage::into_rgb8)
        .map_err(decode_error)
}

// tiff 0.11 rejects RGBPalette. For a classic TIFF, substitute BlackIsZero
// in a private copy of the first IFD so tiff can unpack the indices, including
// compressed strips. The on-disk input is never modified.
fn decode_palette_tiff(mut input: BufReader<File>) -> Result<RgbImage, i32> {
    use tiff::decoder::{Decoder, DecodingResult};
    use tiff::tags::Tag;
    let bad = |_| BAD_IMAGE;
    let mut decoder = Decoder::new(&mut input).map_err(bad)?;
    let (width, height) = decoder.dimensions().map_err(bad)?;
    check_size(width, height)?;
    if decoder
        .get_tag_unsigned::<u16>(Tag::PhotometricInterpretation)
        .map_err(bad)?
        != 3
    {
        return Err(BAD_IMAGE);
    }
    let bits = decoder
        .get_tag_unsigned::<usize>(Tag::BitsPerSample)
        .map_err(bad)?;
    if !matches!(bits, 1 | 2 | 4 | 8) {
        return Err(BAD_IMAGE);
    }
    let colors = 1usize << bits;
    let map = decoder.get_tag_u16_vec(Tag::ColorMap).map_err(bad)?;
    if map.len() != 3 * colors {
        return Err(BAD_IMAGE);
    }
    drop(decoder);
    input.rewind().map_err(|_| BAD_IMAGE)?;
    let mut bytes = Vec::new();
    const LIMIT: u64 = 256 << 20;
    input
        .take(LIMIT + 1)
        .read_to_end(&mut bytes)
        .map_err(|_| BAD_IMAGE)?;
    if bytes.len() as u64 > LIMIT {
        return Err(RESOURCE);
    }
    let header = bytes.first_chunk::<8>().ok_or(BAD_IMAGE)?;
    let little = match &header[..4] {
        b"II*\0" => true,
        b"MM\0*" => false,
        _ => return Err(BAD_IMAGE),
    };
    let offset = header[4..8].try_into().unwrap();
    let offset = if little {
        u32::from_le_bytes(offset)
    } else {
        u32::from_be_bytes(offset)
    };
    let ifd = bytes.get_mut(offset as usize..).ok_or(BAD_IMAGE)?;
    let count = *ifd.first_chunk::<2>().ok_or(BAD_IMAGE)?;
    let count = if little {
        u16::from_le_bytes(count)
    } else {
        u16::from_be_bytes(count)
    };
    let tag = if little {
        262u16.to_le_bytes()
    } else {
        262u16.to_be_bytes()
    };
    let entry = ifd[2..]
        .as_chunks_mut::<12>()
        .0
        .iter_mut()
        .take(count as usize)
        .find(|e| e[..2] == tag)
        .ok_or(BAD_IMAGE)?;
    entry[8..10].copy_from_slice(if little { &[1, 0] } else { &[0, 1] });
    let mut decoder = Decoder::new(std::io::Cursor::new(bytes)).map_err(bad)?;
    let DecodingResult::U8(data) = decoder.read_image().map_err(bad)? else {
        return Err(BAD_IMAGE);
    };
    let stride = (width as usize * bits).div_ceil(8);
    if data.len() != stride * height as usize {
        return Err(BAD_IMAGE);
    }
    Ok(RgbImage::from_fn(width, height, |x, y| {
        let bit = x as usize * bits;
        let byte = data[y as usize * stride + bit / 8];
        let index = (byte >> (8 - bits - bit % 8)) as usize & (colors - 1);
        image::Rgb(std::array::from_fn(|c| {
            (map[c * colors + index] >> 8) as u8
        }))
    }))
}

// Legacy grayscale truncates instead of rounding, e.g. solid green becomes 149.
fn gray(p: &image::Rgb<u8>) -> u8 {
    ((299 * p[0] as u32 + 587 * p[1] as u32 + 114 * p[2] as u32) / 1000) as u8
}

fn mono(img: &RgbImage) -> Vec<u8> {
    img.pixels().map(gray).collect()
}

fn encode(img: RgbImage, format: Format, out: &mut (impl Write + Seek)) -> Result<(), i32> {
    use Format::*;
    let (w, h) = img.dimensions();
    let short = || -> Result<_, i32> {
        Ok((
            u16::try_from(w).map_err(|_| BAD_PARAM)?,
            u16::try_from(h).map_err(|_| BAD_PARAM)?,
        ))
    };
    let mode = |binary| {
        if binary {
            SampleEncoding::Binary
        } else {
            SampleEncoding::Ascii
        }
    };
    let image_error = |e| {
        if matches!(e, ImageError::Limits(_)) {
            ENCODE_RESOURCE
        } else {
            WRITE
        }
    };
    match format {
        Jpeg {
            gray,
            quality,
            optimize,
            smooth,
        } => {
            let (w, h) = short()?;
            let mut encoder = jpeg_encoder::Encoder::new(out, quality as u8);
            encoder.set_optimized_huffman_tables(optimize);
            let img = if smooth == 0 {
                img
            } else {
                image::imageops::blur(&img, smooth as f32 / 100.0)
            };
            if gray {
                encoder.encode(&mono(&img), w, h, jpeg_encoder::ColorType::Luma)
            } else {
                encoder.encode(img.as_raw(), w, h, jpeg_encoder::ColorType::Rgb)
            }
            .map_err(|_| WRITE)
        }
        Tiff { gray: true } => image::codecs::tiff::TiffEncoder::new(out)
            .write_image(&mono(&img), w, h, ExtendedColorType::L8)
            .map_err(image_error),
        Bmp | Png { .. } | Tiff { .. } => {
            let kind = match format {
                Bmp => ImageFormat::Bmp,
                Png { .. } => ImageFormat::Png,
                _ => ImageFormat::Tiff,
            };
            DynamicImage::ImageRgb8(img)
                .write_to(out, kind)
                .map_err(image_error)
        }
        Ppm { binary } => PnmEncoder::new(out)
            .with_subtype(PnmSubtype::Pixmap(mode(binary)))
            .encode(img.as_raw().as_slice(), w, h, ExtendedColorType::Rgb8)
            .map_err(image_error),
        Pgm { binary } => PnmEncoder::new(out)
            .with_subtype(PnmSubtype::Graymap(mode(binary)))
            .encode(&mono(&img)[..], w, h, ExtendedColorType::L8)
            .map_err(image_error),
        Pbm => {
            // Original P1 writes 1 for bright pixels, including white.
            let bits: Vec<_> = img.pixels().map(|p| u8::from(gray(p) > 128)).collect();
            PnmEncoder::new(out)
                .with_subtype(PnmSubtype::Bitmap(SampleEncoding::Ascii))
                .encode(&bits[..], w, h, ExtendedColorType::L8)
                .map_err(image_error)
        }
        Pcx => {
            let size = short()?;
            if size.0 == u16::MAX {
                return Err(BAD_PARAM);
            } // PCX rounds rows to an even u16.
            let mut writer = pcx::WriterRgb::new(out, size, (300, 300)).map_err(|_| WRITE)?;
            for row in img.as_raw().chunks_exact(w as usize * 3) {
                writer.write_row(row).map_err(|_| WRITE)?;
            }
            writer.finish().map_err(|_| WRITE)
        }
        Pic => legacy::pic(out, short()?, &img).map_err(|_| WRITE),
        Sgi => legacy::sgi(out, short()?, &img).map_err(|_| WRITE),
    }
}
