use core::ffi::{c_char, c_void, CStr};
use core::mem::size_of;
use core::ptr;

use edk::abi::*;

use crate::wire::{
    decode_zigzag32, decode_zigzag64, encode_zigzag32, encode_zigzag64, validate_message,
    write_bytes_field, write_fixed32, write_tag, write_varint, PbMessage, WIRE_END_GROUP,
    WIRE_FIXED32, WIRE_START_GROUP, WIRE_VARINT,
};

use super::{
    make_bin, make_bool, make_f32, make_f64, make_i64, make_int, make_text, setup_mock_host,
};

// ========================================================================
// 1. 元数据、AttrSchema v2 与 commands.tsv 一致性验证
// ========================================================================

#[test]
fn metadata_attr_schema_v2_and_commands_tsv_parity() {
    let lib = unsafe { &*crate::edk_lib_info() };
    assert_eq!(lib.cmd_count as usize, crate::commands::COMMANDS.len());
    assert_eq!(lib.cmd_count, 47);
    assert_eq!(lib.data_type_count, 1);
    assert_eq!(lib.major_version, 1);
    assert_eq!(lib.minor_version, 0);
    assert_eq!(lib.build_number, 0);
    assert_eq!(lib.rq_sys_major_ver, 6);
    assert_eq!(lib.rq_sys_minor_ver, 0);
    assert_eq!(lib.rq_sys_krnl_lib_major_ver, 1);
    assert_eq!(lib.rq_sys_krnl_lib_minor_ver, 0);
    unsafe {
        assert_eq!(
            CStr::from_ptr(lib.guid).to_str().unwrap(),
            "e7f4a2198c3d4b6ea10592f834c6d701"
        );
        assert_eq!(CStr::from_ptr(lib.name).to_str().unwrap(), "Protobuf支持库");

        // 检查 PB消息 类型元数据
        let ty = &crate::types::TYPES[0];
        assert_eq!(ty.cmd_count, 43);
        assert_eq!(ty.element_count, 1);
        assert_eq!((*ty.element_begin).data_type, SDT_INT_PTR);

        // 检查 NAS_GET_ATTR_SCHEMA 回调返回 v2 AttrSchemaTable
        let ret_ptr = crate::eproto_on_notify(NotifyLib::NAS_GET_ATTR_SCHEMA, 0, 0);
        assert!(ret_ptr != 0 && ret_ptr != notify_result::ERR);
        let tbl = &*(ret_ptr as *const AttrSchemaTable);
        assert_eq!(tbl.abi_version, ATTR_SCHEMA_ABI_VERSION);
        assert_eq!(tbl.struct_size, size_of::<AttrSchemaTable>() as u32);
        assert_eq!(tbl.item_size, size_of::<AttrSchemaItem>() as u32);
        assert_eq!(tbl.reserved, 0);
        assert_eq!(tbl.count, 4);
        let items = core::slice::from_raw_parts(tbl.items, tbl.count as usize);
        assert_eq!(CStr::from_ptr(items[0].name_utf8).to_str().unwrap(), "字段号");
        assert_eq!(
            CStr::from_ptr(items[0].alias_utf8).to_str().unwrap(),
            "pb_tag"
        );
        assert_eq!(items[0].target_mask, attr_target_mask::MEMBER);
        assert_eq!(items[0].value_kind, attr_value_kind::INT);
        assert_eq!(
            items[0].flags,
            attr_schema_flags::REQUIRED | attr_schema_flags::POSITIVE
        );
        assert_eq!(items[0].hook_cmd_slot, NO_HOOK_CMD_SLOT);

        assert_eq!(CStr::from_ptr(items[1].name_utf8).to_str().unwrap(), "PB类型");
        assert_eq!(
            CStr::from_ptr(items[1].alias_utf8).to_str().unwrap(),
            "pb_type"
        );
        assert_eq!(items[1].target_mask, attr_target_mask::MEMBER);
        assert_eq!(items[1].value_kind, attr_value_kind::ENUM);

        assert_eq!(CStr::from_ptr(items[2].name_utf8).to_str().unwrap(), "忽略PB");
        assert_eq!(
            CStr::from_ptr(items[2].alias_utf8).to_str().unwrap(),
            "pb_ignore"
        );
        assert_eq!(items[2].target_mask, attr_target_mask::MEMBER);
        assert_eq!(items[2].value_kind, attr_value_kind::BOOL);

        assert_eq!(CStr::from_ptr(items[3].name_utf8).to_str().unwrap(), "PB包名");
        assert_eq!(
            CStr::from_ptr(items[3].alias_utf8).to_str().unwrap(),
            "pb_package"
        );
        assert_eq!(items[3].target_mask, attr_target_mask::DATA_TYPE);
        assert_eq!(items[3].value_kind, attr_value_kind::STRING);

        // 验证 Android 平台位已自动注入
        assert_ne!(
            crate::EXPORTED_COMMANDS[43].info.state.raw() & CommandState::OS_ANDROID.raw(),
            0
        );
        assert_ne!(
            crate::EXPORTED_TYPES[0].state.raw() & DataTypeState::OS_ANDROID.raw(),
            0
        );

        // 验证 commands.tsv 与 COMMANDS 逐槽 1:1 对齐
        let tsv = include_str!("../../commands.tsv");
        let rows: Vec<&str> = tsv
            .lines()
            .skip(1)
            .filter(|l| !l.trim().is_empty())
            .collect();
        assert_eq!(rows.len(), crate::commands::COMMANDS.len());
        for (idx, line) in rows.iter().enumerate() {
            let cols: Vec<&str> = line.split('\t').collect();
            assert_eq!(cols[0].parse::<usize>().unwrap(), idx);
            let cmd = &crate::commands::COMMANDS[idx];
            assert_eq!(CStr::from_ptr(cmd.info.name).to_str().unwrap(), cols[1]);
            assert_eq!(CStr::from_ptr(cmd.symbol).to_str().unwrap(), cols[3]);
            assert!(cols[3].starts_with("eproto_fn"));
        }
    }
}

