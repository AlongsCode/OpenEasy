use super::*;

fn try_lock(db: &mut Database, target: LockTarget) -> Result<(), DbLockError> {
    let (off, len) = target.range(db).unwrap();
    db.try_lock_offset(off, len)
}

fn temp_test_dir(tag: &str) -> PathBuf {
    let mut p = std::env::temp_dir();
    p.push(format!(
        "ert_edb_test_{tag}_{}",
        std::process::id()
    ));
    let _ = std::fs::remove_dir_all(&p);
    std::fs::create_dir_all(&p).unwrap();
    p
}

#[test]
fn edb_legacy_utf8_upgrade_preserves_records_and_memos() {
    let root = std::env::temp_dir().join(format!("krnln-edb-upgrade-test-{}", std::process::id()));
    std::fs::create_dir_all(&root).unwrap();
    let path = root.join("legacy.edb");
    let index = root.join("legacy.ENX");
    let indexes = [index.to_str().unwrap().to_owned()];
    let path_str = path.to_str().unwrap();
    let fields = [
        CreateFieldInf { name: "Person".into(), field_type: 10, width: 4 },
        CreateFieldInf { name: "Note".into(), field_type: 12, width: 0 },
        CreateFieldInf { name: "Blob".into(), field_type: 11, width: 0 },
        CreateFieldInf { name: "Id".into(), field_type: 3, width: 0 },
    ];
    let raw_name = b"\xd5\xe2\xca\xc7\xd2\xbb\xb8\xf6\xbd\xcf\xb3\xa4\xd7\xd6\xb6\xce";
    let name = "这是一个较长字段";
    let gbk = b"\xce\xe2\xcc\xce";
    assert_eq!(Database::create(path_str, &fields), 0);
    let mut db = Database::default();
    assert_eq!(db.open(path_str, "", false, 0, "", &[]), 0);
    assert_eq!(db.append_blank(), 0);
    let offset = db.field_file_offset(0, Some(0)) as usize;
    assert_eq!(db.write_field_raw(1, gbk, None), 0);
    assert_eq!(db.write_field_raw(2, &[0x00, 0x80, 0xFF], None), 0);
    assert_eq!(db.write_field_raw(3, &37i32.to_le_bytes(), None), 0);
    assert_eq!(db.create_and_open_index(&indexes[0], &["Id".to_owned()], 0, 0, 1), 0);
    assert_eq!(db.set_record_deleted(0, true), 0);
    db.close();
    let memo_original = memo_path(path_str);
    let mut raw = std::fs::read(&path).unwrap();
    raw[4..8].copy_from_slice(&LEGACY_EDB_VERSION.to_le_bytes());
    raw[offset..offset + 4].copy_from_slice(gbk);
    let begin = EDB_HEADER_SIZE + 4;
    raw[begin..begin + LEGACY_FIELD_NAME_BYTES].fill(0);
    raw[begin..begin + raw_name.len()].copy_from_slice(raw_name);
    std::fs::write(&path, &raw).unwrap();
    let mut memo_raw = std::fs::read(&memo_original).unwrap();
    memo_raw[4..8].copy_from_slice(&LEGACY_EDB_VERSION.to_le_bytes());
    std::fs::write(&memo_original, &memo_raw).unwrap();
    let mut index_raw = std::fs::read(&index).unwrap();
    index_raw[4..8].copy_from_slice(&LEGACY_EDB_VERSION.to_le_bytes());
    std::fs::write(&index, &index_raw).unwrap();

    assert_eq!(db.open(path_str, "", true, 0, "", &[]), 0);
    assert_eq!(db.find_field(name), Some(0));
    assert_eq!(db.read_field_raw(0, None).unwrap(), "吴涛".as_bytes());
    assert_eq!(std::fs::read(&path).unwrap(), raw);
    db.close();

    assert_eq!(db.open(path_str, "", false, 0, "", &[]), 0);
    assert!(db.is_read_only());
    assert_eq!(db.header[1], LEGACY_EDB_VERSION);
    db.close();
    assert_eq!(db.open(path_str, "", false, 0, "", &indexes), 0);
    assert_eq!(db.header[1], EDB_VERSION);
    assert!(!db.is_read_only());
    assert_eq!(db.find_field(name), Some(0));
    assert_eq!(db.read_field_raw(0, None).unwrap(), "吴涛".as_bytes());
    assert_eq!(db.read_field_raw(1, None).unwrap(), "吴涛".as_bytes());
    assert_eq!(db.read_field_raw(2, None).unwrap(), [0x00, 0x80, 0xFF]);
    assert_eq!(db.read_leader(0), Ok(-1));
    assert_eq!(db.read_counts(), Ok((1, 2)));
    assert_eq!(db.get_index_fields(0), ["Id"]);
    db.close();
    assert_eq!(std::fs::read(legacy_backup(&path)).unwrap(), raw);
    assert_eq!(std::fs::read(legacy_backup(&memo_original)).unwrap(), memo_raw);
    assert_eq!(std::fs::read(legacy_backup(&index)).unwrap(), index_raw);
    assert_eq!(db.open(path_str, "", false, 0, "", &[]), 0);
    assert_eq!(db.header[1], EDB_VERSION);
    db.close();

    for file in [legacy_backup(&path), legacy_backup(&memo_original), legacy_backup(&index), path, memo_original, index] {
        std::fs::remove_file(file).unwrap();
    }
    std::fs::remove_dir(root).unwrap();
}

