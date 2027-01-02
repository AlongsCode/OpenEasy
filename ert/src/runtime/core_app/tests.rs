use super::*;

#[test]
fn program_path_notifications_borrow_the_command_cache() {
    let exe = std::env::current_exe().unwrap();
    assert_eq!(run_directory(), exe.parent().unwrap().to_string_lossy());
    assert_eq!(executable_name(), exe.file_name().unwrap().to_string_lossy());
    for (msg, expected) in [
        (NotifySys::NRS_GET_EXE_PATH_STR, run_directory()),
        (NotifySys::NRS_GET_EXE_NAME, executable_name()),
    ] {
        let raw = unsafe { process_notify_sys(msg, 0, 0) } as *const c_char;
        assert_eq!(raw.cast::<u8>(), expected.as_ptr());
        assert_eq!(unsafe { CStr::from_ptr(raw) }.to_bytes(), expected.as_bytes());
    }
}

#[test]
fn debug_directory_only_overrides_the_user_path() {
    use std::path::{Path, MAIN_SEPARATOR};
    let paths = ProgramPaths::new(Path::new("stage/program.exe"));
    let mut out = [0u8; 260];
    let text = |out: &[u8]| CStr::from_bytes_until_nul(out).unwrap().to_str().unwrap().to_string();
    assert_eq!(paths.run_dir().to_bytes(), b"stage");
    paths.debug_dir.set(CString::new("源码 目录").unwrap()).unwrap();
    paths.nas_path(NasPathKind::USER_EXE_DIR.raw(), &mut out);
    assert_eq!(text(&out), format!("源码 目录{MAIN_SEPARATOR}"));
    paths.nas_path(NasPathKind::SYSTEM_DIR.raw(), &mut out);
    assert_eq!(text(&out), format!("stage{MAIN_SEPARATOR}"));
    paths.nas_path(NasPathKind::USER_EXE_NAME.raw(), &mut out);
    assert_eq!(text(&out), "program.exe");
    let long = ProgramPaths::new(Path::new(&format!("{}/app", "中".repeat(100))));
    long.nas_path(NasPathKind::USER_EXE_DIR.raw(), &mut out);
    assert_eq!(text(&out), "中".repeat(86));
}

#[cfg(windows)]
#[test]
fn a_batch_of_short_texts_reuses_distinct_process_heap_blocks() {
    let _lock = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
    small_blocks::close();
    small_blocks::open();
    let original = [(); 100].map(|_| krnl_malloc(8));
    for p in original {
        assert!(!p.is_null());
        krnl_free(p);
    }
    let mut nodes: [*mut u8; 100] = [ptr::null_mut(); 100];
    unsafe { small_blocks::take_text_nodes(&["1234567"; 100], nodes.as_mut_ptr()) };
    for (i, p) in nodes.into_iter().enumerate() {
        assert!(original.contains(&p.cast()) && !nodes[..i].contains(&p));
        krnl_free(p.cast());
    }
    small_blocks::close();
}

#[cfg(windows)]
#[test]
fn retained_blocks_support_both_initialized_and_uninitialized_allocations() {
    let _lock = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
    small_blocks::close();
    small_blocks::open();
    let blocks = [(); 4].map(|_| krnl_malloc(65));
    for &p in &blocks {
        assert!(!p.is_null());
        unsafe { p.cast::<u8>().write_bytes(0xa5, 65) };
        krnl_free(p);
    }
    let reused = [(); 4].map(|_| alloc_block(65, false));
    for (i, &p) in reused.iter().enumerate() {
        assert!(blocks.contains(&p) && !reused[..i].contains(&p));
        assert_eq!(unsafe { *p.cast::<u8>() }, 0xa5);
    }
    for p in reused { krnl_free(p); }
    let p = krnl_malloc(65);
    assert!(unsafe { core::slice::from_raw_parts(p.cast::<u8>(), 65) }.iter().all(|&b| b == 0));
    krnl_free(p);
    small_blocks::close();
}

#[cfg(windows)]
#[test]
fn notification_buffers_stay_zeroed_and_process_heap_compatible() {
    let _lock = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
    small_blocks::open();
    unsafe {
        let heap = win_sys::GetProcessHeap();
        let external = win_sys::HeapAlloc(heap, 0, 136).cast::<u8>();
        assert!(!external.is_null());
        external.write_bytes(0xff, 136);
        process_notify_sys(NotifySys::NRS_MFREE, external as usize, 0);

        let p = process_notify_sys(NotifySys::NRS_MALLOC, 136, 0) as *mut u8;
        assert!(!p.is_null());
        assert!(core::slice::from_raw_parts(p, 136).iter().all(|&v| v == 0));
        p.write_bytes(0x55, 136);
        let q = process_notify_sys(NotifySys::NRS_MREALLOC, p as usize, 512) as *mut u8;
        assert!(!q.is_null());
        let bytes = core::slice::from_raw_parts(q, 512);
        assert!(bytes[..136].iter().all(|&v| v == 0x55));
        assert!(bytes[136..].iter().all(|&v| v == 0));
        assert_ne!(win_sys::HeapFree(heap, 0, q.cast()), 0);
    }
    small_blocks::close();
    assert!(small_blocks::take(136).is_none());
}

