//! 影像框属性序列化与多帧 GIF 解码回归测试。

use core::mem::size_of;

use crate::runtime::ui_common::PropWriter;

use super::gif::decode_gif_animation;
use super::props::AnimateProps;
use super::state::anim_w32;

fn build_two_frame_gif89a() -> Vec<u8> {
    // Minimal valid 2x2 2-frame GIF89a (2 colors: red=0, green=1).
    // min_code_size=2 -> clear=4, eoi=5, initial 3-bit codes (bumping to 4 bits at next_code=8):
    // Frame 1: clear(4:3b), 0(3b), 0(3b), 0(3b), 0(4b), eoi(5:4b) -> [0x04, 0x00, 0x05]
    // Frame 2: clear(4:3b), 1(3b), 1(3b), 1(3b), 1(4b), eoi(5:4b) -> [0x4C, 0x12, 0x05]
    vec![
        b'G', b'I', b'F', b'8', b'9', b'a', // Header
        2, 0, 2, 0, // 2x2
        0x80, 0, 0, // GCT flag, 2 colors
        255, 0, 0, // color 0: red
        0, 255, 0, // color 1: green
        // GCE 1: delay 5cs (50ms)
        0x21, 0xF9, 4, 0x00, 5, 0, 0, 0,
        // Image 1
        0x2C, 0, 0, 0, 0, 2, 0, 2, 0, 0x00,
        2, 3, 0x04, 0x00, 0x05, 0,
        // GCE 2: delay 8cs (80ms)
        0x21, 0xF9, 4, 0x00, 8, 0, 0, 0,
        // Image 2
        0x2C, 0, 0, 0, 0, 2, 0, 2, 0, 0x00,
        2, 3, 0x4C, 0x12, 0x05, 0,
        0x3B, // Trailer
    ]
}

#[test]
fn animate_box_wire_and_gif_animation_decoder() {
    #[cfg(target_pointer_width = "32")]
    assert_eq!(size_of::<anim_w32::BITMAP>(), 24);
    #[cfg(target_pointer_width = "64")]
    assert_eq!(size_of::<anim_w32::BITMAP>(), 32);

    let mut p = AnimateProps::default();
    p.center = 0;
    p.transparent = 0;
    p.play = 0;
    p.play_count = 3;
    p.file = "C:\\media\\demo_测试.avi".to_owned();

    let mut wr = PropWriter::new();
    p.save(&mut wr);
    let bytes = wr.bytes();

    let mut p2 = AnimateProps::default();
    assert!(p2.load(bytes.as_ptr(), bytes.len() as i32));
    assert_eq!(p, p2);

    // Reject unsupported version
    let bad = [2u8, 0, 0, 0];
    assert!(!p2.load(bad.as_ptr(), bad.len() as i32));

    // Multi-frame GIF decoder check
    let gif = build_two_frame_gif89a();
    let anim = decode_gif_animation(&gif).expect("2-frame gif must decode");
    assert_eq!((anim.width, anim.height), (2, 2));
    assert_eq!(anim.frames.len(), 2);
    assert_eq!(anim.frames[0].delay_ms, 50);
    assert_eq!(&anim.frames[0].rgba[0..4], &[255, 0, 0, 255]);
    assert_eq!(anim.frames[1].delay_ms, 80);
    assert_eq!(&anim.frames[1].rgba[0..4], &[0, 255, 0, 255]);
}
