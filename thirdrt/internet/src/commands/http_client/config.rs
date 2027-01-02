//! `HTTP客户端` 配置与最近响应状态查询命令。

pub mod set_timeout {
    use edk::abi::*;
    use super::super::ensure_client;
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
    use super::super::ensure_client;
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

pub mod get_last_status {
    use edk::abi::*;
    use super::super::ensure_client;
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
    use super::super::ensure_client;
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

pub mod set_proxy {
    use edk::abi::*;
    use super::super::ensure_client;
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
    use super::super::ensure_client;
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
    use super::super::ensure_client;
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
    use super::super::ensure_client;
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
    use super::super::ensure_client;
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
    use super::super::ensure_client;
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

pub mod get_last_headers_json {
    use edk::abi::*;
    use super::super::ensure_client;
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
    use super::super::ensure_client;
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
    use super::super::ensure_client;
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
    use super::super::ensure_client;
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
