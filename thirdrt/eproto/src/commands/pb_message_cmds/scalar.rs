//! `PB消息` 生命周期与基础标量字段命令（槽位 `0..=22`）。

pub mod ctor {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "_PB消息构造",
        eg: "PbMsgCtor",
        explain: "构造 PB消息 对象。",
        owner_type: 0,
        state: CommandState(CommandState::OBJECT_CONSTRUCT.raw() | CommandState::HIDDEN.raw() | super::super::OS_WL.raw()),
        ret: SDT_NULL,
        symbol: "eproto_fnMsgCtor",
        args: [],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        crate::runtime::ctor_pb_msg(args);
    }
}

pub mod copy {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "_PB消息复制",
        eg: "PbMsgCopy",
        explain: "深拷贝 PB消息 对象。",
        owner_type: 0,
        state: CommandState(CommandState::OBJECT_COPY.raw() | CommandState::HIDDEN.raw() | super::super::OS_WL.raw()),
        ret: SDT_NULL,
        symbol: "eproto_fnMsgCopy",
        args: [edk::edk_arg!("源消息", local_type(0), ArgState::NONE, "被复制的源 PB消息 对象")],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        crate::runtime::copy_pb_msg(args);
    }
}

pub mod dtor {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "_PB消息析构",
        eg: "PbMsgDtor",
        explain: "释放 PB消息 对象。",
        owner_type: 0,
        state: CommandState(CommandState::OBJECT_FREE.raw() | CommandState::HIDDEN.raw() | super::super::OS_WL.raw()),
        ret: SDT_NULL,
        symbol: "eproto_fnMsgDtor",
        args: [],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        crate::runtime::dtor_pb_msg(args);
    }
}

pub mod clear {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "清空",
        eg: "Clear",
        explain: "清空当前 PB消息 中的全部字段与错误信息。",
        owner_type: 0,
        state: super::super::OS_WL,
        ret: SDT_NULL,
        symbol: "eproto_fnMsgClear",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(m) = unsafe { crate::runtime::borrow_msg_mut(args, 0) } {
            m.clear();
        }
        crate::runtime::write_null(ret);
    }
}

pub mod get_field_count {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "取字段数",
        eg: "GetFieldCount",
        explain: "返回当前消息中包含的不同字段号个数。",
        owner_type: 0,
        state: super::super::OS_WL,
        ret: SDT_INT,
        symbol: "eproto_fnMsgGetFieldCount",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let cnt = unsafe {
            crate::runtime::borrow_msg_ref(args, 0)
                .map(|m| m.field_count() as i32)
                .unwrap_or(0)
        };
        crate::runtime::write_i32(ret, cnt);
    }
}

pub mod has_field {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "是否存在",
        eg: "HasField",
        explain: "判断指定字段号是否存在于当前消息中。",
        owner_type: 0,
        state: super::super::OS_WL,
        ret: SDT_BOOL,
        symbol: "eproto_fnMsgHasField",
        args: [edk::edk_arg!("字段号", SDT_INT, ArgState::NONE, "Protobuf 字段编号（1..=536870911）")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let tag = crate::runtime::arg_i32(args, 1, 0);
        let ok = if tag > 0 {
            unsafe {
                crate::runtime::borrow_msg_ref(args, 0)
                    .map(|m| m.has_field(tag as u32))
                    .unwrap_or(false)
            }
        } else {
            false
        };
        crate::runtime::write_bool(ret, ok);
    }
}

pub mod remove_field {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "删除字段",
        eg: "RemoveField",
        explain: "删除指定字段号的所有值，若该字段原本存在则返回真。",
        owner_type: 0,
        state: super::super::OS_WL,
        ret: SDT_BOOL,
        symbol: "eproto_fnMsgRemoveField",
        args: [edk::edk_arg!("字段号", SDT_INT, ArgState::NONE, "Protobuf 字段编号（1..=536870911）")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let tag = crate::runtime::arg_i32(args, 1, 0);
        let ok = if tag > 0 {
            unsafe {
                crate::runtime::borrow_msg_mut(args, 0)
                    .map(|m| m.remove_field(tag as u32))
                    .unwrap_or(false)
            }
        } else {
            false
        };
        crate::runtime::write_bool(ret, ok);
    }
}

