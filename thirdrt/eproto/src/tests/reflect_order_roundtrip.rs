use core::ffi::{c_char, c_void, CStr};
use core::mem::{offset_of, size_of};
use core::ptr;

use edk::abi::*;

use crate::wire::{
    write_fixed64, write_tag, write_varint, PbMessage, WIRE_FIXED64, WIRE_VARINT,
};

use super::{make_bin, make_field, setup_mock_host};

// ========================================================================
// 4. 静态反射 PB编码结构 <-> PB解码到结构 完整往返测试
//    （含嵌套结构体、结构体数组、标量数组、@字段号、@PB类型="sint64"、@忽略PB、unpacked 兼容）
// ========================================================================

#[repr(C, packed)]
struct TestItem {
    sku: *mut c_char,
    qty: i32,
    price: f64,
}

#[repr(C, packed)]
struct TestOrder {
    order_id: i64,               // @字段号 10, @PB类型 "sint64"
    customer: *mut c_char,       // @字段号 2
    secret: *mut c_char,         // @忽略PB 真
    flags_byte: u32,             // 非数组 BYTE 提升为 4B u32 槽位（无 @字段号 -> 回退序号 4）
    short_val: i32,              // 非数组 SHORT 提升为 4B i32 槽位 (@字段号 5)
    fixed_crc: u32,              // @字段号 6, @PB类型 "fixed32"
    ratio: f32,                  // @字段号 7
    paid: Bool,                  // @字段号 8
    raw_sig: *mut u8,            // @字段号 9 (SDT_BIN)
    primary_item: *mut TestItem, // @字段号 11 (嵌套 STRUCT)
    scores: *mut u8,             // @字段号 12 (i32[])
    tags: *mut u8,               // @字段号 13 (TEXT[])
    items: *mut u8,              // @字段号 14 (TestItem[])
}

unsafe extern "C" fn test_item_new(slot: *mut *mut c_void) {
    let p = edk::host::alloc(size_of::<TestItem>()) as *mut TestItem;
    ptr::write_bytes(p as *mut u8, 0, size_of::<TestItem>());
    *slot = p as *mut c_void;
}

unsafe extern "C" fn test_item_release(slot: *mut *mut c_void) {
    let p = *slot as *mut TestItem;
    if !p.is_null() {
        let sku = ptr::read_unaligned(ptr::addr_of!((*p).sku));
        if !sku.is_null() {
            edk::host::free(sku as *mut c_void);
        }
        edk::host::free(p as *mut c_void);
        *slot = ptr::null_mut();
    }
}

unsafe extern "C" fn test_order_new(slot: *mut *mut c_void) {
    let p = edk::host::alloc(size_of::<TestOrder>()) as *mut TestOrder;
    ptr::write_bytes(p as *mut u8, 0, size_of::<TestOrder>());
    *slot = p as *mut c_void;
}

