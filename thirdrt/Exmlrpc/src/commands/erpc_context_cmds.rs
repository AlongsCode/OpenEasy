//! `RPC上下文` (owner_type = 2) 生命周期与成员方法（槽位 40..=50）。

pub mod ctor {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "_RPC上下文构造",
        eg: "RpcContextCtor",
        explain: "构造 RPC上下文 对象。",
        owner_type: 2,
        state: CommandState(CommandState::OBJECT_CONSTRUCT.raw() | CommandState::HIDDEN.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_NULL,
        symbol: "exmlrpc_fnRpcCtxCtor",
        args: [],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        crate::rpc_dispatch::ctor_rpc_ctx(args);
    }
}

pub mod copy {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "_RPC上下文复制",
        eg: "RpcContextCopy",
        explain: "复制 RPC上下文 对象引用。",
        owner_type: 2,
        state: CommandState(CommandState::OBJECT_COPY.raw() | CommandState::HIDDEN.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_NULL,
        symbol: "exmlrpc_fnRpcCtxCopy",
        args: [],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        crate::rpc_dispatch::copy_rpc_ctx(args);
    }
}

pub mod dtor {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "_RPC上下文析构",
        eg: "RpcContextDtor",
        explain: "释放 RPC上下文 对象引用。",
        owner_type: 2,
        state: CommandState(CommandState::OBJECT_FREE.raw() | CommandState::HIDDEN.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_NULL,
        symbol: "exmlrpc_fnRpcCtxDtor",
        args: [],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        crate::rpc_dispatch::dtor_rpc_ctx(args);
    }
}

pub mod get_client_handle {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "取客户句柄",
        eg: "GetClientHandle",
        explain: "返回当前请求/事件所属客户端连接句柄。",
        owner_type: 2,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_INT,
        symbol: "exmlrpc_fnRpcCtxGetClientHandle",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let h = unsafe { crate::rpc_dispatch::borrow_rpc_ctx(args).map(|c| c.client_handle).unwrap_or(0) };
        crate::runtime::write_i32(ret, h);
    }
}

pub mod get_client_ip {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "取客户IP",
        eg: "GetClientIP",
        explain: "返回当前请求/事件所属客户端的远端 IP 地址。",
        owner_type: 2,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "exmlrpc_fnRpcCtxGetClientIP",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ip = unsafe { crate::rpc_dispatch::borrow_rpc_ctx(args).map(|c| c.peer_ip.clone()).unwrap_or_default() };
        crate::runtime::write_text_str(ret, &ip);
    }
}

pub mod get_proto_ver {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "取协议版本",
        eg: "GetProtoVersion",
        explain: "返回当前客户端连接协商的 ERPC 协议版本（1 或 2）。",
        owner_type: 2,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_INT,
        symbol: "exmlrpc_fnRpcCtxGetProtoVer",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let v = unsafe { crate::rpc_dispatch::borrow_rpc_ctx(args).map(|c| c.proto_ver).unwrap_or(0) };
        crate::runtime::write_i32(ret, v);
    }
}

pub mod get_method {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "取方法名",
        eg: "GetMethod",
        explain: "返回当前被调用的 RPC 方法全名（如 \"user.get\"）；连接/原始事件为空文本。",
        owner_type: 2,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "exmlrpc_fnRpcCtxGetMethod",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let m = unsafe { crate::rpc_dispatch::borrow_rpc_ctx(args).map(|c| c.method.clone()).unwrap_or_default() };
        crate::runtime::write_text_str(ret, &m);
    }
}

pub mod get_raw_text {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "取原始文本",
        eg: "GetRawText",
        explain: "返回当前请求或消息帧的原始 UTF-8/GBK 文本载荷。",
        owner_type: 2,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "exmlrpc_fnRpcCtxGetRawText",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let bytes = unsafe { crate::rpc_dispatch::borrow_rpc_ctx(args).map(|c| c.raw_payload.clone()).unwrap_or_default() };
        let s = String::from_utf8_lossy(&bytes);
        crate::runtime::write_text_str(ret, &s);
    }
}

pub mod get_raw_bin {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "取原始字节集",
        eg: "GetRawBin",
        explain: "返回当前请求或消息帧的原始字节集载荷。",
        owner_type: 2,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BIN,
        symbol: "exmlrpc_fnRpcCtxGetRawBin",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let bytes = unsafe { crate::rpc_dispatch::borrow_rpc_ctx(args).map(|c| c.raw_payload.clone()).unwrap_or_default() };
        crate::runtime::write_bin_bytes(ret, &bytes);
    }
}

pub mod set_attr {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "置属性",
        eg: "SetAttr",
        explain: "在当前请求上下文中写入自定义键值属性（常用于 @eRPC中间件 鉴权后向 @eRPC方法 传递用户ID等）。",
        owner_type: 2,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_NULL,
        symbol: "exmlrpc_fnRpcCtxSetAttr",
        args: [
            edk::edk_arg!("属性名", SDT_TEXT, ArgState::NONE, "属性键名"),
            edk::edk_arg!("属性值", SDT_TEXT, ArgState::NONE, "属性文本值"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let k = crate::runtime::arg_text_lossy(args, 1);
        let v = crate::runtime::arg_text_lossy(args, 2);
        if let Some(c) = unsafe { crate::rpc_dispatch::borrow_rpc_ctx(args) } {
            c.set_attr(&k, &v);
        }
        crate::runtime::write_null(ret);
    }
}

pub mod get_attr {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "取属性",
        eg: "GetAttr",
        explain: "读取当前请求上下文中的自定义键值属性；不存在时返回默认值。",
        owner_type: 2,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "exmlrpc_fnRpcCtxGetAttr",
        args: [
            edk::edk_arg!("属性名", SDT_TEXT, ArgState::NONE, "属性键名"),
            edk::edk_arg!("默认值", SDT_TEXT, ArgState::OPTIONAL, "不存在时返回的默认文本"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let k = crate::runtime::arg_text_lossy(args, 1);
        let def = crate::runtime::arg_text_lossy(args, 2);
        let v = unsafe { crate::rpc_dispatch::borrow_rpc_ctx(args).map(|c| c.get_attr(&k, &def)).unwrap_or(def) };
        crate::runtime::write_text_str(ret, &v);
    }
}
