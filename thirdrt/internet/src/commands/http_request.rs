//! `HTTP请求` 类方法（槽位 12..=28）。

crate::define_arc_lifecycle! {
    ty: crate::runtime::HttpRequestInner,
    init: crate::runtime::HttpRequestInner::default(),
    ctor: ("_HTTP请求构造", "HttpReqCtor", "构造 HTTP请求 对象。", "internet_fnHttpReqCtor"),
    dtor: ("_HTTP请求析构", "HttpReqDtor", "析构 HTTP请求 对象。", "internet_fnHttpReqDtor"),
    copy: ("_HTTP请求拷贝", "HttpReqCopy", "拷贝 HTTP请求 对象引用。", "internet_fnHttpReqCopy", [edk::edk_arg!("源对象", SDT_ALL, ArgState::NONE, "源 HTTP请求")]),
}

pub mod get_method {
    use edk::abi::*;
    use crate::runtime::{clone_arc_slot, write_text, HttpRequestInner};

    edk::edk_raw_cmd! {
        name: "取方法",
        eg: "GetMethod",
        explain: "返回 HTTP 请求方法（如 GET / POST）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHttpReqGetMethod",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(r) = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpRequestInner>(s) })
        {
            write_text(ret, r.method_str());
        } else {
            write_text(ret, "");
        }
    }
}

pub mod get_path {
    use edk::abi::*;
    use crate::runtime::{clone_arc_slot, write_text, HttpRequestInner};

    edk::edk_raw_cmd! {
        name: "取路径",
        eg: "GetPath",
        explain: "返回 HTTP 请求路径（不含查询串）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHttpReqGetPath",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(r) = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpRequestInner>(s) })
        {
            write_text(ret, r.path());
        } else {
            write_text(ret, "");
        }
    }
}

pub mod get_raw_query {
    use edk::abi::*;
    use crate::runtime::{clone_arc_slot, write_text, HttpRequestInner};

    edk::edk_raw_cmd! {
        name: "取原始查询",
        eg: "GetRawQuery",
        explain: "返回原始 URL 查询字符串（不含问号）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHttpReqGetRawQuery",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(r) = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpRequestInner>(s) })
        {
            write_text(ret, r.raw_query());
        } else {
            write_text(ret, "");
        }
    }
}

pub mod get_path_param {
    use edk::abi::*;
    use crate::runtime::{clone_arc_slot, read_text, write_text, HttpRequestInner};

    edk::edk_raw_cmd! {
        name: "取路径参数",
        eg: "GetPathParam",
        explain: "按名称读取路由模板中的路径参数（如 :id）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHttpReqGetPathParam",
        args: [edk::edk_arg!("参数名", SDT_TEXT, ArgState::NONE, "路径参数名")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let key = read_text(args, 1);
        let s = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpRequestInner>(s) })
            .and_then(|r| r.path_params.get(&key).cloned())
            .unwrap_or_default();
        write_text(ret, &s);
    }
}

pub mod get_query_param {
    use edk::abi::*;
    use crate::runtime::{clone_arc_slot, read_text, write_text, HttpRequestInner};

    edk::edk_raw_cmd! {
        name: "取查询参数",
        eg: "GetQueryParam",
        explain: "读取 URL 查询参数，未提供时返回默认值。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHttpReqGetQueryParam",
        args: [
            edk::edk_arg!("参数名", SDT_TEXT, ArgState::NONE, "查询参数名"),
            edk::edk_arg!("默认值", SDT_TEXT, ArgState::OPTIONAL, "不存在时返回的默认文本"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let key = read_text(args, 1);
        let def = read_text(args, 2);
        let s = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpRequestInner>(s) })
            .and_then(|r| r.query_params.get(&key).cloned())
            .unwrap_or(def);
        write_text(ret, &s);
    }
}

pub mod get_param {
    use edk::abi::*;
    use crate::runtime::{clone_arc_slot, read_text, write_text, HttpRequestInner};

    edk::edk_raw_cmd! {
        name: "取参数",
        eg: "GetParam",
        explain: "按 路径参数 -> 查询参数 -> 表单参数 顺序读取文本参数。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHttpReqGetParam",
        args: [
            edk::edk_arg!("参数名", SDT_TEXT, ArgState::NONE, "参数名"),
            edk::edk_arg!("默认值", SDT_TEXT, ArgState::OPTIONAL, "不存在时返回的默认文本"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let key = read_text(args, 1);
        let def = read_text(args, 2);
        let s = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpRequestInner>(s) })
            .and_then(|r| r.get_param_auto(&key))
            .unwrap_or(def);
        write_text(ret, &s);
    }
}