#[test]
fn core_app_heap_const_guard_and_notify_sys_basics() {
    let _lock = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
    let p = krnl_malloc(64);
    assert!(!p.is_null());
    unsafe {
        *(p as *mut u32) = 0x1234_5678;
    }
    let p2 = krnl_realloc(p, 128);
    assert!(!p2.is_null());
    assert_eq!(unsafe { *(p2 as *const u32) }, 0x1234_5678);
    krnl_free(p2);

    // Verify NotifySys metadata queries directly
    unsafe {
        assert_eq!(
            process_notify_sys(NotifySys::NAS_GET_LANG_ID, 0, 0),
            Lang::UTF8.raw() as usize
        );
        assert_eq!(
            process_notify_sys(NotifySys::NAS_GET_VER, 0, 0),
            0x0007_0005
        );
        let ti = process_notify_sys(
            NotifySys::NAS_GET_LIB_DATA_TYPE_INFO,
            FORM_WINDOW_DATA_TYPE as usize,
            0,
        );
        assert_ne!(ti, 0);
        let kind = process_notify_sys(
            NotifySys::NRS_GET_DATA_TYPE_KIND,
            FORM_WINDOW_DATA_TYPE as usize,
            0,
        );
        assert_eq!(kind, 1); // LDT_WIN_UNIT
        let vt = process_notify_sys(NotifySys::NAS_GET_JSON_VTABLE, 0, 0);
        assert_ne!(vt, 0);

        // Open-file registry parity (2011..2013)
        let fk = 0x1234_5678usize;
        assert_eq!(
            process_notify_sys(NotifySys::NRS_GET_FILE_OPEN_MODE, fk, 0),
            (!0usize) as NotifyRet
        );
        process_notify_sys(NotifySys::NRS_REGISTER_OPEN_FILE, fk, 17);
        process_notify_sys(NotifySys::NRS_REGISTER_OPEN_FILE, fk, 25); // no overwrite
        assert_eq!(process_notify_sys(NotifySys::NRS_GET_FILE_OPEN_MODE, fk, 0), 17);
        assert_eq!(process_notify_sys(NotifySys::NRS_UNREGISTER_OPEN_FILE, fk, 0), 1);
        assert_eq!(process_notify_sys(NotifySys::NRS_UNREGISTER_OPEN_FILE, fk, 0), 0);

        // Back-picture cache registry parity (2019..2021)
        let bk = 0xCAFE_BABEusize;
        assert_eq!(process_notify_sys(NotifySys::NRS_IS_BACKPIC_CACHE, bk, 0), 0);
        process_notify_sys(NotifySys::NRS_REGISTER_BACKPIC_CACHE, bk, 0);
        assert_eq!(process_notify_sys(NotifySys::NRS_IS_BACKPIC_CACHE, bk, 0), 1);
        process_notify_sys(NotifySys::NRS_FREE_BACKPIC_CACHE, bk, 0);
        assert_eq!(process_notify_sys(NotifySys::NRS_IS_BACKPIC_CACHE, bk, 0), 0);

        // COM record fallback free (2035)
        #[repr(C)]
        struct RawComRec {
            info: *mut c_void,
            data: *mut c_void,
        }
        let mut rec = RawComRec {
            info: ptr::null_mut(),
            data: krnl_malloc(32),
        };
        assert!(!rec.data.is_null());
        process_notify_sys(
            NotifySys::NRS_FREE_COM_OBJECT,
            &mut rec as *mut RawComRec as usize,
            0,
        );
        assert!(rec.data.is_null());
    }
}

fn sample_event_archive() -> Vec<u8> {
    // Build a minimal valid serialized form archive matching SerializeForms layout:
    // 1 form (id=0x5200_0001) with 1 window unit (id=0x0600_0001, dt=0x0001_0001, 1 event)
    let mut unit_payload = Vec::new();
    unit_payload.extend_from_slice(&FORM_WINDOW_DATA_TYPE.to_le_bytes()); // dataType
    unit_payload.extend_from_slice(&0u32.to_le_bytes()); // cloneSourceUnitId
    unit_payload.extend_from_slice(&[0u8; 16]); // reservedPrefix
    unit_payload.extend_from_slice(b"win\0\0"); // name\0 remark\0
    unit_payload.extend_from_slice(&0u32.to_le_bytes()); // runtimeWindowSlot
    unit_payload.extend_from_slice(&10i32.to_le_bytes()); // left
    unit_payload.extend_from_slice(&20i32.to_le_bytes()); // top
    unit_payload.extend_from_slice(&320i32.to_le_bytes()); // width
    unit_payload.extend_from_slice(&240i32.to_le_bytes()); // height
    unit_payload.extend_from_slice(&0u32.to_le_bytes()); // cursorSlot
    unit_payload.extend_from_slice(&0u32.to_le_bytes()); // parentId
    unit_payload.extend_from_slice(&0u32.to_le_bytes()); // childCount
    unit_payload.extend_from_slice(&0u32.to_le_bytes()); // cursorBytes
    unit_payload.extend_from_slice(b"tag1\0"); // tag\0
    unit_payload.extend_from_slice(&0u32.to_le_bytes()); // reservedTagWord
    unit_payload.extend_from_slice(&UNIT_FLAG_VISIBLE.to_le_bytes()); // flags
    unit_payload.extend_from_slice(&0i32.to_le_bytes()); // tabIndex
    unit_payload.extend_from_slice(&1u32.to_le_bytes()); // eventCount = 1
    unit_payload.extend_from_slice(&0i32.to_le_bytes()); // eventIndex = 0
    unit_payload.extend_from_slice(&0x100u32.to_le_bytes()); // handlerOffset = +0x100
    unit_payload.extend_from_slice(&[0u8; 20]); // reservedTail

    let mut records = Vec::new();
    records.extend_from_slice(&(unit_payload.len() as u32).to_le_bytes());
    records.extend_from_slice(&unit_payload);

    let mut archive = Vec::new();
    archive.extend_from_slice(&8u32.to_le_bytes()); // 1 form * 8
    archive.extend_from_slice(&0x5200_0001u32.to_le_bytes()); // form_id
    archive.extend_from_slice(&0u32.to_le_bytes()); // placeholder
    archive.extend_from_slice(&0u32.to_le_bytes()); // legacy_word0
    archive.extend_from_slice(&0x1900_0001u32.to_le_bytes()); // assembly_id
    archive.extend_from_slice(&0u32.to_le_bytes()); // reserved0
    archive.extend_from_slice(&0u32.to_le_bytes()); // reserved1
    archive.extend_from_slice(&1u32.to_le_bytes()); // unit_count
    archive.extend_from_slice(&((records.len() + 8) as u32).to_le_bytes()); // data+table
    archive.extend_from_slice(&0x0600_0001u32.to_le_bytes()); // unit_id
    archive.extend_from_slice(&0u32.to_le_bytes()); // offset 0
    archive.extend_from_slice(&records);
    archive
}

#[test]
fn live_tags_and_event_forwarding_are_scoped_to_a_form() {
    let mut store = FormStore::default();
    store.load_archive(&sample_event_archive(), 0x0040_0000).unwrap();
    let f = store.find_form_mut(0x5200_0001).unwrap();
    let mut source = f.units[0].clone();
    source.id = 0x1601_0001;
    source.hunit = 1;
    source.handlers.clear();
    source.set_tag_bytes(b"0019");
    let mut target = source.clone();
    target.id += 1;
    target.handlers.push((0, 0x1234));
    target.set_tag_bytes(b"");
    let (a,b) = (source.id, target.id);
    f.units.extend([source, target]);
    assert_eq!(f.tagged_child(19).unwrap().id, a);
    assert!(f.tagged_child(0).is_none());
    f.units[1].set_tag_bytes(b"-7");
    assert!(f.tagged_child(19).is_none());
    assert_eq!(f.tagged_child(-7).unwrap().id, a);
    assert!(!f.forward_events(a, Some(99)));
    assert!(f.forward_events(a, Some(b)));
    assert_eq!(f.find_event_handler(a, 0), Some(0x1234));
    assert!(f.forward_events(a, None));
    assert_eq!(f.find_event_handler(a, 0), None);
    assert!(f.forward_events(a, Some(b)));
    assert!(f.forward_events(0, None));
    assert!(f.event_targets.is_empty());
}

