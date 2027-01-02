use core::ffi::{c_char, c_void, CStr};
use core::mem::{offset_of, size_of};
use core::ptr;
use std::collections::HashMap;
use std::sync::Mutex;

use edk::abi::*;

use crate::{attr_schema, commands, dialect, orm, pool};

use super::mock_host::{
    mk_ptr_arg, mk_text_arg, mock_notify_sys, take_ret_text, HOST_TEST_LOCK, MOCK_HEAP,
};

// ----------------------------------------------------------------------------
// Full ORM Closure: _数据库实体注册 + 自动迁移 + 插入/查询/更新/数组映射
// ----------------------------------------------------------------------------

#[repr(C, packed)]
struct TestUserRecord {
    id: i64,
    name: *mut c_char,
    age: i32,
    score: f64,
    active: Bool,
    avatar: *mut u8,
    cached_secret: *mut c_char,
}

unsafe extern "C" fn test_user_new(slot: *mut *mut c_void) {
    let p = edk::host::alloc(size_of::<TestUserRecord>()) as *mut TestUserRecord;
    ptr::write_bytes(p as *mut u8, 0, size_of::<TestUserRecord>());
    ptr::write_unaligned(slot, p as *mut c_void);
}

unsafe extern "C" fn test_user_release(slot: *mut *mut c_void) {
    let p = ptr::read_unaligned(slot) as *mut TestUserRecord;
    if !p.is_null() {
        let name = ptr::read_unaligned(ptr::addr_of!((*p).name));
        if !name.is_null() {
            edk::host::free(name as *mut c_void);
        }
        let avatar = ptr::read_unaligned(ptr::addr_of!((*p).avatar));
        if !avatar.is_null() {
            edk::host::free(avatar as *mut c_void);
        }
        let secret = ptr::read_unaligned(ptr::addr_of!((*p).cached_secret));
        if !secret.is_null() {
            edk::host::free(secret as *mut c_void);
        }
        edk::host::free(p as *mut c_void);
        ptr::write_unaligned(slot, ptr::null_mut());
    }
}

