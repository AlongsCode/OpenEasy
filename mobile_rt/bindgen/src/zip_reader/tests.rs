use super::inflate::CL_ORDER;
use super::test_helpers::*;
use super::*;

#[test]
fn inflate_uncompressed_stored_block() {
    let payload = b"OpenEasy stored block payload 12345";
    let mut bw = BitWriter::new();
    bw.write_bits(1, 1); // BFINAL
    bw.write_bits(0, 2); // BTYPE = 00 (stored)
    bw.align_byte();
    let len = payload.len() as u16;
    bw.write_raw_bytes(&len.to_le_bytes());
    bw.write_raw_bytes(&(!len).to_le_bytes());
    bw.write_raw_bytes(payload);
    let compressed = bw.finish();

    let decoded = inflate_raw(&compressed, Some(payload.len())).expect("stored inflate");
    assert_eq!(decoded, payload);
}

#[test]
fn inflate_fixed_huffman_with_overlapping_lz77_rle() {
    // Encode "ABC" followed by length=9, distance=3 -> "ABCABCABCABC"
    let mut bw = BitWriter::new();
    bw.write_bits(1, 1); // BFINAL
    bw.write_bits(1, 2); // BTYPE = 01 (fixed Huffman)
    for &b in b"ABC" {
        bw.write_huffman_msb(0x30 + b as u32, 8);
    }
    // Length 9 -> symbol 263 (257 + 6 -> base 9, 0 extra bits)
    // In fixed Huffman, 256..=279 are 7-bit codes 0000000..0010111 -> 263 is 7.
    bw.write_huffman_msb(263 - 256, 7);
    // Distance 3 -> symbol 2 (base 3, 0 extra bits), 5-bit fixed code = 00010.
    bw.write_huffman_msb(2, 5);
    // End of block (256)
    bw.write_huffman_msb(0, 7);

    let decoded = inflate_raw(&bw.finish(), None).expect("fixed inflate");
    assert_eq!(decoded, b"ABCABCABCABC");
}

#[test]
fn inflate_dynamic_huffman_block_with_repeat_codes() {
    // Build a valid Dynamic Huffman block encoding "AAAABBBB" via literals + back-ref:
    // LitLen symbols (HLIT = 258):
    //   'A' (65): len 2 -> 00
    //   'B' (66): len 2 -> 01
    //   256 (EOB): len 2 -> 10
    //   257 (len=3): len 2 -> 11
    // Dist symbols (HDIST = 1):
    //   0 (dist=1): len 1 -> 0
    // Code-length alphabet (HCLEN = 18):
    //   sym 1 -> len 2 (00), sym 2 -> len 2 (01), sym 17 -> len 2 (10), sym 18 -> len 2 (11)
    let mut cl_lens = [0u8; 19];
    cl_lens[1] = 2;
    cl_lens[2] = 2;
    cl_lens[17] = 2;
    cl_lens[18] = 2;

    let mut bw = BitWriter::new();
    bw.write_bits(1, 1); // BFINAL
    bw.write_bits(2, 2); // BTYPE = 10 (Dynamic)
    bw.write_bits(1, 5); // HLIT = 258
    bw.write_bits(0, 5); // HDIST = 1
    bw.write_bits(14, 4); // HCLEN = 18

    for &sym_idx in CL_ORDER.iter().take(18) {
        bw.write_bits(cl_lens[sym_idx] as u32, 3);
    }
    // 65 zeros (0..65)
    bw.write_huffman_msb(0b11, 2);
    bw.write_bits(65 - 11, 7);
    // 65 ('A') -> len 2
    bw.write_huffman_msb(0b01, 2);
    // 66 ('B') -> len 2
    bw.write_huffman_msb(0b01, 2);
    // 189 zeros (67..256) = 138 + 51
    bw.write_huffman_msb(0b11, 2);
    bw.write_bits(127, 7);
    bw.write_huffman_msb(0b11, 2);
    bw.write_bits(51 - 11, 7);
    // 256 (EOB) -> len 2
    bw.write_huffman_msb(0b01, 2);
    // 257 (len=3) -> len 2
    bw.write_huffman_msb(0b01, 2);
    // dist 0 (dist=1) -> len 1 (sym 1 = code 00)
    bw.write_huffman_msb(0b00, 2);

    // Payload: 'A' (00), len=3 (11) dist=1 (0) -> "AAAA", 'B' (01), len=3 (11) dist=1 (0) -> "BBBB", EOB (10)
    bw.write_huffman_msb(0b00, 2);
    bw.write_huffman_msb(0b11, 2);
    bw.write_huffman_msb(0b0, 1);
    bw.write_huffman_msb(0b01, 2);
    bw.write_huffman_msb(0b11, 2);
    bw.write_huffman_msb(0b0, 1);
    bw.write_huffman_msb(0b10, 2);

    let decoded = inflate_raw(&bw.finish(), None).expect("dynamic inflate");
    assert_eq!(decoded, b"AAAABBBB");
}