#[test]
fn form_archive_parse_and_relocation_roundtrip() {
    let archive = sample_event_archive();
    let mut store = FormStore::default();
    let added = store.load_archive(&archive, 0x0040_0000).unwrap();
    assert_eq!(added, 1);
    let f = store.find_form(0x5200_0001).unwrap();
    let u = f.find_unit(0x0600_0001).unwrap();
    assert_eq!(u.rect(), (10, 20, 320, 240));
    assert_eq!(u.tag_bytes(), b"tag1");
    assert_eq!(u.find_handler(0), 0x0040_0100);
    assert_eq!(f.find_event_handler(u.id, 0), Some(0x0040_0100));
}

#[test]
fn typed_event_notifications_preserve_values_and_explicit_zero() {
    const FORM: u32 = 0x5200_0001;
    const UNIT: u32 = 0x0600_0001;
    unsafe extern "C" fn adapter(argc: u32, args: *mut EventArgValue, result: *mut MDataInf) {
        let result = &mut *result;
        let slots = core::slice::from_raw_parts_mut(args, argc as usize);
        match slots {
            [a] if a.inf.dt_data_type == SDT_INT && a.inf.value.int_val == 13 => {
                result.value.int_val = 0;
                result.dt_data_type = SDT_INT;
            }
            [a, b] if a.inf.dt_data_type == SDT_DOUBLE && b.inf.dt_data_type == SDT_INT64 => {
                result.value.double_val = a.inf.value.double_val + *b.inf.value.p_int64 as f64;
                *b.inf.value.p_int64 += 1;
                result.dt_data_type = SDT_DOUBLE;
            }
            _ => {}
        }
    }

    let _lock = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
    let archive = sample_event_archive();
    let base = (adapter as *const () as usize).wrapping_sub(0x100);
    let mut store = FormStore::default();
    store.load_archive(&archive, base).unwrap();
    let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
    let previous = core::mem::replace(&mut g.forms, store);
    drop(g);

    let mut v1 = EventNotify::new(FORM, UNIT, 0);
    v1.arg_count = 1;
    v1.arg_value[0] = 13;
    assert_eq!(process_event1(&mut v1), 1);
    assert_eq!((v1.has_ret_val, v1.ret_val), (1, 0));
    v1.arg_value[0] = 65;
    assert_eq!(process_event1(&mut v1), 1);
    assert_eq!((v1.has_ret_val, v1.ret_val), (0, 0));

    let mut wide = 0x1_0000_0000i64;
    let mut v2 = EventNotify2::new(FORM, UNIT, 0);
    v2.arg_count = 2;
    v2.args[0].inf.dt_data_type = SDT_DOUBLE;
    v2.args[0].inf.value.double_val = 0.25;
    v2.args[1].inf.dt_data_type = SDT_INT64;
    v2.args[1].state = edk::abi::EventArgValueFlag::IS_POINTER;
    v2.args[1].inf.value.p_int64 = &mut wide;
    assert_eq!(process_event2(&mut v2), 1);
    assert_eq!(v2.has_ret_val, 1);
    let (tag, value) = (v2.ret_data.dt_data_type, unsafe { v2.ret_data.value.double_val });
    assert_eq!((tag, value, wide), (SDT_DOUBLE, 4294967296.25, 0x1_0000_0001));
    v2.arg_count = 0;
    assert_eq!(process_event2(&mut v2), 1);
    assert_eq!(v2.has_ret_val, 0);
    app_state().lock().unwrap_or_else(|e| e.into_inner()).forms = previous;
}

#[cfg(windows)]
#[test]
fn krnl_free_safe_ignores_static_stack_and_foreign_heap_pointers() {
    extern "system" {
        fn HeapCreate(fl_options: u32, dw_initial_size: usize, dw_maximum_size: usize) -> *mut c_void;
        fn HeapDestroy(h_heap: *mut c_void) -> i32;
    }

    let _lock = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
    small_blocks::close();

    // 1. Null pointer
    assert!(!is_managed_heap_ptr(ptr::null()));
    assert!(!krnl_free_safe(ptr::null_mut()));

    // 2. Read-only static string literal (.rdata / MEM_IMAGE)
    static LITERAL: &[u8] = b"static literal from fne\0";
    let lit_ptr = LITERAL.as_ptr() as *mut c_void;
    assert!(!is_managed_heap_ptr(lit_ptr));
    assert!(!krnl_free_safe(lit_ptr));

    // 3. Writable static buffer (.data / MEM_IMAGE)
    static mut STATIC_BUF: [u8; 32] = [0x41; 32];
    let static_ptr = ptr::addr_of_mut!(STATIC_BUF) as *mut c_void;
    assert!(!is_managed_heap_ptr(static_ptr));
    assert!(!krnl_free_safe(static_ptr));

    // 4. Stack buffer (MEM_PRIVATE, not on process heap)
    let mut stack_buf = [0x42u8; 64];
    let stack_ptr = stack_buf.as_mut_ptr() as *mut c_void;
    assert!(!is_managed_heap_ptr(stack_ptr));
    assert!(!krnl_free_safe(stack_ptr));

    // 5. Foreign private heap allocation (MEM_PRIVATE, different heap)
    unsafe {
        let foreign_heap = HeapCreate(0, 0, 0);
        assert!(!foreign_heap.is_null());
        let foreign_ptr = win_sys::HeapAlloc(foreign_heap, 0, 64);
        assert!(!foreign_ptr.is_null());
        assert!(!is_managed_heap_ptr(foreign_ptr));
        assert!(!krnl_free_safe(foreign_ptr));
        assert_ne!(HeapDestroy(foreign_heap), 0);
    }

    // 6. Valid process-heap allocations (small + large) and interior pointer rejection
    let small = krnl_malloc(24);
    assert!(!small.is_null());
    let interior = unsafe { (small as *mut u8).add(7) as *mut c_void };
    assert!(!is_managed_heap_ptr(interior));
    assert!(!krnl_free_safe(interior));
    assert!(is_managed_heap_ptr(small));
    assert!(krnl_free_safe(small));

    let large = krnl_malloc(4096);
    assert!(!large.is_null());
    assert!(is_managed_heap_ptr(large));
    assert!(krnl_free_safe(large));

    // 7. Small-block reuse cache (`small_blocks::open()`): live blocks are accepted,
    //    interior pointers and already-cached blocks are safely rejected (no duplicate caching).
    small_blocks::open();
    for sz in [24u32, 128u32] {
        let blk = krnl_malloc(sz);
        assert!(!blk.is_null());
        let mid = unsafe { (blk as *mut u8).add(7) as *mut c_void };
        assert!(!is_managed_heap_ptr(mid));
        assert!(!krnl_free_safe(mid));
        assert!(is_managed_heap_ptr(blk));
        assert!(krnl_free_safe(blk));
        // Now retained in `small_blocks`: must be rejected on re-entry.
        assert!(!is_managed_heap_ptr(blk));
        assert!(!krnl_free_safe(blk));
        // Re-allocating reuses the block and makes it live again.
        let reused = krnl_malloc(sz);
        assert_eq!(reused, blk);
        assert!(is_managed_heap_ptr(reused));
        assert!(krnl_free_safe(reused));
    }
    small_blocks::close();
}