pub mod get_int_param {
    use edk::abi::*;
    use crate::runtime::{clone_arc_slot, read_i32, read_text, write_i32, HttpRequestInner};

    edk::edk_raw_cmd! {
        name: "取整数参数",
        eg: "GetIntParam",
        explain: "按 路径 -> 查询 -> 表单 顺序读取并转为整数型参数。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_INT,
        symbol: "internet_fnHttpReqGetIntParam",
        args: [
            edk::edk_arg!("参数名", SDT_TEXT, ArgState::NONE, "参数名"),
            edk::edk_arg!("默认值", SDT_INT, ArgState::OPTIONAL, "不存在或解析失败时的默认值"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let key = read_text(args, 1);
        let def = read_i32(args, 2, 0);
        let v = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpRequestInner>(s) })
            .and_then(|r| r.get_param_auto(&key))
            .and_then(|s| s.trim().parse::<i32>().ok())
            .unwrap_or(def);
        write_i32(ret, v);
    }
}

pub mod get_header {
    use edk::abi::*;
    use crate::runtime::{clone_arc_slot, read_text, write_text, HttpRequestInner};

    edk::edk_raw_cmd! {
        name: "取请求头",
        eg: "GetHeader",
        explain: "按名称（大小写无关）读取 HTTP 请求头。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHttpReqGetHeader",
        args: [edk::edk_arg!("名称", SDT_TEXT, ArgState::NONE, "请求头名称")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let key = read_text(args, 1);
        let s = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpRequestInner>(s) })
            .map(|r| r.get_header(&key))
            .unwrap_or_default();
        write_text(ret, &s);
    }
}

pub mod get_cookie {
    use edk::abi::*;
    use crate::runtime::{clone_arc_slot, read_text, write_text, HttpRequestInner};

    edk::edk_raw_cmd! {
        name: "取Cookie",
        eg: "GetCookie",
        explain: "按名称读取请求中的 Cookie 值。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHttpReqGetCookie",
        args: [edk::edk_arg!("名称", SDT_TEXT, ArgState::NONE, "Cookie 名称")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let key = read_text(args, 1);
        let s = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpRequestInner>(s) })
            .and_then(|r| r.get_cookie(&key))
            .unwrap_or_default();
        write_text(ret, &s);
    }
}

pub mod get_body_text {
    use edk::abi::*;
    use crate::runtime::{clone_arc_slot, write_text, HttpRequestInner};

    edk::edk_raw_cmd! {
        name: "取正文文本",
        eg: "GetBodyText",
        explain: "以 UTF-8 文本形式返回 HTTP 请求体。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHttpReqGetBodyText",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let s = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpRequestInner>(s) })
            .map(|r| String::from_utf8_lossy(&r.body).into_owned())
            .unwrap_or_default();
        write_text(ret, &s);
    }
}

pub mod get_body_bin {
    use edk::abi::*;
    use crate::runtime::{clone_arc_slot, write_bin, HttpRequestInner};

    edk::edk_raw_cmd! {
        name: "取正文字节集",
        eg: "GetBodyBin",
        explain: "以原始字节集返回 HTTP 请求体。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BIN,
        symbol: "internet_fnHttpReqGetBodyBin",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let data = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpRequestInner>(s) })
            .map(|r| r.body.clone())
            .unwrap_or_default();
        write_bin(ret, &data);
    }
}

pub mod get_remote_addr {
    use edk::abi::*;
    use crate::runtime::{clone_arc_slot, write_text, HttpRequestInner};

    edk::edk_raw_cmd! {
        name: "取客户端地址",
        eg: "GetRemoteAddr",
        explain: "返回客户端 IP:端口 地址文本。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHttpReqGetRemoteAddr",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let s = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpRequestInner>(s) })
            .map(|r| r.remote_addr_string())
            .unwrap_or_default();
        write_text(ret, &s);
    }
}

pub mod set_attr {
    use edk::abi::*;
    use crate::runtime::{clone_arc_slot, read_text, write_bool, HttpRequestInner};

    edk::edk_raw_cmd! {
        name: "置属性",
        eg: "SetAttr",
        explain: "在当前请求上下文中存取临时键值（常用于中间件向路由透传用户信息）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHttpReqSetAttr",
        args: [
            edk::edk_arg!("键名", SDT_TEXT, ArgState::NONE, "键名"),
            edk::edk_arg!("值", SDT_TEXT, ArgState::NONE, "值文本"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(r) = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpRequestInner>(s) })
        else {
            write_bool(ret, false);
            return;
        };
        r.attrs
            .write()
            .unwrap_or_else(|e| e.into_inner())
            .insert(read_text(args, 1), read_text(args, 2));
        write_bool(ret, true);
    }
}