#[test]
fn file_and_edb_coordinate_sharing_and_ranges() {
    use crate::runtime::file_io::{close, lock_file, open_disk, unlock_file};
    use std::process::Command;
    const CHILD_PATH: &str = "KRN_TEST_EDB_LOCK_PATH";
    const FIRST: i32 = 0x7fff_f000;
    if let Some(path) = std::env::var_os(CHILD_PATH) {
        let name = path.to_str().unwrap();
        assert_eq!(open_disk(name, 1, 3), 0);
        let file = open_disk(name, 2, 1);
        assert!(file > 0);
        assert!(!lock_file(file, FIRST, 1, 5));
        close(file);
        let mut other = Database::new(2);
        assert_eq!(other.open(name, "", false, 1, "", &[]), 0);
        assert_eq!(try_lock(&mut other, LockTarget::Record(1)), Err(DbLockError::Busy));
        assert_eq!(try_lock(&mut other, LockTarget::Record(2)), Ok(()));
        assert_eq!(try_lock(&mut other, LockTarget::RecordCount), Ok(()));
        return;
    }

    let dir = temp_test_dir("shared_open");
    let path = dir.join("share.edb");
    std::fs::write(&path, b"unchanged").unwrap();
    let name = path.to_str().unwrap();

    // Check compatibility in both directions, including multiple deny-write readers.
    for write_a in [false, true] {
        for share_a in 1..=4 {
            let first = EdbFile::open(&path, false, !write_a, share_a, "", 0).unwrap();
            for write_b in [false, true] {
                for share_b in 1..=4 {
                    let allows = |share, write: bool| share == 1 || (share == 3 && !write);
                    let expected = allows(share_a, write_b) && allows(share_b, write_a);
                    let handle = open_disk(name, if write_b { 2 } else { 1 }, share_b);
                    assert_eq!(handle > 0, expected, "{write_a}/{share_a} + {write_b}/{share_b}");
                    if handle > 0 { close(handle); }
                }
            }
            if share_a != 1 {
                assert_eq!(open_disk(name, 4, 1), 0);
                assert!(EdbFile::open(&path, true, false, 1, "", 0).is_none());
            }
            drop(first);
        }
    }
    assert_eq!(std::fs::read(&path).unwrap(), b"unchanged");

    let field = CreateFieldInf { name: "id".into(), field_type: 3, width: 0 };
    assert_eq!(Database::create(name, &[field]), 0);
    let mut db = Database::new(1);
    assert_eq!(db.open(name, "", false, 1, "", &[]), 0);
    assert_eq!(db.append_blank(), 0);
    assert_eq!(db.append_blank(), 0);
    db.flush();
    assert_eq!(try_lock(&mut db, LockTarget::Database), Ok(()));
    assert_eq!(try_lock(&mut db, LockTarget::Record(1)), Ok(()));
    assert_eq!(try_lock(&mut db, LockTarget::Record(2)), Ok(()));
    assert_eq!(db.unlock(LockTarget::Record(2)), 0);
    let unrelated = open_disk(name, 1, 1);
    assert!(unrelated > 0);
    close(unrelated);
    let status = Command::new(std::env::current_exe().unwrap())
        .args(["--exact", "runtime::edb::tests::file_and_edb_coordinate_sharing_and_ranges"])
        .env(CHILD_PATH, &path).status().unwrap();
    assert!(status.success());
    drop(db);

    let reader = open_disk(name, 1, 1);
    let other = open_disk(name, 1, 1);
    assert!(lock_file(reader, FIRST, 1, 0));
    assert!(!lock_file(other, FIRST, 1, 0));
    assert!(unlock_file(reader, FIRST, 1));
    assert!(lock_file(other, FIRST, 1, 0));
    close(reader);
    close(other);
    std::fs::remove_dir_all(dir).unwrap();
}

