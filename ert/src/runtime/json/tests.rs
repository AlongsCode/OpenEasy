use super::*;

unsafe extern "C" fn collect_str(data: *const c_char, size: usize, ctx: *mut c_void) {
    if !ctx.is_null() && !data.is_null() && size > 0 {
        let out = &mut *(ctx as *mut String);
        let bytes = slice::from_raw_parts(data as *const u8, size);
        out.push_str(&String::from_utf8_lossy(bytes));
    }
}

unsafe fn vtable_stringify(vt: &JsonVTable, h: *const JsonHandle, indent: i32) -> String {
    let mut s = String::new();
    (vt.stringify)(h, indent, Some(collect_str), &mut s as *mut String as *mut c_void);
    s
}

#[test]
fn yyjson_preserves_order_numbers_indentation_and_parse_transactions() {
    let src = br#"{"a":1,"b":{"\u0000":"\n\u001f"},"a":2,"n":[1.0,-0.0,-0,18446744073709551615]}"#;
    let expected = r#"{"a":2,"b":{"\u0000":"\n\u001f"},"n":[1,-0,0,18446744073709551615]}"#;
    unsafe {
        let vt = vtable();
        let mut h = ptr::null_mut();
        assert_eq!((vt.parse)(&mut h, src.as_ptr().cast(), src.len(), None, ptr::null_mut()), 1);
        assert_eq!(vtable_stringify(vt, h, 0), expected);
        for indent in [1, 2, 3, 4, 8, 16, 20] {
            let pretty = vtable_stringify(vt, h, indent);
            let unit = " ".repeat(indent.min(16) as usize);
            assert!(pretty.contains(&format!("\n{unit}{unit}\"\\u0000\": \"\\n\\u001f\"")));
            assert!(pretty.ends_with(&format!("\n{unit}]\n}}")));
        }
        let orig = h;
        for invalid in [&b"\"\xff\""[..], br#""\uD800""#, b"[1,]", b"1e999", b"{} false"] {
            let mut err = String::new();
            assert_eq!((vt.parse)(&mut h, invalid.as_ptr().cast(), invalid.len(),
                Some(collect_str), (&mut err as *mut String).cast()), 0);
            assert!(!err.is_empty());
            assert_eq!(err, last_error());
            assert_eq!(h, orig);
            assert_eq!(vtable_stringify(vt, h, 0), expected);
        }
        let deep = "[".repeat(512) + "0" + &"]".repeat(512);
        assert_eq!((vt.parse)(&mut h, deep.as_ptr().cast(), deep.len(), None, ptr::null_mut()), 1);
        assert!(last_error().is_empty());
        assert_eq!(vtable_stringify(vt, h, 0), deep);
        (vt.release)(h);
    }
}

#[test]
fn vtable_parse_cow_path_and_depth_limit() {
    let vt = vtable();
    assert_eq!(vt.abi_version, JSON_ABI_VERSION);
    assert_eq!(vt.struct_size as usize, size_of::<JsonVTable>());

    unsafe {
        let mut h: *mut JsonHandle = ptr::null_mut();
        let sample = "\u{FEFF}{\"name\":\"张三\\uD83D\\uDE00\",\"big\":9007199254740993,\"u64\":18446744073709551615,\"pi\":3.14159,\"ok\":true,\"nil\":null,\"arr\":[10,20]}";
        let mut err = String::new();
        assert_eq!(
            (vt.parse)(
                &mut h,
                sample.as_ptr() as *const c_char,
                sample.len(),
                Some(collect_str),
                &mut err as *mut String as *mut c_void
            ),
            1
        );
        assert!(err.is_empty());
        assert_eq!((vt.kind)(h), JsonKind::OBJECT);
        assert_eq!((vt.size)(h), 7);

        // Exact insertion order
        let mut k0 = String::new();
        assert_eq!(
            (vt.obj_key_at)(h, 0, Some(collect_str), &mut k0 as *mut String as *mut c_void),
            1
        );
        assert_eq!(k0, "name");

        // Emoji surrogate decoded
        let name_h = (vt.obj_get)(h, b"name".as_ptr() as *const c_char, 4);
        let mut name_s = String::new();
        assert_eq!(
            (vt.get_string)(name_h, Some(collect_str), &mut name_s as *mut String as *mut c_void),
            1
        );
        assert_eq!(name_s, "张三😀");

        // 64-bit integer precision
        let big_h = (vt.obj_get)(h, b"big".as_ptr() as *const c_char, 3);
        let mut big_v = 0i64;
        assert_eq!((vt.get_i64)(big_h, &mut big_v), 1);
        assert_eq!(big_v, 9_007_199_254_740_993i64);

        let u64_h = (vt.obj_get)(h, b"u64".as_ptr() as *const c_char, 3);
        let mut u64_v = 0u64;
        assert_eq!((vt.get_u64)(u64_h, &mut u64_v), 1);
        assert_eq!(u64_v, u64::MAX);

        // COW retain + path_set isolation
        let mut h2 = (vt.retain)(h);
        assert_eq!(h, h2);
        let mut v_new: *mut JsonHandle = ptr::null_mut();
        (vt.set_string)(&mut v_new, b"Bob".as_ptr() as *const c_char, 3);
        assert_eq!(
            (vt.path_set)(&mut h2, b"user.roles[2].title".as_ptr() as *const c_char, 19, v_new),
            1
        );
        assert_ne!(h, h2);
        assert_eq!((vt.equals)(h, h2), 0);
        assert!((vt.path_get)(h, b"user.roles[-1].title".as_ptr() as *const c_char, 20).is_null());
        let found = (vt.path_get)(h2, b"user.roles[-1].title".as_ptr() as *const c_char, 20);
        assert!(!found.is_null());
        assert_eq!(vtable_stringify(vt, found, 0), "\"Bob\"");

        // Self-assignment COW safety
        assert_eq!((vt.obj_set)(&mut h2, b"self".as_ptr() as *const c_char, 4, h2), 1);

        // Deep clone + equality
        let h3 = (vt.deep_clone)(h);
        assert_ne!(h, h3);
        assert_eq!((vt.equals)(h, h3), 1);

        // Bytes base64 roundtrip
        let mut hb: *mut JsonHandle = ptr::null_mut();
        (vt.set_bytes)(&mut hb, b"hi!".as_ptr(), 3);
        assert_eq!(vtable_stringify(vt, hb, 0), "\"aGkh\"");

        // Nesting depth limit (513 levels must fail cleanly without stack overflow)
        let mut deep = "[".repeat(513);
        deep.push_str(&"]".repeat(513));
        let mut deep_err = String::new();
        let mut h_deep: *mut JsonHandle = ptr::null_mut();
        assert_eq!(
            (vt.parse)(
                &mut h_deep,
                deep.as_ptr() as *const c_char,
                deep.len(),
                Some(collect_str),
                &mut deep_err as *mut String as *mut c_void
            ),
            0
        );
        assert!(deep_err.contains("512"));

        (vt.release)(v_new);
        (vt.release)(hb);
        (vt.release)(h3);
        (vt.release)(h2);
        (vt.release)(h);
    }
}
