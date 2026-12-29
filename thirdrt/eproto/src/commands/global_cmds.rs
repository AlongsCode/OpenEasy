//! 全局零样板静态反射编解码、错误查询与线格式快速校验命令（槽位 `43..=46`）。

const OS_WL: edk::abi::CommandState = edk::abi::CommandState(
    edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw(),
);

pub mod encode_struct {
    use edk::abi::*;
    use edk::reflect::StructArgRef;

    edk::edk_raw_cmd! {
        name: "PB编码结构",
        eg: "PbEncodeStruct",
        explain: "利用静态反射直接将任意自定义数据类型（支持 @字段号/@PB类型/@忽略PB、嵌套结构体与一维数组）编码为标准 Protobuf 二进制字节集。",
        category: 1,
        state: super::OS_WL,
        ret: SDT_BIN,
        symbol: "eproto_fnEncodeStruct",
        args: [
            edk::edk_arg!(
                "结构体",
                SDT_ALL,
                ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::RECEIVE_STRUCT_DESC.raw()),
                "要编码的自定义数据类型变量"
            ),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        crate::runtime::clear_global_error();
        let Some(arg0) = args.first() else {
            crate::runtime::set_global_error("PB编码结构 缺少结构体参数");
            crate::runtime::write_bin(ret, &[]);
            return;
        };
        let Some(sarg) = (unsafe { StructArgRef::from_arg(arg0) }) else {
            crate::runtime::set_global_error("PB编码结构 参数不是有效的静态反射结构体描述符");
            crate::runtime::write_bin(ret, &[]);
            return;
        };
        match unsafe { crate::struct_codec::encode_struct_arg(sarg) } {
            Ok(bytes) => crate::runtime::write_bin(ret, &bytes),
            Err(e) => {
                crate::runtime::set_global_error(e);
                crate::runtime::write_bin(ret, &[]);
            }
        }
    }
}

pub mod decode_struct {
    use edk::abi::*;
    use edk::reflect::StructArgRef;

    edk::edk_raw_cmd! {
        name: "PB解码到结构",
        eg: "PbDecodeStruct",
        explain: "将标准 Protobuf 二进制字节集直接反序列化写入目标自定义数据类型（支持自动构造嵌套结构体、重建一维数组及 packed/unpacked 双形态）。",
        category: 1,
        state: super::OS_WL,
        ret: SDT_BOOL,
        symbol: "eproto_fnDecodeStruct",
        args: [
            edk::edk_arg!("数据", SDT_BIN, ArgState::NONE, "Protobuf 二进制编码字节集"),
            edk::edk_arg!(
                "结构体",
                SDT_ALL,
                ArgState(
                    ArgState::RECEIVE_VAR.raw()
                        | ArgState::RECEIVE_ALL_TYPE.raw()
                        | ArgState::RECEIVE_STRUCT_DESC.raw()
                ),
                "接收解码结果的自定义数据类型变量（参考传参）"
            ),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        crate::runtime::clear_global_error();
        if args.len() < 2 {
            crate::runtime::set_global_error("PB解码到结构 缺少必需参数");
            crate::runtime::write_bool(ret, false);
            return;
        }
        let data = crate::runtime::arg_bin_slice(args, 0);
        let Some(sarg) = (unsafe { StructArgRef::from_arg(&args[1]) }) else {
            crate::runtime::set_global_error("PB解码到结构 目标参数不是有效的静态反射结构体描述符");
            crate::runtime::write_bool(ret, false);
            return;
        };
        match unsafe { crate::struct_codec::decode_struct_arg(data, sarg) } {
            Ok(()) => crate::runtime::write_bool(ret, true),
            Err(e) => {
                crate::runtime::set_global_error(e);
                crate::runtime::write_bool(ret, false);
            }
        }
    }
}

pub mod get_last_error {
    use edk::abi::*;

    edk::edk_raw_cmd! {
        name: "PB取最后错误",
        eg: "PbGetLastError",
        explain: "返回当前线程最近一次 Protobuf 编解码或校验失败的详细错误文本。",
        category: 1,
        state: super::OS_WL,
        ret: SDT_TEXT,
        symbol: "eproto_fnGetLastError",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, _args: &[MDataInf]) {
        let err = crate::runtime::get_global_error();
        crate::runtime::write_text(ret, &err);
    }
}

pub mod validate_message {
    use edk::abi::*;

    edk::edk_raw_cmd! {
        name: "PB校验消息",
        eg: "PbValidateMessage",
        explain: "快速扫描校验二进制字节集是否为合法的 Protobuf 线格式消息（防范畸形 varint、非法标签与越界长度攻击）。",
        category: 1,
        state: super::OS_WL,
        ret: SDT_BOOL,
        symbol: "eproto_fnValidateMessage",
        args: [edk::edk_arg!("数据", SDT_BIN, ArgState::NONE, "待校验的 Protobuf 二进制字节集")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        crate::runtime::clear_global_error();
        let data = crate::runtime::arg_bin_slice(args, 0);
        match crate::wire::validate_message(data) {
            Ok(()) => crate::runtime::write_bool(ret, true),
            Err(e) => {
                crate::runtime::set_global_error(e);
                crate::runtime::write_bool(ret, false);
            }
        }
    }
}
