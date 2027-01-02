use super::*;

#[test]
fn whole_file_commands_respect_sharing_before_truncation() {
    let dir = std::env::temp_dir().join(format!("krnln-share-{}", std::process::id()));
    std::fs::create_dir(&dir).unwrap();
    let (a, b) = (dir.join("a"), dir.join("b"));
    let (src, dst) = (a.to_str().unwrap(), b.to_str().unwrap());
    std::fs::write(src, b"original").unwrap();
    std::fs::write(dst, b"other").unwrap();
    let guard = DiskFile::open(&a, true, false, false, 3).unwrap();
    assert!(open_output(src).is_err());
    assert!(copy_file(dst, src).is_err());
    assert!(copy_file(src, dst).is_ok());
    drop(guard);
    assert!(copy_file(src, src).is_err());
    assert_eq!(std::fs::read(src).unwrap(), b"original");
    assert_eq!(std::fs::read(dst).unwrap(), b"original");
    let guard = DiskFile::open(&a, true, false, false, 2).unwrap();
    assert!(open_input(src).is_err());
    assert!(copy_file(src, dst).is_err());
    drop(guard);
    std::fs::remove_dir_all(dir).unwrap();
}

#[test]
fn crypt_md5_and_block_rc4_roundtrip() {
    let md5_empty = crypt::md5_hex_lower(b"");
    assert_eq!(&md5_empty, b"d41d8cd98f00b204e9800998ecf8427e");

    let mut codec = crypt::BlockRc4Codec::default();
    codec.set_password("中文密码123!", 16);
    assert!(codec.read_active());
    assert!(codec.write_active());

    // Cross 4096-byte block boundary with 16-byte plaintext prefix
    let mut orig = vec![0u8; 9000];
    for (i, b) in orig.iter_mut().enumerate() {
        *b = ((i * 37 + 11) & 0xFF) as u8;
    }
    let mut enc = orig.clone();
    codec.transform(0, &mut enc, false);
    assert_eq!(&enc[..16], &orig[..16]);
    assert_ne!(&enc[16..], &orig[16..]);

    // Random-access decrypt mid-block spanning 4096 boundary
    let mut mid = enc[4000..4200].to_vec();
    codec.transform(4000, &mut mid, true);
    assert_eq!(&mid[..], &orig[4000..4200]);

    codec.transform(0, &mut enc, true);
    assert_eq!(enc, orig);
}

#[test]
fn mem_and_encrypted_disk_file_io() {
    let mh = open_memory();
    assert!(mh > 0);
    assert!(write_bin(mh, [&b"Hello\r\n"[..], &b"\xE4\xB8\xAD\xE6\x96\x87\r\n"[..]]));
    assert!(seek(mh, 1, 0));
    assert_eq!(read_line(mh), "Hello");
    assert_eq!(read_line(mh), "中文");
    assert!(is_eof(mh, false));
    assert!(seek(mh, 1, 0));
    assert!(insert_bin(mh, [&b"PRE_"[..]]));
    assert!(seek(mh, 1, 0));
    assert_eq!(read_text(mh, Some(4)), "PRE_");
    assert!(seek(mh, 1, 0));
    assert!(remove_data(mh, 4));
    assert_eq!(read_text(mh, Some(5)), "Hello");
    close(mh);

    // Encrypted disk round-trip
    let tmp_dir = std::env::temp_dir().join("ert_g3_unit_测试😀");
    let _ = std::fs::remove_dir_all(&tmp_dir);
    assert!(std::fs::create_dir_all(&tmp_dir).is_ok());
    let fp = tmp_dir.join("enc_测试.dat");
    let fp_s = fp.to_string_lossy().into_owned();
    let fh = open_encrypted_disk(&fp_s, 4, 1, "secret密码", 8);
    assert!(fh > 0);
    let payload = "PLAIN_08EncryptedPayloadAcrossUTF8😀1234567890".as_bytes();
    assert!(write_bin(fh, [&payload[..]]));
    assert!(lock_file(fh, 0, 16, 10));
    assert!(unlock_file(fh, 0, 16));
    close(fh);

    // Verify disk bytes have intact 8-byte plaintext header and encrypted tail
    let raw_disk = std::fs::read(&fp).unwrap();
    assert_eq!(&raw_disk[..8], b"PLAIN_08");
    assert_ne!(&raw_disk[8..], &payload[8..]);

    // Re-open with same password and verify exact plaintext readback
    let fh2 = open_encrypted_disk(&fp_s, 1, 1, "secret密码", 8);
    assert!(fh2 > 0);
    assert_eq!(length(fh2), payload.len() as i32);
    assert_eq!(read_bin(fh2, payload.len() as i32), payload);
    close(fh2);

    let _ = std::fs::remove_dir_all(&tmp_dir);
}

