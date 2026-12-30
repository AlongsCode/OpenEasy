//! `HTTP客户端` 类方法（槽位 41..=53）。

crate::define_arc_lifecycle! {
    ty: crate::http_client::HttpClientInner,
    init: crate::http_client::HttpClientInner::new(),
    ctor: ("_HTTP客户端构造", "HttpClientCtor", "构造 HTTP客户端 对象。", "internet_fnHttpClientCtor"),
    dtor: ("_HTTP客户端析构", "HttpClientDtor", "析构 HTTP客户端 对象。", "internet_fnHttpClientDtor"),
    copy: ("_HTTP客户端拷贝", "HttpClientCopy", "拷贝 HTTP客户端 对象引用。", "internet_fnHttpClientCopy", [edk::edk_arg!("源对象", SDT_ALL, ArgState::NONE, "源 HTTP客户端")]),
}

fn ensure_client(self_arg: &edk::abi::MDataInf) -> std::sync::Arc<crate::http_client::HttpClientInner> {
    crate::runtime::ensure_arc_slot(self_arg, || crate::http_client::HttpClientInner::new())
}

pub mod set_timeout {
    use edk::abi::*;
    use super::ensure_client;
    use crate::runtime::{read_i32, write_bool};

    edk::edk_raw_cmd! {
        name: "置超时",
        eg: "SetTimeout",
        explain: "设置 HTTP 请求超时时间（毫秒，默认 15000）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHttpClientSetTimeout",
        args: [edk::edk_arg!("超时毫秒", SDT_INT, ArgState::NONE, "超时毫秒数")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_bool(ret, false);
            return;
        };
        ensure_client(s).set_timeout(read_i32(args, 1, 15_000));
        write_bool(ret, true);
    }
}

pub mod set_default_header {
    use edk::abi::*;
    use super::ensure_client;
    use crate::runtime::{read_text, write_bool};

    edk::edk_raw_cmd! {
        name: "置默认请求头",
        eg: "SetDefaultHeader",
        explain: "添加或覆盖客户端默认请求头。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHttpClientSetDefaultHeader",
        args: [
            edk::edk_arg!("名称", SDT_TEXT, ArgState::NONE, "请求头名称"),
            edk::edk_arg!("值", SDT_TEXT, ArgState::NONE, "请求头值"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_bool(ret, false);
            return;
        };
        ensure_client(s).set_default_header(&read_text(args, 1), &read_text(args, 2));
        write_bool(ret, true);
    }
}

pub mod request_sync {
    use edk::abi::*;
    use super::ensure_client;
    use crate::runtime::{read_text, write_text};

    edk::edk_raw_cmd! {
        name: "请求",
        eg: "Request",
        explain: "发送同步 HTTP/1.1 请求并返回响应正文文本。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHttpClientRequest",
        args: [
            edk::edk_arg!("方法", SDT_TEXT, ArgState::NONE, "HTTP 方法，如 GET / POST / PUT / DELETE"),
            edk::edk_arg!("网址", SDT_TEXT, ArgState::NONE, "完整 URL（如 http://127.0.0.1:8080/api）"),
            edk::edk_arg!("正文", SDT_TEXT, ArgState::OPTIONAL, "请求体文本"),
            edk::edk_arg!("内容类型", SDT_TEXT, ArgState::OPTIONAL, "Content-Type 头"),
            edk::edk_arg!("附加请求头", SDT_TEXT, ArgState::OPTIONAL, "按行分隔的 Key: Value 请求头"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_text(ret, "");
            return;
        };
        let body = ensure_client(s).request_sync(
            &read_text(args, 1),
            &read_text(args, 2),
            &read_text(args, 3),
            &read_text(args, 4),
            &read_text(args, 5),
        );
        write_text(ret, &body);
    }
}

pub mod get_sync {
    use edk::abi::*;
    use super::ensure_client;
    use crate::runtime::{read_text, write_text};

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
            edk::edk_arg!("附加请求头", SDT_TEXT, ArgState::OPTIONAL, "按行分隔的 Key: Value 请求头"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_text(ret, "");
            return;
        };
        let body = ensure_client(s).request_sync("GET", &read_text(args, 1), "", "", &read_text(args, 2));
        write_text(ret, &body);
    }
}

pub mod post_sync {
    use edk::abi::*;
    use super::ensure_client;
    use crate::runtime::{read_text, write_text};