#[cfg(all(windows, not(feature = "win32-provider")))]
#[test]
fn krnl_free_safe_validates_mimalloc_notification_heap_end_to_end() {
    struct HeapGuard(*mut mimalloc_sys::mi_heap_t, *mut mimalloc_sys::mi_heap_t);
    impl Drop for HeapGuard {
        fn drop(&mut self) {
            notification_heap::swap_heap_for_test(self.0);
            unsafe { mimalloc_sys::mi_heap_delete(self.1) };
        }
    }

    let _lock = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
    let test_heap = unsafe { mimalloc_sys::mi_heap_new() };
    assert!(!test_heap.is_null());
    let prev = notification_heap::swap_heap_for_test(test_heap);
    let _guard = HeapGuard(prev, test_heap);
    const ALIGNMENT: usize = 2 * size_of::<usize>();

    unsafe {
        let p = notification_heap::alloc(64, true).cast::<u8>();
        assert!(!p.is_null());
        assert!(is_managed_heap_ptr(p.cast()));

        // Reject unaligned interior, aligned interior (even with forged header), raw base, and foreign mimalloc.
        let base = p.sub(ALIGNMENT);
        ptr::copy_nonoverlapping(base, p, ALIGNMENT);
        for bad in [
            p.add(1),
            p.add(7),
            p.add(ALIGNMENT),
            base,
        ] {
            assert!(!is_managed_heap_ptr(bad.cast()));
            assert!(!krnl_free_safe(bad.cast()));
        }
        let foreign = mimalloc_sys::mi_malloc(64);
        assert!(!is_managed_heap_ptr(foreign));
        assert!(!krnl_free_safe(foreign));
        mimalloc_sys::mi_free(foreign);

        // Live block is still intact and frees cleanly once; second call is safely ignored.
        assert!(is_managed_heap_ptr(p.cast()));
        assert!(krnl_free_safe(p.cast()));
        assert!(!is_managed_heap_ptr(p.cast()));
        assert!(!krnl_free_safe(p.cast()));

        // Realloc through `krnl_realloc` keeps exact ownership accurate across relocation.
        let p2 = notification_heap::alloc(16, true).cast::<u8>();
        assert!(is_managed_heap_ptr(p2.cast()));
        let q2 = krnl_realloc(p2.cast(), 65536).cast::<u8>();
        assert!(!q2.is_null());
        if q2 != p2 {
            assert!(!is_managed_heap_ptr(p2.cast()));
            assert!(!krnl_free_safe(p2.cast()));
        }
        assert!(is_managed_heap_ptr(q2.cast()));
        assert!(krnl_free_safe(q2.cast()));
        assert!(!is_managed_heap_ptr(q2.cast()));
        assert!(!krnl_free_safe(q2.cast()));
    }
}

#[cfg(windows)]
#[test]
fn default_logfont_and_font_property_read_return_utf8() {
    let lf = default_logfont_a();
    let face_bytes = read_cstr_from_fixed(&lf.face_name);
    assert!(!face_bytes.is_empty());
    assert!(
        core::str::from_utf8(face_bytes).is_ok(),
        "default_logfont_a face_name must be valid UTF-8 even under non-UTF-8 CP_ACP"
    );

    // Simulate a legacy CP936 LOGFONTA containing GBK "宋体" (\xCB\xCE\xCC\xE5).
    let mut gbk_lf = win_sys::LogFontA::default();
    write_cstr_to_fixed(&mut gbk_lf.face_name, b"\xCB\xCE\xCC\xE5");
    let mut val = UnitPropertyValue::zeroed();
    val.data = UnitPropertyBinary {
        data: (&mut gbk_lf as *mut win_sys::LogFontA).cast(),
        data_size: size_of::<win_sys::LogFontA>() as i32,
    };
    let prop = UnitProperty {
        name: ptr::null(),
        eg_name: ptr::null(),
        explain: ptr::null(),
        kind: PropertyKind::FONT,
        state: edk::abi::PropertyState::NONE,
        pick_str: ptr::null(),
    };
    let raw_ptr = process_read_property_value(&prop, 6, val) as usize as *mut c_char;
    assert!(!raw_ptr.is_null());
    let got = unsafe { CStr::from_ptr(raw_ptr).to_str().expect("must be valid UTF-8") }.to_owned();
    krnl_free(raw_ptr.cast());
    assert_eq!(got, "宋体");
}