// ========================================================================
// 2. Wire-Format 全类型单测（含 ZigZag / Packed / Group / 未知字段 / 畸形拒绝）
// ========================================================================

#[test]
fn wire_primitives_zigzag_packed_unknown_and_malformed() {
    // ZigZag 32/64 边界值
    for v in [0i32, -1, 1, -2, 2, i32::MIN, i32::MAX, -123456] {
        assert_eq!(decode_zigzag32(encode_zigzag32(v)), v);
    }
    for v in [0i64, -1, 1, -2, 2, i64::MIN, i64::MAX, -9_876_543_210_123] {
        assert_eq!(decode_zigzag64(encode_zigzag64(v)), v);
    }
    assert_eq!(encode_zigzag32(-1), 1);
    assert_eq!(encode_zigzag64(-1), 1);

    // 标准 Protobuf 示例（官方编码文档 150 -> 08 96 01）
    let mut msg = PbMessage::new();
    msg.set_int(1, 150);
    assert_eq!(msg.encode(), vec![0x08, 0x96, 0x01]);

    // 含全标量、定长、浮点、字符串、字节集、子消息、重复与打包字段
    let mut sub = PbMessage::new();
    sub.set_string(1, "nested-你好");
    sub.set_sint64(2, -9999);

    let mut m = PbMessage::new();
    m.set_int(1, -42);
    m.set_int64(2, i64::MIN);
    m.set_sint64(3, -123_456_789_012);
    m.set_fixed32(4, 0x1234_5678);
    m.set_fixed64(5, 0x1122_3344_5566_7788);
    m.set_float(6, 3.5);
    m.set_double(7, -123.456789);
    m.set_bool(8, true);
    m.set_string(9, "OpenEasy Protobuf");
    m.set_bytes(10, &[0xDE, 0xAD, 0xBE, 0xEF]);
    m.set_sub_message(11, &sub);
    m.add_repeated_int(12, 10);
    m.add_repeated_int(12, -20);
    m.add_repeated_int(12, 30);
    m.add_repeated_string(13, "alpha");
    m.add_repeated_string(13, "beta");

    let encoded = m.encode();
    assert!(validate_message(&encoded).is_ok());

    let mut decoded = PbMessage::new();
    decoded.parse_from_bytes(&encoded).expect("parse ok");
    assert_eq!(decoded.field_count(), 13);
    assert_eq!(decoded.get_int(1, 0), -42);
    assert_eq!(decoded.get_int64(2, 0), i64::MIN);
    assert_eq!(decoded.get_sint64(3, 0), -123_456_789_012);
    assert_eq!(decoded.get_fixed32(4, 0), 0x1234_5678);
    assert_eq!(decoded.get_fixed64(5, 0), 0x1122_3344_5566_7788);
    assert_eq!(decoded.get_float(6, 0.0), 3.5);
    assert_eq!(decoded.get_double(7, 0.0), -123.456789);
    assert!(decoded.get_bool(8, false));
    assert_eq!(decoded.get_string(9, ""), "OpenEasy Protobuf");
    assert_eq!(decoded.get_bytes(10), vec![0xDE, 0xAD, 0xBE, 0xEF]);
    let dsub = decoded.get_sub_message(11);
    assert_eq!(dsub.get_string(1, ""), "nested-你好");
    assert_eq!(dsub.get_sint64(2, 0), -9999);
    assert_eq!(decoded.get_repeated_int(12), vec![10, -20, 30]);
    assert_eq!(decoded.get_repeated_string(13), vec!["alpha", "beta"]);

    // 测试 packed varint 重复字段读取
    let mut packed_payload = Vec::new();
    write_varint(&mut packed_payload, 100);
    write_varint(&mut packed_payload, 200);
    write_varint(&mut packed_payload, (-5i64) as u64);
    let mut wire_packed = Vec::new();
    write_bytes_field(&mut wire_packed, 20, &packed_payload);
    let mut pm = PbMessage::new();
    pm.parse_from_bytes(&wire_packed).unwrap();
    assert_eq!(pm.get_repeated_int(20), vec![100, 200, -5]);

    // 测试 proto2 group 跳过与合法校验
    let mut grp = Vec::new();
    write_tag(&mut grp, 50, WIRE_START_GROUP);
    write_tag(&mut grp, 1, WIRE_VARINT);
    write_varint(&mut grp, 777);
    write_tag(&mut grp, 50, WIRE_END_GROUP);
    write_tag(&mut grp, 2, WIRE_FIXED32);
    write_fixed32(&mut grp, 99);
    assert!(validate_message(&grp).is_ok());

    // 畸形输入必须严格拒绝
    assert!(validate_message(&[0x08, 0x80]).is_err(), "truncated varint");
    assert!(validate_message(&[0x00, 0x01]).is_err(), "field number 0");
    assert!(validate_message(&[0x0E]).is_err(), "invalid wire type 6");
    assert!(validate_message(&[0x0F]).is_err(), "invalid wire type 7");
    assert!(
        validate_message(&[0x12, 0x10, 0x01, 0x02]).is_err(),
        "length OOB"
    );
    assert!(
        validate_message(&[0x0D, 0x01, 0x02]).is_err(),
        "truncated fixed32"
    );
    assert!(
        validate_message(&[0x09, 0x01, 0x02, 0x03]).is_err(),
        "truncated fixed64"
    );
    // 11 字节过长 varint 必须拒绝
    let overlong = [
        0x08, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x01,
    ];
    assert!(validate_message(&overlong).is_err(), "overlong varint");
    // 10 字节但第 10 字节 >= 0x02 必须拒绝
    let bad_tenth = [
        0x08, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x02,
    ];
    assert!(validate_message(&bad_tenth).is_err(), "bad 10th byte");
    // 未配对 END_GROUP 必须拒绝
    let mut bad_grp = Vec::new();
    write_tag(&mut bad_grp, 10, WIRE_END_GROUP);
    assert!(validate_message(&bad_grp).is_err());
}