#[test]
fn edb_lock_wait_keeps_table_identity_and_allows_close() {
    use std::sync::mpsc;
    use std::time::Duration;

    let _guard = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
    let dir = temp_test_dir("workspace_lock_wait");
    let paths = [dir.join("first.edb"), dir.join("second.edb")];
    for path in &paths {
        let field = CreateFieldInf { name: "id".into(), field_type: 3, width: 0 };
        assert_eq!(Database::create(path.to_str().unwrap(), &[field]), 0);
    }
    let first = paths[0].to_str().unwrap();
    let second = paths[1].to_str().unwrap();
    let timeout = with_workspace(|ws| {
        let previous = ws.lock_timeout_ms();
        ws.set_lock_timeout_ms(3000);
        assert_eq!(ws.open_db(first, "first", false, 1, "", &[], false), 0);
        previous
    });
    let mut blocker = Database::new(0);
    assert_eq!(blocker.open(first, "", false, 1, "", &[]), 0);
    assert_eq!(try_lock(&mut blocker, LockTarget::Database), Ok(()));

    let wait_for_first = || {
        let (selected, ready) = mpsc::channel();
        let waiter = std::thread::spawn(move || {
            lock_current(std::iter::once_with(|| {
                selected.send(()).unwrap();
                LockTarget::Database
            }))
        });
        ready.recv_timeout(Duration::from_secs(5)).unwrap();
        waiter
    };

    let waiter = wait_for_first();
    with_workspace(|ws| assert_eq!(ws.open_db(second, "second", false, 1, "", &[], false), 0));
    assert_eq!(blocker.unlock(LockTarget::Database), 0);
    assert!(waiter.join().unwrap());
    assert_eq!(try_lock(&mut blocker, LockTarget::Database), Err(DbLockError::Busy));
    with_workspace(|ws| {
        assert_eq!(ws.select_db("first"), 0);
        assert_eq!(ws.cur_db_mut().unwrap().unlock(LockTarget::Database), 0);
    });

    assert_eq!(try_lock(&mut blocker, LockTarget::Database), Ok(()));
    let waiter = wait_for_first();
    with_workspace(|ws| {
        ws.close_db("first");
        assert_eq!(ws.open_db(first, "first", false, 1, "", &[], false), 0);
    });
    assert!(!waiter.join().unwrap());
    with_workspace(|ws| {
        assert_eq!(ws.last_error(), -67);
        ws.close_db("first");
        ws.close_db("second");
        ws.set_lock_timeout_ms(timeout);
    });
    drop(blocker);
    std::fs::remove_dir_all(dir).unwrap();
}

#[test]
fn edb_md5_and_block_rc4_roundtrip() {
    // Known RFC 1321 MD5("abc") = 900150983cd24fb0d6963f7d28e17f72
    let raw = crypt::md5_hex_lower(b"abc");
    assert_eq!(cstr_slice(&raw), "900150983cd24fb0d6963f7d28e17f72");
    // Verify NewGetMD5 (swap adjacent pairs then reverse 32 chars)
    let emd5 = easy_password_md5(b"abc");
    let s = cstr_slice(&emd5);
    assert_eq!(s.len(), 32);
    assert_eq!(&s[..4], "727f"); // reverse of "f727"? Wait: "7f72" swapped -> "f727", reversed -> "727f"

    let mut codec = BlockRc4Codec::default();
    codec.set_password("EDB_Pass#2026", 4);
    let orig: Vec<u8> = (0..10_000usize).map(|i| ((i * 31 + 7) & 0xFF) as u8).collect();
    let mut buf = orig.clone();
    codec.transform(0, &mut buf, false);
    assert_eq!(&buf[..4], &orig[..4]); // plain_offset = 4 preserved!
    assert_ne!(&buf[4..], &orig[4..]);
    // Random-access decrypt across block boundaries (4096)
    codec.transform(4090, &mut buf[4090..4120], true);
    assert_eq!(&buf[4090..4120], &orig[4090..4120]);
    // Re-encrypt that subrange and full decrypt
    codec.transform(4090, &mut buf[4090..4120], false);
    codec.transform(0, &mut buf, true);
    assert_eq!(buf, orig);
}

