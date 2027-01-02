//! `HTTP客户端` 常规文本/方法同步与异步请求命令。

pub mod request_sync {
    use edk::abi::*;
    use super::super::ensure_client;
    use crate::runtime::{read_body_payload, read_json_text, read_text, write_text};

    edk::edk_raw_cmd! {
        name: "请求",
        eg: "Request",
        explain: "发送同步 HTTP/HTTPS 请求并返回响应正文文本（未指定内容类型时自动按正文类型推断，指定表单类型时原生 JSON 自动转 & 编码）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHttpClientRequest",
        args: [
            edk::edk_arg!("方法", SDT_TEXT, ArgState::NONE, "HTTP 方法，如 GET / POST / PUT / DELETE"),
            edk::edk_arg!("网址", SDT_TEXT, ArgState::NONE, "完整 URL（如 http://127.0.0.1:8080/api）"),
            edk::edk_arg!("正文", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::OPTIONAL.raw()), "可选请求体（支持文本、原生 JSON 或字节集）"),
            edk::edk_arg!("内容类型", SDT_TEXT, ArgState::OPTIONAL, "可选 Content-Type（留空自动按正文类型推断）"),
            edk::edk_arg!("附加请求头", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::OPTIONAL.raw()), "可选请求头（支持 Key: Value 换行文本或原生 JSON 对象）"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_text(ret, "");
            return;
        };
        let (body, kind) = read_body_payload(args, 3);
        let resp = ensure_client(s).request_payload_sync(
            &read_text(args, 1),
            &read_text(args, 2),
            body,
            kind,
            &read_text(args, 4),
            &read_json_text(args, 5),
        );
        write_text(ret, &resp);
    }
}

pub mod get_sync {
    use edk::abi::*;
    use super::super::ensure_client;
    use crate::runtime::{read_json_text, read_text, write_text};

    edk::edk_raw_cmd! {
        name: "GET",
        eg: "Get",
        explain: "发送同步 HTTP GET 请求并返回响应文本。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHttpClientGet",
        args: [
            edk::edk_arg!("网址", SDT_TEXT, ArgState::NONE, "目标 URL"),
            edk::edk_arg!("附加请求头", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::OPTIONAL.raw()), "可选请求头（支持 Key: Value 换行文本或原生 JSON 对象）"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_text(ret, "");
            return;
        };
        let body = ensure_client(s).request_sync("GET", &read_text(args, 1), "", "", &read_json_text(args, 2));
        write_text(ret, &body);
    }
}

pub mod post_sync {
    use edk::abi::*;
    use super::super::{ensure_client, post_compat_ct};
    use crate::runtime::{read_body_payload, read_json_text, read_text, write_text};

    edk::edk_raw_cmd! {
        name: "POST",
        eg: "Post",
        explain: "发送同步 HTTP POST 请求并返回响应文本（正文支持文本/原生JSON/字节集，附加请求头支持文本或原生JSON）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHttpClientPost",
        args: [
            edk::edk_arg!("网址", SDT_TEXT, ArgState::NONE, "目标 URL"),
            edk::edk_arg!("正文", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::OPTIONAL.raw()), "POST 请求正文（支持文本、原生 JSON 或字节集）"),
            edk::edk_arg!("内容类型", SDT_TEXT, ArgState::OPTIONAL, "可选 Content-Type（留空自动按正文类型推断，传表单类型时 JSON 自动转 & 编码）"),
            edk::edk_arg!("附加请求头", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::OPTIONAL.raw()), "可选请求头（支持 Key: Value 换行文本或原生 JSON 对象）"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_text(ret, "");
            return;
        };
        let (body, kind) = read_body_payload(args, 2);
        let ct = post_compat_ct(&read_text(args, 3), &body, kind);
        let resp = ensure_client(s).request_payload_sync(
            "POST",
            &read_text(args, 1),
            body,
            kind,
            &ct,
            &read_json_text(args, 4),
        );
        write_text(ret, &resp);
    }
}

pub mod request_async {
    use edk::abi::*;
    use super::super::ensure_client;
    use crate::runtime::{read_body_payload, read_json_text, read_text, write_i64};