pub mod get_attr {
    use edk::abi::*;
    use crate::runtime::{clone_arc_slot, read_text, write_text, HttpRequestInner};

    edk::edk_raw_cmd! {
        name: "取属性",
        eg: "GetAttr",
        explain: "读取请求上下文中的临时属性值。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHttpReqGetAttr",
        args: [
            edk::edk_arg!("键名", SDT_TEXT, ArgState::NONE, "键名"),
            edk::edk_arg!("默认值", SDT_TEXT, ArgState::OPTIONAL, "不存在时的默认值"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let key = read_text(args, 1);
        let def = read_text(args, 2);
        let s = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpRequestInner>(s) })
            .and_then(|r| {
                r.attrs
                    .read()
                    .unwrap_or_else(|e| e.into_inner())
                    .get(&key)
                    .cloned()
            })
            .unwrap_or(def);
        write_text(ret, &s);
    }
}


// ============================================================================
// v2.0 Extended HTTPRequest Methods (Slots 78..=94)
// ============================================================================

pub mod get_form_param {
    use edk::abi::*;
    use crate::runtime::{clone_arc_slot, read_text, write_text, HttpRequestInner};

    edk::edk_raw_cmd! {
        name: "取表单参数",
        eg: "GetFormParam",
        explain: "读取 application/x-www-form-urlencoded 或 multipart/form-data 中的表单文本字段。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHttpReqGetFormParam",
        args: [
            edk::edk_arg!("参数名", SDT_TEXT, ArgState::NONE, "表单字段名"),
            edk::edk_arg!("默认值", SDT_TEXT, ArgState::OPTIONAL, "不存在时的默认值"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let key = read_text(args, 1);
        let def = read_text(args, 2);
        let s = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpRequestInner>(s) })
            .and_then(|r| r.form_params.get(&key).cloned())
            .unwrap_or(def);
        write_text(ret, &s);
    }
}

pub mod get_double_param {
    use edk::abi::*;
    use crate::runtime::{clone_arc_slot, read_f64, read_text, write_f64, HttpRequestInner};

    edk::edk_raw_cmd! {
        name: "取小数参数",
        eg: "GetDoubleParam",
        explain: "按 路径 -> 查询 -> 表单 顺序读取并转为双精度小数型参数。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_DOUBLE,
        symbol: "internet_fnHttpReqGetDoubleParam",
        args: [
            edk::edk_arg!("参数名", SDT_TEXT, ArgState::NONE, "参数名"),
            edk::edk_arg!("默认值", SDT_DOUBLE, ArgState::OPTIONAL, "不存在或解析失败时的默认值"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let key = read_text(args, 1);
        let def = read_f64(args, 2, 0.0);
        let v = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpRequestInner>(s) })
            .and_then(|r| r.get_param_auto(&key))
            .and_then(|s| s.trim().parse::<f64>().ok())
            .unwrap_or(def);
        write_f64(ret, v);
    }
}

pub mod get_all_params_json {
    use edk::abi::*;
    use crate::runtime::{clone_arc_slot, write_json_from_str, HttpRequestInner};

    edk::edk_raw_cmd! {
        name: "取所有参数JSON",
        eg: "GetAllParamsJson",
        explain: "返回合并后的路径参数、查询参数与表单参数（原生 JSON 对象）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: JSON_DATA_TYPE,
        symbol: "internet_fnHttpReqGetAllParamsJson",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let j = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpRequestInner>(s) })
            .map(|r| r.all_params_json())
            .unwrap_or_else(|| "{}".to_string());
        write_json_from_str(ret, &j);
    }
}

pub mod get_all_headers_json {
    use edk::abi::*;
    use crate::runtime::{clone_arc_slot, write_json_from_str, HttpRequestInner};

    edk::edk_raw_cmd! {
        name: "取所有请求头JSON",
        eg: "GetAllHeadersJson",
        explain: "返回全部 HTTP 请求头键值对（键名已规范小写，原生 JSON 对象）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: JSON_DATA_TYPE,
        symbol: "internet_fnHttpReqGetAllHeadersJson",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let j = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpRequestInner>(s) })
            .map(|r| r.all_headers_json())
            .unwrap_or_else(|| "{}".to_string());
        write_json_from_str(ret, &j);
    }
}

