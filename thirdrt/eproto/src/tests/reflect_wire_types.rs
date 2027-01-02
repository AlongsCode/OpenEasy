use core::ffi::c_void;
use core::mem::{offset_of, size_of};
use core::ptr;

use edk::abi::*;

use super::{make_bin, make_field, setup_mock_host};

#[test]
fn reflect_codec_all_pb_types_scalar_arrays_and_error_guards() {
    let _lock = setup_mock_host();
    let cmds = &crate::commands::COMMANDS;

    #[repr(C, packed)]
    struct AllWireStruct {
        s32: i32,
        sf32: i32,
        f64_u: u64,
        sf64: i64,
        raw_bytes: *mut u8, // BYTE[] with @PB类型="bytes"
        shorts: *mut u8,    // SHORT[] packed
        floats: *mut u8,    // FLOAT[] packed
        bools: *mut u8,     // BOOL[] packed
        bins: *mut u8,      // BIN[]
    }

    let a1 = [
        ReflectAttrKv {
            name_utf8: c"字段号".as_ptr(),
            value_utf8: c"1".as_ptr(),
        },
        ReflectAttrKv {
            name_utf8: c"PB类型".as_ptr(),
            value_utf8: c"sint32".as_ptr(),
        },
    ];
    let a2 = [
        ReflectAttrKv {
            name_utf8: c"字段号".as_ptr(),
            value_utf8: c"2".as_ptr(),
        },
        ReflectAttrKv {
            name_utf8: c"PB类型".as_ptr(),
            value_utf8: c"sfixed32".as_ptr(),
        },
    ];
    let a3 = [
        ReflectAttrKv {
            name_utf8: c"字段号".as_ptr(),
            value_utf8: c"3".as_ptr(),
        },
        ReflectAttrKv {
            name_utf8: c"PB类型".as_ptr(),
            value_utf8: c"fixed64".as_ptr(),
        },
    ];
    let a4 = [
        ReflectAttrKv {
            name_utf8: c"字段号".as_ptr(),
            value_utf8: c"4".as_ptr(),
        },
        ReflectAttrKv {
            name_utf8: c"PB类型".as_ptr(),
            value_utf8: c"sfixed64".as_ptr(),
        },
    ];
    let a5 = [
        ReflectAttrKv {
            name_utf8: c"字段号".as_ptr(),
            value_utf8: c"5".as_ptr(),
        },
        ReflectAttrKv {
            name_utf8: c"PB类型".as_ptr(),
            value_utf8: c"bytes".as_ptr(),
        },
    ];
    let a6 = [ReflectAttrKv {
        name_utf8: c"字段号".as_ptr(),
        value_utf8: c"6".as_ptr(),
    }];
    let a7 = [ReflectAttrKv {
        name_utf8: c"字段号".as_ptr(),
        value_utf8: c"7".as_ptr(),
    }];
    let a8 = [ReflectAttrKv {
        name_utf8: c"字段号".as_ptr(),
        value_utf8: c"8".as_ptr(),
    }];
    let a9 = [ReflectAttrKv {
        name_utf8: c"字段号".as_ptr(),
        value_utf8: c"9".as_ptr(),
    }];

    let fields = [
        make_field(
            c"s32",
            offset_of!(AllWireStruct, s32),
            4,
            0,
            reflect_type::INT,
            0,
            ptr::null(),
            &a1,
        ),
        make_field(
            c"sf32",
            offset_of!(AllWireStruct, sf32),
            4,
            0,
            reflect_type::INT,
            0,
            ptr::null(),
            &a2,
        ),
        make_field(
            c"f64_u",
            offset_of!(AllWireStruct, f64_u),
            8,
            0,
            reflect_type::UINT64,
            0,
            ptr::null(),
            &a3,
        ),
        make_field(
            c"sf64",
            offset_of!(AllWireStruct, sf64),
            8,
            0,
            reflect_type::INT64,
            0,
            ptr::null(),
            &a4,
        ),
        make_field(
            c"raw_bytes",
            offset_of!(AllWireStruct, raw_bytes),
            1,
            reflect_field_flag::IS_ARRAY,
            reflect_type::BYTE,
            1,
            ptr::null(),
            &a5,
        ),
        make_field(
            c"shorts",
            offset_of!(AllWireStruct, shorts),
            2,
            reflect_field_flag::IS_ARRAY,
            reflect_type::SHORT,
            1,
            ptr::null(),
            &a6,
        ),
        make_field(
            c"floats",
            offset_of!(AllWireStruct, floats),
            4,
            reflect_field_flag::IS_ARRAY,
            reflect_type::FLOAT,
            1,
            ptr::null(),
            &a7,
        ),
        make_field(
            c"bools",
            offset_of!(AllWireStruct, bools),
            4,
            reflect_field_flag::IS_ARRAY,
            reflect_type::BOOL,
            1,
            ptr::null(),
            &a8,
        ),
        make_field(
            c"bins",
            offset_of!(AllWireStruct, bins),
            size_of::<*mut u8>(),
            reflect_field_flag::IS_ARRAY,
            reflect_type::BIN,
            1,
            ptr::null(),
            &a9,
        ),
    ];
    let desc = ReflectStructDesc {
        name_utf8: c"全类型结构".as_ptr(),
        fields: fields.as_ptr(),
        new_fn: None,
        release_fn: None,
        abi_version: REFLECT_ABI_VERSION,
        struct_size: size_of::<ReflectStructDesc>() as u32,
        type_id: 0x4100_0201,
        byte_size: size_of::<AllWireStruct>() as u32,
        field_count: fields.len() as u32,
        flags: 0,
        attrs: ptr::null(),
        attr_count: 0,
        field_size: size_of::<ReflectFieldDesc>() as u32,
    };

    unsafe {
        let src = AllWireStruct {
            s32: -45678,
            sf32: -999999,
            f64_u: 0xFEDC_BA98_7654_3210,
            sf64: -0x1234_5678_9ABC,
            raw_bytes: edk::host::clone_array(&[1u8, 2, 3, 4]) as *mut u8,
            shorts: edk::host::clone_array(&[-10i16, 0, 32000]) as *mut u8,
            floats: edk::host::clone_array(&[1.5f32, -2.25f32]) as *mut u8,
            bools: edk::host::clone_bool_array(&[true, false, true]) as *mut u8,
            bins: edk::host::clone_bin_array(&[&[9u8, 8][..], &[7u8][..]]) as *mut u8,
        };

        let enc_sarg = ReflectStructArg {
            desc: &desc,
            data: &src as *const AllWireStruct as *mut c_void,
            abi_version: REFLECT_ABI_VERSION,
            struct_size: size_of::<ReflectStructArg>() as u32,
            type_id: 0x4100_0201,
            flags: reflect_struct_arg_flag::NONE,
        };
        let mut arg_enc = MDataInf::zeroed();
        arg_enc.dt_data_type = SDT_UINT64;
        arg_enc.value.uint64_val = (&enc_sarg as *const ReflectStructArg) as usize as u64;
        let mut ret = MDataInf::zeroed();
        (cmds[43].func)(&mut ret, 1, &mut arg_enc);
        let enc_bin = ret.value.bin_ptr;
        assert!(!edk::marshal::bin_to_slice(enc_bin).is_empty());

        // 测试无 new_fn 时通过 byte_size 自动分配并解码
        let mut dst_ptr: *mut c_void = ptr::null_mut();
        let dec_sarg = ReflectStructArg {
            desc: &desc,
            data: (&mut dst_ptr as *mut *mut c_void) as *mut c_void,
            abi_version: REFLECT_ABI_VERSION,
            struct_size: size_of::<ReflectStructArg>() as u32,
            type_id: 0x4100_0201,
            flags: reflect_struct_arg_flag::BY_REF,
        };
        let mut arg_dec = MDataInf::zeroed();
        arg_dec.dt_data_type = SDT_UINT64;
        arg_dec.value.uint64_val = (&dec_sarg as *const ReflectStructArg) as usize as u64;
        let mut dargs = [make_bin(enc_bin), arg_dec];
        (cmds[44].func)(&mut ret, 2, dargs.as_mut_ptr());
        assert_eq!({ ret.value.bool_val }, 1);
        let dst = &*(dst_ptr as *const AllWireStruct);
        assert_eq!(ptr::read_unaligned(ptr::addr_of!(dst.s32)), -45678);
        assert_eq!(ptr::read_unaligned(ptr::addr_of!(dst.sf32)), -999999);
        assert_eq!(
            ptr::read_unaligned(ptr::addr_of!(dst.f64_u)),
            0xFEDC_BA98_7654_3210
        );
        assert_eq!(
            ptr::read_unaligned(ptr::addr_of!(dst.sf64)),
            -0x1234_5678_9ABC
        );

        let drb = ptr::read_unaligned(ptr::addr_of!(dst.raw_bytes));
        assert_eq!(ptr::read_unaligned(drb.add(4) as *const i32), 4);
        assert_eq!(core::slice::from_raw_parts(drb.add(8), 4), &[1, 2, 3, 4]);

        let dsh = ptr::read_unaligned(ptr::addr_of!(dst.shorts));
        assert_eq!(ptr::read_unaligned(dsh.add(4) as *const i32), 3);
        assert_eq!(ptr::read_unaligned(dsh.add(8) as *const i16), -10);
        assert_eq!(ptr::read_unaligned(dsh.add(12) as *const i16), 32000);

        let dfl = ptr::read_unaligned(ptr::addr_of!(dst.floats));
        assert_eq!(ptr::read_unaligned(dfl.add(8) as *const f32), 1.5);
        assert_eq!(ptr::read_unaligned(dfl.add(12) as *const f32), -2.25);

        let dbl = ptr::read_unaligned(ptr::addr_of!(dst.bools));
        assert_eq!(ptr::read_unaligned(dbl.add(8) as *const i32), 1);
        assert_eq!(ptr::read_unaligned(dbl.add(12) as *const i32), 0);
        assert_eq!(ptr::read_unaligned(dbl.add(16) as *const i32), 1);

        let dbi = ptr::read_unaligned(ptr::addr_of!(dst.bins));
        assert_eq!(ptr::read_unaligned(dbi.add(4) as *const i32), 2);
        let b0 = ptr::read_unaligned(dbi.add(8) as *const *mut u8);
        let b1 = ptr::read_unaligned(dbi.add(8 + size_of::<*mut u8>()) as *const *mut u8);
        assert_eq!(edk::marshal::bin_to_slice(b0), &[9, 8]);
        assert_eq!(edk::marshal::bin_to_slice(b1), &[7]);

        // 非法 @字段号 = 0 必须报错
        let bad_attr = [ReflectAttrKv {
            name_utf8: c"字段号".as_ptr(),
            value_utf8: c"0".as_ptr(),
        }];
        let bad_fields = [make_field(
            c"x",
            0,
            4,
            0,
            reflect_type::INT,
            0,
            ptr::null(),
            &bad_attr,
        )];
        let bad_desc = ReflectStructDesc {
            name_utf8: c"坏结构".as_ptr(),
            fields: bad_fields.as_ptr(),
            new_fn: None,
            release_fn: None,
            abi_version: REFLECT_ABI_VERSION,
            struct_size: size_of::<ReflectStructDesc>() as u32,
            type_id: 0x4100_0202,
            byte_size: 4,
            field_count: 1,
            flags: 0,
            attrs: ptr::null(),
            attr_count: 0,
            field_size: size_of::<ReflectFieldDesc>() as u32,
        };
        let dummy = 1i32;
        let bad_sarg = ReflectStructArg {
            desc: &bad_desc,
            data: &dummy as *const i32 as *mut c_void,
            abi_version: REFLECT_ABI_VERSION,
            struct_size: size_of::<ReflectStructArg>() as u32,
            type_id: 0x4100_0202,
            flags: reflect_struct_arg_flag::NONE,
        };
        let parsed_bad = edk::reflect::StructArgRef::from_ptr(&bad_sarg).unwrap();
        assert!(crate::struct_codec::encode_struct_arg(parsed_bad).is_err());

        // 清理
        edk::host::free(enc_bin as *mut c_void);
        edk::host::free(ptr::read_unaligned(ptr::addr_of!(src.raw_bytes)) as *mut c_void);
        edk::host::free(ptr::read_unaligned(ptr::addr_of!(src.shorts)) as *mut c_void);
        edk::host::free(ptr::read_unaligned(ptr::addr_of!(src.floats)) as *mut c_void);
        edk::host::free(ptr::read_unaligned(ptr::addr_of!(src.bools)) as *mut c_void);
        let sbins = ptr::read_unaligned(ptr::addr_of!(src.bins));
        edk::host::free(ptr::read_unaligned(sbins.add(8) as *const *mut c_void));
        edk::host::free(
            ptr::read_unaligned(sbins.add(8 + size_of::<*mut u8>()) as *const *mut c_void),
        );
        edk::host::free(sbins as *mut c_void);
        edk::host::free(drb as *mut c_void);
        edk::host::free(dsh as *mut c_void);
        edk::host::free(dfl as *mut c_void);
        edk::host::free(dbl as *mut c_void);
        edk::host::free(b0 as *mut c_void);
        edk::host::free(b1 as *mut c_void);
        edk::host::free(dbi as *mut c_void);
        edk::host::free(dst_ptr);
    }
}