pub mod set_int {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "置整数",
        eg: "SetInt",
        explain: "设置指定字段号的 32 位 Varint 整数值（int32）。",
        owner_type: 0,
        state: super::super::OS_WL,
        ret: SDT_NULL,
        symbol: "eproto_fnMsgSetInt",
        args: [
            edk::edk_arg!("字段号", SDT_INT, ArgState::NONE, "Protobuf 字段编号"),
            edk::edk_arg!("值", SDT_INT, ArgState::NONE, "32 位整数值"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let tag = crate::runtime::arg_i32(args, 1, 0);
        let val = crate::runtime::arg_i32(args, 2, 0);
        if let Some(m) = unsafe { crate::runtime::borrow_msg_mut(args, 0) } {
            m.set_int(tag, val);
        }
        crate::runtime::write_null(ret);
    }
}

pub mod get_int {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "取整数",
        eg: "GetInt",
        explain: "读取指定字段号的 32 位整数值；字段不存在时返回默认值（默认 0）。",
        owner_type: 0,
        state: super::super::OS_WL,
        ret: SDT_INT,
        symbol: "eproto_fnMsgGetInt",
        args: [
            edk::edk_arg!("字段号", SDT_INT, ArgState::NONE, "Protobuf 字段编号"),
            edk::edk_arg!("默认值", SDT_INT, ArgState::OPTIONAL, "字段不存在时返回的默认值"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let tag = crate::runtime::arg_i32(args, 1, 0);
        let def = crate::runtime::arg_i32(args, 2, 0);
        let v = unsafe {
            crate::runtime::borrow_msg_ref(args, 0)
                .map(|m| m.get_int(tag, def))
                .unwrap_or(def)
        };
        crate::runtime::write_i32(ret, v);
    }
}

pub mod set_int64 {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "置长整数",
        eg: "SetInt64",
        explain: "设置指定字段号的 64 位 Varint 长整数值（int64）。",
        owner_type: 0,
        state: super::super::OS_WL,
        ret: SDT_NULL,
        symbol: "eproto_fnMsgSetInt64",
        args: [
            edk::edk_arg!("字段号", SDT_INT, ArgState::NONE, "Protobuf 字段编号"),
            edk::edk_arg!("值", SDT_INT64, ArgState::NONE, "64 位长整数值"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let tag = crate::runtime::arg_i32(args, 1, 0);
        let val = crate::runtime::arg_i64(args, 2, 0);
        if let Some(m) = unsafe { crate::runtime::borrow_msg_mut(args, 0) } {
            m.set_int64(tag, val);
        }
        crate::runtime::write_null(ret);
    }
}

pub mod get_int64 {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "取长整数",
        eg: "GetInt64",
        explain: "读取指定字段号的 64 位长整数值；字段不存在时返回默认值（默认 0）。",
        owner_type: 0,
        state: super::super::OS_WL,
        ret: SDT_INT64,
        symbol: "eproto_fnMsgGetInt64",
        args: [
            edk::edk_arg!("字段号", SDT_INT, ArgState::NONE, "Protobuf 字段编号"),
            edk::edk_arg!("默认值", SDT_INT64, ArgState::OPTIONAL, "字段不存在时返回的默认值"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let tag = crate::runtime::arg_i32(args, 1, 0);
        let def = crate::runtime::arg_i64(args, 2, 0);
        let v = unsafe {
            crate::runtime::borrow_msg_ref(args, 0)
                .map(|m| m.get_int64(tag, def))
                .unwrap_or(def)
        };
        crate::runtime::write_i64(ret, v);
    }
}

pub mod set_sint64 {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "置有符号变长",
        eg: "SetSint64",
        explain: "按 ZigZag（sint64）编码写入指定字段号的 64 位有符号整数，适合高频负数。",
        owner_type: 0,
        state: super::super::OS_WL,
        ret: SDT_NULL,
        symbol: "eproto_fnMsgSetSint64",
        args: [
            edk::edk_arg!("字段号", SDT_INT, ArgState::NONE, "Protobuf 字段编号"),
            edk::edk_arg!("值", SDT_INT64, ArgState::NONE, "有符号长整数值"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let tag = crate::runtime::arg_i32(args, 1, 0);
        let val = crate::runtime::arg_i64(args, 2, 0);
        if let Some(m) = unsafe { crate::runtime::borrow_msg_mut(args, 0) } {
            m.set_sint64(tag, val);
        }
        crate::runtime::write_null(ret);
    }
}

pub mod get_sint64 {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "取有符号变长",
        eg: "GetSint64",
        explain: "按 ZigZag（sint64）解码读取指定字段号的 64 位有符号整数；不存在时返回默认值。",
        owner_type: 0,
        state: super::super::OS_WL,
        ret: SDT_INT64,
        symbol: "eproto_fnMsgGetSint64",
        args: [
            edk::edk_arg!("字段号", SDT_INT, ArgState::NONE, "Protobuf 字段编号"),
            edk::edk_arg!("默认值", SDT_INT64, ArgState::OPTIONAL, "字段不存在时返回的默认值"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let tag = crate::runtime::arg_i32(args, 1, 0);
        let def = crate::runtime::arg_i64(args, 2, 0);
        let v = unsafe {
            crate::runtime::borrow_msg_ref(args, 0)
                .map(|m| m.get_sint64(tag, def))
                .unwrap_or(def)
        };
        crate::runtime::write_i64(ret, v);
    }
}

pub mod set_fixed32 {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "置定长32",
        eg: "SetFixed32",
        explain: "按 4 字节小端定长（fixed32/sfixed32）写入指定字段号的 32 位整数值。",
        owner_type: 0,
        state: super::super::OS_WL,
        ret: SDT_NULL,
        symbol: "eproto_fnMsgSetFixed32",
        args: [
            edk::edk_arg!("字段号", SDT_INT, ArgState::NONE, "Protobuf 字段编号"),
            edk::edk_arg!("值", SDT_INT, ArgState::NONE, "32 位定长整数值"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let tag = crate::runtime::arg_i32(args, 1, 0);
        let val = crate::runtime::arg_i32(args, 2, 0);
        if let Some(m) = unsafe { crate::runtime::borrow_msg_mut(args, 0) } {
            m.set_fixed32(tag, val);
        }
        crate::runtime::write_null(ret);
    }
}

pub mod get_fixed32 {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "取定长32",
        eg: "GetFixed32",
        explain: "读取指定字段号的 32 位定长整数值；字段不存在时返回默认值。",
        owner_type: 0,
        state: super::super::OS_WL,
        ret: SDT_INT,
        symbol: "eproto_fnMsgGetFixed32",
        args: [
            edk::edk_arg!("字段号", SDT_INT, ArgState::NONE, "Protobuf 字段编号"),
            edk::edk_arg!("默认值", SDT_INT, ArgState::OPTIONAL, "字段不存在时返回的默认值"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let tag = crate::runtime::arg_i32(args, 1, 0);
        let def = crate::runtime::arg_i32(args, 2, 0);
        let v = unsafe {
            crate::runtime::borrow_msg_ref(args, 0)
                .map(|m| m.get_fixed32(tag, def))
                .unwrap_or(def)
        };
        crate::runtime::write_i32(ret, v);
    }
}

pub mod set_fixed64 {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "置定长64",
        eg: "SetFixed64",
        explain: "按 8 字节小端定长（fixed64/sfixed64）写入指定字段号的 64 位长整数值。",
        owner_type: 0,
        state: super::super::OS_WL,
        ret: SDT_NULL,
        symbol: "eproto_fnMsgSetFixed64",
        args: [
            edk::edk_arg!("字段号", SDT_INT, ArgState::NONE, "Protobuf 字段编号"),
            edk::edk_arg!("值", SDT_INT64, ArgState::NONE, "64 位定长长整数值"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let tag = crate::runtime::arg_i32(args, 1, 0);
        let val = crate::runtime::arg_i64(args, 2, 0);
        if let Some(m) = unsafe { crate::runtime::borrow_msg_mut(args, 0) } {
            m.set_fixed64(tag, val);
        }
        crate::runtime::write_null(ret);
    }
}

pub mod get_fixed64 {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "取定长64",
        eg: "GetFixed64",
        explain: "读取指定字段号的 64 位定长长整数值；字段不存在时返回默认值。",
        owner_type: 0,
        state: super::super::OS_WL,
        ret: SDT_INT64,
        symbol: "eproto_fnMsgGetFixed64",
        args: [
            edk::edk_arg!("字段号", SDT_INT, ArgState::NONE, "Protobuf 字段编号"),
            edk::edk_arg!("默认值", SDT_INT64, ArgState::OPTIONAL, "字段不存在时返回的默认值"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let tag = crate::runtime::arg_i32(args, 1, 0);
        let def = crate::runtime::arg_i64(args, 2, 0);
        let v = unsafe {
            crate::runtime::borrow_msg_ref(args, 0)
                .map(|m| m.get_fixed64(tag, def))
                .unwrap_or(def)
        };
        crate::runtime::write_i64(ret, v);
    }
}

pub mod set_float {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "置小数",
        eg: "SetFloat",
        explain: "设置指定字段号的 32 位 IEEE-754 单精度浮点数（float）。",
        owner_type: 0,
        state: super::super::OS_WL,
        ret: SDT_NULL,
        symbol: "eproto_fnMsgSetFloat",
        args: [
            edk::edk_arg!("字段号", SDT_INT, ArgState::NONE, "Protobuf 字段编号"),
            edk::edk_arg!("值", SDT_FLOAT, ArgState::NONE, "单精度小数值"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let tag = crate::runtime::arg_i32(args, 1, 0);
        let val = crate::runtime::arg_f32(args, 2, 0.0);
        if let Some(m) = unsafe { crate::runtime::borrow_msg_mut(args, 0) } {
            m.set_float(tag, val);
        }
        crate::runtime::write_null(ret);
    }
}

pub mod get_float {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "取小数",
        eg: "GetFloat",
        explain: "读取指定字段号的 32 位单精度浮点数；字段不存在时返回默认值。",
        owner_type: 0,
        state: super::super::OS_WL,
        ret: SDT_FLOAT,
        symbol: "eproto_fnMsgGetFloat",
        args: [
            edk::edk_arg!("字段号", SDT_INT, ArgState::NONE, "Protobuf 字段编号"),
            edk::edk_arg!("默认值", SDT_FLOAT, ArgState::OPTIONAL, "字段不存在时返回的默认值"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let tag = crate::runtime::arg_i32(args, 1, 0);
        let def = crate::runtime::arg_f32(args, 2, 0.0);
        let v = unsafe {
            crate::runtime::borrow_msg_ref(args, 0)
                .map(|m| m.get_float(tag, def))
                .unwrap_or(def)
        };
        crate::runtime::write_f32(ret, v);
    }
}

pub mod set_double {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "置双精度",
        eg: "SetDouble",
        explain: "设置指定字段号的 64 位 IEEE-754 双精度浮点数（double）。",
        owner_type: 0,
        state: super::super::OS_WL,
        ret: SDT_NULL,
        symbol: "eproto_fnMsgSetDouble",
        args: [
            edk::edk_arg!("字段号", SDT_INT, ArgState::NONE, "Protobuf 字段编号"),
            edk::edk_arg!("值", SDT_DOUBLE, ArgState::NONE, "双精度小数值"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let tag = crate::runtime::arg_i32(args, 1, 0);
        let val = crate::runtime::arg_f64(args, 2, 0.0);
        if let Some(m) = unsafe { crate::runtime::borrow_msg_mut(args, 0) } {
            m.set_double(tag, val);
        }
        crate::runtime::write_null(ret);
    }
}

pub mod get_double {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "取双精度",
        eg: "GetDouble",
        explain: "读取指定字段号的 64 位双精度浮点数；字段不存在时返回默认值。",
        owner_type: 0,
        state: super::super::OS_WL,
        ret: SDT_DOUBLE,
        symbol: "eproto_fnMsgGetDouble",
        args: [
            edk::edk_arg!("字段号", SDT_INT, ArgState::NONE, "Protobuf 字段编号"),
            edk::edk_arg!("默认值", SDT_DOUBLE, ArgState::OPTIONAL, "字段不存在时返回的默认值"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let tag = crate::runtime::arg_i32(args, 1, 0);
        let def = crate::runtime::arg_f64(args, 2, 0.0);
        let v = unsafe {
            crate::runtime::borrow_msg_ref(args, 0)
                .map(|m| m.get_double(tag, def))
                .unwrap_or(def)
        };
        crate::runtime::write_f64(ret, v);
    }
}

pub mod set_bool {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "置逻辑",
        eg: "SetBool",
        explain: "设置指定字段号的布尔逻辑值（bool）。",
        owner_type: 0,
        state: super::super::OS_WL,
        ret: SDT_NULL,
        symbol: "eproto_fnMsgSetBool",
        args: [
            edk::edk_arg!("字段号", SDT_INT, ArgState::NONE, "Protobuf 字段编号"),
            edk::edk_arg!("值", SDT_BOOL, ArgState::NONE, "逻辑值"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let tag = crate::runtime::arg_i32(args, 1, 0);
        let val = crate::runtime::arg_bool(args, 2, false);
        if let Some(m) = unsafe { crate::runtime::borrow_msg_mut(args, 0) } {
            m.set_bool(tag, val);
        }
        crate::runtime::write_null(ret);
    }
}

pub mod get_bool {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "取逻辑",
        eg: "GetBool",
        explain: "读取指定字段号的布尔逻辑值；字段不存在时返回默认值。",
        owner_type: 0,
        state: super::super::OS_WL,
        ret: SDT_BOOL,
        symbol: "eproto_fnMsgGetBool",
        args: [
            edk::edk_arg!("字段号", SDT_INT, ArgState::NONE, "Protobuf 字段编号"),
            edk::edk_arg!("默认值", SDT_BOOL, ArgState::OPTIONAL, "字段不存在时返回的默认值"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let tag = crate::runtime::arg_i32(args, 1, 0);
        let def = crate::runtime::arg_bool(args, 2, false);
        let v = unsafe {
            crate::runtime::borrow_msg_ref(args, 0)
                .map(|m| m.get_bool(tag, def))
                .unwrap_or(def)
        };
        crate::runtime::write_bool(ret, v);
    }
}
