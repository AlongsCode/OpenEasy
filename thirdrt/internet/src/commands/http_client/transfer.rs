//! `HTTP客户端` 二进制请求、文件上传/下载与强类型响应对象命令。

pub mod request_bin_sync {
    use edk::abi::*;
    use super::super::ensure_client;
    use crate::runtime::{read_body_payload, read_json_text, read_text, write_bin};

    edk::edk_raw_cmd! {
        name: "请求字节集",
        eg: "RequestBin",
        explain: "发送同步 HTTP/HTTPS 请求并以原始二进制字节集返回响应体（适合下载图片、压缩包、Protobuf 等）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BIN,
        symbol: "internet_fnHttpClientRequestBin",
        args: [
            edk::edk_arg!("方法", SDT_TEXT, ArgState::NONE, "HTTP 方法"),
            edk::edk_arg!("网址", SDT_TEXT, ArgState::NONE, "完整 URL"),
            edk::edk_arg!("正文", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::OPTIONAL.raw()), "可选请求体（支持字节集、文本或原生 JSON）"),
            edk::edk_arg!("内容类型", SDT_TEXT, ArgState::OPTIONAL, "可选 Content-Type（留空自动按正文类型推断）"),
            edk::edk_arg!("附加请求头", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::OPTIONAL.raw()), "可选请求头（支持 Key: Value 换行文本或原生 JSON 对象）"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_bin(ret, &[]);
            return;
        };
        let (body, kind) = read_body_payload(args, 3);
        let bytes = ensure_client(s).request_payload_bin_sync(
            &read_text(args, 1),
            &read_text(args, 2),
            body,
            kind,
            &read_text(args, 4),
            &read_json_text(args, 5),
        );
        write_bin(ret, &bytes);
    }
}

pub mod request_bin_async {
    use edk::abi::*;
    use super::super::ensure_client;
    use crate::runtime::{read_body_payload, read_json_text, read_text, write_i64};

    edk::edk_raw_cmd! {
        name: "异步请求字节集",
        eg: "AsyncRequestBin",
        explain: "发起非阻塞异步二进制请求并直接返回字节集响应体。",
        category: -1,
        state: CommandState(CommandState::ASYNC.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BIN,
        symbol: "internet_fnHttpClientAsyncRequestBin",
        args: [
            edk::edk_arg!("方法", SDT_TEXT, ArgState::NONE, "HTTP 方法"),
            edk::edk_arg!("网址", SDT_TEXT, ArgState::NONE, "完整 URL"),
            edk::edk_arg!("正文", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::OPTIONAL.raw()), "可选请求体（支持字节集、文本或原生 JSON）"),
            edk::edk_arg!("内容类型", SDT_TEXT, ArgState::OPTIONAL, "可选 Content-Type（留空自动按正文类型推断）"),
            edk::edk_arg!("附加请求头", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::OPTIONAL.raw()), "可选请求头（支持 Key: Value 换行文本或原生 JSON 对象）"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let (body, kind) = read_body_payload(args, 3);
        let tid = ensure_client(s).request_payload_bin_async(
            &read_text(args, 1),
            &read_text(args, 2),
            body,
            kind,
            &read_text(args, 4),
            &read_json_text(args, 5),
        );
        write_i64(ret, tid);
    }
}

pub mod upload_file_sync {
    use edk::abi::*;
    use super::super::ensure_client;
    use crate::runtime::{read_json_text, read_text, write_text};

    edk::edk_raw_cmd! {
        name: "上传文件",
        eg: "UploadFile",
        explain: "通过 multipart/form-data 同步上传本地文件（支持附加表单 JSON 字段），返回服务器响应文本。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHttpClientUploadFile",
        args: [
            edk::edk_arg!("网址", SDT_TEXT, ArgState::NONE, "目标上传 URL"),
            edk::edk_arg!("字段名", SDT_TEXT, ArgState::NONE, "文件表单字段名（如 file）"),
            edk::edk_arg!("文件路径", SDT_TEXT, ArgState::NONE, "待上传本地文件路径"),
            edk::edk_arg!("附加表单", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::OPTIONAL.raw()), "可选附加表单键值对（原生 JSON 或 JSON 文本）"),
            edk::edk_arg!("附加请求头", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::OPTIONAL.raw()), "可选请求头（支持 Key: Value 换行文本或原生 JSON 对象）"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_text(ret, "");
            return;
        };
        let resp = ensure_client(s).upload_file_sync(
            &read_text(args, 1),
            &read_text(args, 2),
            &read_text(args, 3),
            &read_json_text(args, 4),
            &read_json_text(args, 5),
        );
        write_text(ret, &resp);
    }
}