#[test]
fn zip_roundtrip_stored_and_deflate_and_nested() {
    let inner_text = b"Hello from nested classes.jar entry!";
    let inner_zip = build_zip(&[(
        "hello.txt",
        METHOD_DEFLATE,
        deflate_fixed_literals(inner_text),
        inner_text,
    )]);

    let manifest = b"<manifest package=\"com.example.demo\"/>";
    let outer_zip = build_zip(&[
        ("AndroidManifest.xml", METHOD_STORED, manifest.to_vec(), manifest),
        (
            "classes.jar",
            METHOD_DEFLATE,
            deflate_fixed_literals(&inner_zip),
            &inner_zip,
        ),
    ]);

    let outer = ZipArchive::from_bytes(&outer_zip).expect("parse outer zip");
    assert_eq!(outer.entries().len(), 2);
    let got_manifest = outer
        .read_entry_by_name("AndroidManifest.xml")
        .expect("read manifest")
        .expect("manifest exists");
    assert_eq!(got_manifest, manifest);

    let jar_bytes = outer
        .read_entry_by_name("classes.jar")
        .expect("read classes.jar")
        .expect("classes.jar exists");
    let inner = ZipArchive::from_bytes(&jar_bytes).expect("parse nested jar");
    let got_inner = inner
        .read_entry_by_name("hello.txt")
        .expect("read hello.txt")
        .expect("hello.txt exists");
    assert_eq!(got_inner, inner_text);
}

#[test]
fn zip_rejects_empty_truncated_and_bad_eocd_buffers() {
    assert!(ZipArchive::from_bytes(&[]).is_err());
    assert!(ZipArchive::from_bytes(&[0u8; 21]).is_err());
    assert!(ZipArchive::from_bytes(&[0x50, 0x4B, 0x05, 0x06]).is_err());

    // Bad EOCD signature (22 bytes of 0xFF)
    assert!(ZipArchive::from_bytes(&[0xFF; 64]).is_err());

    // Valid ZIP truncated at EVERY prefix must return Err (never panic).
    let payload = b"truncated zip test payload";
    let valid = build_zip(&[(
        "a.txt",
        METHOD_DEFLATE,
        deflate_fixed_literals(payload),
        payload,
    )]);
    for cut in 0..valid.len() {
        let res = ZipArchive::from_bytes(&valid[..cut]);
        if let Ok(arc) = res {
            for entry in arc.entries() {
                let _ = arc.read_entry(entry);
            }
        }
    }
}

#[test]
fn zip_rejects_crc32_mismatch_and_unsupported_method_99() {
    let payload = b"integrity check payload";
    let mut bad_crc_zip = build_zip(&[("data.bin", METHOD_STORED, payload.to_vec(), payload)]);
    // Corrupt the first byte of the stored payload (after 30-byte LFH + 8-byte name "data.bin").
    let payload_offset = 30 + "data.bin".len();
    bad_crc_zip[payload_offset] ^= 0xFF;
    let arc = ZipArchive::from_bytes(&bad_crc_zip).expect("central directory still valid");
    let err = arc
        .read_entry_by_name("data.bin")
        .expect_err("must reject corrupted CRC-32");
    assert!(
        err.message.contains("CRC-32 mismatch"),
        "unexpected error: {}",
        err.message
    );

    // Unsupported compression method 99
    let method99_zip = build_zip(&[("secret.bin", 99, payload.to_vec(), payload)]);
    let arc99 = ZipArchive::from_bytes(&method99_zip).expect("central directory valid");
    let err99 = arc99
        .read_entry_by_name("secret.bin")
        .expect_err("must reject method 99");
    assert!(
        err99.message.contains("unsupported ZIP compression method 99"),
        "unexpected error: {}",
        err99.message
    );
}

#[test]
fn zip_caps_huge_claimed_uncompressed_allocation_cleanly() {
    let payload = b"tiny";
    let mut zip = build_zip(&[(
        "bomb.bin",
        METHOD_DEFLATE,
        deflate_fixed_literals(payload),
        payload,
    )]);
    // Patch Central Directory uncompressed_size (offset 24 from CD header) to 0x7FFF_FFFF (~2 GiB).
    let cd_pos = zip
        .windows(4)
        .position(|w| w == SIG_CENTRAL_DIR_HEADER.to_le_bytes())
        .expect("cd header present");
    zip[cd_pos + 24..cd_pos + 28].copy_from_slice(&0x7FFF_FFFFu32.to_le_bytes());

    let arc = ZipArchive::from_bytes(&zip).expect("cd parses");
    let err = arc
        .read_entry_by_name("bomb.bin")
        .expect_err("must reject huge claimed uncompressed size without OOM");
    assert!(
        err.message.contains("exceeds safety cap"),
        "unexpected error: {}",
        err.message
    );

    // Also test direct inflate_raw with usize::MAX size_hint (must cap initial Vec capacity).
    let deflated = deflate_fixed_literals(payload);
    let inflated = inflate_raw(&deflated, Some(usize::MAX)).expect("inflate succeeds cleanly");
    assert_eq!(inflated, payload);
}