#[cfg(windows)]
#[test]
fn create_form_win_creates_reverse_zorder_and_restores_win32_zorder() {
    use edk::abi::{LibState, PfnInterface};

    const FORM_ID: u32 = 0x5200_0042;
    const MAIN_ID: u32 = 0x0600_0001;
    const MOCK_CTRL_DT: DataType = 0x0002_0001;
    const MOCK_CONTAINER_DT: DataType = 0x0002_0002;
    const ID_TOP: u32 = 0x1601_0001;
    const ID_CHILD_TOP: u32 = 0x1601_0002;
    const ID_CHILD_BOT: u32 = 0x1601_0003;
    const ID_CONTAINER: u32 = 0x1601_0004;
    const ID_BOTTOM: u32 = 0x1601_0005;

    #[derive(Default)]
    struct Trace {
        created_ids: Vec<u32>,
        created_parents: Vec<(u32, usize)>,
        hwnd_by_id: std::collections::HashMap<u32, usize>,
        id_by_hwnd: std::collections::HashMap<usize, u32>,
        saw_form_hwnd_in_first_create: bool,
        saw_bottom_hunit_in_top_create: bool,
        msg_806f_ids: Vec<u32>,
        msg_8076_ids: Vec<u32>,
        zorder_at_806f_main: Option<Vec<u32>>,
        zorder_at_806f_container: Option<Vec<u32>>,
    }

    static TRACE: OnceLock<Mutex<Trace>> = OnceLock::new();
    fn trace() -> &'static Mutex<Trace> {
        TRACE.get_or_init(|| Mutex::new(Trace::default()))
    }

    unsafe fn child_zorder_ids(parent: Handle, id_by_hwnd: &std::collections::HashMap<usize, u32>) -> Vec<u32> {
        let mut out = Vec::new();
        let mut cur = w32::GetTopWindow(parent);
        while !cur.is_null() {
            if let Some(&id) = id_by_hwnd.get(&(cur as usize)) {
                out.push(id);
            }
            cur = w32::GetWindow(cur, w32::GW_HWNDNEXT);
        }
        out
    }

    unsafe fn mock_msg_handler(
        state: *mut c_void,
        hwnd: Handle,
        msg: u32,
        _wparam: usize,
        _lparam: isize,
    ) -> Option<isize> {
        let unit_id = *(state as *const u32);
        if msg == 0x806F {
            let mut t = trace().lock().unwrap_or_else(|e| e.into_inner());
            t.msg_806f_ids.push(unit_id);
            if t.zorder_at_806f_main.is_none() {
                let main_hwnd = w32::GetParent(hwnd);
                t.zorder_at_806f_main = Some(child_zorder_ids(main_hwnd, &t.id_by_hwnd));
                if let Some(&cont_raw) = t.hwnd_by_id.get(&ID_CONTAINER) {
                    t.zorder_at_806f_container = Some(child_zorder_ids(cont_raw as Handle, &t.id_by_hwnd));
                }
            }
        } else if msg == 0x8076 {
            let mut t = trace().lock().unwrap_or_else(|e| e.into_inner());
            t.msg_8076_ids.push(unit_id);
        }
        None
    }

    unsafe extern "system" fn mock_create_unit(
        _all_data: *mut u8,
        _all_data_size: i32,
        style: u32,
        parent_hwnd: Handle,
        id: u32,
        _hmenu: Handle,
        x: i32,
        y: i32,
        cx: i32,
        cy: i32,
        form_id: u32,
        unit_id: u32,
        _hwnd_in_design: Handle,
        _in_design_mode: i32,
    ) -> HUnit {
        if unit_id == ID_BOTTOM {
            let fh = process_notify_sys(NotifySys::NRS_GET_WINFORM_HWND, 0, 0);
            let main_hu = process_notify_sys(NotifySys::NRS_GET_UNIT_PTR, form_id as usize, MAIN_ID as usize);
            let mut t = trace().lock().unwrap_or_else(|e| e.into_inner());
            t.saw_form_hwnd_in_first_create = fh != 0 && fh == parent_hwnd as usize && main_hu != 0;
        } else if unit_id == ID_TOP {
            let bh = process_notify_sys(NotifySys::NRS_GET_UNIT_PTR, form_id as usize, ID_BOTTOM as usize);
            let mut t = trace().lock().unwrap_or_else(|e| e.into_inner());
            t.saw_bottom_hunit_in_top_create = bh != 0;
        }
        let class_w: Vec<u16> = "STATIC\0".encode_utf16().collect();
        let hwnd = w32::CreateWindowExW(
            0,
            class_w.as_ptr(),
            ptr::null(),
            w32::WS_CHILD | style,
            x,
            y,
            cx.max(10),
            cy.max(10),
            parent_hwnd,
            id as usize as Handle,
            ptr::null_mut(),
            ptr::null_mut(),
        );
        if hwnd.is_null() {
            return 0;
        }
        {
            let mut t = trace().lock().unwrap_or_else(|e| e.into_inner());
            t.created_ids.push(unit_id);
            t.created_parents.push((unit_id, parent_hwnd as usize));
            t.hwnd_by_id.insert(unit_id, hwnd as usize);
            t.id_by_hwnd.insert(hwnd as usize, unit_id);
        }
        ui_host::register_native_unit(
            hwnd,
            parent_hwnd,
            form_id,
            unit_id,
            false,
            ui_common::kind_tag::NONE,
            Box::new(unit_id),
            Some(mock_msg_handler),
            None,
            None,
        )
    }

    unsafe extern "system" fn mock_get_interface(iface: InterfaceId) -> Option<PfnInterface> {
        if iface == InterfaceId::CREATE_UNIT {
            Some(core::mem::transmute::<PfnCreateUnit, PfnInterface>(mock_create_unit))
        } else {
            None
        }
    }

    fn encode_unit(dt: DataType, name: &str, parent_id: u32, flags: u32) -> Vec<u8> {
        let mut p = Vec::new();
        p.extend_from_slice(&dt.to_le_bytes());
        p.extend_from_slice(&0u32.to_le_bytes()); // cloneSourceUnitId
        p.extend_from_slice(&[0u8; 16]); // reservedPrefix
        p.extend_from_slice(name.as_bytes());
        p.push(0);
        p.push(0); // remark\0
        p.extend_from_slice(&0u32.to_le_bytes()); // runtimeWindowSlot
        p.extend_from_slice(&0i32.to_le_bytes()); // left
        p.extend_from_slice(&0i32.to_le_bytes()); // top
        p.extend_from_slice(&120i32.to_le_bytes()); // width
        p.extend_from_slice(&80i32.to_le_bytes()); // height
        p.extend_from_slice(&0u32.to_le_bytes()); // cursorSlot
        p.extend_from_slice(&parent_id.to_le_bytes()); // parentId
        p.extend_from_slice(&0u32.to_le_bytes()); // childCount
        p.extend_from_slice(&0u32.to_le_bytes()); // cursorBytes
        p.push(0); // tag\0
        p.extend_from_slice(&0u32.to_le_bytes()); // reservedTagWord
        p.extend_from_slice(&flags.to_le_bytes());
        p.extend_from_slice(&0i32.to_le_bytes()); // tabIndex
        p.extend_from_slice(&0u32.to_le_bytes()); // eventCount
        p.extend_from_slice(&[0u8; 20]); // reservedTail
        p
    }

    let unit_defs = [
        (MAIN_ID, FORM_WINDOW_DATA_TYPE, "win", 0u32, 0u32), // hidden form
        (ID_TOP, MOCK_CTRL_DT, "top_ctrl", 0u32, UNIT_FLAG_VISIBLE),
        (ID_CHILD_TOP, MOCK_CTRL_DT, "child_top", ID_CONTAINER, UNIT_FLAG_VISIBLE),
        (ID_CHILD_BOT, MOCK_CTRL_DT, "child_bot", ID_CONTAINER, UNIT_FLAG_VISIBLE),
        (ID_CONTAINER, MOCK_CONTAINER_DT, "box", 0u32, UNIT_FLAG_VISIBLE),
        (ID_BOTTOM, MOCK_CTRL_DT, "base_host", 0u32, UNIT_FLAG_VISIBLE),
    ];
    let mut records = Vec::new();
    let mut offsets = Vec::new();
    for &(_, dt, name, parent_id, flags) in &unit_defs {
        offsets.push(records.len() as u32);
        let payload = encode_unit(dt, name, parent_id, flags);
        records.extend_from_slice(&(payload.len() as u32).to_le_bytes());
        records.extend_from_slice(&payload);
    }
    let table_len = unit_defs.len() * 8;
    let mut archive = Vec::new();
    archive.extend_from_slice(&8u32.to_le_bytes()); // 1 form * 8
    archive.extend_from_slice(&FORM_ID.to_le_bytes());
    archive.extend_from_slice(&0u32.to_le_bytes());
    archive.extend_from_slice(&0u32.to_le_bytes()); // legacy_word0
    archive.extend_from_slice(&0x1900_0001u32.to_le_bytes()); // assembly_id
    archive.extend_from_slice(&0u32.to_le_bytes());
    archive.extend_from_slice(&0u32.to_le_bytes());
    archive.extend_from_slice(&(unit_defs.len() as u32).to_le_bytes());
    archive.extend_from_slice(&((records.len() + table_len) as u32).to_le_bytes());
    for &(uid, _, _, _, _) in &unit_defs {
        archive.extend_from_slice(&uid.to_le_bytes());
    }
    for off in offsets {
        archive.extend_from_slice(&off.to_le_bytes());
    }
    archive.extend_from_slice(&records);

    static MOCK_TYPES: [LibDataTypeInfo; 2] = [
        LibDataTypeInfo {
            name: c"MockCtrl".as_ptr(),
            eg_name: c"MockCtrl".as_ptr(),
            explain: c"".as_ptr(),
            cmd_count: 0,
            cmds_index: ptr::null(),
            state: DataTypeState::WINDOW_UNIT,
            unit_bmp_id: 0,
            event_count: 0,
            event_begin: ptr::null(),
            property_count: 0,
            property_begin: ptr::null(),
            get_interface: Some(mock_get_interface),
            element_count: 0,
            element_begin: ptr::null(),
        },
        LibDataTypeInfo {
            name: c"MockContainer".as_ptr(),
            eg_name: c"MockContainer".as_ptr(),
            explain: c"".as_ptr(),
            cmd_count: 0,
            cmds_index: ptr::null(),
            state: DataTypeState::WINDOW_UNIT.union(DataTypeState::CONTAINER),
            unit_bmp_id: 0,
            event_count: 0,
            event_begin: ptr::null(),
            property_count: 0,
            property_begin: ptr::null(),
            get_interface: Some(mock_get_interface),
            element_count: 0,
            element_begin: ptr::null(),
        },
    ];
    static MOCK_LIB: LibInfo = LibInfo {
        lib_format_ver: 20_000_101,
        guid: c"00000000-0000-0000-0000-000000000042".as_ptr(),
        major_version: 1,
        minor_version: 0,
        build_number: 0,
        rq_sys_major_ver: 3,
        rq_sys_minor_ver: 0,
        rq_sys_krnl_lib_major_ver: 3,
        rq_sys_krnl_lib_minor_ver: 0,
        name: c"mock_zorder".as_ptr(),
        language: Lang::UTF8,
        explain: c"".as_ptr(),
        state: LibState::NONE,
        author: c"".as_ptr(),
        zip_code: c"".as_ptr(),
        address: c"".as_ptr(),
        photo: c"".as_ptr(),
        fax: c"".as_ptr(),
        email: c"".as_ptr(),
        home_page: c"".as_ptr(),
        other: c"".as_ptr(),
        data_type_count: MOCK_TYPES.len() as i32,
        data_type: MOCK_TYPES.as_ptr(),
        category_count: 0,
        category: ptr::null(),
        cmd_count: 0,
        begin_cmd_info: ptr::null(),
        cmds_func: ptr::null(),
        run_addin_fn: None,
        addin_fn_info: ptr::null(),
        notify: None,
        super_template: None,
        super_template_info: ptr::null(),
        lib_const_count: 0,
        lib_const: ptr::null(),
        depend_files: ptr::null(),
    };

    struct TestGuard {
        prev_forms: FormStore,
        prev_libs: Vec<usize>,
        main_hwnd: Handle,
    }
    impl Drop for TestGuard {
        fn drop(&mut self) {
            if !self.main_hwnd.is_null() && unsafe { w32::IsWindow(self.main_hwnd) != 0 } {
                unsafe { w32::DestroyWindow(self.main_hwnd) };
            }
            let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
            g.forms = core::mem::take(&mut self.prev_forms);
            g.libraries = core::mem::take(&mut self.prev_libs);
        }
    }

    let _lock = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
    *trace().lock().unwrap_or_else(|e| e.into_inner()) = Trace::default();

    let mut store = FormStore::default();
    store.load_archive(&archive, 0).unwrap();
    let (prev_forms, prev_libs) = {
        let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
        let pf = core::mem::replace(&mut g.forms, store);
        let pl = core::mem::replace(&mut g.libraries, vec![0, &MOCK_LIB as *const LibInfo as usize]);
        (pf, pl)
    };
    let mut guard = TestGuard {
        prev_forms,
        prev_libs,
        main_hwnd: ptr::null_mut(),
    };

    assert!(create_form_win(FORM_ID, 0, false, ptr::null_mut()));
    let main_hwnd = {
        let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
        let h = g.forms.find_form(FORM_ID).unwrap().main_hunit();
        ui_host::get_hwnd_of_cwnd_object(h)
    };
    assert!(!main_hwnd.is_null());
    guard.main_hwnd = main_hwnd;

    let t = trace().lock().unwrap_or_else(|e| e.into_inner());
    // 1. Creation order: depth-1 reverse (`ID_BOTTOM`, `ID_CONTAINER`, `ID_TOP`),
    //    then depth-2 reverse (`ID_CHILD_BOT`, `ID_CHILD_TOP`) directly inside `ID_CONTAINER`.
    assert_eq!(
        t.created_ids,
        vec![ID_BOTTOM, ID_CONTAINER, ID_TOP, ID_CHILD_BOT, ID_CHILD_TOP]
    );
    let cont_hwnd = *t.hwnd_by_id.get(&ID_CONTAINER).unwrap();
    assert_eq!(
        t.created_parents,
        vec![
            (ID_BOTTOM, main_hwnd as usize),
            (ID_CONTAINER, main_hwnd as usize),
            (ID_TOP, main_hwnd as usize),
            (ID_CHILD_BOT, cont_hwnd),
            (ID_CHILD_TOP, cont_hwnd),
        ]
    );
    // 2. Previously created unit handles were immediately visible via NotifySys during CreateUnit.
    assert!(t.saw_form_hwnd_in_first_create);
    assert!(t.saw_bottom_hunit_in_top_create);
    // 3. 0x806F and 0x8076 both arrive in descending `form.units` index order (`n - 1 .. 1`).
    assert_eq!(
        t.msg_806f_ids,
        vec![ID_BOTTOM, ID_CONTAINER, ID_CHILD_BOT, ID_CHILD_TOP, ID_TOP]
    );
    assert_eq!(
        t.msg_8076_ids,
        vec![ID_BOTTOM, ID_CONTAINER, ID_CHILD_BOT, ID_CHILD_TOP, ID_TOP]
    );
    // 4. Win32 Z-order was already restored front-to-back BEFORE 0x806F ran, and remains so.
    assert_eq!(
        t.zorder_at_806f_main.as_deref(),
        Some(&[ID_TOP, ID_CONTAINER, ID_BOTTOM][..])
    );
    assert_eq!(
        t.zorder_at_806f_container.as_deref(),
        Some(&[ID_CHILD_TOP, ID_CHILD_BOT][..])
    );
    let final_main_z = unsafe { child_zorder_ids(main_hwnd, &t.id_by_hwnd) };
    let final_cont_z = unsafe { child_zorder_ids(cont_hwnd as Handle, &t.id_by_hwnd) };
    assert_eq!(final_main_z, vec![ID_TOP, ID_CONTAINER, ID_BOTTOM]);
    assert_eq!(final_cont_z, vec![ID_CHILD_TOP, ID_CHILD_BOT]);
}