// ========================================================================
// 3. PB消息 全套 EDK ABI 命令集成测试
// ========================================================================

#[test]
fn pb_message_edk_abi_all_commands_end_to_end() {
    let _lock = setup_mock_host();
    let cmds = &crate::commands::COMMANDS;

    let mut obj_slot: *mut c_void = ptr::null_mut();
    let mut box_ptr: *mut c_void = (&mut obj_slot as *mut *mut c_void) as *mut c_void;
    let mut msg_self = MDataInf::zeroed();
    msg_self.dt_data_type = DT_IS_VAR | local_type(0);
    msg_self.value.pp_compound_data = &mut box_ptr as *mut *mut c_void;

    let mut ret = MDataInf::zeroed();
    unsafe {
        // 0: ctor
        (cmds[0].func)(&mut ret, 1, &mut msg_self);
        assert!(!obj_slot.is_null());

        // 7/8: int
        let mut a = [msg_self, make_int(1), make_int(-12345)];
        (cmds[7].func)(&mut ret, 3, a.as_mut_ptr());
        let mut q = [msg_self, make_int(1), make_int(999)];
        (cmds[8].func)(&mut ret, 3, q.as_mut_ptr());
        assert_eq!({ ret.value.int_val }, -12345);

        // 9/10: int64
        let mut a = [msg_self, make_int(2), make_i64(9_000_000_000_123)];
        (cmds[9].func)(&mut ret, 3, a.as_mut_ptr());
        let mut q = [msg_self, make_int(2)];
        (cmds[10].func)(&mut ret, 2, q.as_mut_ptr());
        assert_eq!({ ret.value.int64_val }, 9_000_000_000_123);

        // 11/12: sint64 (ZigZag)
        let mut a = [msg_self, make_int(3), make_i64(-777_888_999)];
        (cmds[11].func)(&mut ret, 3, a.as_mut_ptr());
        let mut q = [msg_self, make_int(3)];
        (cmds[12].func)(&mut ret, 2, q.as_mut_ptr());
        assert_eq!({ ret.value.int64_val }, -777_888_999);

        // 13/14: fixed32, 15/16: fixed64
        let mut a = [msg_self, make_int(4), make_int(0x0102_0304)];
        (cmds[13].func)(&mut ret, 3, a.as_mut_ptr());
        let mut q = [msg_self, make_int(4)];
        (cmds[14].func)(&mut ret, 2, q.as_mut_ptr());
        assert_eq!({ ret.value.int_val }, 0x0102_0304);

        let mut a = [msg_self, make_int(5), make_i64(0x0102_0304_0506_0708)];
        (cmds[15].func)(&mut ret, 3, a.as_mut_ptr());
        let mut q = [msg_self, make_int(5)];
        (cmds[16].func)(&mut ret, 2, q.as_mut_ptr());
        assert_eq!({ ret.value.int64_val }, 0x0102_0304_0506_0708);

        // 17/18: float, 19/20: double, 21/22: bool
        let mut a = [msg_self, make_int(6), make_f32(1.25)];
        (cmds[17].func)(&mut ret, 3, a.as_mut_ptr());
        let mut q = [msg_self, make_int(6)];
        (cmds[18].func)(&mut ret, 2, q.as_mut_ptr());
        assert_eq!({ ret.value.float_val }, 1.25);

        let mut a = [msg_self, make_int(7), make_f64(-9.875)];
        (cmds[19].func)(&mut ret, 3, a.as_mut_ptr());
        let mut q = [msg_self, make_int(7)];
        (cmds[20].func)(&mut ret, 2, q.as_mut_ptr());
        assert_eq!({ ret.value.double_val }, -9.875);

        let mut a = [msg_self, make_int(8), make_bool(true)];
        (cmds[21].func)(&mut ret, 3, a.as_mut_ptr());
        let mut q = [msg_self, make_int(8)];
        (cmds[22].func)(&mut ret, 2, q.as_mut_ptr());
        assert_eq!({ ret.value.bool_val }, 1);

        // 23/24: string
        let mut a = [msg_self, make_int(9), make_text("你好PB\0".as_bytes())];
        (cmds[23].func)(&mut ret, 3, a.as_mut_ptr());
        let mut q = [msg_self, make_int(9)];
        (cmds[24].func)(&mut ret, 2, q.as_mut_ptr());
        let tp = ret.value.text_ptr;
        assert_eq!(CStr::from_ptr(tp).to_str().unwrap(), "你好PB");
        edk::host::free(tp as *mut c_void);

        // 25/26: bytes
        let raw_b = edk::host::clone_bin(&[1, 2, 3, 255]);
        let mut a = [msg_self, make_int(10), make_bin(raw_b)];
        (cmds[25].func)(&mut ret, 3, a.as_mut_ptr());
        edk::host::free(raw_b as *mut c_void);
        let mut q = [msg_self, make_int(10)];
        (cmds[26].func)(&mut ret, 2, q.as_mut_ptr());
        let bp = ret.value.bin_ptr;
        assert_eq!(edk::marshal::bin_to_slice(bp), &[1, 2, 3, 255]);
        edk::host::free(bp as *mut c_void);

        // 27/28: submessage
        let mut sub_slot: *mut c_void = ptr::null_mut();
        let mut sub_box: *mut c_void = (&mut sub_slot as *mut *mut c_void) as *mut c_void;
        let mut sub_self = MDataInf::zeroed();
        sub_self.dt_data_type = DT_IS_VAR | local_type(0);
        sub_self.value.pp_compound_data = &mut sub_box as *mut *mut c_void;
        (cmds[0].func)(&mut ret, 1, &mut sub_self);
        let mut sa = [sub_self, make_int(1), make_text("子消息值\0".as_bytes())];
        (cmds[23].func)(&mut ret, 3, sa.as_mut_ptr());

        let mut set_sub = [msg_self, make_int(11), sub_self];
        (cmds[27].func)(&mut ret, 3, set_sub.as_mut_ptr());
        let mut get_sub = [msg_self, make_int(11)];
        (cmds[28].func)(&mut ret, 2, get_sub.as_mut_ptr());
        let ret_sub_rec = ret.value.compound_data;
        assert!(!ret_sub_rec.is_null());
        let mut ret_sub_arg = MDataInf::zeroed();
        ret_sub_arg.dt_data_type = local_type(0);
        ret_sub_arg.value.compound_data = ret_sub_rec;
        let mut gs = [ret_sub_arg, make_int(1)];
        (cmds[24].func)(&mut ret, 2, gs.as_mut_ptr());
        let sub_txt = ret.value.text_ptr;
        assert_eq!(CStr::from_ptr(sub_txt).to_str().unwrap(), "子消息值");
        edk::host::free(sub_txt as *mut c_void);
        (cmds[2].func)(&mut ret, 1, &mut ret_sub_arg);
        edk::host::free(ret_sub_rec);

        // 30..=39: repeated int / int64 / string / bytes / submessage
        for v in [10, 20, 30] {
            let mut ra = [msg_self, make_int(12), make_int(v)];
            (cmds[30].func)(&mut ret, 3, ra.as_mut_ptr());
        }
        let mut rq = [msg_self, make_int(12)];
        (cmds[31].func)(&mut ret, 2, rq.as_mut_ptr());
        let ary_i = ret.value.ary_data as *const u8;
        assert_eq!(ptr::read_unaligned(ary_i.add(4) as *const i32), 3);
        assert_eq!(ptr::read_unaligned(ary_i.add(8) as *const i32), 10);
        assert_eq!(ptr::read_unaligned(ary_i.add(16) as *const i32), 30);
        edk::host::free(ary_i as *mut c_void);

        let mut rs1 = [msg_self, make_int(13), make_text("第一\0".as_bytes())];
        (cmds[34].func)(&mut ret, 3, rs1.as_mut_ptr());
        let mut rs2 = [msg_self, make_int(13), make_text("第二\0".as_bytes())];
        (cmds[34].func)(&mut ret, 3, rs2.as_mut_ptr());
        let mut rsq = [msg_self, make_int(13)];
        (cmds[35].func)(&mut ret, 2, rsq.as_mut_ptr());
        let ary_s = ret.value.ary_data as *const u8;
        assert_eq!(ptr::read_unaligned(ary_s.add(4) as *const i32), 2);
        let s0 = ptr::read_unaligned(ary_s.add(8) as *const *mut c_char);
        let s1 = ptr::read_unaligned(ary_s.add(8 + size_of::<*mut c_char>()) as *const *mut c_char);
        assert_eq!(CStr::from_ptr(s0).to_str().unwrap(), "第一");
        assert_eq!(CStr::from_ptr(s1).to_str().unwrap(), "第二");
        edk::host::free(s0 as *mut c_void);
        edk::host::free(s1 as *mut c_void);
        edk::host::free(ary_s as *mut c_void);

        // repeated submessage + count + 1-based lookup
        let mut add_rsub = [msg_self, make_int(14), sub_self];
        (cmds[38].func)(&mut ret, 3, add_rsub.as_mut_ptr());
        let mut rcnt = [msg_self, make_int(14)];
        (cmds[29].func)(&mut ret, 2, rcnt.as_mut_ptr());
        assert_eq!({ ret.value.int_val }, 1);
        let mut rsub_get = [msg_self, make_int(14), make_int(1)];
        (cmds[39].func)(&mut ret, 3, rsub_get.as_mut_ptr());
        let rsub_rec = ret.value.compound_data;
        let mut rsub_arg = MDataInf::zeroed();
        rsub_arg.dt_data_type = local_type(0);
        rsub_arg.value.compound_data = rsub_rec;
        let mut rsub_q = [rsub_arg, make_int(1)];
        (cmds[24].func)(&mut ret, 2, rsub_q.as_mut_ptr());
        let rsub_t = ret.value.text_ptr;
        assert_eq!(CStr::from_ptr(rsub_t).to_str().unwrap(), "子消息值");
        edk::host::free(rsub_t as *mut c_void);
        (cmds[2].func)(&mut ret, 1, &mut rsub_arg);
        edk::host::free(rsub_rec);

        // 4/5/6: count, has, remove
        (cmds[4].func)(&mut ret, 1, &mut msg_self);
        assert_eq!({ ret.value.int_val }, 14);
        let mut has_q = [msg_self, make_int(10)];
        (cmds[5].func)(&mut ret, 2, has_q.as_mut_ptr());
        assert_eq!({ ret.value.bool_val }, 1);
        (cmds[6].func)(&mut ret, 2, has_q.as_mut_ptr());
        assert_eq!({ ret.value.bool_val }, 1);
        (cmds[5].func)(&mut ret, 2, has_q.as_mut_ptr());
        assert_eq!({ ret.value.bool_val }, 0);

        // 40/41/46: Encode -> PB校验消息 -> Copy -> Parse
        (cmds[40].func)(&mut ret, 1, &mut msg_self);
        let enc_bin = ret.value.bin_ptr;
        assert!(!enc_bin.is_null());

        let mut val_arg = [make_bin(enc_bin)];
        (cmds[46].func)(&mut ret, 1, val_arg.as_mut_ptr());
        assert_eq!({ ret.value.bool_val }, 1);

        // 1: copy ctor (shallow copied ptr beforehand, must NOT double-free!)
        let mut copy_slot: *mut c_void = obj_slot;
        let mut copy_box: *mut c_void = (&mut copy_slot as *mut *mut c_void) as *mut c_void;
        let mut copy_self = MDataInf::zeroed();
        copy_self.dt_data_type = DT_IS_VAR | local_type(0);
        copy_self.value.pp_compound_data = &mut copy_box as *mut *mut c_void;
        let mut copy_args = [copy_self, msg_self];
        (cmds[1].func)(&mut ret, 2, copy_args.as_mut_ptr());
        assert_ne!(copy_slot, obj_slot);

        // 3: Clear + 41: Parse bad bytes -> 42: GetLastError
        (cmds[3].func)(&mut ret, 1, &mut copy_self);
        (cmds[4].func)(&mut ret, 1, &mut copy_self);
        assert_eq!({ ret.value.int_val }, 0);

        let bad_bin = edk::host::clone_bin(&[0x08, 0x80]);
        let mut bad_parse = [copy_self, make_bin(bad_bin)];
        (cmds[41].func)(&mut ret, 2, bad_parse.as_mut_ptr());
        assert_eq!({ ret.value.bool_val }, 0);
        edk::host::free(bad_bin as *mut c_void);
        (cmds[42].func)(&mut ret, 1, &mut copy_self);
        let err_p = ret.value.text_ptr;
        assert!(!CStr::from_ptr(err_p).to_str().unwrap().is_empty());
        edk::host::free(err_p as *mut c_void);

        // Parse valid encoded bytes
        let mut ok_parse = [copy_self, make_bin(enc_bin)];
        (cmds[41].func)(&mut ret, 2, ok_parse.as_mut_ptr());
        assert_eq!({ ret.value.bool_val }, 1);
        edk::host::free(enc_bin as *mut c_void);

        // dtor all
        (cmds[2].func)(&mut ret, 1, &mut copy_self);
        (cmds[2].func)(&mut ret, 1, &mut sub_self);
        (cmds[2].func)(&mut ret, 1, &mut msg_self);
        assert!(obj_slot.is_null());
        assert!(copy_slot.is_null());
        assert!(sub_slot.is_null());
    }
}