#[test]
fn orm_entity_register_auto_migrate_and_full_struct_crud_via_edk_abi() {
    let _lock = HOST_TEST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
    edk::host::set_notify_sys(Some(mock_notify_sys));
    orm::clear_entity_registry_for_test();

    let heap_before = MOCK_HEAP
        .get_or_init(|| Mutex::new(HashMap::new()))
        .lock()
        .unwrap()
        .len();

    // Build ReflectStructDesc v2 with @数据表, @列名, @主键, @自增, @非空, @唯一, @忽略列
    let struct_attrs = [ReflectAttrKv {
        name_utf8: c"数据表".as_ptr(),
        value_utf8: c"\"users_orm\"".as_ptr(),
    }];
    let id_attrs = [
        ReflectAttrKv {
            name_utf8: c"列名".as_ptr(),
            value_utf8: c"\"user_id\"".as_ptr(),
        },
        ReflectAttrKv {
            name_utf8: c"主键".as_ptr(),
            value_utf8: c"真".as_ptr(),
        },
        ReflectAttrKv {
            name_utf8: c"自增".as_ptr(),
            value_utf8: c"真".as_ptr(),
        },
    ];
    let name_attrs = [
        ReflectAttrKv {
            name_utf8: c"列名".as_ptr(),
            value_utf8: c"\"full_name\"".as_ptr(),
        },
        ReflectAttrKv {
            name_utf8: c"非空".as_ptr(),
            value_utf8: c"真".as_ptr(),
        },
        ReflectAttrKv {
            name_utf8: c"唯一".as_ptr(),
            value_utf8: c"真".as_ptr(),
        },
    ];
    let age_attrs = [
        ReflectAttrKv {
            name_utf8: c"列名".as_ptr(),
            value_utf8: c"\"age\"".as_ptr(),
        },
        ReflectAttrKv {
            name_utf8: c"非空".as_ptr(),
            value_utf8: c"真".as_ptr(),
        },
    ];
    let score_attrs = [ReflectAttrKv {
        name_utf8: c"列名".as_ptr(),
        value_utf8: c"\"score\"".as_ptr(),
    }];
    let active_attrs = [ReflectAttrKv {
        name_utf8: c"列名".as_ptr(),
        value_utf8: c"\"is_active\"".as_ptr(),
    }];
    let avatar_attrs = [ReflectAttrKv {
        name_utf8: c"列名".as_ptr(),
        value_utf8: c"\"avatar_blob\"".as_ptr(),
    }];
    let ignore_attrs = [ReflectAttrKv {
        name_utf8: c"忽略列".as_ptr(),
        value_utf8: c"真".as_ptr(),
    }];

    let fields = [
        ReflectFieldDesc {
            name_utf8: c"编号".as_ptr(),
            json_name_utf8: c"user_id".as_ptr(),
            sub_desc: ptr::null(),
            offset: offset_of!(TestUserRecord, id) as u32,
            elem_size: 8,
            flags: 0,
            type_kind: reflect_type::INT64,
            array_dims: 0,
            reserved: 0,
            attrs: id_attrs.as_ptr(),
            attr_count: id_attrs.len() as u32,
            reserved2: 0,
        },
        ReflectFieldDesc {
            name_utf8: c"姓名".as_ptr(),
            json_name_utf8: c"full_name".as_ptr(),
            sub_desc: ptr::null(),
            offset: offset_of!(TestUserRecord, name) as u32,
            elem_size: size_of::<*mut c_char>() as u32,
            flags: 0,
            type_kind: reflect_type::TEXT,
            array_dims: 0,
            reserved: 0,
            attrs: name_attrs.as_ptr(),
            attr_count: name_attrs.len() as u32,
            reserved2: 0,
        },
        ReflectFieldDesc {
            name_utf8: c"年龄".as_ptr(),
            json_name_utf8: c"age".as_ptr(),
            sub_desc: ptr::null(),
            offset: offset_of!(TestUserRecord, age) as u32,
            elem_size: 4,
            flags: 0,
            type_kind: reflect_type::INT,
            array_dims: 0,
            reserved: 0,
            attrs: age_attrs.as_ptr(),
            attr_count: age_attrs.len() as u32,
            reserved2: 0,
        },
        ReflectFieldDesc {
            name_utf8: c"分数".as_ptr(),
            json_name_utf8: c"score".as_ptr(),
            sub_desc: ptr::null(),
            offset: offset_of!(TestUserRecord, score) as u32,
            elem_size: 8,
            flags: 0,
            type_kind: reflect_type::DOUBLE,
            array_dims: 0,
            reserved: 0,
            attrs: score_attrs.as_ptr(),
            attr_count: score_attrs.len() as u32,
            reserved2: 0,
        },
        ReflectFieldDesc {
            name_utf8: c"启用".as_ptr(),
            json_name_utf8: c"is_active".as_ptr(),
            sub_desc: ptr::null(),
            offset: offset_of!(TestUserRecord, active) as u32,
            elem_size: 4,
            flags: 0,
            type_kind: reflect_type::BOOL,
            array_dims: 0,
            reserved: 0,
            attrs: active_attrs.as_ptr(),
            attr_count: active_attrs.len() as u32,
            reserved2: 0,
        },
        ReflectFieldDesc {
            name_utf8: c"头像".as_ptr(),
            json_name_utf8: c"avatar_blob".as_ptr(),
            sub_desc: ptr::null(),
            offset: offset_of!(TestUserRecord, avatar) as u32,
            elem_size: size_of::<*mut u8>() as u32,
            flags: 0,
            type_kind: reflect_type::BIN,
            array_dims: 0,
            reserved: 0,
            attrs: avatar_attrs.as_ptr(),
            attr_count: avatar_attrs.len() as u32,
            reserved2: 0,
        },
        ReflectFieldDesc {
            name_utf8: c"临时缓存".as_ptr(),
            json_name_utf8: c"cached_secret".as_ptr(),
            sub_desc: ptr::null(),
            offset: offset_of!(TestUserRecord, cached_secret) as u32,
            elem_size: size_of::<*mut c_char>() as u32,
            flags: 0,
            type_kind: reflect_type::TEXT,
            array_dims: 0,
            reserved: 0,
            attrs: ignore_attrs.as_ptr(),
            attr_count: ignore_attrs.len() as u32,
            reserved2: 0,
        },
    ];

    let desc = ReflectStructDesc {
        name_utf8: c"用户实体".as_ptr(),
        fields: fields.as_ptr(),
        new_fn: Some(test_user_new),
        release_fn: Some(test_user_release),
        abi_version: REFLECT_ABI_VERSION,
        struct_size: size_of::<ReflectStructDesc>() as u32,
        type_id: 0x4100_0088,
        byte_size: size_of::<TestUserRecord>() as u32,
        field_count: fields.len() as u32,
        flags: 0,
        attrs: struct_attrs.as_ptr(),
        attr_count: struct_attrs.len() as u32,
        field_size: size_of::<ReflectFieldDesc>() as u32,
    };

    // 1. Register via startup hook slot 34 (`_数据库实体注册`)
    let reg = AttrHookRegistration {
        attr_name_utf8: c"数据表".as_ptr(),
        attr_value_utf8: c"\"users_orm\"".as_ptr(),
        owner_name_utf8: c"".as_ptr(),
        target_name_utf8: c"用户实体".as_ptr(),
        owner_attrs: ptr::null(),
        target_attrs: struct_attrs.as_ptr(),
        params: ptr::null(),
        target_struct: &desc,
        invoke_thunk: None,
        reserved_ptr: ptr::null(),
        abi_version: ATTR_HOOK_ABI_VERSION,
        struct_size: size_of::<AttrHookRegistration>() as u32,
        target_kind: attr_hook_target_kind::DATA_TYPE,
        reg_flags: 0,
        target_id: 0x4100_0088,
        owner_attr_count: 0,
        target_attr_count: struct_attrs.len() as u32,
        param_count: 0,
        return_type: 0,
        reserved_u32: 0,
    };

    let mut ret = MDataInf::zeroed();
    let mut reg_arg = mk_ptr_arg((&reg as *const AttrHookRegistration) as usize);
    unsafe {
        (commands::COMMANDS[attr_schema::ENTITY_REGISTER_SLOT as usize].func)(
            &mut ret,
            1,
            &mut reg_arg,
        );
    }

    // Verify MySQL / PostgreSQL DDL dialect generation from registered entity
    let registered = orm::registered_entities();
    assert_eq!(registered.len(), 1);
    let mysql_ddl = orm::build_create_table_ddl(&registered[0], dialect::Dialect::MySql).unwrap();
    assert!(mysql_ddl.contains("CREATE TABLE IF NOT EXISTS `users_orm`"));
    assert!(mysql_ddl.contains("`user_id` BIGINT NOT NULL AUTO_INCREMENT PRIMARY KEY"));
    assert!(mysql_ddl.contains("`full_name` VARCHAR(255) NOT NULL UNIQUE"));
    assert!(mysql_ddl.contains("`avatar_blob` LONGBLOB"));
    assert!(!mysql_ddl.contains("临时缓存"));

    let pg_ddl = orm::build_create_table_ddl(&registered[0], dialect::Dialect::Postgres).unwrap();
    assert!(pg_ddl.contains("CREATE TABLE IF NOT EXISTS \"users_orm\""));
    assert!(pg_ddl.contains("\"user_id\" BIGSERIAL PRIMARY KEY"));
    assert!(pg_ddl.contains("\"avatar_blob\" BYTEA"));
    assert!(!pg_ddl.contains("临时缓存"));

    // 2. Construct pool & connect to sqlite::memory:
    let mut pool_slot: *mut c_void = ptr::null_mut();
    let mut pool_box: *mut c_void = (&mut pool_slot as *mut *mut c_void) as *mut c_void;
    let mut pool_self = MDataInf::zeroed();
    pool_self.dt_data_type = DT_IS_VAR | local_type(0);
    pool_self.value.pp_compound_data = &mut pool_box as *mut *mut c_void;

    unsafe {
        (commands::COMMANDS[0].func)(&mut ret, 1, &mut pool_self);
        let dsn = std::ffi::CString::new("sqlite::memory:").unwrap();
        let mut conn_args = [pool_self, mk_text_arg(&dsn)];
        (commands::COMMANDS[3].func)(&mut ret, conn_args.len() as i32, conn_args.as_mut_ptr());
        assert_eq!({ ret.value.bool_val }, 1);

        // 3. 自动迁移 (slot 23)
        (commands::COMMANDS[23].func)(&mut ret, 1, &mut pool_self);
        assert_eq!({ ret.value.int_val }, 1);

        // 4. 插入结构 (slot 21) x 2 rows (autoinc id=0 skipped & backfilled!)
        let avatar1 = [0x00u8, 0xFF, 0x10, 0x2A, 0x7F];
        let mut u1_slot: *mut c_void = ptr::null_mut();
        test_user_new(&mut u1_slot);
        let u1 = u1_slot as *mut TestUserRecord;
        ptr::write_unaligned(ptr::addr_of_mut!((*u1).id), 0);
        ptr::write_unaligned(ptr::addr_of_mut!((*u1).name), edk::host::clone_text("张三"));
        ptr::write_unaligned(ptr::addr_of_mut!((*u1).age), 28);
        ptr::write_unaligned(ptr::addr_of_mut!((*u1).score), 98.75);
        ptr::write_unaligned(ptr::addr_of_mut!((*u1).active), 1);
        ptr::write_unaligned(
            ptr::addr_of_mut!((*u1).avatar),
            edk::host::clone_bin(&avatar1),
        );
        ptr::write_unaligned(
            ptr::addr_of_mut!((*u1).cached_secret),
            edk::host::clone_text("do-not-store"),
        );

        let sarg_u1 = ReflectStructArg {
            desc: &desc,
            data: u1_slot,
            abi_version: REFLECT_ABI_VERSION,
            struct_size: size_of::<ReflectStructArg>() as u32,
            type_id: 0x4100_0088,
            flags: 0,
        };
        let mut ins_args = [
            pool_self,
            mk_ptr_arg((&sarg_u1 as *const ReflectStructArg) as usize),
        ];
        (commands::COMMANDS[21].func)(&mut ret, ins_args.len() as i32, ins_args.as_mut_ptr());
        let new_id1 = { ret.value.int64_val };
        assert_eq!(new_id1, 1);
        // Verify @自增 backfilled into struct in-place!
        assert_eq!(ptr::read_unaligned(ptr::addr_of!((*u1).id)), 1);

        // UNIQUE constraint check: inserting duplicate full_name must fail!
        let mut u_dup_slot: *mut c_void = ptr::null_mut();
        test_user_new(&mut u_dup_slot);
        let u_dup = u_dup_slot as *mut TestUserRecord;
        ptr::write_unaligned(ptr::addr_of_mut!((*u_dup).name), edk::host::clone_text("张三"));
        ptr::write_unaligned(ptr::addr_of_mut!((*u_dup).age), 20);
        let sarg_dup = ReflectStructArg {
            desc: &desc,
            data: u_dup_slot,
            abi_version: REFLECT_ABI_VERSION,
            struct_size: size_of::<ReflectStructArg>() as u32,
            type_id: 0x4100_0088,
            flags: 0,
        };
        let mut dup_args = [
            pool_self,
            mk_ptr_arg((&sarg_dup as *const ReflectStructArg) as usize),
        ];
        (commands::COMMANDS[21].func)(&mut ret, dup_args.len() as i32, dup_args.as_mut_ptr());
        assert_eq!({ ret.value.int64_val }, -1);
        test_user_release(&mut u_dup_slot);

        // Insert 2nd row
        let avatar2 = [0xDEu8, 0xAD, 0xBE, 0xEF];
        let mut u2_slot: *mut c_void = ptr::null_mut();
        test_user_new(&mut u2_slot);
        let u2 = u2_slot as *mut TestUserRecord;
        ptr::write_unaligned(
            ptr::addr_of_mut!((*u2).name),
            edk::host::clone_text("Alice"),
        );
        ptr::write_unaligned(ptr::addr_of_mut!((*u2).age), 31);
        ptr::write_unaligned(ptr::addr_of_mut!((*u2).score), 85.5);
        ptr::write_unaligned(ptr::addr_of_mut!((*u2).active), 0);
        ptr::write_unaligned(
            ptr::addr_of_mut!((*u2).avatar),
            edk::host::clone_bin(&avatar2),
        );
        let sarg_u2 = ReflectStructArg {
            desc: &desc,
            data: u2_slot,
            abi_version: REFLECT_ABI_VERSION,
            struct_size: size_of::<ReflectStructArg>() as u32,
            type_id: 0x4100_0088,
            flags: 0,
        };
        let mut ins_args2 = [
            pool_self,
            mk_ptr_arg((&sarg_u2 as *const ReflectStructArg) as usize),
        ];
        (commands::COMMANDS[21].func)(&mut ret, ins_args2.len() as i32, ins_args2.as_mut_ptr());
        assert_eq!({ ret.value.int64_val }, 2);
        assert_eq!(ptr::read_unaligned(ptr::addr_of!((*u2).id)), 2);

        // 5. 查询到结构 (slot 19)
        let mut out_u_slot: *mut c_void = ptr::null_mut();
        let sarg_out = ReflectStructArg {
            desc: &desc,
            data: (&mut out_u_slot as *mut *mut c_void) as *mut c_void,
            abi_version: REFLECT_ABI_VERSION,
            struct_size: size_of::<ReflectStructArg>() as u32,
            type_id: 0x4100_0088,
            flags: reflect_struct_arg_flag::BY_REF,
        };
        let q1 = std::ffi::CString::new("SELECT * FROM users_orm WHERE user_id = ?").unwrap();
        let qp1 = std::ffi::CString::new("[1]").unwrap();
        let mut q1_args = [
            pool_self,
            mk_text_arg(&q1),
            mk_text_arg(&qp1),
            mk_ptr_arg((&sarg_out as *const ReflectStructArg) as usize),
        ];
        (commands::COMMANDS[19].func)(&mut ret, q1_args.len() as i32, q1_args.as_mut_ptr());
        assert_eq!({ ret.value.bool_val }, 1);
        assert!(!out_u_slot.is_null());
        let got1 = out_u_slot as *const TestUserRecord;
        assert_eq!(ptr::read_unaligned(ptr::addr_of!((*got1).id)), 1);
        assert_eq!(
            CStr::from_ptr(ptr::read_unaligned(ptr::addr_of!((*got1).name)) as *const c_char)
                .to_str()
                .unwrap(),
            "张三"
        );
        assert_eq!(ptr::read_unaligned(ptr::addr_of!((*got1).age)), 28);
        assert!((ptr::read_unaligned(ptr::addr_of!((*got1).score)) - 98.75).abs() < 1e-9);
        assert_eq!(ptr::read_unaligned(ptr::addr_of!((*got1).active)), 1);
        assert_eq!(
            edk::marshal::bin_to_slice(
                ptr::read_unaligned(ptr::addr_of!((*got1).avatar)) as *const u8
            ),
            &avatar1
        );
        assert!(ptr::read_unaligned(ptr::addr_of!((*got1).cached_secret)).is_null());
        test_user_release(&mut out_u_slot);

        // 6. 更新结构 (slot 22): update u1 only, verify u2 untouched!
        let old_name = ptr::read_unaligned(ptr::addr_of!((*u1).name));
        edk::host::free(old_name as *mut c_void);
        ptr::write_unaligned(
            ptr::addr_of_mut!((*u1).name),
            edk::host::clone_text("张三-更新"),
        );
        ptr::write_unaligned(ptr::addr_of_mut!((*u1).score), 99.5);
        ptr::write_unaligned(ptr::addr_of_mut!((*u1).active), 0);
        let mut upd_args = [
            pool_self,
            mk_ptr_arg((&sarg_u1 as *const ReflectStructArg) as usize),
        ];
        (commands::COMMANDS[22].func)(&mut ret, upd_args.len() as i32, upd_args.as_mut_ptr());
        assert_eq!({ ret.value.int64_val }, 1);

        // 7. 查询到结构数组 (slot 20)
        let mut arr_slot: *mut c_void = ptr::null_mut();
        let sarg_arr = ReflectStructArg {
            desc: &desc,
            data: (&mut arr_slot as *mut *mut c_void) as *mut c_void,
            abi_version: REFLECT_ABI_VERSION,
            struct_size: size_of::<ReflectStructArg>() as u32,
            type_id: 0x4100_0088,
            flags: reflect_struct_arg_flag::BY_REF | reflect_struct_arg_flag::IS_ARRAY,
        };
        let qall = std::ffi::CString::new("SELECT * FROM users_orm ORDER BY user_id ASC").unwrap();
        let qempty = std::ffi::CString::new("").unwrap();
        let mut qall_args = [
            pool_self,
            mk_text_arg(&qall),
            mk_text_arg(&qempty),
            mk_ptr_arg((&sarg_arr as *const ReflectStructArg) as usize),
        ];
        (commands::COMMANDS[20].func)(&mut ret, qall_args.len() as i32, qall_args.as_mut_ptr());
        assert_eq!({ ret.value.int_val }, 2);
        assert!(!arr_slot.is_null());

        // Verify 1D array layout [dims=1, count=2, ptr0, ptr1]
        let raw_arr = arr_slot as *const u8;
        assert_eq!(ptr::read_unaligned(raw_arr as *const i32), 1);
        assert_eq!(ptr::read_unaligned(raw_arr.add(4) as *const i32), 2);
        let elem_ptrs = raw_arr.add(8) as *const *const TestUserRecord;
        let r0 = ptr::read_unaligned(elem_ptrs.add(0));
        let r1 = ptr::read_unaligned(elem_ptrs.add(1));
        assert_eq!(ptr::read_unaligned(ptr::addr_of!((*r0).id)), 1);
        assert_eq!(
            CStr::from_ptr(ptr::read_unaligned(ptr::addr_of!((*r0).name)) as *const c_char)
                .to_str()
                .unwrap(),
            "张三-更新"
        );
        assert!((ptr::read_unaligned(ptr::addr_of!((*r0).score)) - 99.5).abs() < 1e-9);
        assert_eq!(ptr::read_unaligned(ptr::addr_of!((*r0).active)), 0);

        assert_eq!(ptr::read_unaligned(ptr::addr_of!((*r1).id)), 2);
        assert_eq!(
            CStr::from_ptr(ptr::read_unaligned(ptr::addr_of!((*r1).name)) as *const c_char)
                .to_str()
                .unwrap(),
            "Alice"
        );
        assert_eq!(
            edk::marshal::bin_to_slice(
                ptr::read_unaligned(ptr::addr_of!((*r1).avatar)) as *const u8
            ),
            &avatar2
        );

        // Re-run 查询到结构数组 into the SAME arr_slot (verifies old array cleanly freed!)
        (commands::COMMANDS[20].func)(&mut ret, qall_args.len() as i32, qall_args.as_mut_ptr());
        assert_eq!({ ret.value.int_val }, 2);

        // 8. 建表结构 (slot 24) with custom table name override
        let custom_tbl = std::ffi::CString::new("users_backup").unwrap();
        let mut ct_args = [
            pool_self,
            mk_ptr_arg((&sarg_u1 as *const ReflectStructArg) as usize),
            mk_text_arg(&custom_tbl),
        ];
        (commands::COMMANDS[24].func)(&mut ret, ct_args.len() as i32, ct_args.as_mut_ptr());
        assert_eq!({ ret.value.bool_val }, 1);

        // 9. 更新结构 without @主键 must be rejected to prevent full-table update!
        let no_pk_fields = [ReflectFieldDesc {
            name_utf8: c"标题".as_ptr(),
            json_name_utf8: c"title".as_ptr(),
            sub_desc: ptr::null(),
            offset: 0,
            elem_size: size_of::<*mut c_char>() as u32,
            flags: 0,
            type_kind: reflect_type::TEXT,
            array_dims: 0,
            reserved: 0,
            attrs: ptr::null(),
            attr_count: 0,
            reserved2: 0,
        }];
        let no_pk_desc = ReflectStructDesc {
            name_utf8: c"无主键表".as_ptr(),
            fields: no_pk_fields.as_ptr(),
            new_fn: None,
            release_fn: None,
            abi_version: REFLECT_ABI_VERSION,
            struct_size: size_of::<ReflectStructDesc>() as u32,
            type_id: 0x4100_0099,
            byte_size: size_of::<*mut c_char>() as u32,
            field_count: 1,
            flags: 0,
            attrs: ptr::null(),
            attr_count: 0,
            field_size: size_of::<ReflectFieldDesc>() as u32,
        };
        let mut dummy_txt: *mut c_char = ptr::null_mut();
        let sarg_nopk = ReflectStructArg {
            desc: &no_pk_desc,
            data: (&mut dummy_txt as *mut *mut c_char) as *mut c_void,
            abi_version: REFLECT_ABI_VERSION,
            struct_size: size_of::<ReflectStructArg>() as u32,
            type_id: 0x4100_0099,
            flags: 0,
        };
        let mut nopk_args = [
            pool_self,
            mk_ptr_arg((&sarg_nopk as *const ReflectStructArg) as usize),
        ];
        (commands::COMMANDS[22].func)(&mut ret, nopk_args.len() as i32, nopk_args.as_mut_ptr());
        assert_eq!({ ret.value.int64_val }, -1);
        (commands::COMMANDS[9].func)(&mut ret, 1, &mut pool_self);
        let err_txt = take_ret_text(&ret);
        assert!(err_txt.contains("@主键"), "unexpected err: {err_txt}");

        // Clean up all host allocations and verify ZERO leaks!
        let raw_arr2 = arr_slot as *mut u8;
        let cnt2 = ptr::read_unaligned(raw_arr2.add(4) as *const i32) as usize;
        let base2 = raw_arr2.add(8) as *mut *mut c_void;
        for i in 0..cnt2 {
            test_user_release(base2.add(i));
        }
        edk::host::free(arr_slot);
        test_user_release(&mut u1_slot);
        test_user_release(&mut u2_slot);

        (commands::COMMANDS[1].func)(&mut ret, 1, &mut pool_self);
        assert!(pool_slot.is_null());
    }

    let heap_after = MOCK_HEAP
        .get_or_init(|| Mutex::new(HashMap::new()))
        .lock()
        .unwrap()
        .len();
    assert_eq!(heap_after, heap_before, "detected host heap memory leak in ORM!");
    orm::clear_entity_registry_for_test();
}

