//! `PB消息` 文本/字节集/子消息、重复字段与编解码命令（槽位 `23..=42`）。

pub mod set_string {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "置文本",
        eg: "SetString",
        explain: "设置指定字段号的 UTF-8 文本值（string）。",
        owner_type: 0,
        state: super::super::OS_WL,
        ret: SDT_NULL,
        symbol: "eproto_fnMsgSetString",
        args: [
            edk::edk_arg!("字段号", SDT_INT, ArgState::NONE, "Protobuf 字段编号"),
            edk::edk_arg!("值", SDT_TEXT, ArgState::NONE, "UTF-8 文本值"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let tag = crate::runtime::arg_i32(args, 1, 0);
        let val = crate::runtime::arg_text_lossy(args, 2, "");
        if let Some(m) = unsafe { crate::runtime::borrow_msg_mut(args, 0) } {
            m.set_string(tag, &val);
        }
        crate::runtime::write_null(ret);
    }
}

pub mod get_string {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "取文本",
        eg: "GetString",
        explain: "读取指定字段号的 UTF-8 文本值；字段不存在时返回默认值。",
        owner_type: 0,
        state: super::super::OS_WL,
        ret: SDT_TEXT,
        symbol: "eproto_fnMsgGetString",
        args: [
            edk::edk_arg!("字段号", SDT_INT, ArgState::NONE, "Protobuf 字段编号"),
            edk::edk_arg!("默认值", SDT_TEXT, ArgState::OPTIONAL, "字段不存在时返回的默认文本"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let tag = crate::runtime::arg_i32(args, 1, 0);
        let def = crate::runtime::arg_text_lossy(args, 2, "");
        let v = unsafe {
            crate::runtime::borrow_msg_ref(args, 0)
                .map(|m| m.get_string(tag, &def))
                .unwrap_or(def)
        };
        crate::runtime::write_text(ret, &v);
    }
}

pub mod set_bytes {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "置字节集",
        eg: "SetBytes",
        explain: "设置指定字段号的原始二进制字节集（bytes）。",
        owner_type: 0,
        state: super::super::OS_WL,
        ret: SDT_NULL,
        symbol: "eproto_fnMsgSetBytes",
        args: [
            edk::edk_arg!("字段号", SDT_INT, ArgState::NONE, "Protobuf 字段编号"),
            edk::edk_arg!("值", SDT_BIN, ArgState::NONE, "二进制字节集"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let tag = crate::runtime::arg_i32(args, 1, 0);
        let val = crate::runtime::arg_bin_slice(args, 2).to_vec();
        if let Some(m) = unsafe { crate::runtime::borrow_msg_mut(args, 0) } {
            m.set_bytes(tag, &val);
        }
        crate::runtime::write_null(ret);
    }
}

pub mod get_bytes {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "取字节集",
        eg: "GetBytes",
        explain: "读取指定字段号的原始二进制字节集；字段不存在时返回空字节集。",
        owner_type: 0,
        state: super::super::OS_WL,
        ret: SDT_BIN,
        symbol: "eproto_fnMsgGetBytes",
        args: [edk::edk_arg!("字段号", SDT_INT, ArgState::NONE, "Protobuf 字段编号")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let tag = crate::runtime::arg_i32(args, 1, 0);
        let bytes = unsafe {
            crate::runtime::borrow_msg_ref(args, 0)
                .map(|m| m.get_bytes(tag))
                .unwrap_or_default()
        };
        crate::runtime::write_bin(ret, &bytes);
    }
}

pub mod set_sub_message {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "置子消息",
        eg: "SetSubMessage",
        explain: "将另一个 PB消息 编码为 Length-Delimited 嵌套子消息写入指定字段号。",
        owner_type: 0,
        state: super::super::OS_WL,
        ret: SDT_NULL,
        symbol: "eproto_fnMsgSetSubMessage",
        args: [
            edk::edk_arg!("字段号", SDT_INT, ArgState::NONE, "Protobuf 字段编号"),
            edk::edk_arg!("子消息", local_type(0), ArgState::NONE, "要写入的子 PB消息 对象"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let tag = crate::runtime::arg_i32(args, 1, 0);
        let encoded = unsafe {
            crate::runtime::borrow_msg_ref(args, 2)
                .map(|sub| sub.encode())
                .unwrap_or_default()
        };
        if let Some(m) = unsafe { crate::runtime::borrow_msg_mut(args, 0) } {
            m.set_bytes(tag, &encoded);
        }
        crate::runtime::write_null(ret);
    }
}

pub mod get_sub_message {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "取子消息",
        eg: "GetSubMessage",
        explain: "解析并返回指定字段号的嵌套子 PB消息 对象（自动合并同字段号多个子消息）。",
        owner_type: 0,
        state: super::super::OS_WL,
        ret: local_type(0),
        symbol: "eproto_fnMsgGetSubMessage",
        args: [edk::edk_arg!("字段号", SDT_INT, ArgState::NONE, "Protobuf 字段编号")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let tag = crate::runtime::arg_i32(args, 1, 0);
        let sub = unsafe {
            crate::runtime::borrow_msg_ref(args, 0)
                .map(|m| m.get_sub_message(tag))
                .unwrap_or_default()
        };
        crate::runtime::write_pb_msg(ret, sub);
    }
}

pub mod get_repeated_count {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "取重复项数",
        eg: "GetRepeatedCount",
        explain: "返回指定字段号存储的重复条目数量（适用于重复文本/字节集/子消息与未打包重复标量）。",
        owner_type: 0,
        state: super::super::OS_WL,
        ret: SDT_INT,
        symbol: "eproto_fnMsgGetRepeatedCount",
        args: [edk::edk_arg!("字段号", SDT_INT, ArgState::NONE, "Protobuf 字段编号")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let tag = crate::runtime::arg_i32(args, 1, 0);
        let cnt = unsafe {
            crate::runtime::borrow_msg_ref(args, 0)
                .map(|m| m.repeated_count(tag))
                .unwrap_or(0)
        };
        crate::runtime::write_i32(ret, cnt);
    }
}

pub mod add_repeated_int {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "添加重复整数",
        eg: "AddRepeatedInt",
        explain: "向指定重复字段追加一个 32 位整数值。",
        owner_type: 0,
        state: super::super::OS_WL,
        ret: SDT_NULL,
        symbol: "eproto_fnMsgAddRepeatedInt",
        args: [
            edk::edk_arg!("字段号", SDT_INT, ArgState::NONE, "Protobuf 字段编号"),
            edk::edk_arg!("值", SDT_INT, ArgState::NONE, "要追加的整数值"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let tag = crate::runtime::arg_i32(args, 1, 0);
        let val = crate::runtime::arg_i32(args, 2, 0);
        if let Some(m) = unsafe { crate::runtime::borrow_msg_mut(args, 0) } {
            m.add_repeated_int(tag, val);
        }
        crate::runtime::write_null(ret);
    }
}

pub mod get_repeated_int {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "取重复整数",
        eg: "GetRepeatedInt",
        explain: "读取指定重复字段的全部 32 位整数数组（自动兼容 packed 与 unpacked 线格式）。",
        owner_type: 0,
        state: CommandState(super::super::OS_WL.raw() | CommandState::RETURN_ARRAY.raw()),
        ret: SDT_INT,
        symbol: "eproto_fnMsgGetRepeatedInt",
        args: [edk::edk_arg!("字段号", SDT_INT, ArgState::NONE, "Protobuf 字段编号")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let tag = crate::runtime::arg_i32(args, 1, 0);
        let items = unsafe {
            crate::runtime::borrow_msg_ref(args, 0)
                .map(|m| m.get_repeated_int(tag))
                .unwrap_or_default()
        };
        let ary = edk::host::clone_array(&items);
        crate::runtime::write_array_raw(ret, SDT_INT, ary);
    }
}

pub mod add_repeated_int64 {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "添加重复长整数",
        eg: "AddRepeatedInt64",
        explain: "向指定重复字段追加一个 64 位长整数值。",
        owner_type: 0,
        state: super::super::OS_WL,
        ret: SDT_NULL,
        symbol: "eproto_fnMsgAddRepeatedInt64",
        args: [
            edk::edk_arg!("字段号", SDT_INT, ArgState::NONE, "Protobuf 字段编号"),
            edk::edk_arg!("值", SDT_INT64, ArgState::NONE, "要追加的长整数值"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let tag = crate::runtime::arg_i32(args, 1, 0);
        let val = crate::runtime::arg_i64(args, 2, 0);
        if let Some(m) = unsafe { crate::runtime::borrow_msg_mut(args, 0) } {
            m.add_repeated_int64(tag, val);
        }
        crate::runtime::write_null(ret);
    }
}

pub mod get_repeated_int64 {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "取重复长整数",
        eg: "GetRepeatedInt64",
        explain: "读取指定重复字段的全部 64 位长整数数组（自动兼容 packed 与 unpacked 线格式）。",
        owner_type: 0,
        state: CommandState(super::super::OS_WL.raw() | CommandState::RETURN_ARRAY.raw()),
        ret: SDT_INT64,
        symbol: "eproto_fnMsgGetRepeatedInt64",
        args: [edk::edk_arg!("字段号", SDT_INT, ArgState::NONE, "Protobuf 字段编号")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let tag = crate::runtime::arg_i32(args, 1, 0);
        let items = unsafe {
            crate::runtime::borrow_msg_ref(args, 0)
                .map(|m| m.get_repeated_int64(tag))
                .unwrap_or_default()
        };
        let ary = edk::host::clone_array(&items);
        crate::runtime::write_array_raw(ret, SDT_INT64, ary);
    }
}

pub mod add_repeated_string {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "添加重复文本",
        eg: "AddRepeatedString",
        explain: "向指定重复字段追加一条 UTF-8 文本。",
        owner_type: 0,
        state: super::super::OS_WL,
        ret: SDT_NULL,
        symbol: "eproto_fnMsgAddRepeatedString",
        args: [
            edk::edk_arg!("字段号", SDT_INT, ArgState::NONE, "Protobuf 字段编号"),
            edk::edk_arg!("值", SDT_TEXT, ArgState::NONE, "要追加的文本值"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let tag = crate::runtime::arg_i32(args, 1, 0);
        let val = crate::runtime::arg_text_lossy(args, 2, "");
        if let Some(m) = unsafe { crate::runtime::borrow_msg_mut(args, 0) } {
            m.add_repeated_string(tag, &val);
        }
        crate::runtime::write_null(ret);
    }
}

pub mod get_repeated_string {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "取重复文本",
        eg: "GetRepeatedString",
        explain: "读取指定重复字段的全部文本数组。",
        owner_type: 0,
        state: CommandState(super::super::OS_WL.raw() | CommandState::RETURN_ARRAY.raw()),
        ret: SDT_TEXT,
        symbol: "eproto_fnMsgGetRepeatedString",
        args: [edk::edk_arg!("字段号", SDT_INT, ArgState::NONE, "Protobuf 字段编号")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let tag = crate::runtime::arg_i32(args, 1, 0);
        let items = unsafe {
            crate::runtime::borrow_msg_ref(args, 0)
                .map(|m| m.get_repeated_string(tag))
                .unwrap_or_default()
        };
        let ary = edk::host::clone_text_array(&items);
        crate::runtime::write_array_raw(ret, SDT_TEXT, ary);
    }
}

pub mod add_repeated_bytes {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "添加重复字节集",
        eg: "AddRepeatedBytes",
        explain: "向指定重复字段追加一段二进制字节集。",
        owner_type: 0,
        state: super::super::OS_WL,
        ret: SDT_NULL,
        symbol: "eproto_fnMsgAddRepeatedBytes",
        args: [
            edk::edk_arg!("字段号", SDT_INT, ArgState::NONE, "Protobuf 字段编号"),
            edk::edk_arg!("值", SDT_BIN, ArgState::NONE, "要追加的字节集"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let tag = crate::runtime::arg_i32(args, 1, 0);
        let val = crate::runtime::arg_bin_slice(args, 2).to_vec();
        if let Some(m) = unsafe { crate::runtime::borrow_msg_mut(args, 0) } {
            m.add_repeated_bytes(tag, &val);
        }
        crate::runtime::write_null(ret);
    }
}

pub mod get_repeated_bytes {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "取重复字节集",
        eg: "GetRepeatedBytes",
        explain: "读取指定重复字段的全部字节集数组。",
        owner_type: 0,
        state: CommandState(super::super::OS_WL.raw() | CommandState::RETURN_ARRAY.raw()),
        ret: SDT_BIN,
        symbol: "eproto_fnMsgGetRepeatedBytes",
        args: [edk::edk_arg!("字段号", SDT_INT, ArgState::NONE, "Protobuf 字段编号")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let tag = crate::runtime::arg_i32(args, 1, 0);
        let items = unsafe {
            crate::runtime::borrow_msg_ref(args, 0)
                .map(|m| m.get_repeated_bytes(tag))
                .unwrap_or_default()
        };
        let ary = edk::host::clone_bin_array(&items);
        crate::runtime::write_array_raw(ret, SDT_BIN, ary);
    }
}

pub mod add_repeated_sub_message {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "添加重复子消息",
        eg: "AddRepeatedSubMessage",
        explain: "向指定重复字段追加一个子 PB消息。",
        owner_type: 0,
        state: super::super::OS_WL,
        ret: SDT_NULL,
        symbol: "eproto_fnMsgAddRepeatedSubMessage",
        args: [
            edk::edk_arg!("字段号", SDT_INT, ArgState::NONE, "Protobuf 字段编号"),
            edk::edk_arg!("子消息", local_type(0), ArgState::NONE, "要追加的子 PB消息 对象"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let tag = crate::runtime::arg_i32(args, 1, 0);
        let encoded = unsafe {
            crate::runtime::borrow_msg_ref(args, 2)
                .map(|sub| sub.encode())
                .unwrap_or_default()
        };
        if let Some(m) = unsafe { crate::runtime::borrow_msg_mut(args, 0) } {
            m.add_repeated_bytes(tag, &encoded);
        }
        crate::runtime::write_null(ret);
    }
}

pub mod get_repeated_sub_message {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "取重复子消息",
        eg: "GetRepeatedSubMessage",
        explain: "按 1 基索引读取指定重复字段中的第 N 个子 PB消息（配合 取重复项数 使用）。",
        owner_type: 0,
        state: super::super::OS_WL,
        ret: local_type(0),
        symbol: "eproto_fnMsgGetRepeatedSubMessage",
        args: [
            edk::edk_arg!("字段号", SDT_INT, ArgState::NONE, "Protobuf 字段编号"),
            edk::edk_arg!("索引", SDT_INT, ArgState::NONE, "1 基索引位置（1..=取重复项数）"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let tag = crate::runtime::arg_i32(args, 1, 0);
        let idx = crate::runtime::arg_i32(args, 2, 1);
        let sub = unsafe {
            crate::runtime::borrow_msg_ref(args, 0)
                .map(|m| m.get_repeated_sub_message(tag, idx))
                .unwrap_or_default()
        };
        crate::runtime::write_pb_msg(ret, sub);
    }
}

pub mod encode {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "编码",
        eg: "Encode",
        explain: "将当前 PB消息 按字段号升序序列化为标准 Protobuf 二进制字节集。",
        owner_type: 0,
        state: super::super::OS_WL,
        ret: SDT_BIN,
        symbol: "eproto_fnMsgEncode",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let data = unsafe {
            crate::runtime::borrow_msg_ref(args, 0)
                .map(|m| m.encode())
                .unwrap_or_default()
        };
        crate::runtime::write_bin(ret, &data);
    }
}

pub mod parse {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "解析",
        eg: "Parse",
        explain: "解析标准 Protobuf 二进制字节集到当前 PB消息；成功返回真，失败返回假（可用 取最后错误 查看原因）。",
        owner_type: 0,
        state: super::super::OS_WL,
        ret: SDT_BOOL,
        symbol: "eproto_fnMsgParse",
        args: [edk::edk_arg!("数据", SDT_BIN, ArgState::NONE, "Protobuf 二进制编码字节集")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let data = crate::runtime::arg_bin_slice(args, 1).to_vec();
        let ok = if let Some(m) = unsafe { crate::runtime::borrow_msg_mut(args, 0) } {
            match m.parse_from_bytes(&data) {
                Ok(()) => {
                    crate::runtime::clear_global_error();
                    true
                }
                Err(e) => {
                    m.last_error = e.clone();
                    crate::runtime::set_global_error(e);
                    false
                }
            }
        } else {
            crate::runtime::set_global_error("PB消息对象为空");
            false
        };
        crate::runtime::write_bool(ret, ok);
    }
}

pub mod get_last_error {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "取最后错误",
        eg: "GetLastError",
        explain: "返回当前 PB消息 最近一次操作失败的详细错误信息。",
        owner_type: 0,
        state: super::super::OS_WL,
        ret: SDT_TEXT,
        symbol: "eproto_fnMsgGetLastError",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let err = unsafe {
            crate::runtime::borrow_msg_ref(args, 0)
                .map(|m| m.last_error.clone())
                .unwrap_or_default()
        };
        crate::runtime::write_text(ret, &err);
    }
}
