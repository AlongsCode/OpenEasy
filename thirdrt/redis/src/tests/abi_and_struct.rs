//! `@异步` + `@可错误` command ABI tests and ReflectStructDesc v2 `@Redis前缀` tests.

use core::ffi::{c_char, c_void, CStr};
use core::mem::{offset_of, size_of};
use core::ptr;
use std::ffi::CString;

use edk::abi::*;

use crate::mock_server::MockRedisServer;
use crate::{client, commands, struct_codec};

use super::mock_host::{
    init_mock_host, make_i32_arg, make_i64_arg, make_ptr_arg, make_text_arg, take_ret_text,
    wait_task,
};

// ========================================================================
// Test 6: `@异步` + `@可错误` Commands via Raw EDK ABI
// ========================================================================

#[test]
fn async_fallible_commands_via_edk_abi() {
    init_mock_host();
    let srv = MockRedisServer::start(None, None);

    let mut cli_obj_slot: *mut c_void = ptr::null_mut();
    let mut cli_slot_ptr: *mut c_void = (&mut cli_obj_slot as *mut *mut c_void) as *mut c_void;
    let mut self_arg = MDataInf::zeroed();
    self_arg.dt_data_type = DT_IS_VAR | local_type(0);
    self_arg.value.pp_compound_data = &mut cli_slot_ptr as *mut *mut c_void;

    let mut ret = MDataInf::zeroed();
    unsafe {
        // Ctor (slot 0)
        (commands::COMMANDS[0].func)(&mut ret, 1, &mut self_arg);
        assert!(!cli_obj_slot.is_null());

        // 异步连接 (slot 4)
        let url_cs = CString::new(srv.url()).unwrap();
        let mut conn_args = [self_arg, make_text_arg(&url_cs), make_i32_arg(4), make_i32_arg(3000)];
        (commands::COMMANDS[4].func)(&mut ret, conn_args.len() as i32, conn_args.as_mut_ptr());
        let tid_conn = ret.value.int64_val;
        assert!(tid_conn > 0);
        let (ok_b, _, _, ec, _) = wait_task(tid_conn);
        assert_eq!(ok_b, Some(true));
        assert_eq!(ec, 0);

        // 异步置文本 (slot 11)
        let k_cs = CString::new("async:k").unwrap();
        let v_cs = CString::new("async:你好").unwrap();
        let mut set_args = [self_arg, make_text_arg(&k_cs), make_text_arg(&v_cs), make_i64_arg(60)];
        (commands::COMMANDS[11].func)(&mut ret, set_args.len() as i32, set_args.as_mut_ptr());
        let tid_set = ret.value.int64_val;
        let (ok_s, _, _, ec, _) = wait_task(tid_set);
        assert_eq!(ok_s, Some(true));
        assert_eq!(ec, 0);

        // 异步取文本 (slot 13)
        let mut get_args = [self_arg, make_text_arg(&k_cs)];
        (commands::COMMANDS[13].func)(&mut ret, get_args.len() as i32, get_args.as_mut_ptr());
        let tid_get = ret.value.int64_val;
        let (_, txt, _, ec, _) = wait_task(tid_get);
        assert_eq!(txt.as_deref(), Some("async:你好"));
        assert_eq!(ec, 0);

        // 异步执行JSON (slot 52) - success & error path
        let j_cs = CString::new(r#"["INCRBY","async:cnt",21]"#).unwrap();
        let mut exec_args = [self_arg, make_text_arg(&j_cs)];
        (commands::COMMANDS[52].func)(&mut ret, exec_args.len() as i32, exec_args.as_mut_ptr());
        let (_, jres, _, ec, _) = wait_task(ret.value.int64_val);
        assert_eq!(jres.as_deref(), Some("21"));
        assert_eq!(ec, 0);

        let bad_cs = CString::new("not-json").unwrap();
        let mut bad_args = [self_arg, make_text_arg(&bad_cs)];
        (commands::COMMANDS[52].func)(&mut ret, bad_args.len() as i32, bad_args.as_mut_ptr());
        let (_, _, _, ec, emsg) = wait_task(ret.value.int64_val);
        assert_ne!(ec, 0);
        assert!(emsg.unwrap_or_default().contains("JSON"));

        // 异步发布 (slot 45)
        let ch_cs = CString::new("ch:async").unwrap();
        let msg_cs = CString::new("ping").unwrap();
        let mut pub_args = [self_arg, make_text_arg(&ch_cs), make_text_arg(&msg_cs)];
        (commands::COMMANDS[45].func)(&mut ret, pub_args.len() as i32, pub_args.as_mut_ptr());
        let (_, _, n_recv, ec, _) = wait_task(ret.value.int64_val);
        assert_eq!(n_recv, Some(0));
        assert_eq!(ec, 0);

        // Dtor (slot 1)
        (commands::COMMANDS[1].func)(&mut ret, 1, &mut self_arg);
        assert!(cli_obj_slot.is_null());
    }
}

// ========================================================================
// Test 7: `置结构` <-> `取到结构` with Real ReflectStructDesc v2 & `@Redis前缀`
// ========================================================================

#[repr(C, packed)]
struct TestProfile {
    city: *mut c_char,
    zip: i32,
}

#[repr(C, packed)]
struct TestUser {
    id: i64,
    name: *mut c_char,
    secret: *mut c_char,
    empty_note: *mut c_char,
    level_byte: u32, // promoted 4-byte slot matching easycl
    score: f64,
    active: Bool,
    avatar: *mut u8,
    profile: *mut TestProfile,
    scores: *mut u8,
}

unsafe extern "C" fn profile_new(slot: *mut *mut c_void) {
    let p = edk::host::alloc(size_of::<TestProfile>()) as *mut TestProfile;
    ptr::write_bytes(p as *mut u8, 0, size_of::<TestProfile>());
    *slot = p as *mut c_void;
}

unsafe extern "C" fn profile_release(slot: *mut *mut c_void) {
    let p = *slot as *mut TestProfile;
    if !p.is_null() {
        let c = ptr::read_unaligned(ptr::addr_of!((*p).city));
        if !c.is_null() {
            edk::host::free(c as *mut c_void);
        }
        edk::host::free(p as *mut c_void);
        *slot = ptr::null_mut();
    }
}

#[test]
fn struct_direct_storage_with_reflect_v2_and_redis_prefix() {
    init_mock_host();
    let srv = MockRedisServer::start(None, None);

    let profile_fields = [
        ReflectFieldDesc {
            name_utf8: c"城市".as_ptr(),
            json_name_utf8: c"city".as_ptr(),
            sub_desc: ptr::null(),
            offset: offset_of!(TestProfile, city) as u32,
            elem_size: size_of::<*mut c_char>() as u32,
            flags: 0,
            type_kind: reflect_type::TEXT,
            array_dims: 0,
            reserved: 0,
            attrs: ptr::null(),
            attr_count: 0,
            reserved2: 0,
        },
        ReflectFieldDesc {
            name_utf8: c"邮编".as_ptr(),
            json_name_utf8: c"zip".as_ptr(),
            sub_desc: ptr::null(),
            offset: offset_of!(TestProfile, zip) as u32,
            elem_size: 4,
            flags: 0,
            type_kind: reflect_type::INT,
            array_dims: 0,
            reserved: 0,
            attrs: ptr::null(),
            attr_count: 0,
            reserved2: 0,
        },
    ];
    let profile_desc = ReflectStructDesc {
        name_utf8: c"档案".as_ptr(),
        fields: profile_fields.as_ptr(),
        new_fn: Some(profile_new),
        release_fn: Some(profile_release),
        abi_version: REFLECT_ABI_VERSION,
        struct_size: size_of::<ReflectStructDesc>() as u32,
        type_id: 0x4100_0010,
        byte_size: size_of::<TestProfile>() as u32,
        field_count: profile_fields.len() as u32,
        flags: 0,
        attrs: ptr::null(),
        attr_count: 0,
        field_size: size_of::<ReflectFieldDesc>() as u32,
    };

    let user_attrs = [ReflectAttrKv {
        name_utf8: c"Redis前缀".as_ptr(),
        value_utf8: c"\"user:\"".as_ptr(),
    }];
    let user_fields = [
        ReflectFieldDesc {
            name_utf8: c"编号".as_ptr(),
            json_name_utf8: c"id".as_ptr(),
            sub_desc: ptr::null(),
            offset: offset_of!(TestUser, id) as u32,
            elem_size: 8,
            flags: reflect_field_flag::REQUIRED,
            type_kind: reflect_type::INT64,
            array_dims: 0,
            reserved: 0,
            attrs: ptr::null(),
            attr_count: 0,
            reserved2: 0,
        },
        ReflectFieldDesc {
            name_utf8: c"姓名".as_ptr(),
            json_name_utf8: c"name".as_ptr(),
            sub_desc: ptr::null(),
            offset: offset_of!(TestUser, name) as u32,
            elem_size: size_of::<*mut c_char>() as u32,
            flags: 0,
            type_kind: reflect_type::TEXT,
            array_dims: 0,
            reserved: 0,
            attrs: ptr::null(),
            attr_count: 0,
            reserved2: 0,
        },
        ReflectFieldDesc {
            name_utf8: c"密钥".as_ptr(),
            json_name_utf8: c"secret".as_ptr(),
            sub_desc: ptr::null(),
            offset: offset_of!(TestUser, secret) as u32,
            elem_size: size_of::<*mut c_char>() as u32,
            flags: reflect_field_flag::IGNORE_JSON,
            type_kind: reflect_type::TEXT,
            array_dims: 0,
            reserved: 0,
            attrs: ptr::null(),
            attr_count: 0,
            reserved2: 0,
        },
        ReflectFieldDesc {
            name_utf8: c"备注".as_ptr(),
            json_name_utf8: c"note".as_ptr(),
            sub_desc: ptr::null(),
            offset: offset_of!(TestUser, empty_note) as u32,
            elem_size: size_of::<*mut c_char>() as u32,
            flags: reflect_field_flag::OMIT_EMPTY,
            type_kind: reflect_type::TEXT,
            array_dims: 0,
            reserved: 0,
            attrs: ptr::null(),
            attr_count: 0,
            reserved2: 0,
        },
        ReflectFieldDesc {
            name_utf8: c"等级".as_ptr(),
            json_name_utf8: c"level".as_ptr(),
            sub_desc: ptr::null(),
            offset: offset_of!(TestUser, level_byte) as u32,
            elem_size: 4,
            flags: 0,
            type_kind: reflect_type::BYTE,
            array_dims: 0,
            reserved: 0,
            attrs: ptr::null(),
            attr_count: 0,
            reserved2: 0,
        },
        ReflectFieldDesc {
            name_utf8: c"分数".as_ptr(),
            json_name_utf8: c"score".as_ptr(),
            sub_desc: ptr::null(),
            offset: offset_of!(TestUser, score) as u32,
            elem_size: 8,
            flags: 0,
            type_kind: reflect_type::DOUBLE,
            array_dims: 0,
            reserved: 0,
            attrs: ptr::null(),
            attr_count: 0,
            reserved2: 0,
        },
        ReflectFieldDesc {
            name_utf8: c"启用".as_ptr(),
            json_name_utf8: c"active".as_ptr(),
            sub_desc: ptr::null(),
            offset: offset_of!(TestUser, active) as u32,
            elem_size: 4,
            flags: 0,
            type_kind: reflect_type::BOOL,
            array_dims: 0,
            reserved: 0,
            attrs: ptr::null(),
            attr_count: 0,
            reserved2: 0,
        },
        ReflectFieldDesc {
            name_utf8: c"头像".as_ptr(),
            json_name_utf8: c"avatar".as_ptr(),
            sub_desc: ptr::null(),
            offset: offset_of!(TestUser, avatar) as u32,
            elem_size: size_of::<*mut u8>() as u32,
            flags: 0,
            type_kind: reflect_type::BIN,
            array_dims: 0,
            reserved: 0,
            attrs: ptr::null(),
            attr_count: 0,
            reserved2: 0,
        },
        ReflectFieldDesc {
            name_utf8: c"档案".as_ptr(),
            json_name_utf8: c"profile".as_ptr(),
            sub_desc: &profile_desc,
            offset: offset_of!(TestUser, profile) as u32,
            elem_size: size_of::<*mut c_void>() as u32,
            flags: 0,
            type_kind: reflect_type::STRUCT,
            array_dims: 0,
            reserved: 0,
            attrs: ptr::null(),
            attr_count: 0,
            reserved2: 0,
        },
        ReflectFieldDesc {
            name_utf8: c"成绩".as_ptr(),
            json_name_utf8: c"scores".as_ptr(),
            sub_desc: ptr::null(),
            offset: offset_of!(TestUser, scores) as u32,
            elem_size: 4,
            flags: reflect_field_flag::IS_ARRAY,
            type_kind: reflect_type::INT,
            array_dims: 1,
            reserved: 0,
            attrs: ptr::null(),
            attr_count: 0,
            reserved2: 0,
        },
    ];
    let user_desc = ReflectStructDesc {
        name_utf8: c"用户".as_ptr(),
        fields: user_fields.as_ptr(),
        new_fn: None,
        release_fn: None,
        abi_version: REFLECT_ABI_VERSION,
        struct_size: size_of::<ReflectStructDesc>() as u32,
        type_id: 0x4100_0011,
        byte_size: size_of::<TestUser>() as u32,
        field_count: user_fields.len() as u32,
        flags: 0,
        attrs: user_attrs.as_ptr(),
        attr_count: user_attrs.len() as u32,
        field_size: size_of::<ReflectFieldDesc>() as u32,
    };

    // Construct source struct
    let mut src_profile = TestProfile {
        city: edk::host::clone_text("大连"),
        zip: 116001,
    };
    let src_scores = edk::host::clone_array(&[95i32, 88, 100]) as *mut u8;
    let mut src_user = TestUser {
        id: 42,
        name: edk::host::clone_text("张三"),
        secret: edk::host::clone_text("do-not-store"),
        empty_note: ptr::null_mut(),
        level_byte: 7,
        score: 98.5,
        active: 1,
        avatar: edk::host::clone_bin(&[0xDE, 0xAD, 0xBE, 0xEF]),
        profile: &mut src_profile,
        scores: src_scores,
    };

    // Create Redis客户端 via ABI
    let mut cli_obj_slot: *mut c_void = ptr::null_mut();
    let mut cli_slot_ptr: *mut c_void = (&mut cli_obj_slot as *mut *mut c_void) as *mut c_void;
    let mut self_arg = MDataInf::zeroed();
    self_arg.dt_data_type = DT_IS_VAR | local_type(0);
    self_arg.value.pp_compound_data = &mut cli_slot_ptr as *mut *mut c_void;
    let mut ret = MDataInf::zeroed();

    unsafe {
        (commands::COMMANDS[0].func)(&mut ret, 1, &mut self_arg);
        let url_cs = CString::new(srv.url()).unwrap();
        let mut cargs = [self_arg, make_text_arg(&url_cs)];
        (commands::COMMANDS[3].func)(&mut ret, 2, cargs.as_mut_ptr());
        assert_eq!({ ret.value.bool_val }, 1);

        // Call 置结构 (slot 49) with key "42" -> auto-prefixed to "user:42"!
        let sarg_in = ReflectStructArg {
            desc: &user_desc,
            data: (&mut src_user as *mut TestUser) as *mut c_void,
            abi_version: REFLECT_ABI_VERSION,
            struct_size: size_of::<ReflectStructArg>() as u32,
            type_id: user_desc.type_id,
            flags: reflect_struct_arg_flag::NONE,
        };
        let k42 = CString::new("42").unwrap();
        let mut set_args = [
            self_arg,
            make_text_arg(&k42),
            make_ptr_arg(&sarg_in as *const ReflectStructArg as usize),
            make_i64_arg(120),
        ];
        (commands::COMMANDS[49].func)(&mut ret, set_args.len() as i32, set_args.as_mut_ptr());
        assert_eq!({ ret.value.bool_val }, 1);

        // Verify raw Redis key "user:42" holds compact JSON without ignored/omitted fields
        let full_k = CString::new("user:42").unwrap();
        let mut get_args = [self_arg, make_text_arg(&full_k)];
        (commands::COMMANDS[12].func)(&mut ret, 2, get_args.as_mut_ptr());
        let stored_json = take_ret_text(&ret);
        let parsed: serde_json::Value = serde_json::from_str(&stored_json).unwrap();
        assert_eq!(parsed["id"], 42);
        assert_eq!(parsed["name"], "张三");
        assert!(parsed.get("secret").is_none(), "IGNORE_JSON must be skipped");
        assert!(parsed.get("note").is_none(), "OMIT_EMPTY empty string must be skipped");
        assert_eq!(parsed["level"], 7);
        assert_eq!(parsed["profile"]["city"], "大连");
        assert_eq!(parsed["scores"], serde_json::json!([95, 88, 100]));

        // Call 取到结构 (slot 50) using "user:42" (verifying no double prefix!)
        let mut dst_user = TestUser {
            id: 0,
            name: ptr::null_mut(),
            secret: ptr::null_mut(),
            empty_note: ptr::null_mut(),
            level_byte: 0,
            score: 0.0,
            active: 0,
            avatar: ptr::null_mut(),
            profile: ptr::null_mut(),
            scores: ptr::null_mut(),
        };
        let mut dst_slot: *mut c_void = (&mut dst_user as *mut TestUser) as *mut c_void;
        let sarg_out = ReflectStructArg {
            desc: &user_desc,
            data: (&mut dst_slot as *mut *mut c_void) as *mut c_void,
            abi_version: REFLECT_ABI_VERSION,
            struct_size: size_of::<ReflectStructArg>() as u32,
            type_id: user_desc.type_id,
            flags: reflect_struct_arg_flag::BY_REF,
        };
        let mut load_args = [
            self_arg,
            make_text_arg(&full_k),
            make_ptr_arg(&sarg_out as *const ReflectStructArg as usize),
        ];
        (commands::COMMANDS[50].func)(&mut ret, load_args.len() as i32, load_args.as_mut_ptr());
        assert_eq!({ ret.value.bool_val }, 1);

        assert_eq!({ dst_user.id }, 42);
        let dst_name = dst_user.name;
        assert_eq!(CStr::from_ptr(dst_name).to_str().unwrap(), "张三");
        assert_eq!({ dst_user.level_byte } & 0xFF, 7);
        assert!(({ dst_user.score } - 98.5).abs() < 1e-9);
        assert_eq!({ dst_user.active }, 1);
        let dst_avatar = dst_user.avatar;
        assert_eq!(edk::marshal::bin_to_slice(dst_avatar), &[0xDE, 0xAD, 0xBE, 0xEF]);
        let dst_prof = dst_user.profile;
        assert!(!dst_prof.is_null());
        let dst_city = (*dst_prof).city;
        assert_eq!(CStr::from_ptr(dst_city).to_str().unwrap(), "大连");
        assert_eq!({ (*dst_prof).zip }, 116001);
        let dst_scores = dst_user.scores;
        assert!(!dst_scores.is_null());
        assert_eq!(ptr::read_unaligned(dst_scores.add(4) as *const i32), 3);
        assert_eq!(ptr::read_unaligned(dst_scores.add(8) as *const i32), 95);
        assert_eq!(ptr::read_unaligned(dst_scores.add(12) as *const i32), 88);
        assert_eq!(ptr::read_unaligned(dst_scores.add(16) as *const i32), 100);

        // Cleanup allocations
        edk::host::free({ src_user.name } as *mut c_void);
        edk::host::free({ src_user.secret } as *mut c_void);
        edk::host::free({ src_user.avatar } as *mut c_void);
        edk::host::free({ src_profile.city } as *mut c_void);
        edk::host::free({ src_user.scores } as *mut c_void);
        edk::host::free({ dst_user.name } as *mut c_void);
        edk::host::free({ dst_user.avatar } as *mut c_void);
        let mut prof_slot = dst_prof as *mut c_void;
        profile_release(&mut prof_slot);
        edk::host::free(dst_scores as *mut c_void);

        (commands::COMMANDS[1].func)(&mut ret, 1, &mut self_arg);
    }
}


// ========================================================================
// Test 10: `@Redis前缀` Prefix Rules & Missing Key Deserialization
// ========================================================================

#[test]
fn struct_prefix_edge_cases_and_missing_key() {
    assert_eq!(struct_codec::resolve_key_with_prefix("42", Some("user:")), "user:42");
    assert_eq!(struct_codec::resolve_key_with_prefix("user:42", Some("user:")), "user:42");
    assert_eq!(struct_codec::resolve_key_with_prefix("42", Some("session")), "session:42");
    assert_eq!(struct_codec::resolve_key_with_prefix("session:42", Some("session")), "session:42");
    assert_eq!(struct_codec::resolve_key_with_prefix("sessions:42", Some("session")), "session:sessions:42");
    assert_eq!(struct_codec::resolve_key_with_prefix("raw_key", None), "raw_key");

    // Missing key returns false and records descriptive error
    init_mock_host();
    let srv = MockRedisServer::start(None, None);
    let cli = client::RedisClientInner::new();
    assert!(cli.connect_sync(&srv.url(), Some(2), Some(3000)));
    let desc = ReflectStructDesc {
        name_utf8: c"空结构".as_ptr(),
        fields: ptr::null(),
        new_fn: None,
        release_fn: None,
        abi_version: REFLECT_ABI_VERSION,
        struct_size: size_of::<ReflectStructDesc>() as u32,
        type_id: 0x4100_0099,
        byte_size: 4,
        field_count: 0,
        flags: 0,
        attrs: ptr::null(),
        attr_count: 0,
        field_size: size_of::<ReflectFieldDesc>() as u32,
    };
    let mut dummy: i32 = 0;
    let mut slot: *mut c_void = (&mut dummy as *mut i32) as *mut c_void;
    let sarg = ReflectStructArg {
        desc: &desc,
        data: (&mut slot as *mut *mut c_void) as *mut c_void,
        abi_version: REFLECT_ABI_VERSION,
        struct_size: size_of::<ReflectStructArg>() as u32,
        type_id: desc.type_id,
        flags: reflect_struct_arg_flag::BY_REF,
    };
    let parsed = unsafe { edk::reflect::StructArgRef::from_ptr(&sarg) }.unwrap();
    assert!(!unsafe { cli.get_struct("nonexistent:key", parsed) });
    assert!(cli.last_error().contains("nonexistent:key"));
}