#[test]
fn reflect_struct_encode_and_decode_full_roundtrip() {
    let _lock = setup_mock_host();
    let cmds = &crate::commands::COMMANDS;

    let item_a1 = [ReflectAttrKv {
        name_utf8: c"字段号".as_ptr(),
        value_utf8: c"1".as_ptr(),
    }];
    let item_a2 = [ReflectAttrKv {
        name_utf8: c"字段号".as_ptr(),
        value_utf8: c"2".as_ptr(),
    }];
    let item_a3 = [ReflectAttrKv {
        name_utf8: c"字段号".as_ptr(),
        value_utf8: c"3".as_ptr(),
    }];
    let item_fields = [
        make_field(
            c"sku",
            offset_of!(TestItem, sku),
            size_of::<*mut c_char>(),
            0,
            reflect_type::TEXT,
            0,
            ptr::null(),
            &item_a1,
        ),
        make_field(
            c"qty",
            offset_of!(TestItem, qty),
            4,
            0,
            reflect_type::INT,
            0,
            ptr::null(),
            &item_a2,
        ),
        make_field(
            c"price",
            offset_of!(TestItem, price),
            8,
            0,
            reflect_type::DOUBLE,
            0,
            ptr::null(),
            &item_a3,
        ),
    ];
    let item_desc = ReflectStructDesc {
        name_utf8: c"订单项".as_ptr(),
        fields: item_fields.as_ptr(),
        new_fn: Some(test_item_new),
        release_fn: Some(test_item_release),
        abi_version: REFLECT_ABI_VERSION,
        struct_size: size_of::<ReflectStructDesc>() as u32,
        type_id: 0x4100_0102,
        byte_size: size_of::<TestItem>() as u32,
        field_count: item_fields.len() as u32,
        flags: 0,
        attrs: ptr::null(),
        attr_count: 0,
        field_size: size_of::<ReflectFieldDesc>() as u32,
    };

    let a_order_id = [
        ReflectAttrKv {
            name_utf8: c"字段号".as_ptr(),
            value_utf8: c"10".as_ptr(),
        },
        ReflectAttrKv {
            name_utf8: c"PB类型".as_ptr(),
            value_utf8: c"sint64".as_ptr(),
        },
    ];
    let a_customer = [ReflectAttrKv {
        name_utf8: c"字段号".as_ptr(),
        value_utf8: c"2".as_ptr(),
    }];
    let a_secret = [ReflectAttrKv {
        name_utf8: c"忽略PB".as_ptr(),
        value_utf8: c"真".as_ptr(),
    }];
    let a_short = [ReflectAttrKv {
        name_utf8: c"字段号".as_ptr(),
        value_utf8: c"5".as_ptr(),
    }];
    let a_crc = [
        ReflectAttrKv {
            name_utf8: c"字段号".as_ptr(),
            value_utf8: c"6".as_ptr(),
        },
        ReflectAttrKv {
            name_utf8: c"PB类型".as_ptr(),
            value_utf8: c"fixed32".as_ptr(),
        },
    ];
    let a_ratio = [ReflectAttrKv {
        name_utf8: c"字段号".as_ptr(),
        value_utf8: c"7".as_ptr(),
    }];
    let a_paid = [ReflectAttrKv {
        name_utf8: c"字段号".as_ptr(),
        value_utf8: c"8".as_ptr(),
    }];
    let a_sig = [ReflectAttrKv {
        name_utf8: c"字段号".as_ptr(),
        value_utf8: c"9".as_ptr(),
    }];
    let a_primary = [ReflectAttrKv {
        name_utf8: c"字段号".as_ptr(),
        value_utf8: c"11".as_ptr(),
    }];
    let a_scores = [ReflectAttrKv {
        name_utf8: c"字段号".as_ptr(),
        value_utf8: c"12".as_ptr(),
    }];
    let a_tags = [ReflectAttrKv {
        name_utf8: c"字段号".as_ptr(),
        value_utf8: c"13".as_ptr(),
    }];
    let a_items = [ReflectAttrKv {
        name_utf8: c"字段号".as_ptr(),
        value_utf8: c"14".as_ptr(),
    }];

    let order_pkg = [ReflectAttrKv {
        name_utf8: c"PB包名".as_ptr(),
        value_utf8: c"shop.v1".as_ptr(),
    }];
    let order_fields = [
        make_field(
            c"订单号",
            offset_of!(TestOrder, order_id),
            8,
            0,
            reflect_type::INT64,
            0,
            ptr::null(),
            &a_order_id,
        ),
        make_field(
            c"客户",
            offset_of!(TestOrder, customer),
            size_of::<*mut c_char>(),
            0,
            reflect_type::TEXT,
            0,
            ptr::null(),
            &a_customer,
        ),
        make_field(
            c"内部密钥",
            offset_of!(TestOrder, secret),
            size_of::<*mut c_char>(),
            0,
            reflect_type::TEXT,
            0,
            ptr::null(),
            &a_secret,
        ),
        make_field(
            c"标志字节",
            offset_of!(TestOrder, flags_byte),
            1,
            0,
            reflect_type::BYTE,
            0,
            ptr::null(),
            &[],
        ),
        make_field(
            c"短整",
            offset_of!(TestOrder, short_val),
            2,
            0,
            reflect_type::SHORT,
            0,
            ptr::null(),
            &a_short,
        ),
        make_field(
            c"校验码",
            offset_of!(TestOrder, fixed_crc),
            4,
            0,
            reflect_type::UINT32,
            0,
            ptr::null(),
            &a_crc,
        ),
        make_field(
            c"折扣率",
            offset_of!(TestOrder, ratio),
            4,
            0,
            reflect_type::FLOAT,
            0,
            ptr::null(),
            &a_ratio,
        ),
        make_field(
            c"已支付",
            offset_of!(TestOrder, paid),
            4,
            0,
            reflect_type::BOOL,
            0,
            ptr::null(),
            &a_paid,
        ),
        make_field(
            c"签名",
            offset_of!(TestOrder, raw_sig),
            size_of::<*mut u8>(),
            0,
            reflect_type::BIN,
            0,
            ptr::null(),
            &a_sig,
        ),
        make_field(
            c"主商品",
            offset_of!(TestOrder, primary_item),
            size_of::<*mut c_void>(),
            0,
            reflect_type::STRUCT,
            0,
            &item_desc,
            &a_primary,
        ),
        make_field(
            c"评分",
            offset_of!(TestOrder, scores),
            4,
            reflect_field_flag::IS_ARRAY,
            reflect_type::INT,
            1,
            ptr::null(),
            &a_scores,
        ),
        make_field(
            c"标签",
            offset_of!(TestOrder, tags),
            size_of::<*mut c_char>(),
            reflect_field_flag::IS_ARRAY,
            reflect_type::TEXT,
            1,
            ptr::null(),
            &a_tags,
        ),
        make_field(
            c"明细列表",
            offset_of!(TestOrder, items),
            size_of::<*mut c_void>(),
            reflect_field_flag::IS_ARRAY,
            reflect_type::STRUCT,
            1,
            &item_desc,
            &a_items,
        ),
    ];
    let order_desc = ReflectStructDesc {
        name_utf8: c"订单".as_ptr(),
        fields: order_fields.as_ptr(),
        new_fn: Some(test_order_new),
        release_fn: None,
        abi_version: REFLECT_ABI_VERSION,
        struct_size: size_of::<ReflectStructDesc>() as u32,
        type_id: 0x4100_0101,
        byte_size: size_of::<TestOrder>() as u32,
        field_count: order_fields.len() as u32,
        flags: 0,
        attrs: order_pkg.as_ptr(),
        attr_count: order_pkg.len() as u32,
        field_size: size_of::<ReflectFieldDesc>() as u32,
    };

    unsafe {
        let mut primary = TestItem {
            sku: edk::host::clone_text("BOOK-001"),
            qty: 2,
            price: 49.5,
        };
        let mut arr_item1 = TestItem {
            sku: edk::host::clone_text("PEN-01"),
            qty: 10,
            price: 2.25,
        };
        let mut arr_item2 = TestItem {
            sku: edk::host::clone_text("PAD-02"),
            qty: 1,
            price: 199.0,
        };

        let scores_ary = edk::host::clone_array(&[100i32, -50, 200]) as *mut u8;
        let tags_ary = edk::host::clone_text_array(&["VIP", "加急"]) as *mut u8;

        let items_ary = edk::host::alloc(8 + 2 * size_of::<*mut c_void>()) as *mut u8;
        ptr::write_unaligned(items_ary as *mut i32, 1);
        ptr::write_unaligned(items_ary.add(4) as *mut i32, 2);
        ptr::write_unaligned(items_ary.add(8) as *mut *mut TestItem, &mut arr_item1);
        ptr::write_unaligned(
            items_ary.add(8 + size_of::<*mut c_void>()) as *mut *mut TestItem,
            &mut arr_item2,
        );

        let src_order = TestOrder {
            order_id: -9876543210,
            customer: edk::host::clone_text("李四"),
            secret: edk::host::clone_text("SHOULD_BE_IGNORED"),
            flags_byte: 0xAB,
            short_val: -321,
            fixed_crc: 0xCAFE_BABE,
            ratio: 0.85,
            paid: 1,
            raw_sig: edk::host::clone_bin(&[0x11, 0x22, 0x33]),
            primary_item: &mut primary,
            scores: scores_ary,
            tags: tags_ary,
            items: items_ary,
        };

        // 构造非 BY_REF ReflectStructArg 调用 PB编码结构 (slot 43)
        let enc_sarg = ReflectStructArg {
            desc: &order_desc,
            data: &src_order as *const TestOrder as *mut c_void,
            abi_version: REFLECT_ABI_VERSION,
            struct_size: size_of::<ReflectStructArg>() as u32,
            type_id: 0x4100_0101,
            flags: reflect_struct_arg_flag::NONE,
        };
        let mut arg_enc = MDataInf::zeroed();
        arg_enc.dt_data_type = SDT_UINT64;
        arg_enc.value.uint64_val = (&enc_sarg as *const ReflectStructArg) as usize as u64;
        let mut ret = MDataInf::zeroed();
        (cmds[43].func)(&mut ret, 1, &mut arg_enc);
        let encoded_bin = ret.value.bin_ptr;
        assert!(!encoded_bin.is_null());
        let wire_bytes = edk::marshal::bin_to_slice(encoded_bin).to_vec();
        assert!(!wire_bytes.is_empty());

        // 验证 @PB类型="sint64" 确实用了 ZigZag、@PB类型="fixed32" 确实用了定长、@忽略PB 未出现在 wire 中
        let mut dyn_msg = PbMessage::new();
        dyn_msg.parse_from_bytes(&wire_bytes).unwrap();
        assert_eq!(dyn_msg.get_sint64(10, 0), -9876543210);
        assert_eq!(dyn_msg.get_fixed32(6, 0) as u32, 0xCAFE_BABE);
        assert!(
            !dyn_msg.has_field(3),
            "secret member annotated @忽略PB must not be encoded"
        );
        assert_eq!(
            dyn_msg.get_int(4, 0),
            0xAB,
            "unannotated member falls back to 1-based ordinal 4"
        );

        // 追加未知字段 999 与 unpacked 重复评分 777 验证前向兼容 & packed+unpacked 混合解码
        let mut extended = wire_bytes.clone();
        write_tag(&mut extended, 999, WIRE_FIXED64);
        write_fixed64(&mut extended, 0xDEAD_C0DE);
        write_tag(&mut extended, 12, WIRE_VARINT);
        write_varint(&mut extended, 777);
        let ext_bin = edk::host::clone_bin(&extended);

        // 构造 BY_REF 且初始为 NULL 的槽位调用 PB解码到结构 (slot 44)，验证自动调用 new_fn!
        let mut dst_ptr: *mut c_void = ptr::null_mut();
        let dec_sarg = ReflectStructArg {
            desc: &order_desc,
            data: (&mut dst_ptr as *mut *mut c_void) as *mut c_void,
            abi_version: REFLECT_ABI_VERSION,
            struct_size: size_of::<ReflectStructArg>() as u32,
            type_id: 0x4100_0101,
            flags: reflect_struct_arg_flag::BY_REF,
        };
        let mut arg_dec_s = MDataInf::zeroed();
        arg_dec_s.dt_data_type = SDT_UINT64;
        arg_dec_s.value.uint64_val = (&dec_sarg as *const ReflectStructArg) as usize as u64;
        let mut dec_args = [make_bin(ext_bin), arg_dec_s];
        (cmds[44].func)(&mut ret, 2, dec_args.as_mut_ptr());
        assert_eq!({ ret.value.bool_val }, 1, "PB解码到结构 should succeed");
        assert!(
            !dst_ptr.is_null(),
            "root struct should be auto-allocated via new_fn"
        );

        let dst = &*(dst_ptr as *const TestOrder);
        assert_eq!(ptr::read_unaligned(ptr::addr_of!(dst.order_id)), -9876543210);
        let dst_customer: *mut c_char = ptr::read_unaligned(ptr::addr_of!(dst.customer));
        assert_eq!(CStr::from_ptr(dst_customer).to_str().unwrap(), "李四");
        assert!(ptr::read_unaligned(ptr::addr_of!(dst.secret)).is_null());
        assert_eq!(ptr::read_unaligned(ptr::addr_of!(dst.flags_byte)), 0xAB);
        assert_eq!(ptr::read_unaligned(ptr::addr_of!(dst.short_val)), -321);
        assert_eq!(ptr::read_unaligned(ptr::addr_of!(dst.fixed_crc)), 0xCAFE_BABE);
        assert_eq!(ptr::read_unaligned(ptr::addr_of!(dst.ratio)), 0.85);
        assert_eq!(ptr::read_unaligned(ptr::addr_of!(dst.paid)), 1);
        let dst_sig: *mut u8 = ptr::read_unaligned(ptr::addr_of!(dst.raw_sig));
        assert_eq!(edk::marshal::bin_to_slice(dst_sig), &[0x11, 0x22, 0x33]);

        // 校验嵌套主商品
        let dp = ptr::read_unaligned(ptr::addr_of!(dst.primary_item));
        assert!(!dp.is_null());
        let dp_sku: *mut c_char = ptr::read_unaligned(ptr::addr_of!((*dp).sku));
        assert_eq!(CStr::from_ptr(dp_sku).to_str().unwrap(), "BOOK-001");
        assert_eq!(ptr::read_unaligned(ptr::addr_of!((*dp).qty)), 2);
        assert_eq!(ptr::read_unaligned(ptr::addr_of!((*dp).price)), 49.5);

        // 校验标量数组（原 packed 3 项 + 追加 unpacked 777 = 4 项！）
        let ds = ptr::read_unaligned(ptr::addr_of!(dst.scores));
        assert_eq!(ptr::read_unaligned(ds as *const i32), 1);
        assert_eq!(ptr::read_unaligned(ds.add(4) as *const i32), 4);
        assert_eq!(ptr::read_unaligned(ds.add(8) as *const i32), 100);
        assert_eq!(ptr::read_unaligned(ds.add(12) as *const i32), -50);
        assert_eq!(ptr::read_unaligned(ds.add(16) as *const i32), 200);
        assert_eq!(ptr::read_unaligned(ds.add(20) as *const i32), 777);

        // 校验文本数组
        let dt = ptr::read_unaligned(ptr::addr_of!(dst.tags));
        assert_eq!(ptr::read_unaligned(dt.add(4) as *const i32), 2);
        let t0 = ptr::read_unaligned(dt.add(8) as *const *mut c_char);
        let t1 = ptr::read_unaligned(dt.add(8 + size_of::<*mut c_char>()) as *const *mut c_char);
        assert_eq!(CStr::from_ptr(t0).to_str().unwrap(), "VIP");
        assert_eq!(CStr::from_ptr(t1).to_str().unwrap(), "加急");

        // 校验结构体数组
        let di = ptr::read_unaligned(ptr::addr_of!(dst.items));
        assert_eq!(ptr::read_unaligned(di.add(4) as *const i32), 2);
        let i0 = ptr::read_unaligned(di.add(8) as *const *mut TestItem);
        let i1 =
            ptr::read_unaligned(di.add(8 + size_of::<*mut c_void>()) as *const *mut TestItem);
        let i0_sku: *mut c_char = ptr::read_unaligned(ptr::addr_of!((*i0).sku));
        assert_eq!(CStr::from_ptr(i0_sku).to_str().unwrap(), "PEN-01");
        assert_eq!(ptr::read_unaligned(ptr::addr_of!((*i0).qty)), 10);
        assert_eq!(ptr::read_unaligned(ptr::addr_of!((*i1).price)), 199.0);

        // 校验解码畸形数据返回假且 PB取最后错误 (slot 45) 有详细文本
        let bad_wire = edk::host::clone_bin(&[0x12, 0xFF, 0x01]);
        let mut bad_dec = [make_bin(bad_wire), arg_dec_s];
        (cmds[44].func)(&mut ret, 2, bad_dec.as_mut_ptr());
        assert_eq!({ ret.value.bool_val }, 0);
        (cmds[45].func)(&mut ret, 0, ptr::null_mut());
        let ge = ret.value.text_ptr;
        assert!(!CStr::from_ptr(ge).to_str().unwrap().is_empty());
        edk::host::free(ge as *mut c_void);
        edk::host::free(bad_wire as *mut c_void);

        // 清理全部测试堆分配
        edk::host::free(encoded_bin as *mut c_void);
        edk::host::free(ext_bin as *mut c_void);
        edk::host::free(ptr::read_unaligned(ptr::addr_of!(src_order.customer)) as *mut c_void);
        edk::host::free(ptr::read_unaligned(ptr::addr_of!(src_order.secret)) as *mut c_void);
        edk::host::free(ptr::read_unaligned(ptr::addr_of!(src_order.raw_sig)) as *mut c_void);
        edk::host::free(ptr::read_unaligned(ptr::addr_of!(primary.sku)) as *mut c_void);
        edk::host::free(ptr::read_unaligned(ptr::addr_of!(arr_item1.sku)) as *mut c_void);
        edk::host::free(ptr::read_unaligned(ptr::addr_of!(arr_item2.sku)) as *mut c_void);
        edk::host::free(scores_ary as *mut c_void);
        let st0 = ptr::read_unaligned(tags_ary.add(8) as *const *mut c_void);
        let st1 =
            ptr::read_unaligned(tags_ary.add(8 + size_of::<*mut c_char>()) as *const *mut c_void);
        edk::host::free(st0);
        edk::host::free(st1);
        edk::host::free(tags_ary as *mut c_void);
        edk::host::free(items_ary as *mut c_void);

        edk::host::free(ptr::read_unaligned(ptr::addr_of!(dst.customer)) as *mut c_void);
        edk::host::free(ptr::read_unaligned(ptr::addr_of!(dst.raw_sig)) as *mut c_void);
        let mut dp_slot = dp as *mut c_void;
        test_item_release(&mut dp_slot);
        edk::host::free(ds as *mut c_void);
        edk::host::free(t0 as *mut c_void);
        edk::host::free(t1 as *mut c_void);
        edk::host::free(dt as *mut c_void);
        let mut i0_slot = i0 as *mut c_void;
        let mut i1_slot = i1 as *mut c_void;
        test_item_release(&mut i0_slot);
        test_item_release(&mut i1_slot);
        edk::host::free(di as *mut c_void);
        edk::host::free(dst_ptr);
    }
}