    edk::edk_raw_cmd! {
        name: "异步请求",
        eg: "AsyncRequest",
        explain: "发起非阻塞异步 HTTP 请求并直接返回响应文本（正文与附加请求头均支持文本/原生JSON）。",
        category: -1,
        state: CommandState(CommandState::ASYNC.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHttpClientAsyncRequest",
        args: [
            edk::edk_arg!("方法", SDT_TEXT, ArgState::NONE, "HTTP 方法"),
            edk::edk_arg!("网址", SDT_TEXT, ArgState::NONE, "完整 URL"),
            edk::edk_arg!("正文", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::OPTIONAL.raw()), "可选请求体（支持文本、原生 JSON 或字节集）"),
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
        let tid = ensure_client(s).request_payload_async(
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

pub mod get_async {
    use edk::abi::*;
    use super::super::ensure_client;
    use crate::runtime::{read_json_text, read_text, write_i64};

    edk::edk_raw_cmd! {
        name: "异步GET",
        eg: "AsyncGet",
        explain: "发起非阻塞异步 HTTP GET 请求并直接返回响应文本。",
        category: -1,
        state: CommandState(CommandState::ASYNC.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHttpClientAsyncGet",
        args: [
            edk::edk_arg!("网址", SDT_TEXT, ArgState::NONE, "目标 URL"),
            edk::edk_arg!("附加请求头", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::OPTIONAL.raw()), "可选请求头（支持 Key: Value 换行文本或原生 JSON 对象）"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_client(s).request_async("GET", &read_text(args, 1), "", "", &read_json_text(args, 2));
        write_i64(ret, tid);
    }
}

pub mod post_async {
    use edk::abi::*;
    use super::super::{ensure_client, post_compat_ct};
    use crate::runtime::{read_body_payload, read_json_text, read_text, write_i64};

    edk::edk_raw_cmd! {
        name: "异步POST",
        eg: "AsyncPost",
        explain: "发起非阻塞异步 HTTP POST 请求并直接返回响应文本（正文支持文本/原生JSON/字节集，附加请求头支持文本或原生JSON）。",
        category: -1,
        state: CommandState(CommandState::ASYNC.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHttpClientAsyncPost",
        args: [
            edk::edk_arg!("网址", SDT_TEXT, ArgState::NONE, "目标 URL"),
            edk::edk_arg!("正文", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::OPTIONAL.raw()), "POST 请求体（支持文本、原生 JSON 或字节集）"),
            edk::edk_arg!("内容类型", SDT_TEXT, ArgState::OPTIONAL, "可选 Content-Type（留空自动按正文类型推断，传表单类型时 JSON 自动转 & 编码）"),
            edk::edk_arg!("附加请求头", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::OPTIONAL.raw()), "可选请求头（支持 Key: Value 换行文本或原生 JSON 对象）"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let (body, kind) = read_body_payload(args, 2);
        let ct = post_compat_ct(&read_text(args, 3), &body, kind);
        let tid = ensure_client(s).request_payload_async(
            "POST",
            &read_text(args, 1),
            body,
            kind,
            &ct,
            &read_json_text(args, 4),
        );
        write_i64(ret, tid);
    }
}

pub mod put_sync {
    use edk::abi::*;
    use super::super::{ensure_client, post_compat_ct};
    use crate::runtime::{read_body_payload, read_json_text, read_text, write_text};

    edk::edk_raw_cmd! {
        name: "PUT",
        eg: "Put",
        explain: "发送同步 HTTP/HTTPS PUT 请求并返回响应文本（正文与附加请求头均支持文本/原生JSON）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHttpClientPut",
        args: [
            edk::edk_arg!("网址", SDT_TEXT, ArgState::NONE, "目标 URL"),
            edk::edk_arg!("正文", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::OPTIONAL.raw()), "请求正文（支持文本、原生 JSON 或字节集）"),
            edk::edk_arg!("内容类型", SDT_TEXT, ArgState::OPTIONAL, "可选 Content-Type（留空自动按正文类型推断）"),
            edk::edk_arg!("附加请求头", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::OPTIONAL.raw()), "可选请求头（支持 Key: Value 换行文本或原生 JSON 对象）"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_text(ret, "");
            return;
        };
        let (body, kind) = read_body_payload(args, 2);
        let ct = post_compat_ct(&read_text(args, 3), &body, kind);
        let resp = ensure_client(s).request_payload_sync("PUT", &read_text(args, 1), body, kind, &ct, &read_json_text(args, 4));
        write_text(ret, &resp);
    }
}

pub mod put_async {
    use edk::abi::*;
    use super::super::{ensure_client, post_compat_ct};
    use crate::runtime::{read_body_payload, read_json_text, read_text, write_i64};

    edk::edk_raw_cmd! {
        name: "异步PUT",
        eg: "AsyncPut",
        explain: "发起非阻塞异步 PUT 请求并直接返回响应文本（正文与附加请求头均支持文本/原生JSON）。",
        category: -1,
        state: CommandState(CommandState::ASYNC.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHttpClientAsyncPut",
        args: [
            edk::edk_arg!("网址", SDT_TEXT, ArgState::NONE, "目标 URL"),
            edk::edk_arg!("正文", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::OPTIONAL.raw()), "请求正文（支持文本、原生 JSON 或字节集）"),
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
        let (body, kind) = read_body_payload(args, 2);
        let ct = post_compat_ct(&read_text(args, 3), &body, kind);
        let tid = ensure_client(s).request_payload_async("PUT", &read_text(args, 1), body, kind, &ct, &read_json_text(args, 4));
        write_i64(ret, tid);
    }
}

pub mod delete_sync {
    use edk::abi::*;
    use super::super::ensure_client;
    use crate::runtime::{read_body_payload, read_json_text, read_text, write_text};

    edk::edk_raw_cmd! {
        name: "DELETE",
        eg: "Delete",
        explain: "发送同步 HTTP/HTTPS DELETE 请求并返回响应文本。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHttpClientDelete",
        args: [
            edk::edk_arg!("网址", SDT_TEXT, ArgState::NONE, "目标 URL"),
            edk::edk_arg!("正文", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::OPTIONAL.raw()), "可选请求正文（支持文本、原生 JSON 或字节集）"),
            edk::edk_arg!("内容类型", SDT_TEXT, ArgState::OPTIONAL, "可选 Content-Type（留空自动按正文类型推断）"),
            edk::edk_arg!("附加请求头", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::OPTIONAL.raw()), "可选请求头（支持 Key: Value 换行文本或原生 JSON 对象）"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_text(ret, "");
            return;
        };
        let (body, kind) = read_body_payload(args, 2);
        let resp = ensure_client(s).request_payload_sync("DELETE", &read_text(args, 1), body, kind, &read_text(args, 3), &read_json_text(args, 4));
        write_text(ret, &resp);
    }
}

pub mod delete_async {
    use edk::abi::*;
    use super::super::ensure_client;
    use crate::runtime::{read_body_payload, read_json_text, read_text, write_i64};

    edk::edk_raw_cmd! {
        name: "异步DELETE",
        eg: "AsyncDelete",
        explain: "发起非阻塞异步 DELETE 请求并直接返回响应文本。",
        category: -1,
        state: CommandState(CommandState::ASYNC.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHttpClientAsyncDelete",
        args: [
            edk::edk_arg!("网址", SDT_TEXT, ArgState::NONE, "目标 URL"),
            edk::edk_arg!("正文", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::OPTIONAL.raw()), "可选请求正文（支持文本、原生 JSON 或字节集）"),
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
        let (body, kind) = read_body_payload(args, 2);
        let tid = ensure_client(s).request_payload_async("DELETE", &read_text(args, 1), body, kind, &read_text(args, 3), &read_json_text(args, 4));
        write_i64(ret, tid);
    }
}

pub mod patch_sync {
    use edk::abi::*;
    use super::super::{ensure_client, post_compat_ct};
    use crate::runtime::{read_body_payload, read_json_text, read_text, write_text};

    edk::edk_raw_cmd! {
        name: "PATCH",
        eg: "Patch",
        explain: "发送同步 HTTP/HTTPS PATCH 请求并返回响应文本（正文与附加请求头均支持文本/原生JSON）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHttpClientPatch",
        args: [
            edk::edk_arg!("网址", SDT_TEXT, ArgState::NONE, "目标 URL"),
            edk::edk_arg!("正文", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::OPTIONAL.raw()), "请求正文（支持文本、原生 JSON 或字节集）"),
            edk::edk_arg!("内容类型", SDT_TEXT, ArgState::OPTIONAL, "可选 Content-Type（留空自动按正文类型推断）"),
            edk::edk_arg!("附加请求头", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::OPTIONAL.raw()), "可选请求头（支持 Key: Value 换行文本或原生 JSON 对象）"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_text(ret, "");
            return;
        };
        let (body, kind) = read_body_payload(args, 2);
        let ct = post_compat_ct(&read_text(args, 3), &body, kind);
        let resp = ensure_client(s).request_payload_sync("PATCH", &read_text(args, 1), body, kind, &ct, &read_json_text(args, 4));
        write_text(ret, &resp);
    }
}

pub mod patch_async {
    use edk::abi::*;
    use super::super::{ensure_client, post_compat_ct};
    use crate::runtime::{read_body_payload, read_json_text, read_text, write_i64};

    edk::edk_raw_cmd! {
        name: "异步PATCH",
        eg: "AsyncPatch",
        explain: "发起非阻塞异步 PATCH 请求并直接返回响应文本（正文与附加请求头均支持文本/原生JSON）。",
        category: -1,
        state: CommandState(CommandState::ASYNC.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHttpClientAsyncPatch",
        args: [
            edk::edk_arg!("网址", SDT_TEXT, ArgState::NONE, "目标 URL"),
            edk::edk_arg!("正文", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::OPTIONAL.raw()), "请求正文（支持文本、原生 JSON 或字节集）"),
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
        let (body, kind) = read_body_payload(args, 2);
        let ct = post_compat_ct(&read_text(args, 3), &body, kind);
        let tid = ensure_client(s).request_payload_async("PATCH", &read_text(args, 1), body, kind, &ct, &read_json_text(args, 4));
        write_i64(ret, tid);
    }
}

pub mod head_sync {
    use edk::abi::*;
    use super::super::ensure_client;
    use crate::runtime::{read_json_text, read_text, write_i32};

    edk::edk_raw_cmd! {
        name: "HEAD",
        eg: "Head",
        explain: "发送同步 HTTP/HTTPS HEAD 请求并返回状态码（不下载响应正文）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_INT,
        symbol: "internet_fnHttpClientHead",
        args: [
            edk::edk_arg!("网址", SDT_TEXT, ArgState::NONE, "目标 URL"),
            edk::edk_arg!("附加请求头", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::OPTIONAL.raw()), "可选请求头（支持 Key: Value 换行文本或原生 JSON 对象）"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let code = args
            .first()
            .map(|s| ensure_client(s).head_sync(&read_text(args, 1), &read_json_text(args, 2)))
            .unwrap_or(0);
        write_i32(ret, code);
    }
}