// ----------------------------------------------------------------------------
// Composite PK, NULL Columns & Promoted 4-Byte BYTE/SHORT/UINT16 Layout
// ----------------------------------------------------------------------------

#[repr(C, packed)]
struct CompositeEntity {
    tenant_id: i32,
    item_key: *mut c_char,
    level_byte: u32, // easycl 4-byte promoted BYTE slot
    rank_short: i32, // easycl 4-byte promoted SHORT slot
    flags_u16: u32,  // easycl 4-byte promoted UINT16 slot
    note: *mut c_char,
}

#[test]
fn orm_composite_pk_null_handling_and_promoted_small_int_fields() {
    let _lock = HOST_TEST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
    edk::host::set_notify_sys(Some(mock_notify_sys));

    let pk_attrs = [ReflectAttrKv {
        name_utf8: c"sql_pk".as_ptr(),
        value_utf8: c"true".as_ptr(),
    }];
    let struct_attrs = [ReflectAttrKv {
        name_utf8: c"sql_table".as_ptr(),
        value_utf8: c"tenant_items".as_ptr(),
    }];
    let fields = [
        ReflectFieldDesc {
            name_utf8: c"tenant_id".as_ptr(),
            json_name_utf8: c"tenant_id".as_ptr(),
            sub_desc: ptr::null(),
            offset: offset_of!(CompositeEntity, tenant_id) as u32,
            elem_size: 4,
            flags: 0,
            type_kind: reflect_type::INT,
            array_dims: 0,
            reserved: 0,
            attrs: pk_attrs.as_ptr(),
            attr_count: pk_attrs.len() as u32,
            reserved2: 0,
        },
        ReflectFieldDesc {
            name_utf8: c"item_key".as_ptr(),
            json_name_utf8: c"item_key".as_ptr(),
            sub_desc: ptr::null(),
            offset: offset_of!(CompositeEntity, item_key) as u32,
            elem_size: size_of::<*mut c_char>() as u32,
            flags: 0,
            type_kind: reflect_type::TEXT,
            array_dims: 0,
            reserved: 0,
            attrs: pk_attrs.as_ptr(),
            attr_count: pk_attrs.len() as u32,
            reserved2: 0,
        },
        ReflectFieldDesc {
            name_utf8: c"level_byte".as_ptr(),
            json_name_utf8: c"level_byte".as_ptr(),
            sub_desc: ptr::null(),
            offset: offset_of!(CompositeEntity, level_byte) as u32,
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
            name_utf8: c"rank_short".as_ptr(),
            json_name_utf8: c"rank_short".as_ptr(),
            sub_desc: ptr::null(),
            offset: offset_of!(CompositeEntity, rank_short) as u32,
            elem_size: 4,
            flags: 0,
            type_kind: reflect_type::SHORT,
            array_dims: 0,
            reserved: 0,
            attrs: ptr::null(),
            attr_count: 0,
            reserved2: 0,
        },
        ReflectFieldDesc {
            name_utf8: c"flags_u16".as_ptr(),
            json_name_utf8: c"flags_u16".as_ptr(),
            sub_desc: ptr::null(),
            offset: offset_of!(CompositeEntity, flags_u16) as u32,
            elem_size: 4,
            flags: 0,
            type_kind: reflect_type::UINT16,
            array_dims: 0,
            reserved: 0,
            attrs: ptr::null(),
            attr_count: 0,
            reserved2: 0,
        },
        ReflectFieldDesc {
            name_utf8: c"note".as_ptr(),
            json_name_utf8: c"note".as_ptr(),
            sub_desc: ptr::null(),
            offset: offset_of!(CompositeEntity, note) as u32,
            elem_size: size_of::<*mut c_char>() as u32,
            flags: 0,
            type_kind: reflect_type::TEXT,
            array_dims: 0,
            reserved: 0,
            attrs: ptr::null(),
            attr_count: 0,
            reserved2: 0,
        },
    ];
    let desc = ReflectStructDesc {
        name_utf8: c"租户项".as_ptr(),
        fields: fields.as_ptr(),
        new_fn: None,
        release_fn: None,
        abi_version: REFLECT_ABI_VERSION,
        struct_size: size_of::<ReflectStructDesc>() as u32,
        type_id: 0x4100_00AA,
        byte_size: size_of::<CompositeEntity>() as u32,
        field_count: fields.len() as u32,
        flags: 0,
        attrs: struct_attrs.as_ptr(),
        attr_count: struct_attrs.len() as u32,
        field_size: size_of::<ReflectFieldDesc>() as u32,
    };

    let pool = pool::SqlPoolInner::new();
    assert!(pool.connect_sync("sqlite::memory:", 1, 5000));

    let mut row1 = CompositeEntity {
        tenant_id: 10,
        item_key: edk::host::clone_text("k1"),
        level_byte: 250,
        rank_short: -320,
        flags_u16: 65000,
        note: edk::host::clone_text("initial"),
    };
    let sarg1 = ReflectStructArg {
        desc: &desc,
        data: (&mut row1 as *mut CompositeEntity) as *mut c_void,
        abi_version: REFLECT_ABI_VERSION,
        struct_size: size_of::<ReflectStructArg>() as u32,
        type_id: 0x4100_00AA,
        flags: 0,
    };
    let parsed1 = unsafe { edk::reflect::StructArgRef::from_ptr(&sarg1) }.unwrap();
    assert!(orm::create_table_struct(&pool, parsed1, None));
    assert!(orm::insert_struct(&pool, parsed1, None) >= 1);

    // Update via composite PK (tenant_id=10 AND item_key='k1')
    row1.level_byte = 42;
    row1.rank_short = -12;
    row1.flags_u16 = 1024;
    assert_eq!(orm::update_struct(&pool, parsed1, None), 1);

    // Explicitly set note = NULL in SQL and verify query_into_struct clears old text pointer!
    assert_eq!(
        pool.execute_sync(
            "UPDATE tenant_items SET note = NULL WHERE tenant_id = ? AND item_key = ?",
            Some(r#"[10, "k1"]"#)
        ),
        1
    );

    let mut out_row = CompositeEntity {
        tenant_id: 0,
        item_key: ptr::null_mut(),
        level_byte: 0,
        rank_short: 0,
        flags_u16: 0,
        note: edk::host::clone_text("stale-will-be-freed"),
    };
    let mut out_ptr: *mut c_void = (&mut out_row as *mut CompositeEntity) as *mut c_void;
    let sarg_out = ReflectStructArg {
        desc: &desc,
        data: (&mut out_ptr as *mut *mut c_void) as *mut c_void,
        abi_version: REFLECT_ABI_VERSION,
        struct_size: size_of::<ReflectStructArg>() as u32,
        type_id: 0x4100_00AA,
        flags: reflect_struct_arg_flag::BY_REF,
    };
    let parsed_out = unsafe { edk::reflect::StructArgRef::from_ptr(&sarg_out) }.unwrap();
    assert!(orm::query_into_struct(
        &pool,
        "SELECT * FROM tenant_items WHERE tenant_id = ? AND item_key = ?",
        Some(r#"[10, "k1"]"#),
        parsed_out
    ));
    assert_eq!({ out_row.tenant_id }, 10);
    assert_eq!({ out_row.level_byte }, 42);
    assert_eq!({ out_row.rank_short }, -12);
    assert_eq!({ out_row.flags_u16 }, 1024);
    assert!(
        { out_row.note }.is_null(),
        "SQL NULL should clear TEXT pointer"
    );

    edk::host::free(row1.item_key as *mut c_void);
    edk::host::free(row1.note as *mut c_void);
    edk::host::free(out_row.item_key as *mut c_void);
}