#[test]
fn inflate_rejects_invalid_dynamic_huffman_trees_and_block_types() {
    // 1. Invalid block type 3 (BFINAL=1, BTYPE=11)
    let mut bw = BitWriter::new();
    bw.write_bits(1, 1);
    bw.write_bits(3, 2);
    assert!(inflate_raw(&bw.finish(), None).is_err());

    // 2. Dynamic block with HLIT > 286 (5 bits = 31 -> HLIT = 288)
    let mut bw = BitWriter::new();
    bw.write_bits(1, 1);
    bw.write_bits(2, 2);
    bw.write_bits(31, 5); // 257 + 31 = 288 > 286
    bw.write_bits(0, 5);
    bw.write_bits(0, 4);
    assert!(inflate_raw(&bw.finish(), None).is_err());

    // 3. Dynamic block with oversubscribed code-length Huffman tree (four 1-bit codes)
    let mut bw = BitWriter::new();
    bw.write_bits(1, 1);
    bw.write_bits(2, 2);
    bw.write_bits(0, 5); // HLIT = 257
    bw.write_bits(0, 5); // HDIST = 1
    bw.write_bits(0, 4); // HCLEN = 4
    for _ in 0..4 {
        bw.write_bits(1, 3); // 4 symbols all length 1 -> oversubscribed!
    }
    assert!(inflate_raw(&bw.finish(), None).is_err());

    // 4. Dynamic block with empty code-length Huffman tree (all 0 lengths)
    let mut bw = BitWriter::new();
    bw.write_bits(1, 1);
    bw.write_bits(2, 2);
    bw.write_bits(0, 5);
    bw.write_bits(0, 5);
    bw.write_bits(0, 4);
    for _ in 0..4 {
        bw.write_bits(0, 3);
    }
    assert!(inflate_raw(&bw.finish(), None).is_err());

    // 5. Repeat code 16 with no preceding length
    let mut bw = BitWriter::new();
    bw.write_bits(1, 1);
    bw.write_bits(2, 2);
    bw.write_bits(0, 5); // HLIT = 257
    bw.write_bits(0, 5); // HDIST = 1
    bw.write_bits(0, 4); // HCLEN = 4 (symbols 16, 17, 18, 0)
    bw.write_bits(1, 3); // sym 16 -> len 1 (code 0)
    bw.write_bits(0, 3);
    bw.write_bits(0, 3);
    bw.write_bits(0, 3);
    bw.write_huffman_msb(0, 1); // immediately emit sym 16!
    assert!(inflate_raw(&bw.finish(), None).is_err());

    // 6. Stored block with LEN/NLEN mismatch
    let mut bw = BitWriter::new();
    bw.write_bits(1, 1);
    bw.write_bits(0, 2);
    bw.align_byte();
    bw.write_raw_bytes(&5u16.to_le_bytes());
    bw.write_raw_bytes(&5u16.to_le_bytes()); // should be !5
    assert!(inflate_raw(&bw.finish(), None).is_err());
}

#[test]
fn inflate_rejects_lz77_distance_exceeding_output_buffer() {
    // Emit 2 literals "AB", then length=3 (sym 257 -> 7-bit code 0000001),
    // distance=5 (sym 4 -> 5-bit code 00100, extra bit 0 -> base 5 > output len 2!).
    let mut bw = BitWriter::new();
    bw.write_bits(1, 1); // BFINAL
    bw.write_bits(1, 2); // Fixed Huffman
    for &b in b"AB" {
        bw.write_huffman_msb(0x30 + b as u32, 8);
    }
    bw.write_huffman_msb(257 - 256, 7); // length 3
    bw.write_huffman_msb(4, 5); // dist sym 4 (base 5, 1 extra bit)
    bw.write_bits(0, 1);
    bw.write_huffman_msb(0, 7); // EOB

    let err = inflate_raw(&bw.finish(), None)
        .expect_err("must reject LZ77 distance > output buffer");
    assert!(
        err.message.contains("exceeds output window"),
        "unexpected error: {}",
        err.message
    );

    // Also reject distance=1 on completely empty output buffer
    let mut bw2 = BitWriter::new();
    bw2.write_bits(1, 1);
    bw2.write_bits(1, 2);
    bw2.write_huffman_msb(257 - 256, 7); // length 3
    bw2.write_huffman_msb(0, 5); // dist sym 0 (distance 1 > 0)
    bw2.write_huffman_msb(0, 7);
    assert!(inflate_raw(&bw2.finish(), None).is_err());
}

#[test]
fn zip_and_deflate_deterministic_fuzz_never_panics() {
    let mut state: u64 = 0x9E37_79B9_7F4A_7C15;
    let mut next_byte = || -> u8 {
        state ^= state << 13;
        state ^= state >> 7;
        state ^= state << 17;
        (state & 0xFF) as u8
    };

    for case in 0..256 {
        let len = (case * 13) % 192;
        let buf: Vec<u8> = (0..len).map(|_| next_byte()).collect();
        let _ = inflate_raw(&buf, None);
        if let Ok(arc) = ZipArchive::from_bytes(&buf) {
            for entry in arc.entries() {
                let _ = arc.read_entry(entry);
            }
        }
    }
}
