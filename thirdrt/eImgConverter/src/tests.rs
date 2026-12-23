use super::codec::{convert, Format::*};
use image::{ColorType, RgbImage};
use std::fs;

const PIXELS: [u8; 18] = [
    255, 0, 0, 0, 255, 0, 0, 0, 255, 0, 0, 0, 128, 128, 128, 255, 255, 255,
];

fn fixture() -> (tempfile::TempDir, String, String) {
    let dir = tempfile::tempdir().unwrap();
    let src = dir.path().join("原始图像.bmp");
    let dst = dir.path().join("无扩展名");
    RgbImage::from_raw(3, 2, PIXELS.to_vec())
        .unwrap()
        .save(&src)
        .unwrap();
    (
        dir,
        src.to_str().unwrap().into(),
        dst.to_str().unwrap().into(),
    )
}

#[test]
fn lossless_odd_width_roundtrips_and_in_place_write() {
    let (_dir, src, dst) = fixture();
    for kind in [Png { depth: 24 }, Tiff { gray: false }, Pcx, Bmp] {
        assert_eq!(convert(&src, &dst, kind), 1);
        assert_eq!(convert(&dst, &dst, Bmp), 1);
        let got = image::load_from_memory(&fs::read(&dst).unwrap()).unwrap();
        assert_eq!(got.to_rgb8().as_raw(), &PIXELS);
    }
}

#[test]
fn pnm_modes_and_legacy_threshold() {
    let (_dir, src, dst) = fixture();
    for binary in [false, true] {
        assert_eq!(convert(&src, &dst, Ppm { binary }), 1);
        let b = fs::read(&dst).unwrap();
        assert!(b.starts_with(if binary { b"P6" } else { b"P3" }));
        assert_eq!(
            image::load_from_memory(&b).unwrap().to_rgb8().as_raw(),
            &PIXELS
        );
        assert_eq!(convert(&src, &dst, Pgm { binary }), 1);
        let b = fs::read(&dst).unwrap();
        assert!(b.starts_with(if binary { b"P5" } else { b"P2" }));
        assert_eq!(
            image::load_from_memory(&b).unwrap().to_luma8().as_raw(),
            &[76, 149, 29, 0, 128, 255]
        );
    }
    assert_eq!(convert(&src, &dst, Pbm), 1);
    let b = fs::read_to_string(&dst).unwrap();
    assert_eq!(
        b.split_whitespace().collect::<Vec<_>>(),
        ["P1", "3", "2", "0", "1", "0", "0", "0", "1"]
    );
}

#[test]
fn pic_and_sgi_layout() {
    let (_dir, src, dst) = fixture();
    assert_eq!(convert(&src, &dst, Pic), 1);
    let b = fs::read(&dst).unwrap();
    assert_eq!(&b[..4], &[0x53, 0x80, 0xf6, 0x34]);
    assert_eq!(&b[88..96], b"PICT\x00\x03\x00\x02");
    assert_eq!(&b[104..108], &[0, 8, 0, 0xe0]);
    assert_eq!(&b[108..], &PIXELS);
    assert_eq!(convert(&src, &dst, Sgi), 1);
    let b = fs::read(&dst).unwrap();
    assert_eq!(&b[..12], &[1, 218, 0, 1, 0, 3, 0, 3, 0, 2, 0, 3]);
    assert_eq!(
        &b[512..],
        &[0, 128, 255, 255, 0, 0, 0, 128, 255, 0, 255, 0, 0, 128, 255, 0, 0, 255]
    );
}