#[test]
fn ini_queries_keep_first_match_and_section_order() {
    let dir = std::env::temp_dir().join(format!("krnln-ini-read-{}", std::process::id()));
    std::fs::create_dir(&dir).unwrap();
    let file = dir.join("配置.ini");
    let path = file.to_str().unwrap();
    assert!(ini::list_sections(path).is_empty());
    assert_eq!(ini::read_key(path, "main", "key", "missing"), "missing");

    let text = "\u{feff}  [ Main ]  \r\n#key=skip\n;key=skip\r\n Key = \"a=b\" \n\
                key=second\n[其他]\r\nlate=skip\n[Main]\nlate=最后";
    std::fs::write(&file, text).unwrap();
    assert_eq!(ini::list_sections(path), ["Main", "其他", "Main"]);
    assert_eq!(ini::read_key(path, " main ", " KEY ", ""), "a=b");
    assert_eq!(ini::read_key(path, "MAIN", "late", ""), "最后");

    std::fs::write(&file, b"[Main]\nKey=\nValue=\xff").unwrap();
    assert_eq!(ini::list_sections(path), ["Main"]);
    assert_eq!(ini::read_key(path, "Main", "Key", "missing"), "");
    assert_eq!(ini::read_key(path, "Main", "Value", ""), "\u{fffd}");
    std::fs::remove_file(file).unwrap();
    std::fs::remove_dir(dir).unwrap();
}

#[test]
fn ini_utf8_and_utf16le_roundtrip() {
    let tmp_dir = std::env::temp_dir().join("ert_g3_ini_测试😀");
    let _ = std::fs::remove_dir_all(&tmp_dir);
    assert!(std::fs::create_dir_all(&tmp_dir).is_ok());
    let p = tmp_dir.join("配置😀.ini");
    let ps = p.to_string_lossy().into_owned();

    assert!(ini::write_key(&ps, "基本设置", Some("标题"), Some("核心库🚀")));
    assert!(ini::write_key(&ps, "Second", Some("K"), Some("V")));
    assert_eq!(ini::read_key(&ps, "基本设置", "标题", "默认"), "核心库🚀");
    assert_eq!(ini::list_sections(&ps), vec!["基本设置", "Second"]);
    assert!(ini::write_key(&ps, "基本设置", Some("标题"), None));
    assert_eq!(ini::read_key(&ps, "基本设置", "标题", "默认"), "默认");

    // UTF-16LE BOM INI read check
    let u16_path = tmp_dir.join("u16.ini");
    let u16_s = u16_path.to_string_lossy().into_owned();
    let mut raw = vec![0xFFu8, 0xFEu8];
    for u in "[节A]\r\n键B=值🚀\r\n".encode_utf16() {
        raw.extend_from_slice(&u.to_le_bytes());
    }
    std::fs::write(&u16_path, &raw).unwrap();
    assert_eq!(ini::read_key(&u16_s, "节A", "键B", ""), "值🚀");

    let _ = std::fs::remove_dir_all(&tmp_dir);
}

#[cfg(windows)]
#[test]
fn disk_sys_and_net_basic() {
    assert!(disk::disk_space_kb(None, false) != 0);
    #[cfg(not(feature = "ert"))]
    {
        assert!(sys::screen_width() > 0);
        assert!(sys::screen_height() > 0);
    }
    assert_eq!(sys::get_sys_ver(), 3);
    assert!(sys::get_sys_ver2() >= 3);
    assert_eq!(media::get_mp3_state(), 0);
    assert!(!net::get_host_name().is_empty());
    assert_eq!(net::host_name_to_ip("127.0.0.1"), "127.0.0.1");
    assert!(net::ping("127.0.0.1", 1000) >= 0);

    #[cfg(not(feature = "ert"))]
    {
        let bmp = sys::capture_win_pic(None, 16, 16);
        assert!(bmp.len() > 54 && &bmp[..2] == b"BM");
    }
}

#[cfg(unix)]
#[test]
fn unix_disk_sys_and_net_fallbacks() {
    assert_eq!(sys::get_sys_ver(), 4);
    assert_eq!(sys::get_sys_ver2(), 4);
    assert_eq!(media::get_mp3_state(), 0);
    #[cfg(not(target_os = "linux"))]
    assert_eq!(disk::disk_space_kb(None, false), -1);
    #[cfg(not(feature = "ert"))]
    {
        if std::env::var_os("DISPLAY").is_none() {
            assert_eq!((sys::screen_width(), sys::screen_height()), (0, 0));
        }
        assert!(sys::capture_win_pic(None, 16, 16).is_empty());
    }
    #[cfg(not(target_os = "linux"))]
    {
        assert!(net::get_host_name().is_empty());
        assert!(net::host_name_to_ip("127.0.0.1").is_empty());
        assert_eq!(net::ping("127.0.0.1", 1000), -1);
    }
}