pub mod upload_file_async {
    use edk::abi::*;
    use super::super::ensure_client;
    use crate::runtime::{read_json_text, read_text, write_i64};

    edk::edk_raw_cmd! {
        name: "异步上传文件",
        eg: "AsyncUploadFile",
        explain: "通过 multipart/form-data 非阻塞异步上传本地文件并直接返回响应文本。",
        category: -1,
        state: CommandState(CommandState::ASYNC.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHttpClientAsyncUploadFile",
        args: [
            edk::edk_arg!("网址", SDT_TEXT, ArgState::NONE, "目标上传 URL"),
            edk::edk_arg!("字段名", SDT_TEXT, ArgState::NONE, "文件表单字段名"),
            edk::edk_arg!("文件路径", SDT_TEXT, ArgState::NONE, "待上传本地文件路径"),
            edk::edk_arg!("附加表单", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::OPTIONAL.raw()), "可选附加表单键值对（JSON）"),
            edk::edk_arg!("附加请求头", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::OPTIONAL.raw()), "可选请求头（支持 Key: Value 换行文本或原生 JSON 对象）"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_client(s).upload_file_async(
            &read_text(args, 1),
            &read_text(args, 2),
            &read_text(args, 3),
            &read_json_text(args, 4),
            &read_json_text(args, 5),
        );
        write_i64(ret, tid);
    }
}

pub mod download_file_sync {
    use edk::abi::*;
    use super::super::ensure_client;
    use crate::runtime::{read_json_text, read_text, write_bool};