#[cfg(windows)]
#[test]
fn mouse_wheel_routes_to_hovered_vscrollbar_and_preserves_bubbling() {
    const FORM_ID: u32 = 0x5200_0092;
    const MAIN_ID: u32 = 0x0600_0001;
    const VSB_ID: u32 = 0x1601_0001;
    const EDIT_ID: u32 = 0x1601_0002;
    const OTHER_FORM_ID: u32 = 0x5200_0093;
    const OTHER_MAIN_ID: u32 = 0x0600_0002;

    static WHEEL_EVENTS: OnceLock<Mutex<Vec<(u32, u32, i32, i32)>>> = OnceLock::new();
    static CONSUME_ON_VSB: AtomicBool = AtomicBool::new(true);

    fn wheel_events() -> &'static Mutex<Vec<(u32, u32, i32, i32)>> {
        WHEEL_EVENTS.get_or_init(|| Mutex::new(Vec::new()))
    }

    unsafe extern "system" fn mock_wheel_notify(
        msg: NotifySys,
        p1: NotifyParam,
        _p2: NotifyParam,
    ) -> NotifyRet {
        if msg == NotifySys::NRS_EVENT_NOTIFY && p1 != 0 {
            let ev = &mut *(p1 as *mut EventNotify);
            if ev.event_index == -12 {
                wheel_events()
                    .lock()
                    .unwrap_or_else(|e| e.into_inner())
                    .push((ev.form_id, ev.unit_id, ev.event_index, ev.arg_value[0]));
                if ev.unit_id == VSB_ID && CONSUME_ON_VSB.load(Ordering::Acquire) {
                    ev.has_ret_val = 1;
                    ev.ret_val = 0;
                    return 1;
                }
            }
        }
        0
    }

    fn pack_point_lparam(pt: w32::POINT) -> isize {
        let low = (pt.x as i16) as u16 as u32;
        let high = (pt.y as i16) as u16 as u32;
        ((high << 16) | low) as i32 as isize
    }

    fn rect_center(rc: w32::RECT) -> w32::POINT {
        w32::POINT {
            x: (rc.left + rc.right) / 2,
            y: (rc.top + rc.bottom) / 2,
        }
    }

    unsafe fn create_builtin_unit(
        info: &LibDataTypeInfo,
        style: u32,
        parent: Handle,
        ctrl_id: u32,
        x: i32,
        y: i32,
        cx: i32,
        cy: i32,
        form_id: u32,
        unit_id: u32,
    ) -> (HUnit, Handle) {
        let get_if = info.get_interface.unwrap();
        let raw = get_if(InterfaceId::CREATE_UNIT).unwrap();
        let create_fn: PfnCreateUnit = core::mem::transmute(raw);
        let hunit = create_fn(
            ptr::null_mut(),
            0,
            style,
            parent,
            ctrl_id,
            ptr::null_mut(),
            x,
            y,
            cx,
            cy,
            form_id,
            unit_id,
            ptr::null_mut(),
            0,
        );
        assert_ne!(hunit, 0);
        let hwnd = ui_host::get_hwnd_of_cwnd_object(hunit);
        assert!(!hwnd.is_null() && w32::IsWindow(hwnd) != 0);
        (hunit, hwnd)
    }

    unsafe fn drain_pending_messages() {
        let mut msg = win_sys::Msg::default();
        let mut count = 0;
        while count < 64
            && win_sys::PeekMessageW(&mut msg, ptr::null_mut(), 0, 0, win_sys::PM_NOREMOVE) != 0
        {
            if msg.message == win_sys::WM_QUIT {
                break;
            }
            if !pump_one_message(&mut msg) {
                break;
            }
            count += 1;
        }
    }

    unsafe fn pump_until_wheel() {
        let mut msg = win_sys::Msg::default();
        for _ in 0..64 {
            assert!(pump_one_message(&mut msg));
            if msg.message == w32::WM_MOUSEWHEEL {
                return;
            }
        }
        panic!("expected posted WM_MOUSEWHEEL to be pumped");
    }

    struct WheelGuard {
        main_hwnd: Handle,
        other_hwnd: Handle,
        prev_notify: Option<edk::abi::PfnNotifySys>,
    }
    impl Drop for WheelGuard {
        fn drop(&mut self) {
            unsafe {
                let _ = w32::ReleaseCapture();
                if !self.other_hwnd.is_null() && w32::IsWindow(self.other_hwnd) != 0 {
                    w32::DestroyWindow(self.other_hwnd);
                }
                if !self.main_hwnd.is_null() && w32::IsWindow(self.main_hwnd) != 0 {
                    w32::DestroyWindow(self.main_hwnd);
                }
            }
            edk::host::set_notify_sys(self.prev_notify);
        }
    }

    let _lock = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
    let prev_notify = edk::host::get_notify_sys();
    edk::host::set_notify_sys(Some(mock_wheel_notify));
    wheel_events().lock().unwrap_or_else(|e| e.into_inner()).clear();
    CONSUME_ON_VSB.store(true, Ordering::Release);

    let (_, main_hwnd) = unsafe {
        create_builtin_unit(
            &crate::types::window::TYPE_INFO,
            0,
            ptr::null_mut(),
            0,
            40,
            40,
            320,
            220,
            FORM_ID,
            MAIN_ID,
        )
    };
    let (_, other_hwnd) = unsafe {
        create_builtin_unit(
            &crate::types::window::TYPE_INFO,
            0,
            ptr::null_mut(),
            0,
            400,
            40,
            160,
            160,
            OTHER_FORM_ID,
            OTHER_MAIN_ID,
        )
    };
    let _guard = WheelGuard {
        main_hwnd,
        other_hwnd,
        prev_notify,
    };

    let (_, vsb_hwnd) = unsafe {
        create_builtin_unit(
            &crate::types::v_scroll_bar::TYPE_INFO,
            w32::WS_VISIBLE,
            main_hwnd,
            101,
            200,
            16,
            28,
            140,
            FORM_ID,
            VSB_ID,
        )
    };
    let (_, edit_hwnd) = unsafe {
        create_builtin_unit(
            &crate::types::edit_box::TYPE_INFO,
            w32::WS_VISIBLE,
            main_hwnd,
            102,
            16,
            16,
            150,
            28,
            FORM_ID,
            EDIT_ID,
        )
    };

    unsafe {
        w32::SetWindowPos(
            main_hwnd,
            w32::HWND_TOPMOST,
            40,
            40,
            320,
            220,
            w32::SWP_NOACTIVATE | w32::SWP_SHOWWINDOW,
        );
        w32::SetWindowPos(
            other_hwnd,
            w32::HWND_TOPMOST,
            400,
            40,
            160,
            160,
            w32::SWP_NOACTIVATE | w32::SWP_SHOWWINDOW,
        );
        w32::ShowWindow(vsb_hwnd, w32::SW_SHOWNA);
        w32::ShowWindow(edit_hwnd, w32::SW_SHOWNA);
        w32::UpdateWindow(main_hwnd);
        w32::UpdateWindow(other_hwnd);
        drain_pending_messages();

        let mut vsb_rc = w32::RECT::default();
        let mut other_rc = w32::RECT::default();
        assert_ne!(w32::GetWindowRect(vsb_hwnd, &mut vsb_rc), 0);
        assert_ne!(w32::GetWindowRect(other_hwnd, &mut other_rc), 0);
        let vsb_pt = rect_center(vsb_rc);
        let other_pt = rect_center(other_rc);
        assert_eq!(w32::WindowFromPoint(vsb_pt), vsb_hwnd);
        assert_eq!(w32::WindowFromPoint(other_pt), other_hwnd);

        // 1. Direct helper checks: redirect to hovered VScrollBar from form or sibling edit.
        let mut msg = win_sys::Msg {
            hwnd: main_hwnd,
            message: w32::WM_MOUSEWHEEL,
            wparam: ((120i16 as u16) as usize) << 16,
            lparam: pack_point_lparam(vsb_pt),
            ..Default::default()
        };
        redirect_mouse_wheel_to_hovered(&mut msg);
        assert_eq!(msg.hwnd, vsb_hwnd);

        msg.hwnd = edit_hwnd;
        redirect_mouse_wheel_to_hovered(&mut msg);
        assert_eq!(msg.hwnd, vsb_hwnd);

        // 2. Non-wheel message must remain untouched.
        let mut non_wheel = win_sys::Msg {
            hwnd: edit_hwnd,
            message: w32::WM_MOUSEMOVE,
            wparam: 0,
            lparam: pack_point_lparam(vsb_pt),
            ..Default::default()
        };
        redirect_mouse_wheel_to_hovered(&mut non_wheel);
        assert_eq!(non_wheel.hwnd, edit_hwnd);

        // 3. Cursor over a different top-level window must NOT redirect.
        let mut cross_root = win_sys::Msg {
            hwnd: edit_hwnd,
            message: w32::WM_MOUSEWHEEL,
            wparam: ((120i16 as u16) as usize) << 16,
            lparam: pack_point_lparam(other_pt),
            ..Default::default()
        };
        redirect_mouse_wheel_to_hovered(&mut cross_root);
        assert_eq!(cross_root.hwnd, edit_hwnd);

        // 4. Disabled or hidden target must NOT redirect.
        w32::EnableWindow(vsb_hwnd, 0);
        let mut disabled_msg = win_sys::Msg {
            hwnd: main_hwnd,
            message: w32::WM_MOUSEWHEEL,
            wparam: ((120i16 as u16) as usize) << 16,
            lparam: pack_point_lparam(vsb_pt),
            ..Default::default()
        };
        redirect_mouse_wheel_to_hovered(&mut disabled_msg);
        assert_eq!(disabled_msg.hwnd, main_hwnd);
        w32::EnableWindow(vsb_hwnd, 1);

        w32::ShowWindow(vsb_hwnd, w32::SW_HIDE);
        let mut hidden_msg = win_sys::Msg {
            hwnd: main_hwnd,
            message: w32::WM_MOUSEWHEEL,
            wparam: ((120i16 as u16) as usize) << 16,
            lparam: pack_point_lparam(vsb_pt),
            ..Default::default()
        };
        redirect_mouse_wheel_to_hovered(&mut hidden_msg);
        assert_eq!(hidden_msg.hwnd, main_hwnd);
        w32::ShowWindow(vsb_hwnd, w32::SW_SHOWNA);

        // 5. Active mouse capture must NOT redirect.
        let _ = w32::SetCapture(edit_hwnd);
        if w32::GetCapture() == edit_hwnd {
            let mut captured_msg = win_sys::Msg {
                hwnd: edit_hwnd,
                message: w32::WM_MOUSEWHEEL,
                wparam: ((120i16 as u16) as usize) << 16,
                lparam: pack_point_lparam(vsb_pt),
                ..Default::default()
            };
            redirect_mouse_wheel_to_hovered(&mut captured_msg);
            assert_eq!(captured_msg.hwnd, edit_hwnd);
            let _ = w32::ReleaseCapture();
        }

        // 6. End-to-end pump_one_message: wheel posted to form reaches hovered VScrollBar.
        wheel_events().lock().unwrap_or_else(|e| e.into_inner()).clear();
        CONSUME_ON_VSB.store(true, Ordering::Release);
        assert_ne!(
            w32::PostMessageW(
                main_hwnd,
                w32::WM_MOUSEWHEEL,
                ((120i16 as u16) as usize) << 16,
                pack_point_lparam(vsb_pt),
            ),
            0
        );
        pump_until_wheel();
        assert_eq!(
            *wheel_events().lock().unwrap_or_else(|e| e.into_inner()),
            vec![(FORM_ID, VSB_ID, -12, 1)]
        );

        // 7. End-to-end pump_one_message: wheel posted to sibling EditBox reaches hovered VScrollBar.
        wheel_events().lock().unwrap_or_else(|e| e.into_inner()).clear();
        assert_ne!(
            w32::PostMessageW(
                edit_hwnd,
                w32::WM_MOUSEWHEEL,
                ((-120i16) as u16 as usize) << 16,
                pack_point_lparam(vsb_pt),
            ),
            0
        );
        pump_until_wheel();
        assert_eq!(
            *wheel_events().lock().unwrap_or_else(|e| e.into_inner()),
            vec![(FORM_ID, VSB_ID, -12, -1)]
        );

        // 8. Bubbling: when hovered VScrollBar does not consume -12, DefWindowProc bubbles to form.
        wheel_events().lock().unwrap_or_else(|e| e.into_inner()).clear();
        CONSUME_ON_VSB.store(false, Ordering::Release);
        assert_ne!(
            w32::PostMessageW(
                edit_hwnd,
                w32::WM_MOUSEWHEEL,
                ((240i16 as u16) as usize) << 16,
                pack_point_lparam(vsb_pt),
            ),
            0
        );
        pump_until_wheel();
        assert_eq!(
            *wheel_events().lock().unwrap_or_else(|e| e.into_inner()),
            vec![(FORM_ID, VSB_ID, -12, 2), (FORM_ID, MAIN_ID, -12, 2)]
        );
    }
}
