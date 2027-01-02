use super::*;
use crate::runtime::json::{abi_impl, serialize};
use core::mem::offset_of;

#[repr(C, packed)]
struct TestAddr {
    city: *mut c_char,
    zip: i32,
}

#[repr(C, packed)]
struct TestUser {
    name: *mut c_char,
    secret: *mut c_char,
    nick: *mut c_char,
    age: i32,
    level_byte: u32, // promoted 4-byte i32 slot in packed struct!
    active: Bool,
    addr: *mut TestAddr,
    scores: *mut u8,
}

unsafe extern "C" fn test_addr_new(slot: *mut *mut c_void) {
    let p = edk::host::alloc(size_of::<TestAddr>()) as *mut TestAddr;
    ptr::write_bytes(p as *mut u8, 0, size_of::<TestAddr>());
    *slot = p as *mut c_void;
}

unsafe extern "C" fn test_addr_release(slot: *mut *mut c_void) {
    let p = *slot as *mut TestAddr;
    if !p.is_null() {
        let city = ptr::read_unaligned(ptr::addr_of!((*p).city));
        if !city.is_null() {
            edk::host::free(city as *mut c_void);
        }
        edk::host::free(p as *mut c_void);
        *slot = ptr::null_mut();
    }
}

#[test]
fn struct_json_roundtrip_with_attrs_and_nested_and_array() {
    let _lock = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
    extern "C" {
        fn malloc(size: usize) -> *mut c_void;
        fn free(p: *mut c_void);
    }
    unsafe extern "system" fn mock_alloc_notify(
        msg: edk::abi::NotifySys,
        p1: edk::abi::NotifyParam,
        _p2: edk::abi::NotifyParam,
    ) -> edk::abi::NotifyRet {
        if msg == edk::abi::NotifySys::NRS_MALLOC {
            return malloc(p1.max(1)) as usize;
        }
        if msg == edk::abi::NotifySys::NRS_MFREE {
            if p1 != 0 {
                free(p1 as *mut c_void);
            }
            return 0;
        }
        0
    }
    let prev_notify = edk::host::get_notify_sys();
    edk::host::set_notify_sys(Some(mock_alloc_notify));
    let addr_fields = [
        ReflectFieldDesc {
            name_utf8: c"城市".as_ptr(),
            json_name_utf8: c"city".as_ptr(),
            sub_desc: ptr::null(),
            offset: offset_of!(TestAddr, city) as u32,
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
            offset: offset_of!(TestAddr, zip) as u32,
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
    let addr_desc = ReflectStructDesc {
        name_utf8: c"地址".as_ptr(),
        fields: addr_fields.as_ptr(),
        new_fn: Some(test_addr_new),
        release_fn: Some(test_addr_release),
        abi_version: REFLECT_ABI_VERSION,
        struct_size: size_of::<ReflectStructDesc>() as u32,
        type_id: 0x4100_0002,
        byte_size: size_of::<TestAddr>() as u32,
        field_count: addr_fields.len() as u32,
        flags: 0,
        attrs: ptr::null(),
        attr_count: 0,
        field_size: size_of::<ReflectFieldDesc>() as u32,
    };
    let user_fields = [
        ReflectFieldDesc {
            name_utf8: c"姓名".as_ptr(),
            json_name_utf8: c"user_name".as_ptr(),
            sub_desc: ptr::null(),
            offset: offset_of!(TestUser, name) as u32,
            elem_size: size_of::<*mut c_char>() as u32,
            flags: reflect_field_flag::REQUIRED,
            type_kind: reflect_type::TEXT,
            array_dims: 0,
            reserved: 0,
            attrs: ptr::null(),
            attr_count: 0,
            reserved2: 0,
        },
        ReflectFieldDesc {
            name_utf8: c"密码".as_ptr(),
            json_name_utf8: c"密码".as_ptr(),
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
            name_utf8: c"昵称".as_ptr(),
            json_name_utf8: c"nick".as_ptr(),
            sub_desc: ptr::null(),
            offset: offset_of!(TestUser, nick) as u32,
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
            name_utf8: c"年龄".as_ptr(),
            json_name_utf8: c"age".as_ptr(),
            sub_desc: ptr::null(),
            offset: offset_of!(TestUser, age) as u32,
            elem_size: 4,
            flags: 0,
            type_kind: reflect_type::INT,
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
            name_utf8: c"地址".as_ptr(),
            json_name_utf8: c"address".as_ptr(),
            sub_desc: &addr_desc,
            offset: offset_of!(TestUser, addr) as u32,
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
            name_utf8: c"分数".as_ptr(),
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
        type_id: 0x4100_0001,
        byte_size: size_of::<TestUser>() as u32,
        field_count: user_fields.len() as u32,
        flags: 0,
        attrs: ptr::null(),
        attr_count: 0,
        field_size: size_of::<ReflectFieldDesc>() as u32,
    };

    unsafe {
        let mut addr = TestAddr {
            city: alloc_host_text("大连"),
            zip: 116001,
        };
        let scores_ary = edk::host::alloc(8 + 3 * 4) as *mut u8;
        ptr::write_unaligned(scores_ary as *mut i32, 1);
        ptr::write_unaligned(scores_ary.add(4) as *mut i32, 3);
        ptr::write_unaligned(scores_ary.add(8) as *mut i32, 90);
        ptr::write_unaligned(scores_ary.add(12) as *mut i32, 95);
        ptr::write_unaligned(scores_ary.add(16) as *mut i32, 100);

        let u1 = TestUser {
            name: alloc_host_text("张三"),
            secret: alloc_host_text("top_secret"),
            nick: ptr::null_mut(), // empty -> omitted by OMIT_EMPTY
            age: 28,
            level_byte: 7,
            active: 1,
            addr: &mut addr,
            scores: scores_ary,
        };

        let mut jslot: *mut JsonHandle = ptr::null_mut();
        assert!(from_struct_desc(
            &mut jslot,
            &user_desc,
            &u1 as *const TestUser as *const c_void
        ));
        let mut out = String::new();
        assert!(serialize(jslot, 0, |s| out.push_str(s)));
        assert_eq!(
            out,
            r#"{"user_name":"张三","age":28,"level":7,"active":true,"address":{"city":"大连","zip":116001},"scores":[90,95,100]}"#
        );

        // Round-trip back into a brand-new zeroed TestUser (nested TestAddr allocated via new_fn!)
        let mut u2 = TestUser {
            name: ptr::null_mut(),
            secret: alloc_host_text("keep_me"),
            nick: ptr::null_mut(),
            age: 0,
            level_byte: 0,
            active: 0,
            addr: ptr::null_mut(),
            scores: ptr::null_mut(),
        };
        assert!(to_struct_desc(
            jslot,
            &user_desc,
            &mut u2 as *mut TestUser as *mut c_void
        ));
        let u2_name = ptr::read_unaligned(ptr::addr_of!(u2.name));
        let u2_secret = ptr::read_unaligned(ptr::addr_of!(u2.secret));
        let u2_age = ptr::read_unaligned(ptr::addr_of!(u2.age));
        let u2_lvl = ptr::read_unaligned(ptr::addr_of!(u2.level_byte));
        let u2_act = ptr::read_unaligned(ptr::addr_of!(u2.active));
        let u2_addr = ptr::read_unaligned(ptr::addr_of!(u2.addr));
        let u2_scores = ptr::read_unaligned(ptr::addr_of!(u2.scores));
        assert_eq!(CStr::from_ptr(u2_name).to_str().unwrap(), "张三");
        assert_eq!(CStr::from_ptr(u2_secret).to_str().unwrap(), "keep_me");
        assert_eq!((u2_age, u2_lvl, u2_act), (28, 7, 1));
        assert!(!u2_addr.is_null());
        let c2 = ptr::read_unaligned(ptr::addr_of!((*u2_addr).city));
        let z2 = ptr::read_unaligned(ptr::addr_of!((*u2_addr).zip));
        assert_eq!(CStr::from_ptr(c2).to_str().unwrap(), "大连");
        assert_eq!(z2, 116001);
        assert!(!u2_scores.is_null());
        assert_eq!(ptr::read_unaligned(u2_scores as *const i32), 1);
        assert_eq!(ptr::read_unaligned(u2_scores.add(4) as *const i32), 3);
        assert_eq!(ptr::read_unaligned(u2_scores.add(8) as *const i32), 90);
        assert_eq!(ptr::read_unaligned(u2_scores.add(16) as *const i32), 100);

        // Missing REQUIRED field must fail cleanly
        let mut bad_slot: *mut JsonHandle = ptr::null_mut();
        let bad_json = b"{\"age\":10}";
        assert_ne!(
            abi_impl::parse(
                &mut bad_slot,
                bad_json.as_ptr() as *const c_char,
                bad_json.len(),
                None,
                ptr::null_mut(),
            ),
            0
        );
        assert!(!to_struct_desc(
            bad_slot,
            &user_desc,
            &mut u2 as *mut TestUser as *mut c_void
        ));

        // Cleanup
        abi_impl::release(jslot);
        abi_impl::release(bad_slot);
        edk::host::free(ptr::read_unaligned(ptr::addr_of!(u1.name)) as *mut c_void);
        edk::host::free(ptr::read_unaligned(ptr::addr_of!(u1.secret)) as *mut c_void);
        edk::host::free(ptr::read_unaligned(ptr::addr_of!(addr.city)) as *mut c_void);
        edk::host::free(ptr::read_unaligned(ptr::addr_of!(u1.scores)) as *mut c_void);
        edk::host::free(u2_name as *mut c_void);
        edk::host::free(u2_secret as *mut c_void);
        let mut addr_slot = u2_addr as *mut c_void;
        test_addr_release(&mut addr_slot);
        edk::host::free(u2_scores as *mut c_void);
    }
    edk::host::set_notify_sys(prev_notify);
}