    edk::edk_raw_cmd! {
        name: "下载文件",
        eg: "DownloadFile",
        explain: "将远程 URL 流式下载到本地磁盘文件（零全量内存缓冲），成功返回真。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHttpClientDownloadFile",
        args: [
            edk::edk_arg!("网址", SDT_TEXT, ArgState::NONE, "远程文件 URL"),
            edk::edk_arg!("保存路径", SDT_TEXT, ArgState::NONE, "本地目标文件路径"),
            edk::edk_arg!("附加请求头", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::OPTIONAL.raw()), "可选请求头（支持 Key: Value 换行文本或原生 JSON 对象）"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| {
                ensure_client(s).download_file_sync(
                    &read_text(args, 1),
                    &read_text(args, 2),
                    &read_json_text(args, 3),
                )
            })
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod download_file_async {
    use edk::abi::*;
    use super::super::ensure_client;
    use crate::runtime::{read_json_text, read_text, write_i64};

    edk::edk_raw_cmd! {
        name: "异步下载文件",
        eg: "AsyncDownloadFile",
        explain: "非阻塞异步流式下载文件到本地，成功返回真，失败返回假。",
        category: -1,
        state: CommandState(CommandState::ASYNC.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHttpClientAsyncDownloadFile",
        args: [
            edk::edk_arg!("网址", SDT_TEXT, ArgState::NONE, "远程文件 URL"),
            edk::edk_arg!("保存路径", SDT_TEXT, ArgState::NONE, "本地目标文件路径"),
            edk::edk_arg!("附加请求头", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::OPTIONAL.raw()), "可选请求头（支持 Key: Value 换行文本或原生 JSON 对象）"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let tid = args
            .first()
            .map(|s| {
                ensure_client(s).download_file_async(
                    &read_text(args, 1),
                    &read_text(args, 2),
                    &read_json_text(args, 3),
                )
            })
            .unwrap_or(0);
        write_i64(ret, tid);
    }
}

pub mod request_response_async {
    use edk::abi::*;
    use super::super::ensure_client;
    use crate::http_client::HTTP_CLIENT_RESP_TYPE;
    use crate::runtime::{read_body_payload, read_json_text, read_text, write_i64};

    edk::edk_raw_cmd! {
        name: "异步请求响应",
        eg: "AsyncRequestResponse",
        explain: "并发安全的非阻塞异步 HTTP/HTTPS 请求（@异步 + @可错误），直接返回独立强类型 HTTP客户端响应 对象（支持文本/二进制字节集/原生JSON/响应头/状态码，多协程共用连接池零串值）；未显式指定 Content-Type 时自动按正文类型推断（文本->text/plain、JSON->application/json、字节集->application/octet-stream），指定 application/x-www-form-urlencoded 时 JSON 正文自动 URL 编码拼接为 k=v&...；附加请求头同时兼容文本与原生 JSON；超时（408）、断网/DNS/TLS 失败（503）自动触发 .出错，收到服务器 HTTP 响应（含 2xx/4xx/5xx）正常返回响应对象。",
        category: -1,
        state: CommandState(
            CommandState::ASYNC.raw()
                | CommandState::FALLIBLE.raw()
                | CommandState::OS_WIN.raw()
                | CommandState::OS_LINUX.raw()
        ),
        ret: HTTP_CLIENT_RESP_TYPE,
        symbol: "internet_fnHttpClientAsyncRequestResponse",
        args: [
            edk::edk_arg!("方法", SDT_TEXT, ArgState::NONE, "HTTP 方法，如 GET / POST / PUT / DELETE"),
            edk::edk_arg!("网址", SDT_TEXT, ArgState::NONE, "完整 URL（支持 http:// 与 https://）"),
            edk::edk_arg!("正文", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::OPTIONAL.raw()), "可选请求体（支持文本、原生 JSON 或原始字节集）"),
            edk::edk_arg!("内容类型", SDT_TEXT, ArgState::OPTIONAL, "可选 Content-Type（留空自动按正文类型推断，传 application/x-www-form-urlencoded 时 JSON 自动转 & 表单）"),
            edk::edk_arg!("附加请求头", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::OPTIONAL.raw()), "可选请求头（支持 Key: Value 换行文本或原生 JSON 对象）"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let (body, kind) = read_body_payload(args, 3);
        let tid = ensure_client(s).request_response_async_kind(
            &read_text(args, 1),
            &read_text(args, 2),
            body,
            kind,
            &read_text(args, 4),
            &read_json_text(args, 5),
        );
        write_i64(ret, tid);
    }
}

pub mod request_response_sync {
    use edk::abi::*;
    use super::super::ensure_client;
    use crate::http_client::{HttpClientResponseInner, HTTP_CLIENT_RESP_TYPE};
    use crate::runtime::{read_body_payload, read_json_text, read_text, write_arc_compound_ret};

    edk::edk_raw_cmd! {
        name: "请求响应",
        eg: "RequestResponse",
        explain: "同步发送 HTTP/HTTPS 请求并直接返回独立强类型 HTTP客户端响应 对象（正文自动推断 Content-Type 且支持表单自动 & 编码，附加请求头兼容文本与原生 JSON；传输层失败时 是否成功() 返回假，可通过 取错误() 获取原因）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: HTTP_CLIENT_RESP_TYPE,
        symbol: "internet_fnHttpClientRequestResponse",
        args: [
            edk::edk_arg!("方法", SDT_TEXT, ArgState::NONE, "HTTP 方法，如 GET / POST / PUT / DELETE"),
            edk::edk_arg!("网址", SDT_TEXT, ArgState::NONE, "完整 URL（支持 http:// 与 https://）"),
            edk::edk_arg!("正文", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::OPTIONAL.raw()), "可选请求体（支持文本、原生 JSON 或原始字节集）"),
            edk::edk_arg!("内容类型", SDT_TEXT, ArgState::OPTIONAL, "可选 Content-Type（留空自动按正文类型推断，传 application/x-www-form-urlencoded 时 JSON 自动转 & 表单）"),
            edk::edk_arg!("附加请求头", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::OPTIONAL.raw()), "可选请求头（支持 Key: Value 换行文本或原生 JSON 对象）"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let resp = match args.first() {
            Some(s) => {
                let (body, kind) = read_body_payload(args, 3);
                ensure_client(s).request_response_sync_kind(
                    &read_text(args, 1),
                    &read_text(args, 2),
                    body,
                    kind,
                    &read_text(args, 4),
                    &read_json_text(args, 5),
                )
            }
            None => std::sync::Arc::new(HttpClientResponseInner::from_err(
                String::new(),
                "HTTP客户端对象无效".to_string(),
            )),
        };
        write_arc_compound_ret(ret, HTTP_CLIENT_RESP_TYPE, resp);
    }
}