pub mod get_body_json {
    use edk::abi::*;
    use crate::runtime::{clone_arc_slot, write_json_from_str, HttpRequestInner};

    edk::edk_raw_cmd! {
        name: "取正文JSON",
        eg: "GetBodyJson",
        explain: "将 HTTP 请求正文直接解析为原生 JSON 对象。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: JSON_DATA_TYPE,
        symbol: "internet_fnHttpReqGetBodyJson",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let s = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpRequestInner>(s) })
            .map(|r| String::from_utf8_lossy(&r.body).into_owned())
            .unwrap_or_default();
        write_json_from_str(ret, &s);
    }
}

pub mod get_protocol_version {
    use edk::abi::*;
    use crate::runtime::{clone_arc_slot, write_text, HttpRequestInner};

    edk::edk_raw_cmd! {
        name: "取协议版本",
        eg: "GetProtocolVersion",
        explain: "返回当前请求的 HTTP 协议版本（如 HTTP/1.1 或 HTTP/2.0）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHttpReqGetProtocolVersion",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let v = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpRequestInner>(s) })
            .map(|r| r.version)
            .unwrap_or("");
        write_text(ret, v);
    }
}

pub mod get_client_ip {
    use edk::abi::*;
    use crate::runtime::{clone_arc_slot, write_text, HttpRequestInner};

    edk::edk_raw_cmd! {
        name: "取客户端IP",
        eg: "GetClientIp",
        explain: "获取真实客户端 IP（依次识别 X-Forwarded-For、X-Real-IP 与对端连接 IP）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHttpReqGetClientIp",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ip = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpRequestInner>(s) })
            .map(|r| r.client_ip())
            .unwrap_or_default();
        write_text(ret, &ip);
    }
}

pub mod get_upload_file_count {
    use edk::abi::*;
    use crate::runtime::{clone_arc_slot, write_i32, HttpRequestInner};

    edk::edk_raw_cmd! {
        name: "取上传文件数量",
        eg: "GetUploadFileCount",
        explain: "返回 multipart/form-data 请求中已解析的上传文件数量。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_INT,
        symbol: "internet_fnHttpReqGetUploadFileCount",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let n = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpRequestInner>(s) })
            .map(|r| r.files.len() as i32)
            .unwrap_or(0);
        write_i32(ret, n);
    }
}

pub mod get_upload_file_name {
    use edk::abi::*;
    use crate::runtime::{clone_arc_slot, write_text, HttpRequestInner};

    edk::edk_raw_cmd! {
        name: "取上传文件名",
        eg: "GetUploadFileName",
        explain: "按表单字段名或 1 起始序号获取上传文件的原始文件名。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHttpReqGetUploadFileName",
        args: [edk::edk_arg!("字段或序号", SDT_ALL, ArgState::RECEIVE_ALL_TYPE, "表单字段名（文本型）或 1 起始索引（整数型）")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let name = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpRequestInner>(s) })
            .and_then(|r| r.find_upload_file_by_key_or_index(args, 1).map(|f| f.file_name.clone()))
            .unwrap_or_default();
        write_text(ret, &name);
    }
}

pub mod get_upload_file_content_type {
    use edk::abi::*;
    use crate::runtime::{clone_arc_slot, write_text, HttpRequestInner};

    edk::edk_raw_cmd! {
        name: "取上传文件类型",
        eg: "GetUploadFileContentType",
        explain: "按表单字段名或 1 起始序号获取上传文件的 MIME 类型。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHttpReqGetUploadFileType",
        args: [edk::edk_arg!("字段或序号", SDT_ALL, ArgState::RECEIVE_ALL_TYPE, "表单字段名（文本型）或 1 起始索引（整数型）")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ct = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpRequestInner>(s) })
            .and_then(|r| r.find_upload_file_by_key_or_index(args, 1).map(|f| f.content_type.clone()))
            .unwrap_or_default();
        write_text(ret, &ct);
    }
}

pub mod get_upload_file_data {
    use edk::abi::*;
    use crate::runtime::{clone_arc_slot, write_bin, HttpRequestInner};

    edk::edk_raw_cmd! {
        name: "取上传文件数据",
        eg: "GetUploadFileData",
        explain: "按表单字段名或 1 起始序号读取上传文件的原始二进制字节集。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BIN,
        symbol: "internet_fnHttpReqGetUploadFileData",
        args: [edk::edk_arg!("字段或序号", SDT_ALL, ArgState::RECEIVE_ALL_TYPE, "表单字段名（文本型）或 1 起始索引（整数型）")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let data = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpRequestInner>(s) })
            .and_then(|r| r.find_upload_file_by_key_or_index(args, 1).map(|f| f.data.clone()))
            .unwrap_or_default();
        write_bin(ret, &data);
    }
}

