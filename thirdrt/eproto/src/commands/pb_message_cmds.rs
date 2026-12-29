//! `PB消息`（`owner_type = 0`）生命周期钩子与全部 43 条成员命令（槽位 `0..=42`）。

const OS_WL: edk::abi::CommandState = edk::abi::CommandState(
    edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw(),
);

pub mod ctor {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "_PB消息构造",
        eg: "PbMsgCtor",
        explain: "构造 PB消息 对象。",
        owner_type: 0,
        state: CommandState(CommandState::OBJECT_CONSTRUCT.raw() | CommandState::HIDDEN.raw() | super::OS_WL.raw()),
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
        state: CommandState(CommandState::OBJECT_COPY.raw() | CommandState::HIDDEN.raw() | super::OS_WL.raw()),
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
        state: CommandState(CommandState::OBJECT_FREE.raw() | CommandState::HIDDEN.raw() | super::OS_WL.raw()),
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
        state: super::OS_WL,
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
        state: super::OS_WL,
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
        state: super::OS_WL,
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
        state: super::OS_WL,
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
        state: super::OS_WL,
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
        state: super::OS_WL,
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
        state: super::OS_WL,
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
        state: super::OS_WL,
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
        state: super::OS_WL,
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
        state: super::OS_WL,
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
        state: super::OS_WL,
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
        state: super::OS_WL,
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
        state: super::OS_WL,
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
        state: super::OS_WL,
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
        state: super::OS_WL,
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
        state: super::OS_WL,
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
        state: super::OS_WL,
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
        state: super::OS_WL,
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
        state: super::OS_WL,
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
        state: super::OS_WL,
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

pub mod set_string {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "置文本",
        eg: "SetString",
        explain: "设置指定字段号的 UTF-8 文本值（string）。",
        owner_type: 0,
        state: super::OS_WL,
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
        state: super::OS_WL,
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
        state: super::OS_WL,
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
        state: super::OS_WL,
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
        state: super::OS_WL,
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
        state: super::OS_WL,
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
        state: super::OS_WL,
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
        state: super::OS_WL,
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
        state: CommandState(super::OS_WL.raw() | CommandState::RETURN_ARRAY.raw()),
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
        state: super::OS_WL,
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
        state: CommandState(super::OS_WL.raw() | CommandState::RETURN_ARRAY.raw()),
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
        state: super::OS_WL,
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
        state: CommandState(super::OS_WL.raw() | CommandState::RETURN_ARRAY.raw()),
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
        state: super::OS_WL,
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
        state: CommandState(super::OS_WL.raw() | CommandState::RETURN_ARRAY.raw()),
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
        state: super::OS_WL,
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
        state: super::OS_WL,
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
        state: super::OS_WL,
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
        state: super::OS_WL,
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
        state: super::OS_WL,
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