#[test]
fn pb_message_repeated_int64_bytes_and_defaults() {
    let _lock = setup_mock_host();
    let cmds = &crate::commands::COMMANDS;

    let mut obj_slot: *mut c_void = ptr::null_mut();
    let mut box_ptr: *mut c_void = (&mut obj_slot as *mut *mut c_void) as *mut c_void;
    let mut msg_self = MDataInf::zeroed();
    msg_self.dt_data_type = DT_IS_VAR | local_type(0);
    msg_self.value.pp_compound_data = &mut box_ptr as *mut *mut c_void;
    let mut ret = MDataInf::zeroed();

    unsafe {
        (cmds[0].func)(&mut ret, 1, &mut msg_self);

        // 缺失字段默认值校验
        let mut q_int = [msg_self, make_int(99), make_int(-77)];
        (cmds[8].func)(&mut ret, 3, q_int.as_mut_ptr());
        assert_eq!({ ret.value.int_val }, -77);

        let mut q_i64 = [msg_self, make_int(99), make_i64(-888_888_888_888)];
        (cmds[10].func)(&mut ret, 3, q_i64.as_mut_ptr());
        assert_eq!({ ret.value.int64_val }, -888_888_888_888);

        let mut q_str = [msg_self, make_int(99), make_text("缺省文本\0".as_bytes())];
        (cmds[24].func)(&mut ret, 3, q_str.as_mut_ptr());
        let sp = ret.value.text_ptr;
        assert_eq!(CStr::from_ptr(sp).to_str().unwrap(), "缺省文本");
        edk::host::free(sp as *mut c_void);

        // 32/33: repeated int64
        for v in [100_000_000_001i64, -200_000_000_002i64] {
            let mut a = [msg_self, make_int(30), make_i64(v)];
            (cmds[32].func)(&mut ret, 3, a.as_mut_ptr());
        }
        let mut q = [msg_self, make_int(30)];
        (cmds[33].func)(&mut ret, 2, q.as_mut_ptr());
        let ary = ret.value.ary_data as *const u8;
        assert_eq!(ptr::read_unaligned(ary.add(4) as *const i32), 2);
        assert_eq!(
            ptr::read_unaligned(ary.add(8) as *const i64),
            100_000_000_001
        );
        assert_eq!(
            ptr::read_unaligned(ary.add(16) as *const i64),
            -200_000_000_002
        );
        edk::host::free(ary as *mut c_void);

        // 36/37: repeated bytes
        let b1 = edk::host::clone_bin(&[0xAA, 0xBB]);
        let b2 = edk::host::clone_bin(&[0xCC, 0xDD, 0xEE]);
        let mut a1 = [msg_self, make_int(31), make_bin(b1)];
        (cmds[36].func)(&mut ret, 3, a1.as_mut_ptr());
        let mut a2 = [msg_self, make_int(31), make_bin(b2)];
        (cmds[36].func)(&mut ret, 3, a2.as_mut_ptr());
        edk::host::free(b1 as *mut c_void);
        edk::host::free(b2 as *mut c_void);

        let mut qb = [msg_self, make_int(31)];
        (cmds[37].func)(&mut ret, 2, qb.as_mut_ptr());
        let bary = ret.value.ary_data as *const u8;
        assert_eq!(ptr::read_unaligned(bary.add(4) as *const i32), 2);
        let p0 = ptr::read_unaligned(bary.add(8) as *const *mut u8);
        let p1 = ptr::read_unaligned(bary.add(8 + size_of::<*mut u8>()) as *const *mut u8);
        assert_eq!(edk::marshal::bin_to_slice(p0), &[0xAA, 0xBB]);
        assert_eq!(edk::marshal::bin_to_slice(p1), &[0xCC, 0xDD, 0xEE]);
        edk::host::free(p0 as *mut c_void);
        edk::host::free(p1 as *mut c_void);
        edk::host::free(bary as *mut c_void);

        (cmds[2].func)(&mut ret, 1, &mut msg_self);
    }
}