pub mod save_upload_file {
    use edk::abi::*;
    use crate::runtime::{clone_arc_slot, read_text, write_bool, HttpRequestInner};

    edk::edk_raw_cmd! {
        name: "保存上传文件",
        eg: "SaveUploadFile",
        explain: "将指定上传文件保存到本地磁盘路径。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHttpReqSaveUploadFile",
        args: [
            edk::edk_arg!("字段或序号", SDT_ALL, ArgState::RECEIVE_ALL_TYPE, "表单字段名（文本型）或 1 起始索引（整数型）"),
            edk::edk_arg!("保存路径", SDT_TEXT, ArgState::NONE, "目标文件完整路径"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let target = read_text(args, 2);
        let ok = if target.is_empty() {
            false
        } else {
            args.first()
                .and_then(|s| unsafe { clone_arc_slot::<HttpRequestInner>(s) })
                .and_then(|r| r.find_upload_file_by_key_or_index(args, 1).map(|f| f.data.clone()))
                .map(|bytes| {
                    if let Some(parent) = std::path::Path::new(&target).parent() {
                        if !parent.as_os_str().is_empty() {
                            let _ = std::fs::create_dir_all(parent);
                        }
                    }
                    std::fs::write(&target, bytes).is_ok()
                })
                .unwrap_or(false)
        };
        write_bool(ret, ok);
    }
}

pub mod get_session_id {
    use edk::abi::*;
    use crate::runtime::{clone_arc_slot, write_text, HttpRequestInner};

    edk::edk_raw_cmd! {
        name: "取SessionID",
        eg: "GetSessionId",
        explain: "返回当前请求的 Session 会话标识（需先在 HTTP服务器 上调用 启用Session）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHttpReqGetSessionId",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let sid = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpRequestInner>(s) })
            .map(|r| r.ensure_session_id())
            .unwrap_or_default();
        write_text(ret, &sid);
    }
}

pub mod get_session {
    use edk::abi::*;
    use crate::runtime::{clone_arc_slot, read_text, write_text, HttpRequestInner};

    edk::edk_raw_cmd! {
        name: "取Session",
        eg: "GetSession",
        explain: "读取当前客户端 Session 中的键值，不存在返回默认值。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHttpReqGetSession",
        args: [
            edk::edk_arg!("键名", SDT_TEXT, ArgState::NONE, "Session 键名"),
            edk::edk_arg!("默认值", SDT_TEXT, ArgState::OPTIONAL, "不存在时的默认值"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let key = read_text(args, 1);
        let def = read_text(args, 2);
        let val = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpRequestInner>(s) })
            .and_then(|r| r.get_session(&key))
            .unwrap_or(def);
        write_text(ret, &val);
    }
}

pub mod set_session {
    use edk::abi::*;
    use crate::runtime::{clone_arc_slot, read_text, write_bool, HttpRequestInner};

    edk::edk_raw_cmd! {
        name: "置Session",
        eg: "SetSession",
        explain: "向当前客户端 Session 写入键值（首次写入时自动下发 Set-Cookie）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHttpReqSetSession",
        args: [
            edk::edk_arg!("键名", SDT_TEXT, ArgState::NONE, "Session 键名"),
            edk::edk_arg!("值", SDT_TEXT, ArgState::NONE, "键值文本"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpRequestInner>(s) })
            .map(|r| r.set_session(&read_text(args, 1), &read_text(args, 2)))
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod remove_session {
    use edk::abi::*;
    use crate::runtime::{clone_arc_slot, read_text, write_bool, HttpRequestInner};

    edk::edk_raw_cmd! {
        name: "删除Session",
        eg: "RemoveSession",
        explain: "删除当前客户端 Session 中的指定键。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHttpReqRemoveSession",
        args: [edk::edk_arg!("键名", SDT_TEXT, ArgState::NONE, "Session 键名")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpRequestInner>(s) })
            .map(|r| r.remove_session_key(&read_text(args, 1)))
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod destroy_session {
    use edk::abi::*;
    use crate::runtime::{clone_arc_slot, write_bool, HttpRequestInner};

    edk::edk_raw_cmd! {
        name: "销毁Session",
        eg: "DestroySession",
        explain: "销毁当前客户端整个 Session 并清除对应 Cookie。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHttpReqDestroySession",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpRequestInner>(s) })
            .map(|r| r.destroy_session())
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}
