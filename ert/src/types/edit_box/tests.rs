use crate::runtime::ui_common::PropWriter;

use super::props::{convert_text_for_mode, decode_first_bmp_codepoint, EditBoxProps};

fn make_test_logfont_a(height: i32, face: &str) -> Vec<u8> {
    let mut lf = vec![0u8; 60];
    lf[0..4].copy_from_slice(&height.to_le_bytes());
    lf[16..20].copy_from_slice(&700i32.to_le_bytes());
    let b = face.as_bytes();
    let n = b.len().min(31);
    lf[28..28 + n].copy_from_slice(&b[..n]);
    lf
}

#[test]
fn edit_box_props_wire_v1_v2_and_convert() {
    // 1. CPIEdit v2 round-trip including BMP U+25CF '●'
    let mut p = EditBoxProps::default();
    p.text = "测试UTF8🚀".to_owned();
    p.source = "DS1".to_owned();
    p.column = "Col1".to_owned();
    p.font = make_test_logfont_a(-16, "Microsoft YaHei");
    p.values[1] = 3;
    p.values[2] = 0x0011_2233;
    p.values[3] = 0x00EE_DDCC;
    p.values[6] = 64;
    p.values[10] = 2;
    p.password_char = decode_first_bmp_codepoint("●");
    p.values[14] = (-10i32) as u32;
    p.values[15] = 250;

    let mut wr = PropWriter::new();
    p.save(&mut wr);
    let bytes = wr.into_bytes();
    // Exact CPIEdit v2 byte length: 4(ver) + 15*4(vals excl. 4 & 11) + 2(pwd_u16)
    // + 4+font + 4+text + 4+source + 4+column
    let expected_v2_len =
        66 + (4 + p.font.len()) + (4 + p.text.len()) + (4 + p.source.len()) + (4 + p.column.len());
    assert_eq!(bytes.len(), expected_v2_len);

    let mut p2 = EditBoxProps::default();
    assert!(unsafe { p2.load_raw(bytes.as_ptr(), bytes.len() as i32) });
    assert_eq!(p2.text, p.text);
    assert_eq!(p2.source, p.source);
    assert_eq!(p2.column, p.column);
    assert_eq!(p2.font, p.font);
    assert_eq!(p2.values, p.values);
    assert_eq!(p2.password_char, 0x25CF);

    // 2. Synthetic CPIEdit v1 payload (no source/column trailing strings)
    let mut v1 = PropWriter::new();
    v1.write_u32(1);
    for idx in 1..=17 {
        if idx == 4 {
            continue;
        }
        if idx == 11 {
            v1.write_u16(b'#' as u16);
        } else if idx == 1 {
            v1.write_u32(2);
        } else {
            v1.write_u32(0);
        }
    }
    v1.write_blob(&[]);
    v1.write_string("LegacyV1");
    let v1_bytes = v1.into_bytes();
    assert_eq!(v1_bytes.len(), 66 + 4 + (4 + "LegacyV1".len()));
    let mut pv1 = EditBoxProps::default();
    assert!(unsafe { pv1.load_raw(v1_bytes.as_ptr(), v1_bytes.len() as i32) });
    assert_eq!(pv1.text, "LegacyV1");
    assert_eq!(pv1.values[1], 2);
    assert_eq!(pv1.password_char, b'#' as u16);
    assert!(pv1.source.is_empty());

    // 3. EN_KILLFOCUS numeric & datetime normalization
    assert_eq!(convert_text_for_mode(5, "999").as_deref(), Some("255"));
    assert_eq!(convert_text_for_mode(6, "99999").as_deref(), Some("32767"));
    assert_eq!(
        convert_text_for_mode(6, "-99999").as_deref(),
        Some("-32768")
    );
    assert_eq!(
        convert_text_for_mode(7, "999999999999").as_deref(),
        Some("2147483647")
    );
    assert_eq!(
        convert_text_for_mode(8, "0001234567890123").as_deref(),
        Some("1234567890123")
    );
    assert_eq!(convert_text_for_mode(9, "003.50").as_deref(), Some("3.5"));
    assert_eq!(convert_text_for_mode(10, "0").as_deref(), Some(""));
    assert_eq!(convert_text_for_mode(11, "not_a_date").as_deref(), Some(""));
    assert_eq!(
        convert_text_for_mode(11, "2026-12-07").as_deref(),
        Some("2026年12月7日")
    );
}