#[test]
fn edb_full_lifecycle_memo_btree_pack_sort_total_and_encryption() {
    let dir = temp_test_dir("lifecycle");
    let db_path = dir.join("employees_员工库.edb").to_string_lossy().into_owned();

    let defs = vec![
        CreateFieldInf { name: "id".into(), field_type: 3, width: 0 },
        CreateFieldInf { name: "dept".into(), field_type: 10, width: 16 },
        CreateFieldInf { name: "name".into(), field_type: 10, width: 32 },
        CreateFieldInf { name: "score".into(), field_type: 6, width: 0 },
        CreateFieldInf { name: "note".into(), field_type: 12, width: 0 },
        CreateFieldInf { name: "blob".into(), field_type: 11, width: 0 },
    ];
    assert_eq!(Database::create(&db_path, &defs), 0);

    let mut db = Database::new(1);
    assert_eq!(db.open(&db_path, "", false, 1, "emp", &[]), 0);
    assert_eq!(db.display_name(), "emp");
    assert_eq!(db.field_count(), 6);

    // Insert 120 records
    for i in 1..=120i32 {
        assert_eq!(db.append_blank(), 0);
        let grp = match i % 3 {
            0 => "研发",
            1 => "产品",
            _ => "测试",
        };
        let name = format!("User_{}", 1000 + i);
        let memo = format!("初始备注#{i}");
        let blob = format!("BIN_{i}");
        assert_eq!(db.write_field_raw(0, &i.to_le_bytes(), None), 0);
        assert_eq!(db.write_field_raw(1, grp.as_bytes(), None), 0);
        assert_eq!(db.write_field_raw(2, name.as_bytes(), None), 0);
        assert_eq!(db.write_field_raw(3, &((i as f64) * 10.0).to_le_bytes(), None), 0);
        assert_eq!(db.write_field_raw(4, memo.as_bytes(), None), 0);
        assert_eq!(db.write_field_raw(5, blob.as_bytes(), None), 0);
    }
    assert_eq!(db.record_count(), 120);

    // Multi-page .EDT memo append (> 1200B across 3 x 500B pages)
    assert_eq!(db.goto_rec(0), 0);
    let big_append = "X".repeat(1200);
    assert_eq!(db.append_memo_or_bin(4, big_append.as_bytes(), true), 0);
    let read_memo = db.read_field_raw(4, None).unwrap();
    assert_eq!(
        String::from_utf8(read_memo).unwrap(),
        format!("初始备注#1{big_append}")
    );

    // Create .ENX B+ tree index with 512B pages (guarantees splits over 120 keys)
    assert_eq!(
        db.create_and_open_index("idx_name", &["name".into()], 0, 1, 1),
        0
    );
    assert_eq!(db.index_count(), 1);

    // Case-insensitive B+ tree seek ("user_1077" -> rec 76 zero-based = rec 77 1-based)
    let mut qkey = vec![0u8; 32];
    qkey[..9].copy_from_slice(b"user_1077");
    assert_eq!(db.seek_current_index(&qkey), 0);
    assert_eq!(db.current_record(), 76);

    // Bookmark + Delete + Pack + Bookmark Jump + Post-Pack Seek
    assert_eq!(db.goto_rec(49), 0);
    let bm50 = db.read_bookmark().unwrap();
    assert_eq!(bm50, 50);

    assert_eq!(db.goto_rec(9), 0);
    assert_eq!(db.set_record_deleted(9, true), 0);
    assert!(db.is_deleted().unwrap());
    assert_eq!(db.pack(), 0);
    assert_eq!(db.record_count(), 119);

    let pos_bm50 = db.find_bookmark(bm50).unwrap();
    assert_eq!(pos_bm50, 48); // 1-based 49

    let mut qkey2 = vec![0u8; 32];
    qkey2[..9].copy_from_slice(b"USER_1120");
    assert_eq!(db.seek_current_index(&qkey2), 0);
    assert_eq!(db.current_record(), 118); // 1-based 119

    // In-place encryption (`置数据库密码`) & wrong/right password reopen
    assert_eq!(db.set_password("EDB_Pass#2026"), 0);
    assert!(db.is_encrypted());
    db.close();

    // Wrong password must fail with -78
    let mut db2 = Database::new(2);
    assert_eq!(
        db2.open(&db_path, "WrongPassword", false, 1, "", &[]),
        -78
    );
    // Correct password reopens and decrypts multi-page .EDT losslessly
    assert_eq!(
        db2.open(&db_path, "EDB_Pass#2026", false, 1, "", &[]),
        0
    );
    assert_eq!(db2.record_count(), 119);
    assert_eq!(db2.goto_rec(0), 0);
    let dec_memo = db2.read_field_raw(4, None).unwrap();
    assert_eq!(
        String::from_utf8(dec_memo).unwrap(),
        format!("初始备注#1{big_append}")
    );

    // Decrypt back to plaintext
    assert_eq!(db2.set_password(""), 0);
    assert!(!db2.is_encrypted());
    db2.close();

    let _ = std::fs::remove_dir_all(&dir);
}