#[test]
fn jpeg_parameters_and_grayscale_tiff() {
    let (_dir, src, dst) = fixture();
    let encode = |gray, quality, optimize, smooth| {
        assert_eq!(
            convert(
                &src,
                &dst,
                Jpeg {
                    gray,
                    quality,
                    optimize,
                    smooth
                }
            ),
            1
        );
        let b = fs::read(&dst).unwrap();
        let img = image::load_from_memory(&b).unwrap();
        assert_eq!(
            img.color(),
            if gray { ColorType::L8 } else { ColorType::Rgb8 }
        );
        assert_eq!(img.to_rgb8().dimensions(), (3, 2));
        b
    };
    let normal = encode(false, 75, true, 0);
    assert_ne!(normal, encode(false, 15, true, 0));
    assert_ne!(normal, encode(false, 75, false, 0));
    assert_ne!(normal, encode(false, 75, true, 100));
    encode(true, 100, true, 0);
    assert_eq!(convert(&src, &dst, Tiff { gray: true }), 1);
    assert_eq!(
        image::load_from_memory(&fs::read(&dst).unwrap())
            .unwrap()
            .color(),
        ColorType::L8
    );
}

#[test]
fn errors_leave_destination_intact() {
    let (dir, src, dst) = fixture();
    fs::write(&dst, b"keep").unwrap();
    assert_eq!(convert(&src, &dst, Png { depth: 32 }), -7);
    for (quality, smooth) in [(0, 0), (101, 0), (75, -1), (75, 101)] {
        assert_eq!(
            convert(
                &src,
                &dst,
                Jpeg {
                    gray: false,
                    quality,
                    optimize: true,
                    smooth
                }
            ),
            -7
        );
    }
    assert_eq!(convert("", &dst, Bmp), -1);
    assert_eq!(
        convert(&src, dir.path().join("missing/out").to_str().unwrap(), Bmp),
        -4
    );
    fs::write(&src, b"broken").unwrap();
    assert_eq!(convert(&src, &dst, Bmp), -3);
    assert_eq!(fs::read(dst).unwrap(), b"keep");
}

#[test]
fn photo_cd_third_image_orientation_and_truncation() {
    let (_dir, src, dst) = fixture();
    let mut b = vec![0; 96 * 2048];
    b[2048..2055].copy_from_slice(b"PCD_IPI");
    fs::write(&src, &b).unwrap();
    assert_eq!(convert(&src, &dst, Bmp), -3);
    for _ in 0..256 {
        b.extend([100; 768 * 2]);
        b.extend([156; 384]);
        b.extend([137; 384]);
    }
    b[0xe02] = 1;
    fs::write(&src, b).unwrap();
    assert_eq!(convert(&src, &dst, Bmp), 1);
    let rgb = image::load_from_memory(&fs::read(dst).unwrap())
        .unwrap()
        .to_rgb8();
    assert_eq!(rgb.dimensions(), (512, 768));
    assert_eq!(rgb.get_pixel(0, 0).0, [136; 3]);
}

#[test]
fn indexed_tiff_and_pcx_use_the_palette() {
    use tiff::encoder::{colortype, TiffEncoder};
    use tiff::tags::Tag;
    let (_dir, src, dst) = fixture();
    let verify = || {
        let source = fs::read(&src).unwrap();
        assert_eq!(convert(&src, &dst, Bmp), 1);
        let rgb = image::load_from_memory(&fs::read(&dst).unwrap())
            .unwrap()
            .to_rgb8();
        assert_eq!(rgb.as_raw(), &PIXELS[..9]);
        assert_eq!(fs::read(&src).unwrap(), source);
    };
    {
        let mut tiff = TiffEncoder::new(fs::File::create(&src).unwrap()).unwrap();
        let mut frame = tiff.new_image::<colortype::Gray8>(3, 1).unwrap();
        let mut palette = [0u16; 768];
        for i in 0..3 {
            palette[256 * i + i] = 0xff00;
        }
        frame
            .encoder()
            .write_tag(Tag::PhotometricInterpretation, 3u16)
            .unwrap();
        frame
            .encoder()
            .write_tag(Tag::ColorMap, &palette[..])
            .unwrap();
        frame.write_data(&[0, 1, 2]).unwrap();
    }
    verify();
    let mut pcx =
        pcx::WriterPaletted::new(fs::File::create(&src).unwrap(), (3, 1), (72, 72)).unwrap();
    pcx.write_row(&[0, 1, 2]).unwrap();
    pcx.write_palette(&PIXELS[..9]).unwrap();
    verify();
}