    edk::edk_raw_cmd! {
        name: "POST",
        eg: "Post",
        explain: "发送同步 HTTP POST 请求并返回响应文本。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHttpClientPost",
        args: [
            edk::edk_arg!("网址", SDT_TEXT, ArgState::NONE, "目标 URL"),
            edk::edk_arg!("正文", SDT_TEXT, ArgState::OPTIONAL, "POST 请求正文"),
            edk::edk_arg!("内容类型", SDT_TEXT, ArgState::OPTIONAL, "默认 application/json; charset=utf-8"),
            edk::edk_arg!("附加请求头", SDT_TEXT, ArgState::OPTIONAL, "按行分隔的 Key: Value 请求头"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_text(ret, "");
            return;
        };
        let ct = read_text(args, 3);
        let ct_str = if ct.is_empty() {
            "application/json; charset=utf-8"
        } else {
            &ct
        };
        let body = ensure_client(s).request_sync(
            "POST",
            &read_text(args, 1),
            &read_text(args, 2),
            ct_str,
            &read_text(args, 4),
        );
        write_text(ret, &body);
    }
}

pub mod request_async {
    use edk::abi::*;
    use super::ensure_client;
    use crate::runtime::{read_text, write_i64};

    edk::edk_raw_cmd! {
        name: "异步请求",
        eg: "AsyncRequest",
        explain: "发起非阻塞异步 HTTP 请求并直接返回响应文本。",
        category: -1,
        state: CommandState(CommandState::ASYNC.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHttpClientAsyncRequest",
        args: [
            edk::edk_arg!("方法", SDT_TEXT, ArgState::NONE, "HTTP 方法"),
            edk::edk_arg!("网址", SDT_TEXT, ArgState::NONE, "完整 URL"),
            edk::edk_arg!("正文", SDT_TEXT, ArgState::OPTIONAL, "请求体文本"),
            edk::edk_arg!("内容类型", SDT_TEXT, ArgState::OPTIONAL, "Content-Type 头"),
            edk::edk_arg!("附加请求头", SDT_TEXT, ArgState::OPTIONAL, "按行分隔的 Key: Value 请求头"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_client(s).request_async(
            &read_text(args, 1),
            &read_text(args, 2),
            &read_text(args, 3),
            &read_text(args, 4),
            &read_text(args, 5),
        );
        write_i64(ret, tid);
    }
}

pub mod get_async {
    use edk::abi::*;
    use super::ensure_client;
    use crate::runtime::{read_text, write_i64};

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
            edk::edk_arg!("附加请求头", SDT_TEXT, ArgState::OPTIONAL, "按行分隔的 Key: Value 请求头"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_client(s).request_async("GET", &read_text(args, 1), "", "", &read_text(args, 2));
        write_i64(ret, tid);
    }
}

pub mod post_async {
    use edk::abi::*;
    use super::ensure_client;
    use crate::runtime::{read_text, write_i64};

    edk::edk_raw_cmd! {
        name: "异步POST",
        eg: "AsyncPost",
        explain: "发起非阻塞异步 HTTP POST 请求并直接返回响应文本。",
        category: -1,
        state: CommandState(CommandState::ASYNC.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHttpClientAsyncPost",
        args: [
            edk::edk_arg!("网址", SDT_TEXT, ArgState::NONE, "目标 URL"),
            edk::edk_arg!("正文", SDT_TEXT, ArgState::OPTIONAL, "POST 请求体"),
            edk::edk_arg!("内容类型", SDT_TEXT, ArgState::OPTIONAL, "默认 application/json; charset=utf-8"),
            edk::edk_arg!("附加请求头", SDT_TEXT, ArgState::OPTIONAL, "按行分隔的 Key: Value 请求头"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let ct = read_text(args, 3);
        let ct_str = if ct.is_empty() {
            "application/json; charset=utf-8"
        } else {
            &ct
        };
        let tid = ensure_client(s).request_async(
            "POST",
            &read_text(args, 1),
            &read_text(args, 2),
            ct_str,
            &read_text(args, 4),
        );
        write_i64(ret, tid);
    }
}

pub mod get_last_status {
    use edk::abi::*;
    use super::ensure_client;
    use crate::runtime::write_i32;

    edk::edk_raw_cmd! {
        name: "取最后状态码",
        eg: "GetLastStatus",
        explain: "返回最近一次 HTTP 请求的响应状态码。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_INT,
        symbol: "internet_fnHttpClientGetLastStatus",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let code = args
            .first()
            .map(|s| ensure_client(s).last_status())
            .unwrap_or(0);
        write_i32(ret, code);
    }
}

pub mod get_last_header {
    use edk::abi::*;
    use super::ensure_client;
    use crate::runtime::{read_text, write_text};

    edk::edk_raw_cmd! {
        name: "取最后响应头",
        eg: "GetLastHeader",
        explain: "按名称读取最近一次 HTTP 响应的响应头。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHttpClientGetLastHeader",
        args: [edk::edk_arg!("名称", SDT_TEXT, ArgState::NONE, "响应头名")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let val = args
            .first()
            .map(|s| ensure_client(s).last_header(&read_text(args, 1)))
            .unwrap_or_default();
        write_text(ret, &val);
    }
}


// ============================================================================
// v2.0 Extended HTTPClient Methods (Slots 104..=126)
// ============================================================================

pub mod set_proxy {
    use edk::abi::*;
    use super::ensure_client;
    use crate::runtime::{read_text, write_bool};

    edk::edk_raw_cmd! {
        name: "置代理",
        eg: "SetProxy",
        explain: "设置 HTTP / HTTPS / SOCKS5 代理地址（如 http://127.0.0.1:7890 或 socks5://127.0.0.1:1080，留空清除代理）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHttpClientSetProxy",
        args: [edk::edk_arg!("代理网址", SDT_TEXT, ArgState::NONE, "代理服务器 URL，留空则直连")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| ensure_client(s).set_proxy(&read_text(args, 1)))
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod set_follow_redirects {
    use edk::abi::*;
    use super::ensure_client;
    use crate::runtime::{read_bool, read_i32, write_bool};

    edk::edk_raw_cmd! {
        name: "置自动重定向",
        eg: "SetFollowRedirects",
        explain: "配置是否自动跟随 301/302/307/308 重定向及最大跳数（默认启用，最大 10 次）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHttpClientSetRedirects",
        args: [
            edk::edk_arg!("是否启用", SDT_BOOL, ArgState::NONE, "真=自动跟随，假=不跟随"),
            edk::edk_arg!("最大次数", SDT_INT, ArgState::OPTIONAL, "最大跳转次数，默认 10"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_bool(ret, false);
            return;
        };
        let enabled = read_bool(args, 1, true);
        let max_n = read_i32(args, 2, 10).max(1) as usize;
        ensure_client(s).set_follow_redirects(enabled, max_n);
        write_bool(ret, true);
    }
}

pub mod set_insecure_tls {
    use edk::abi::*;
    use super::ensure_client;
    use crate::runtime::{read_bool, write_bool};

    edk::edk_raw_cmd! {
        name: "置忽略证书错误",
        eg: "SetInsecureTls",
        explain: "设置是否忽略 HTTPS 自签名或过期 TLS 证书校验（仅建议用于本地测试/内网环境）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHttpClientSetInsecureTls",
        args: [edk::edk_arg!("是否忽略", SDT_BOOL, ArgState::NONE, "真=忽略证书校验")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_bool(ret, false);
            return;
        };
        ensure_client(s).set_insecure_tls(read_bool(args, 1, false));
        write_bool(ret, true);
    }
}

pub mod enable_cookies {
    use edk::abi::*;
    use super::ensure_client;
    use crate::runtime::{read_bool, write_bool};

    edk::edk_raw_cmd! {
        name: "启用Cookie管理",
        eg: "EnableCookies",
        explain: "开启或关闭内置 CookieJar 自动保存与携带（默认开启）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHttpClientEnableCookies",
        args: [edk::edk_arg!("是否启用", SDT_BOOL, ArgState::NONE, "真=自动管理 Cookie")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_bool(ret, false);
            return;
        };
        ensure_client(s).enable_cookies(read_bool(args, 1, true));
        write_bool(ret, true);
    }
}

pub mod clear_cookies {
    use edk::abi::*;
    use super::ensure_client;
    use crate::runtime::write_bool;

    edk::edk_raw_cmd! {
        name: "清空Cookie",
        eg: "ClearCookies",
        explain: "清空当前 HTTP客户端 缓存的全部会话 Cookie。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHttpClientClearCookies",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_bool(ret, false);
            return;
        };
        ensure_client(s).clear_cookies();
        write_bool(ret, true);
    }
}

pub mod set_user_agent {
    use edk::abi::*;
    use super::ensure_client;
    use crate::runtime::{read_text, write_bool};

    edk::edk_raw_cmd! {
        name: "置UserAgent",
        eg: "SetUserAgent",
        explain: "自定义客户端默认 User-Agent 请求头。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHttpClientSetUserAgent",
        args: [edk::edk_arg!("UA文本", SDT_TEXT, ArgState::NONE, "User-Agent 字符串")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_bool(ret, false);
            return;
        };
        ensure_client(s).set_user_agent(&read_text(args, 1));
        write_bool(ret, true);
    }
}

pub mod put_sync {
    use edk::abi::*;
    use super::ensure_client;
    use crate::runtime::{read_text, write_text};

    edk::edk_raw_cmd! {
        name: "PUT",
        eg: "Put",
        explain: "发送同步 HTTP/HTTPS PUT 请求并返回响应文本。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHttpClientPut",
        args: [
            edk::edk_arg!("网址", SDT_TEXT, ArgState::NONE, "目标 URL"),
            edk::edk_arg!("正文", SDT_TEXT, ArgState::OPTIONAL, "请求正文"),
            edk::edk_arg!("内容类型", SDT_TEXT, ArgState::OPTIONAL, "默认 application/json; charset=utf-8"),
            edk::edk_arg!("附加请求头", SDT_TEXT, ArgState::OPTIONAL, "按行分隔的 Key: Value 请求头"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_text(ret, "");
            return;
        };
        let ct = read_text(args, 3);
        let ct_str = if ct.is_empty() { "application/json; charset=utf-8" } else { &ct };
        let body = ensure_client(s).request_sync("PUT", &read_text(args, 1), &read_text(args, 2), ct_str, &read_text(args, 4));
        write_text(ret, &body);
    }
}

pub mod put_async {
    use edk::abi::*;
    use super::ensure_client;
    use crate::runtime::{read_text, write_i64};

    edk::edk_raw_cmd! {
        name: "异步PUT",
        eg: "AsyncPut",
        explain: "发起非阻塞异步 PUT 请求并直接返回响应文本。",
        category: -1,
        state: CommandState(CommandState::ASYNC.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHttpClientAsyncPut",
        args: [
            edk::edk_arg!("网址", SDT_TEXT, ArgState::NONE, "目标 URL"),
            edk::edk_arg!("正文", SDT_TEXT, ArgState::OPTIONAL, "请求正文"),
            edk::edk_arg!("内容类型", SDT_TEXT, ArgState::OPTIONAL, "默认 application/json; charset=utf-8"),
            edk::edk_arg!("附加请求头", SDT_TEXT, ArgState::OPTIONAL, "按行分隔的 Key: Value 请求头"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let ct = read_text(args, 3);
        let ct_str = if ct.is_empty() { "application/json; charset=utf-8" } else { &ct };
        let tid = ensure_client(s).request_async("PUT", &read_text(args, 1), &read_text(args, 2), ct_str, &read_text(args, 4));
        write_i64(ret, tid);
    }
}

pub mod delete_sync {
    use edk::abi::*;
    use super::ensure_client;
    use crate::runtime::{read_text, write_text};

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
            edk::edk_arg!("正文", SDT_TEXT, ArgState::OPTIONAL, "可选请求正文"),
            edk::edk_arg!("内容类型", SDT_TEXT, ArgState::OPTIONAL, "Content-Type 头"),
            edk::edk_arg!("附加请求头", SDT_TEXT, ArgState::OPTIONAL, "按行分隔的 Key: Value 请求头"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_text(ret, "");
            return;
        };
        let body = ensure_client(s).request_sync("DELETE", &read_text(args, 1), &read_text(args, 2), &read_text(args, 3), &read_text(args, 4));
        write_text(ret, &body);
    }
}

pub mod delete_async {
    use edk::abi::*;
    use super::ensure_client;
    use crate::runtime::{read_text, write_i64};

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
            edk::edk_arg!("正文", SDT_TEXT, ArgState::OPTIONAL, "可选请求正文"),
            edk::edk_arg!("内容类型", SDT_TEXT, ArgState::OPTIONAL, "Content-Type 头"),
            edk::edk_arg!("附加请求头", SDT_TEXT, ArgState::OPTIONAL, "按行分隔的 Key: Value 请求头"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_client(s).request_async("DELETE", &read_text(args, 1), &read_text(args, 2), &read_text(args, 3), &read_text(args, 4));
        write_i64(ret, tid);
    }
}

pub mod patch_sync {
    use edk::abi::*;
    use super::ensure_client;
    use crate::runtime::{read_text, write_text};

    edk::edk_raw_cmd! {
        name: "PATCH",
        eg: "Patch",
        explain: "发送同步 HTTP/HTTPS PATCH 请求并返回响应文本。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHttpClientPatch",
        args: [
            edk::edk_arg!("网址", SDT_TEXT, ArgState::NONE, "目标 URL"),
            edk::edk_arg!("正文", SDT_TEXT, ArgState::OPTIONAL, "请求正文"),
            edk::edk_arg!("内容类型", SDT_TEXT, ArgState::OPTIONAL, "默认 application/json; charset=utf-8"),
            edk::edk_arg!("附加请求头", SDT_TEXT, ArgState::OPTIONAL, "按行分隔的 Key: Value 请求头"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_text(ret, "");
            return;
        };
        let ct = read_text(args, 3);
        let ct_str = if ct.is_empty() { "application/json; charset=utf-8" } else { &ct };
        let body = ensure_client(s).request_sync("PATCH", &read_text(args, 1), &read_text(args, 2), ct_str, &read_text(args, 4));
        write_text(ret, &body);
    }
}

pub mod patch_async {
    use edk::abi::*;
    use super::ensure_client;
    use crate::runtime::{read_text, write_i64};

    edk::edk_raw_cmd! {
        name: "异步PATCH",
        eg: "AsyncPatch",
        explain: "发起非阻塞异步 PATCH 请求并直接返回响应文本。",
        category: -1,
        state: CommandState(CommandState::ASYNC.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHttpClientAsyncPatch",
        args: [
            edk::edk_arg!("网址", SDT_TEXT, ArgState::NONE, "目标 URL"),
            edk::edk_arg!("正文", SDT_TEXT, ArgState::OPTIONAL, "请求正文"),
            edk::edk_arg!("内容类型", SDT_TEXT, ArgState::OPTIONAL, "默认 application/json; charset=utf-8"),
            edk::edk_arg!("附加请求头", SDT_TEXT, ArgState::OPTIONAL, "按行分隔的 Key: Value 请求头"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let ct = read_text(args, 3);
        let ct_str = if ct.is_empty() { "application/json; charset=utf-8" } else { &ct };
        let tid = ensure_client(s).request_async("PATCH", &read_text(args, 1), &read_text(args, 2), ct_str, &read_text(args, 4));
        write_i64(ret, tid);
    }
}

pub mod head_sync {
    use edk::abi::*;
    use super::ensure_client;
    use crate::runtime::{read_text, write_i32};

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
            edk::edk_arg!("附加请求头", SDT_TEXT, ArgState::OPTIONAL, "按行分隔的 Key: Value 请求头"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let code = args
            .first()
            .map(|s| ensure_client(s).head_sync(&read_text(args, 1), &read_text(args, 2)))
            .unwrap_or(0);
        write_i32(ret, code);
    }
}

pub mod request_bin_sync {
    use edk::abi::*;
    use super::ensure_client;
    use crate::runtime::{read_bytes_any, read_text, write_bin};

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
            edk::edk_arg!("正文", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::OPTIONAL.raw()), "可选请求体（字节集或文本）"),
            edk::edk_arg!("内容类型", SDT_TEXT, ArgState::OPTIONAL, "Content-Type 头"),
            edk::edk_arg!("附加请求头", SDT_TEXT, ArgState::OPTIONAL, "按行分隔的 Key: Value 请求头"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_bin(ret, &[]);
            return;
        };
        let bytes = ensure_client(s).request_bin_sync(
            &read_text(args, 1),
            &read_text(args, 2),
            read_bytes_any(args, 3),
            &read_text(args, 4),
            &read_text(args, 5),
        );
        write_bin(ret, &bytes);
    }
}

pub mod request_bin_async {
    use edk::abi::*;
    use super::ensure_client;
    use crate::runtime::{read_bytes_any, read_text, write_i64};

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
            edk::edk_arg!("正文", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::OPTIONAL.raw()), "可选请求体（字节集或文本）"),
            edk::edk_arg!("内容类型", SDT_TEXT, ArgState::OPTIONAL, "Content-Type 头"),
            edk::edk_arg!("附加请求头", SDT_TEXT, ArgState::OPTIONAL, "按行分隔的 Key: Value 请求头"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_client(s).request_bin_async(
            &read_text(args, 1),
            &read_text(args, 2),
            read_bytes_any(args, 3),
            &read_text(args, 4),
            &read_text(args, 5),
        );
        write_i64(ret, tid);
    }
}

pub mod upload_file_sync {
    use edk::abi::*;
    use super::ensure_client;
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
            edk::edk_arg!("附加请求头", SDT_TEXT, ArgState::OPTIONAL, "按行分隔的 Key: Value 请求头"),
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
            &read_text(args, 5),
        );
        write_text(ret, &resp);
    }
}

pub mod upload_file_async {
    use edk::abi::*;
    use super::ensure_client;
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
            edk::edk_arg!("附加请求头", SDT_TEXT, ArgState::OPTIONAL, "按行分隔的 Key: Value 请求头"),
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
            &read_text(args, 5),
        );
        write_i64(ret, tid);
    }
}

pub mod download_file_sync {
    use edk::abi::*;
    use super::ensure_client;
    use crate::runtime::{read_text, write_bool};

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
            edk::edk_arg!("附加请求头", SDT_TEXT, ArgState::OPTIONAL, "按行分隔的 Key: Value 请求头"),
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
                    &read_text(args, 3),
                )
            })
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod download_file_async {
    use edk::abi::*;
    use super::ensure_client;
    use crate::runtime::{read_text, write_i64};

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
            edk::edk_arg!("附加请求头", SDT_TEXT, ArgState::OPTIONAL, "按行分隔的 Key: Value 请求头"),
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
                    &read_text(args, 3),
                )
            })
            .unwrap_or(0);
        write_i64(ret, tid);
    }
}

pub mod get_last_headers_json {
    use edk::abi::*;
    use super::ensure_client;
    use crate::runtime::write_json_from_str;

    edk::edk_raw_cmd! {
        name: "取所有响应头JSON",
        eg: "GetLastHeadersJson",
        explain: "以原生 JSON 对象返回最近一次 HTTP 响应的全部响应头。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: JSON_DATA_TYPE,
        symbol: "internet_fnHttpClientGetLastHeadersJson",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let j = args
            .first()
            .map(|s| ensure_client(s).last_headers_json())
            .unwrap_or_else(|| "{}".to_string());
        write_json_from_str(ret, &j);
    }
}

pub mod get_last_url {
    use edk::abi::*;
    use super::ensure_client;
    use crate::runtime::write_text;

    edk::edk_raw_cmd! {
        name: "取最后网址",
        eg: "GetLastUrl",
        explain: "返回最近一次请求（含重定向后）的最终 URL。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHttpClientGetLastUrl",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let u = args.first().map(|s| ensure_client(s).last_url()).unwrap_or_default();
        write_text(ret, &u);
    }
}

pub mod get_last_error {
    use edk::abi::*;
    use super::ensure_client;
    use crate::runtime::write_text;

    edk::edk_raw_cmd! {
        name: "取最后错误",
        eg: "GetLastError",
        explain: "返回最近一次请求失败时的详细错误信息（成功时为空文本）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHttpClientGetLastError",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let e = args.first().map(|s| ensure_client(s).last_error()).unwrap_or_default();
        write_text(ret, &e);
    }
}

pub mod get_last_protocol {
    use edk::abi::*;
    use super::ensure_client;
    use crate::runtime::write_text;

    edk::edk_raw_cmd! {
        name: "取最后协议",
        eg: "GetLastProtocol",
        explain: "返回最近一次响应协商使用的 HTTP 协议版本（如 HTTP/1.1 或 HTTP/2.0）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHttpClientGetLastProtocol",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let p = args.first().map(|s| ensure_client(s).last_protocol()).unwrap_or_default();
        write_text(ret, &p);
    }
}

pub mod request_detail_async {
    use edk::abi::*;
    use super::ensure_client;
    use crate::runtime::{read_text, write_i64};

    edk::edk_raw_cmd! {
        name: "异步请求详情",
        eg: "AsyncRequestDetail",
        explain: "并发安全的非阻塞异步 HTTP/HTTPS 请求，直接返回独立原生 JSON 对象（含 ok、status、body、headers、url、protocol、error），多协程共用同一客户端连接池时互不覆盖状态。",
        category: -1,
        state: CommandState(CommandState::ASYNC.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: JSON_DATA_TYPE,
        symbol: "internet_fnHttpClientAsyncRequestDetail",
        args: [
            edk::edk_arg!("方法", SDT_TEXT, ArgState::NONE, "HTTP 方法，如 GET / POST / PUT / DELETE"),
            edk::edk_arg!("网址", SDT_TEXT, ArgState::NONE, "完整 URL（支持 http:// 与 https://）"),
            edk::edk_arg!("正文", SDT_TEXT, ArgState::OPTIONAL, "请求体文本"),
            edk::edk_arg!("内容类型", SDT_TEXT, ArgState::OPTIONAL, "Content-Type 头"),
            edk::edk_arg!("附加请求头", SDT_TEXT, ArgState::OPTIONAL, "按行分隔的 Key: Value 请求头"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_client(s).request_detail_async(
            &read_text(args, 1),
            &read_text(args, 2),
            &read_text(args, 3),
            &read_text(args, 4),
            &read_text(args, 5),
        );
        write_i64(ret, tid);
    }
}
