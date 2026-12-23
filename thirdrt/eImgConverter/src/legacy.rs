//! Legacy on-disk layouts that are not provided by the image crate.
use image::{imageops, RgbImage};
use std::io::{self, Read, Seek, SeekFrom, Write};

pub fn pic(out: &mut impl Write, (w, h): (u16, u16), img: &RgbImage) -> io::Result<()> {
    // Softimage PIC: one uncompressed, interleaved, eight-bit RGB packet.
    let mut header = [0u8; 108];
    header[..4].copy_from_slice(&0x5380f634u32.to_be_bytes());
    header[4..8].copy_from_slice(&3.0f32.to_be_bytes());
    header[88..92].copy_from_slice(b"PICT");
    header[92..94].copy_from_slice(&w.to_be_bytes());
    header[94..96].copy_from_slice(&h.to_be_bytes());
    header[96..100].copy_from_slice(&1.0f32.to_be_bytes());
    header[100..102].copy_from_slice(&3u16.to_be_bytes());
    header[104..].copy_from_slice(&[0, 8, 0, 0xe0]);
    out.write_all(&header)?;
    out.write_all(img.as_raw())
}

pub fn sgi(out: &mut impl Write, (w, h): (u16, u16), img: &RgbImage) -> io::Result<()> {
    let mut header = [0u8; 512];
    header[..6].copy_from_slice(&[1, 218, 0, 1, 0, 3]);
    header[6..8].copy_from_slice(&w.to_be_bytes());
    header[8..10].copy_from_slice(&h.to_be_bytes());
    header[10..12].copy_from_slice(&3u16.to_be_bytes());
    header[16..20].copy_from_slice(&255u32.to_be_bytes());
    out.write_all(&header)?;
    let mut plane_row = vec![0; w as usize];
    for channel in 0..3 {
        for row in img.as_raw().rchunks_exact(w as usize * 3) {
            for (dst, pixel) in plane_row.iter_mut().zip(row.as_chunks::<3>().0) {
                *dst = pixel[channel];
            }
            out.write_all(&plane_row)?;
        }
    }
    Ok(())
}

// Kodak Photo CD Base (the third image). Sector 96 starts a stream of
// two full Y rows followed by one half-width row each of C1 and C2.
pub fn photo_cd(mut file: impl Read + Seek) -> io::Result<RgbImage> {
    const W: usize = 768;
    file.seek(SeekFrom::Start(0xe02))?;
    let mut orientation = [0u8; 1];
    file.read_exact(&mut orientation)?;
    file.seek(SeekFrom::Start(96 * 2048))?;
    let mut image = RgbImage::new(W as u32, 512);
    let mut lines = [0u8; 3 * W];
    let clamp = |n: i32| ((n + 5000) / 10000).clamp(0, 255) as u8;
    for pair in image.as_mut().as_chunks_mut::<{ W * 6 }>().0 {
        file.read_exact(&mut lines)?;
        for (i, pixel) in pair.as_chunks_mut::<3>().0.iter_mut().enumerate() {
            let x = (i % W) / 2;
            let y = i32::from(lines[i]) * 13584;
            let c1 = i32::from(lines[2 * W + x]) - 156;
            let c2 = i32::from(lines[2 * W + W / 2 + x]) - 137;
            pixel[0] = clamp(y + 18215 * c2);
            pixel[1] = clamp(y - 4303 * c1 - 9271 * c2);
            pixel[2] = clamp(y + 22179 * c1);
        }
    }
    Ok(match orientation[0] & 3 {
        1 => imageops::rotate270(&image),
        2 => imageops::rotate180(&image),
        3 => imageops::rotate90(&image),
        _ => image,
    })
}
