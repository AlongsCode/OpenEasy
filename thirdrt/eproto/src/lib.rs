//! Protobuf 支持库（`eproto`）入口与元数据注册（动态 `.fne` 与静态 `_static.lib` / `.a` 同源编译）。
//!
//! 零 Tokio 依赖、纯 Rust 实现标准 Protobuf（proto2/proto3）wire-format 编解码、
//! `PB消息` 动态消息对象以及基于 `ArgState::RECEIVE_STRUCT_DESC` 的零样板静态反射编解码。

pub mod attr_schema;
pub mod commands;
pub mod runtime;
pub mod struct_codec;
pub mod types;
pub mod wire;

fn eproto_on_notify(
    msg: edk::abi::NotifyLib,
    _p1: edk::abi::NotifyParam,
    _p2: edk::abi::NotifyParam,
) -> edk::abi::NotifyRet {
    if msg == edk::abi::NotifyLib::NAS_GET_ATTR_SCHEMA {
        return edk::abi::notify_ptr(attr_schema::attr_schema_table());
    }
    edk::abi::notify_result::ERR
}

const EXPORTED_COMMANDS: [edk::CmdEntry; commands::COMMANDS.len()] =
    edk::library::with_android_commands(commands::COMMANDS);
static EXPORTED_TYPES: [edk::abi::LibDataTypeInfo; types::TYPES.len()] =
    edk::library::with_android_types(types::TYPES);

edk::edk_scaffold_library! {
    notify_name: "eproto_ProcessNotifyLib",
    guid: "e7f4a2198c3d4b6ea10592f834c6d701",
    name: "Protobuf支持库",
    version: (1, 0, 0),
    rq_sys_ver: (6, 0),
    rq_krnl_ver: (1, 0),
    explain: "跨平台零依赖 Protobuf（proto2/proto3）支持库：提供动态 PB消息 容器、标准线格式校验以及基于静态反射与 @字段号/@PB类型/@忽略PB/@PB包名 扩展属性的零样板结构体直接编解码。",
    state: edk::abi::LibState(
        edk::abi::LibState::OS_WIN.raw()
            | edk::abi::LibState::OS_LINUX.raw()
            | edk::abi::LibState::OS_ANDROID.raw()
    ),
    author: "OpenEasyCore",
    email: "dev@openeasy.org",
    home_page: "https://openeasy.org",
    depend_libs: ["ws2_32.lib", "userenv.lib", "bcrypt.lib", "ntdll.lib", "advapi32.lib"],
    categories: (1, "0000Protobuf编解码\0"),
    commands: EXPORTED_COMMANDS,
    data_types: EXPORTED_TYPES,
    on_notify: eproto_on_notify,
}

#[cfg(test)]
mod tests {
    use core::ffi::{c_char, c_void, CStr};
    use core::mem::{offset_of, size_of};
    use core::ptr;
    use std::alloc::{alloc_zeroed, dealloc, Layout};
    use std::collections::HashMap;
    use std::sync::{Mutex, OnceLock};

    use edk::abi::*;

    use crate::wire::{
        decode_zigzag32, decode_zigzag64, encode_zigzag32, encode_zigzag64, validate_message,
        write_bytes_field, write_fixed32, write_fixed64, write_tag, write_varint, PbMessage,
        WIRE_END_GROUP, WIRE_FIXED32, WIRE_FIXED64, WIRE_START_GROUP, WIRE_VARINT,
    };

    static TEST_HOST_LOCK: Mutex<()> = Mutex::new(());
    static MOCK_HEAP: OnceLock<Mutex<HashMap<usize, Layout>>> = OnceLock::new();

    unsafe extern "system" fn mock_notify_sys(
        msg: NotifySys,
        p1: NotifyParam,
        _p2: NotifyParam,
    ) -> NotifyRet {
        let heap = MOCK_HEAP.get_or_init(|| Mutex::new(HashMap::new()));
        if msg == NotifySys::NRS_MALLOC {
            let sz = p1.max(1);
            let layout = Layout::from_size_align(sz, 8).unwrap();
            let ptr = alloc_zeroed(layout);
            if !ptr.is_null() {
                heap.lock().unwrap().insert(ptr as usize, layout);
            }
            return ptr as NotifyRet;
        }
        if msg == NotifySys::NRS_MFREE {
            if let Some(layout) = heap.lock().unwrap().remove(&p1) {
                dealloc(p1 as *mut u8, layout);
            }
            return 1;
        }
        0
    }