#[cfg(not(feature = "win32-provider"))]
#[test]
fn edb_cmd_dispatch_parity_and_reentrant_statements() {
    let _host_lock = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
    let prev_notify = edk::host::get_notify_sys();
    use edk::abi::{local_type, NotifyParam, NotifyRet, NotifySys, StatementCallData, DT_IS_ARY};
    use std::alloc::{alloc_zeroed, dealloc, Layout};
    use std::collections::HashMap;
    use std::ffi::CString;

    static ALLOC_MAP: OnceLock<Mutex<HashMap<usize, Layout>>> = OnceLock::new();
    unsafe extern "system" fn test_notify(
        msg: NotifySys,
        p1: NotifyParam,
        _p2: NotifyParam,
    ) -> NotifyRet {
        let map = ALLOC_MAP.get_or_init(|| Mutex::new(HashMap::new()));
        match msg {
            NotifySys::NRS_MALLOC => {
                let sz = p1.max(1);
                let layout = Layout::from_size_align(sz, 8).unwrap();
                let p = alloc_zeroed(layout);
                map.lock().unwrap().insert(p as usize, layout);
                p as usize
            }
            NotifySys::NRS_MFREE => {
                if let Some(layout) = map.lock().unwrap().remove(&p1) {
                    dealloc(p1 as *mut u8, layout);
                }
                0
            }
            _ => 0,
        }
    }
    edk::host::set_notify_sys(Some(test_notify));

    let info = unsafe { &*crate::edk_lib_info() };
    let cmds = unsafe {
        core::slice::from_raw_parts(info.cmds_func, info.cmd_count as usize)
    };
    let call = |id: usize, args: &mut [MDataInf]| -> MDataInf {
        let mut r = MDataInf::zeroed();
        let f = cmds[id];
        unsafe {
            f(
                &mut r as *mut MDataInf,
                args.len() as i32,
                if args.is_empty() {
                    ptr::null_mut()
                } else {
                    args.as_mut_ptr()
                },
            );
        }
        r
    };
    let mk_text = |s: &CString| -> MDataInf {
        let mut m = MDataInf::zeroed();
        m.dt_data_type = SDT_TEXT;
        m.value.text_ptr = s.as_ptr() as *mut c_char;
        m
    };
    let mk_int = |v: i32| -> MDataInf {
        let mut m = MDataInf::zeroed();
        m.dt_data_type = SDT_INT;
        m.value.int_val = v;
        m
    };
    let mk_f64 = |v: f64| -> MDataInf {
        let mut m = MDataInf::zeroed();
        m.dt_data_type = SDT_DOUBLE;
        m.value.double_val = v;
        m
    };
    let mk_bool = |v: bool| -> MDataInf {
        let mut m = MDataInf::zeroed();
        m.dt_data_type = SDT_BOOL;
        m.value.bool_val = if v { 1 } else { 0 };
        m
    };

    let dir = temp_test_dir("cmd_parity");
    let db_path = CString::new(
        dir.join("employees_员工库.edb").to_string_lossy().into_owned(),
    )
    .unwrap();

    #[repr(C)]
    struct EField {
        name: *const c_char,
        ft: i32,
        width: i32,
    }
    let n_id = CString::new("id").unwrap();
    let n_dept = CString::new("dept").unwrap();
    let n_name = CString::new("name").unwrap();
    let n_score = CString::new("score").unwrap();
    let n_note = CString::new("note").unwrap();
    let n_blob = CString::new("blob").unwrap();
    let defs = [
        EField { name: n_id.as_ptr(), ft: 3, width: 0 },
        EField { name: n_dept.as_ptr(), ft: 10, width: 16 },
        EField { name: n_name.as_ptr(), ft: 10, width: 32 },
        EField { name: n_score.as_ptr(), ft: 6, width: 0 },
        EField { name: n_note.as_ptr(), ft: 12, width: 0 },
        EField { name: n_blob.as_ptr(), ft: 11, width: 0 },
    ];
    let mut f_ary = vec![0u8; 8 + 6 * core::mem::size_of::<*const EField>()];
    wr_i32(&mut f_ary, 0, 1);
    wr_i32(&mut f_ary, 4, 6);
    unsafe {
        let ptrs = f_ary.as_mut_ptr().add(8) as *mut *const EField;
        for i in 0..6 {
            ptr::write_unaligned(ptrs.add(i), &defs[i] as *const EField);
        }
    }
    let mut m_ary = MDataInf::zeroed();
    m_ary.dt_data_type = local_type(33) | DT_IS_ARY;
    m_ary.value.ary_data = f_ary.as_mut_ptr() as *mut c_void;

    // 339 创建
    let r = call(339, &mut [mk_text(&db_path), m_ary]);
    assert_ne!(unsafe { r.value.bool_val }, 0);

    // 340 打开(alias='emp')
    let alias = CString::new("emp").unwrap();
    let r = call(340, &mut [mk_text(&db_path), mk_text(&alias)]);
    assert_ne!(unsafe { r.value.bool_val }, 0);

    // 343 取当前库
    let r = call(343, &mut []);
    let cur_name = unsafe { CStr::from_ptr(r.value.text_ptr).to_str().unwrap().to_owned() };
    edk::host::free(unsafe { r.value.text_ptr as *mut c_void });
    assert_eq!(cur_name, "emp");

    // 383 加记录 (30 rows)
    for i in 1..=30i32 {
        let grp = CString::new(match i % 3 {
            0 => "研发",
            1 => "产品",
            _ => "测试",
        })
        .unwrap();
        let nm = CString::new(format!("User_{}", 1000 + i)).unwrap();
        let memo = CString::new(format!("初始备注#{i}")).unwrap();
        let blob_bytes = format!("BIN_{i}");
        let mut ebin = vec![0u8; 8 + blob_bytes.len()];
        wr_i32(&mut ebin, 0, 1);
        wr_i32(&mut ebin, 4, blob_bytes.len() as i32);
        ebin[8..].copy_from_slice(blob_bytes.as_bytes());
        let mut m_bin = MDataInf::zeroed();
        m_bin.dt_data_type = SDT_BIN;
        m_bin.value.bin_ptr = ebin.as_mut_ptr();

        let r = call(
            383,
            &mut [
                mk_int(i),
                mk_text(&grp),
                mk_text(&nm),
                mk_f64((i * 10) as f64),
                mk_text(&memo),
                m_bin,
            ],
        );
        assert_ne!(unsafe { r.value.bool_val }, 0);
    }
    let r = call(348, &mut []);
    assert_eq!(unsafe { r.value.int_val }, 30);

    // Original krnln 5.7.64 rejects these operations even in share-all mode.
    // Record count alone misses the copy-to-self bug (rows become blank).
    let table = Path::new(db_path.to_str().unwrap());
    let before = std::fs::read(table).unwrap();
    let alias_path = dir.join("alias.edb");
    std::fs::hard_link(table, &alias_path).unwrap();
    let alias_path = CString::new(alias_path.to_str().unwrap()).unwrap();
    for target in [&db_path, &alias_path] {
        for (slot, mut args) in [
            (339, vec![mk_text(target), m_ary]),
            (377, vec![mk_text(target)]),
            (378, vec![mk_text(target)]),
        ] {
            assert_eq!(unsafe { call(slot, &mut args).value.bool_val }, 0);
            assert_eq!(unsafe { call(337, &mut []).value.int_val }, -12);
            assert_eq!(std::fs::read(table).unwrap(), before);
        }
    }

    // Both callbacks read the current record while the aggregate command is running.
    unsafe extern "C" fn eval_read_score(_frame: *mut c_void, out_type: *mut u32) -> i64 {
        let info = &*crate::edk_lib_info();
        let f_rd = *info.cmds_func.add(392);
        let col = CString::new("score").unwrap();
        let mut a = MDataInf::zeroed();
        a.dt_data_type = SDT_TEXT;
        a.value.text_ptr = col.as_ptr() as *mut c_char;
        let mut r = MDataInf::zeroed();
        f_rd(&mut r, 1, &mut a);
        *out_type = r.dt_data_type;
        r.value.int64_val
    }
    unsafe extern "C" fn eval_where_id_gt(frame: *mut c_void, out_type: *mut u32) -> i64 {
        let info = &*crate::edk_lib_info();
        let f_rd = *info.cmds_func.add(392);
        let col = CString::new("id").unwrap();
        let mut a = MDataInf::zeroed();
        a.dt_data_type = SDT_TEXT;
        a.value.text_ptr = col.as_ptr() as *mut c_char;
        let mut r = MDataInf::zeroed();
        f_rd(&mut r, 1, &mut a);
        *out_type = SDT_BOOL;
        i64::from(r.value.int_val > *frame.cast::<i32>())
    }
    {
        let mut threshold = 20i32;
        let mut st_score = MDataInf::zeroed();
        st_score.dt_data_type = SDT_STATEMENT;
        st_score.value.statement = StatementCallData {
            sub_code_adr: eval_read_score as *const () as usize,
            sub_ebp: 0,
        };
        let mut st_where = MDataInf::zeroed();
        st_where.dt_data_type = SDT_STATEMENT;
        st_where.value.statement = StatementCallData {
            sub_code_adr: eval_where_id_gt as *const () as usize,
            sub_ebp: core::ptr::addr_of_mut!(threshold) as usize,
        };

        // Sum of score for id > 20: (21..=30)*10 = 2550.0
        let r = call(371, &mut [st_score, st_where]);
        assert!((unsafe { r.value.double_val } - 2550.0).abs() < 1e-9);
        // Avg of score for id > 20: 255.0
        let r = call(370, &mut [st_score, st_where]);
        assert!((unsafe { r.value.double_val } - 255.0).abs() < 1e-9);
        // Max of score for id > 20: 300.0 & moves cursor to rec 30!
        let r = call(372, &mut [st_score, st_where]);
        assert!((unsafe { r.value.double_val } - 300.0).abs() < 1e-9);
        let r = call(403, &mut []);
        assert_eq!(unsafe { r.value.int_val }, 30);
        // Count for id > 20: 10
        let r = call(376, &mut [st_where]);
        assert_eq!(unsafe { r.value.int_val }, 10);
        // Locate from top for id > 20 -> rec 21
        let _ = call(400, &mut []);
        let r = call(399, &mut [st_where]);
        assert_ne!(unsafe { r.value.bool_val }, 0);
        let r = call(403, &mut []);
        assert_eq!(unsafe { r.value.int_val }, 21);
    }

    // 380 排序(score DESC) + 381 分类计算(dept, #求和=2)
    let sorted_path = CString::new(dir.join("sorted.edb").to_string_lossy().into_owned()).unwrap();
    let r = call(380, &mut [mk_text(&sorted_path), mk_text(&n_score), mk_bool(false), MDataInf::zeroed()]);
    assert_ne!(unsafe { r.value.bool_val }, 0);

    let total_path = CString::new(dir.join("total.edb").to_string_lossy().into_owned()).unwrap();
    let r = call(381, &mut [mk_text(&total_path), mk_text(&n_dept), mk_int(2), MDataInf::zeroed(), mk_text(&n_score)]);
    assert_ne!(unsafe { r.value.bool_val }, 0);

    // Open total.edb -> 3 groups
    let r = call(340, &mut [mk_text(&total_path)]);
    assert_ne!(unsafe { r.value.bool_val }, 0);
    let r = call(348, &mut []);
    assert_eq!(unsafe { r.value.int_val }, 3);

    // 345 全部关闭 + 337/338 error check
    let _ = call(345, &mut []);
    let r = call(348, &mut []); // no current DB -> -67
    assert_eq!(unsafe { r.value.int_val }, 0);
    let r = call(337, &mut []);
    assert_eq!(unsafe { r.value.int_val }, -67);
    let r = call(338, &mut []);
    let errmsg = unsafe { CStr::from_ptr(r.value.text_ptr).to_str().unwrap().to_owned() };
    edk::host::free(unsafe { r.value.text_ptr as *mut c_void });
    assert_eq!(errmsg, "未设置当前数据库");

    let _ = std::fs::remove_dir_all(&dir);
    edk::host::set_notify_sys(prev_notify);
}
