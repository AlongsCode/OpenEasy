//! `HTTP客户端响应` 类方法（槽位 327..=339）。
//!
//! 不可变强类型 HTTP 客户端响应对象，底层封装 `Arc<HttpClientResponseInner>`：
//! - 多协程共享同一 `HTTP客户端` 连接池并发请求时零状态串值；
//! - 原始二进制正文零转义保存，按需读取 UTF-8 文本、原始字节集或直接解析原生 `JSON`。

use crate::http_client::HttpClientResponseInner;

crate::define_arc_lifecycle! {
    ty: crate::http_client::HttpClientResponseInner,
    init: crate::http_client::HttpClientResponseInner::new_empty(),
    ctor: ("_HTTP客户端响应构造", "HttpClientRespCtor", "构造 HTTP客户端响应 对象。", "internet_fnHttpClientRespCtor"),
    dtor: ("_HTTP客户端响应析构", "HttpClientRespDtor", "析构 HTTP客户端响应 对象。", "internet_fnHttpClientRespDtor"),
    copy: ("_HTTP客户端响应拷贝", "HttpClientRespCopy", "拷贝 HTTP客户端响应 对象引用。", "internet_fnHttpClientRespCopy", [edk::edk_arg!("源对象", SDT_ALL, ArgState::NONE, "源 HTTP客户端响应")]),
}

fn ensure_resp(self_arg: &edk::abi::MDataInf) -> std::sync::Arc<HttpClientResponseInner> {
    crate::runtime::ensure_arc_slot(self_arg, HttpClientResponseInner::new_empty)
}

pub mod is_ok {
    use edk::abi::*;
    use super::ensure_resp;
    use crate::runtime::write_bool;

    edk::edk_raw_cmd! {
        name: "是否成功",
        eg: "IsOk",
        explain: "当 HTTP 状态码位于 200..299 且无传输层错误时返回真，否则返回假。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHttpClientRespIsOk",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args.first().map(|s| ensure_resp(s).is_ok()).unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod get_status {
    use edk::abi::*;
    use super::ensure_resp;
    use crate::runtime::write_i32;

    edk::edk_raw_cmd! {
        name: "取状态码",
        eg: "GetStatus",
        explain: "返回 HTTP 响应状态码（如 200 / 201 / 401 / 404 / 500；若同步请求传输层失败则返回 0）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_INT,
        symbol: "internet_fnHttpClientRespGetStatus",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let st = args.first().map(|s| ensure_resp(s).status()).unwrap_or(0);
        write_i32(ret, st);
    }
}

pub mod get_text {
    use edk::abi::*;
    use super::ensure_resp;
    use crate::runtime::write_text;

    edk::edk_raw_cmd! {
        name: "取正文",
        eg: "GetText",
        explain: "以 UTF-8 文本形式返回响应正文（HTML、纯文本、XML、JSON 等均可）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHttpClientRespGetText",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_text(ret, "");
            return;
        };
        let resp = ensure_resp(s);
        let text = resp.text();
        write_text(ret, text.as_ref());
    }
}

pub mod get_bytes {
    use edk::abi::*;
    use super::ensure_resp;
    use crate::runtime::write_bin;

    edk::edk_raw_cmd! {
        name: "取字节集",
        eg: "GetBytes",
        explain: "返回原始二进制响应体字节集（适合图片、压缩包、Protobuf、文件流，零文本转义）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BIN,
        symbol: "internet_fnHttpClientRespGetBytes",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_bin(ret, &[]);
            return;
        };
        let resp = ensure_resp(s);
        write_bin(ret, resp.bytes());
    }
}

pub mod get_json {
    use edk::abi::*;
    use super::ensure_resp;
    use crate::runtime::write_json_from_bytes;

    edk::edk_raw_cmd! {
        name: "取JSON",
        eg: "GetJson",
        explain: "直接从原始响应字节解析并返回原生 JSON 对象（零中间转义拷贝；非合法 JSON 时返回空 JSON）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: JSON_DATA_TYPE,
        symbol: "internet_fnHttpClientRespGetJson",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_json_from_bytes(ret, b"");
            return;
        };
        let resp = ensure_resp(s);
        write_json_from_bytes(ret, resp.bytes());
    }
}

pub mod get_header {
    use edk::abi::*;
    use super::ensure_resp;
    use crate::runtime::{read_text, write_text};

    edk::edk_raw_cmd! {
        name: "取响应头",
        eg: "GetHeader",
        explain: "按名称读取响应头值（不区分大小写，如 Content-Type / Set-Cookie）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHttpClientRespGetHeader",
        args: [edk::edk_arg!("名称", SDT_TEXT, ArgState::NONE, "响应头名称（不区分大小写）")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_text(ret, "");
            return;
        };
        let resp = ensure_resp(s);
        let name = read_text(args, 1);
        write_text(ret, resp.header(&name));
    }
}

pub mod get_headers_json {
    use edk::abi::*;
    use super::ensure_resp;
    use crate::runtime::write_json_from_str;

    edk::edk_raw_cmd! {
        name: "取所有响应头JSON",
        eg: "GetHeadersJson",
        explain: "以原生 JSON 对象返回本次 HTTP 响应的全部响应头。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: JSON_DATA_TYPE,
        symbol: "internet_fnHttpClientRespGetHeadersJson",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let j = args
            .first()
            .map(|s| ensure_resp(s).headers_json())
            .unwrap_or_else(|| "{}".to_string());
        write_json_from_str(ret, &j);
    }
}

pub mod get_url {
    use edk::abi::*;
    use super::ensure_resp;
    use crate::runtime::write_text;

    edk::edk_raw_cmd! {
        name: "取最后网址",
        eg: "GetUrl",
        explain: "返回本次请求（含重定向跟随之后）的最终 URL。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHttpClientRespGetUrl",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_text(ret, "");
            return;
        };
        let resp = ensure_resp(s);
        write_text(ret, resp.url());
    }
}

pub mod get_protocol {
    use edk::abi::*;
    use super::ensure_resp;
    use crate::runtime::write_text;

    edk::edk_raw_cmd! {
        name: "取协议",
        eg: "GetProtocol",
        explain: "返回本次响应协商使用的 HTTP 协议版本（如 HTTP/1.1 或 HTTP/2.0）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHttpClientRespGetProtocol",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_text(ret, "");
            return;
        };
        let resp = ensure_resp(s);
        write_text(ret, resp.protocol());
    }
}

pub mod get_error {
    use edk::abi::*;
    use super::ensure_resp;
    use crate::runtime::write_text;

    edk::edk_raw_cmd! {
        name: "取错误",
        eg: "GetError",
        explain: "返回同步请求传输层失败时的错误描述（收到服务器 HTTP 响应时为空文本）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHttpClientRespGetError",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_text(ret, "");
            return;
        };
        let resp = ensure_resp(s);
        write_text(ret, resp.error());
    }
}