    fn setup_mock_host() -> std::sync::MutexGuard<'static, ()> {
        let guard = TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
        edk::host::set_notify_sys(Some(mock_notify_sys));
        guard
    }

    fn make_int(v: i32) -> MDataInf {
        let mut a = MDataInf::zeroed();
        a.dt_data_type = SDT_INT;
        a.value.int_val = v;
        a
    }

    fn make_i64(v: i64) -> MDataInf {
        let mut a = MDataInf::zeroed();
        a.dt_data_type = SDT_INT64;
        a.value.int64_val = v;
        a
    }

    fn make_f32(v: f32) -> MDataInf {
        let mut a = MDataInf::zeroed();
        a.dt_data_type = SDT_FLOAT;
        a.value.float_val = v;
        a
    }

    fn make_f64(v: f64) -> MDataInf {
        let mut a = MDataInf::zeroed();
        a.dt_data_type = SDT_DOUBLE;
        a.value.double_val = v;
        a
    }

    fn make_bool(v: bool) -> MDataInf {
        let mut a = MDataInf::zeroed();
        a.dt_data_type = SDT_BOOL;
        a.value.bool_val = if v { 1 } else { 0 };
        a
    }

    fn make_text(nul_bytes: &[u8]) -> MDataInf {
        let mut a = MDataInf::zeroed();
        a.dt_data_type = SDT_TEXT;
        a.value.text_ptr = nul_bytes.as_ptr() as *mut c_char;
        a
    }

    fn make_bin(bin_ptr: *mut u8) -> MDataInf {
        let mut a = MDataInf::zeroed();
        a.dt_data_type = SDT_BIN;
        a.value.bin_ptr = bin_ptr;
        a
    }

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
            assert_eq!(CStr::from_ptr(lib.guid).to_str().unwrap(), "e7f4a2198c3d4b6ea10592f834c6d701");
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
            assert_eq!(CStr::from_ptr(items[0].alias_utf8).to_str().unwrap(), "pb_tag");
            assert_eq!(items[0].target_mask, attr_target_mask::MEMBER);
            assert_eq!(items[0].value_kind, attr_value_kind::INT);
            assert_eq!(items[0].flags, attr_schema_flags::REQUIRED | attr_schema_flags::POSITIVE);
            assert_eq!(items[0].hook_cmd_slot, NO_HOOK_CMD_SLOT);

            assert_eq!(CStr::from_ptr(items[1].name_utf8).to_str().unwrap(), "PB类型");
            assert_eq!(CStr::from_ptr(items[1].alias_utf8).to_str().unwrap(), "pb_type");
            assert_eq!(items[1].target_mask, attr_target_mask::MEMBER);
            assert_eq!(items[1].value_kind, attr_value_kind::ENUM);

            assert_eq!(CStr::from_ptr(items[2].name_utf8).to_str().unwrap(), "忽略PB");
            assert_eq!(CStr::from_ptr(items[2].alias_utf8).to_str().unwrap(), "pb_ignore");
            assert_eq!(items[2].target_mask, attr_target_mask::MEMBER);
            assert_eq!(items[2].value_kind, attr_value_kind::BOOL);

            assert_eq!(CStr::from_ptr(items[3].name_utf8).to_str().unwrap(), "PB包名");
            assert_eq!(CStr::from_ptr(items[3].alias_utf8).to_str().unwrap(), "pb_package");
            assert_eq!(items[3].target_mask, attr_target_mask::DATA_TYPE);
            assert_eq!(items[3].value_kind, attr_value_kind::STRING);

            // 验证 Android 平台位已自动注入
            assert_ne!(crate::EXPORTED_COMMANDS[43].info.state.raw() & CommandState::OS_ANDROID.raw(), 0);
            assert_ne!(crate::EXPORTED_TYPES[0].state.raw() & DataTypeState::OS_ANDROID.raw(), 0);

            // 验证 commands.tsv 与 COMMANDS 逐槽 1:1 对齐
            let tsv = include_str!("../commands.tsv");
            let rows: Vec<&str> = tsv.lines().skip(1).filter(|l| !l.trim().is_empty()).collect();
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
        assert!(validate_message(&[0x12, 0x10, 0x01, 0x02]).is_err(), "length OOB");
        assert!(validate_message(&[0x0D, 0x01, 0x02]).is_err(), "truncated fixed32");
        assert!(validate_message(&[0x09, 0x01, 0x02, 0x03]).is_err(), "truncated fixed64");
        // 11 字节过长 varint 必须拒绝
        let overlong = [0x08, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x01];
        assert!(validate_message(&overlong).is_err(), "overlong varint");
        // 10 字节但第 10 字节 >= 0x02 必须拒绝
        let bad_tenth = [0x08, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x02];
        assert!(validate_message(&bad_tenth).is_err(), "bad 10th byte");
        // 未配对 END_GROUP 必须拒绝
        let mut bad_grp = Vec::new();
        write_tag(&mut bad_grp, 10, WIRE_END_GROUP);
        assert!(validate_message(&bad_grp).is_err());
    }

    // ========================================================================
    // 3. PB消息 全套 EDK ABI 命令端到端测试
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

    // ========================================================================
    // 4. 静态反射 PB编码结构 <-> PB解码到结构 完整闭环测试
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
        order_id: i64,       // @字段号 10, @PB类型 "sint64"
        customer: *mut c_char, // @字段号 2
        secret: *mut c_char, // @忽略PB 真
        flags_byte: u32,     // 非数组 BYTE 提升为 4B u32 槽位（无 @字段号 -> 回退序号 4）
        short_val: i32,      // 非数组 SHORT 提升为 4B i32 槽位 (@字段号 5)
        fixed_crc: u32,      // @字段号 6, @PB类型 "fixed32"
        ratio: f32,          // @字段号 7
        paid: Bool,          // @字段号 8
        raw_sig: *mut u8,    // @字段号 9 (SDT_BIN)
        primary_item: *mut TestItem, // @字段号 11 (嵌套 STRUCT)
        scores: *mut u8,     // @字段号 12 (i32[])
        tags: *mut u8,       // @字段号 13 (TEXT[])
        items: *mut u8,      // @字段号 14 (TestItem[])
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

    fn make_field(
        name: &'static core::ffi::CStr,
        offset: usize,
        elem_size: usize,
        flags: u32,
        type_kind: u8,
        array_dims: u8,
        sub_desc: *const ReflectStructDesc,
        attrs: &[ReflectAttrKv],
    ) -> ReflectFieldDesc {
        ReflectFieldDesc {
            name_utf8: name.as_ptr(),
            json_name_utf8: name.as_ptr(),
            sub_desc,
            offset: offset as u32,
            elem_size: elem_size as u32,
            flags,
            type_kind,
            array_dims,
            reserved: 0,
            attrs: if attrs.is_empty() { ptr::null() } else { attrs.as_ptr() },
            attr_count: attrs.len() as u32,
            reserved2: 0,
        }
    }

    #[test]
    fn reflect_struct_encode_and_decode_full_roundtrip() {
        let _lock = setup_mock_host();
        let cmds = &crate::commands::COMMANDS;

        let item_a1 = [ReflectAttrKv { name_utf8: c"字段号".as_ptr(), value_utf8: c"1".as_ptr() }];
        let item_a2 = [ReflectAttrKv { name_utf8: c"字段号".as_ptr(), value_utf8: c"2".as_ptr() }];
        let item_a3 = [ReflectAttrKv { name_utf8: c"字段号".as_ptr(), value_utf8: c"3".as_ptr() }];
        let item_fields = [
            make_field(c"sku", offset_of!(TestItem, sku), size_of::<*mut c_char>(), 0, reflect_type::TEXT, 0, ptr::null(), &item_a1),
            make_field(c"qty", offset_of!(TestItem, qty), 4, 0, reflect_type::INT, 0, ptr::null(), &item_a2),
            make_field(c"price", offset_of!(TestItem, price), 8, 0, reflect_type::DOUBLE, 0, ptr::null(), &item_a3),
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
            ReflectAttrKv { name_utf8: c"字段号".as_ptr(), value_utf8: c"10".as_ptr() },
            ReflectAttrKv { name_utf8: c"PB类型".as_ptr(), value_utf8: c"sint64".as_ptr() },
        ];
        let a_customer = [ReflectAttrKv { name_utf8: c"字段号".as_ptr(), value_utf8: c"2".as_ptr() }];
        let a_secret = [ReflectAttrKv { name_utf8: c"忽略PB".as_ptr(), value_utf8: c"真".as_ptr() }];
        let a_short = [ReflectAttrKv { name_utf8: c"字段号".as_ptr(), value_utf8: c"5".as_ptr() }];
        let a_crc = [
            ReflectAttrKv { name_utf8: c"字段号".as_ptr(), value_utf8: c"6".as_ptr() },
            ReflectAttrKv { name_utf8: c"PB类型".as_ptr(), value_utf8: c"fixed32".as_ptr() },
        ];
        let a_ratio = [ReflectAttrKv { name_utf8: c"字段号".as_ptr(), value_utf8: c"7".as_ptr() }];
        let a_paid = [ReflectAttrKv { name_utf8: c"字段号".as_ptr(), value_utf8: c"8".as_ptr() }];
        let a_sig = [ReflectAttrKv { name_utf8: c"字段号".as_ptr(), value_utf8: c"9".as_ptr() }];
        let a_primary = [ReflectAttrKv { name_utf8: c"字段号".as_ptr(), value_utf8: c"11".as_ptr() }];
        let a_scores = [ReflectAttrKv { name_utf8: c"字段号".as_ptr(), value_utf8: c"12".as_ptr() }];
        let a_tags = [ReflectAttrKv { name_utf8: c"字段号".as_ptr(), value_utf8: c"13".as_ptr() }];
        let a_items = [ReflectAttrKv { name_utf8: c"字段号".as_ptr(), value_utf8: c"14".as_ptr() }];

        let order_pkg = [ReflectAttrKv {
            name_utf8: c"PB包名".as_ptr(),
            value_utf8: c"shop.v1".as_ptr(),
        }];
        let order_fields = [
            make_field(c"订单号", offset_of!(TestOrder, order_id), 8, 0, reflect_type::INT64, 0, ptr::null(), &a_order_id),
            make_field(c"客户", offset_of!(TestOrder, customer), size_of::<*mut c_char>(), 0, reflect_type::TEXT, 0, ptr::null(), &a_customer),
            make_field(c"内部密钥", offset_of!(TestOrder, secret), size_of::<*mut c_char>(), 0, reflect_type::TEXT, 0, ptr::null(), &a_secret),
            make_field(c"标志字节", offset_of!(TestOrder, flags_byte), 1, 0, reflect_type::BYTE, 0, ptr::null(), &[]),
            make_field(c"短整", offset_of!(TestOrder, short_val), 2, 0, reflect_type::SHORT, 0, ptr::null(), &a_short),
            make_field(c"校验码", offset_of!(TestOrder, fixed_crc), 4, 0, reflect_type::UINT32, 0, ptr::null(), &a_crc),
            make_field(c"折扣率", offset_of!(TestOrder, ratio), 4, 0, reflect_type::FLOAT, 0, ptr::null(), &a_ratio),
            make_field(c"已支付", offset_of!(TestOrder, paid), 4, 0, reflect_type::BOOL, 0, ptr::null(), &a_paid),
            make_field(c"签名", offset_of!(TestOrder, raw_sig), size_of::<*mut u8>(), 0, reflect_type::BIN, 0, ptr::null(), &a_sig),
            make_field(c"主商品", offset_of!(TestOrder, primary_item), size_of::<*mut c_void>(), 0, reflect_type::STRUCT, 0, &item_desc, &a_primary),
            make_field(c"评分", offset_of!(TestOrder, scores), 4, reflect_field_flag::IS_ARRAY, reflect_type::INT, 1, ptr::null(), &a_scores),
            make_field(c"标签", offset_of!(TestOrder, tags), size_of::<*mut c_char>(), reflect_field_flag::IS_ARRAY, reflect_type::TEXT, 1, ptr::null(), &a_tags),
            make_field(c"明细列表", offset_of!(TestOrder, items), size_of::<*mut c_void>(), reflect_field_flag::IS_ARRAY, reflect_type::STRUCT, 1, &item_desc, &a_items),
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
            assert!(!dyn_msg.has_field(3), "secret member annotated @忽略PB must not be encoded");
            assert_eq!(dyn_msg.get_int(4, 0), 0xAB, "unannotated member falls back to 1-based ordinal 4");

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
            assert!(!dst_ptr.is_null(), "root struct should be auto-allocated via new_fn");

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
            let i1 = ptr::read_unaligned(di.add(8 + size_of::<*mut c_void>()) as *const *mut TestItem);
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
            let st1 = ptr::read_unaligned(tags_ary.add(8 + size_of::<*mut c_char>()) as *const *mut c_void);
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
            assert_eq!(ptr::read_unaligned(ary.add(8) as *const i64), 100_000_000_001);
            assert_eq!(ptr::read_unaligned(ary.add(16) as *const i64), -200_000_000_002);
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
            raw_bytes: *mut u8,   // BYTE[] with @PB类型="bytes"
            shorts: *mut u8,      // SHORT[] packed
            floats: *mut u8,      // FLOAT[] packed
            bools: *mut u8,       // BOOL[] packed
            bins: *mut u8,        // BIN[]
        }

        let a1 = [
            ReflectAttrKv { name_utf8: c"字段号".as_ptr(), value_utf8: c"1".as_ptr() },
            ReflectAttrKv { name_utf8: c"PB类型".as_ptr(), value_utf8: c"sint32".as_ptr() },
        ];
        let a2 = [
            ReflectAttrKv { name_utf8: c"字段号".as_ptr(), value_utf8: c"2".as_ptr() },
            ReflectAttrKv { name_utf8: c"PB类型".as_ptr(), value_utf8: c"sfixed32".as_ptr() },
        ];
        let a3 = [
            ReflectAttrKv { name_utf8: c"字段号".as_ptr(), value_utf8: c"3".as_ptr() },
            ReflectAttrKv { name_utf8: c"PB类型".as_ptr(), value_utf8: c"fixed64".as_ptr() },
        ];
        let a4 = [
            ReflectAttrKv { name_utf8: c"字段号".as_ptr(), value_utf8: c"4".as_ptr() },
            ReflectAttrKv { name_utf8: c"PB类型".as_ptr(), value_utf8: c"sfixed64".as_ptr() },
        ];
        let a5 = [
            ReflectAttrKv { name_utf8: c"字段号".as_ptr(), value_utf8: c"5".as_ptr() },
            ReflectAttrKv { name_utf8: c"PB类型".as_ptr(), value_utf8: c"bytes".as_ptr() },
        ];
        let a6 = [ReflectAttrKv { name_utf8: c"字段号".as_ptr(), value_utf8: c"6".as_ptr() }];
        let a7 = [ReflectAttrKv { name_utf8: c"字段号".as_ptr(), value_utf8: c"7".as_ptr() }];
        let a8 = [ReflectAttrKv { name_utf8: c"字段号".as_ptr(), value_utf8: c"8".as_ptr() }];
        let a9 = [ReflectAttrKv { name_utf8: c"字段号".as_ptr(), value_utf8: c"9".as_ptr() }];

        let fields = [
            make_field(c"s32", offset_of!(AllWireStruct, s32), 4, 0, reflect_type::INT, 0, ptr::null(), &a1),
            make_field(c"sf32", offset_of!(AllWireStruct, sf32), 4, 0, reflect_type::INT, 0, ptr::null(), &a2),
            make_field(c"f64_u", offset_of!(AllWireStruct, f64_u), 8, 0, reflect_type::UINT64, 0, ptr::null(), &a3),
            make_field(c"sf64", offset_of!(AllWireStruct, sf64), 8, 0, reflect_type::INT64, 0, ptr::null(), &a4),
            make_field(c"raw_bytes", offset_of!(AllWireStruct, raw_bytes), 1, reflect_field_flag::IS_ARRAY, reflect_type::BYTE, 1, ptr::null(), &a5),
            make_field(c"shorts", offset_of!(AllWireStruct, shorts), 2, reflect_field_flag::IS_ARRAY, reflect_type::SHORT, 1, ptr::null(), &a6),
            make_field(c"floats", offset_of!(AllWireStruct, floats), 4, reflect_field_flag::IS_ARRAY, reflect_type::FLOAT, 1, ptr::null(), &a7),
            make_field(c"bools", offset_of!(AllWireStruct, bools), 4, reflect_field_flag::IS_ARRAY, reflect_type::BOOL, 1, ptr::null(), &a8),
            make_field(c"bins", offset_of!(AllWireStruct, bins), size_of::<*mut u8>(), reflect_field_flag::IS_ARRAY, reflect_type::BIN, 1, ptr::null(), &a9),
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
            assert_eq!(ptr::read_unaligned(ptr::addr_of!(dst.f64_u)), 0xFEDC_BA98_7654_3210);
            assert_eq!(ptr::read_unaligned(ptr::addr_of!(dst.sf64)), -0x1234_5678_9ABC);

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
            let bad_attr = [ReflectAttrKv { name_utf8: c"字段号".as_ptr(), value_utf8: c"0".as_ptr() }];
            let bad_fields = [make_field(c"x", 0, 4, 0, reflect_type::INT, 0, ptr::null(), &bad_attr)];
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
            edk::host::free(ptr::read_unaligned(sbins.add(8 + size_of::<*mut u8>()) as *const *mut c_void));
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
}
