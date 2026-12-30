//! `HTTP服务器` 类方法（槽位 0..=11）。

crate::define_arc_lifecycle! {
    ty: crate::http_server::HttpServerInner,
    init: crate::http_server::HttpServerInner::new(),
    ctor: ("_HTTP服务器构造", "HttpServerCtor", "构造 HTTP服务器 对象。", "internet_fnHttpServerCtor"),
    dtor: ("_HTTP服务器析构", "HttpServerDtor", "析构 HTTP服务器 对象。", "internet_fnHttpServerDtor"),
    copy: ("_HTTP服务器拷贝", "HttpServerCopy", "拷贝 HTTP服务器 对象引用。", "internet_fnHttpServerCopy", [edk::edk_arg!("源对象", SDT_ALL, ArgState::NONE, "源 HTTP服务器")]),
}

pub mod start {
    use std::sync::Arc;
    use edk::abi::*;
    use crate::http_server::HttpServerInner;
    use crate::runtime::{clone_arc_slot, read_bool, read_i32, read_text, set_arc_slot, write_bool};

    edk::edk_raw_cmd! {
        name: "启动",
        eg: "Start",
        explain: "启动异步 HTTP 服务器监听。默认自动挂载全部使用 @GET/@POST/@请求路由 属性声明的子程序路由。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHttpServerStart",
        args: [
            edk::edk_arg!("端口", SDT_INT, ArgState::NONE, "监听端口号（传 0 表示由操作系统分配随机空闲端口）。"),
            edk::edk_arg!("监听地址", SDT_TEXT, ArgState::OPTIONAL, "绑定地址，留空默认为 0.0.0.0。"),
            edk::edk_arg!("挂载自动路由", SDT_BOOL, ArgState::OPTIONAL, "是否在启动前自动挂载所有属性路由，默认真。"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(self_arg) = args.first() else {
            write_bool(ret, false);
            return;
        };
        let srv = unsafe { clone_arc_slot::<HttpServerInner>(self_arg) }.unwrap_or_else(|| {
            let s = Arc::new(HttpServerInner::new());
            unsafe { set_arc_slot(self_arg, Arc::clone(&s)) };
            s
        });
        let port = read_i32(args, 1, 0).clamp(0, 65535) as u16;
        let host = read_text(args, 2);
        let auto_mount = read_bool(args, 3, true);
        write_bool(ret, srv.start(port, &host, auto_mount));
    }
}

pub mod stop {
    use edk::abi::*;
    use crate::http_server::HttpServerInner;
    use crate::runtime::{clone_arc_slot, write_bool};

    edk::edk_raw_cmd! {
        name: "停止",
        eg: "Stop",
        explain: "停止 HTTP 服务器监听。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHttpServerStop",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpServerInner>(s) })
            .map(|srv| srv.stop())
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod is_running {
    use edk::abi::*;
    use crate::http_server::HttpServerInner;
    use crate::runtime::{clone_arc_slot, write_bool};

    edk::edk_raw_cmd! {
        name: "是否运行",
        eg: "IsRunning",
        explain: "返回 HTTP 服务器当前是否正在监听运行。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHttpServerIsRunning",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let running = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpServerInner>(s) })
            .map(|srv| srv.is_running())
            .unwrap_or(false);
        write_bool(ret, running);
    }
}

pub mod get_port {
    use edk::abi::*;
    use crate::http_server::HttpServerInner;
    use crate::runtime::{clone_arc_slot, write_i32};

    edk::edk_raw_cmd! {
        name: "取监听端口",
        eg: "GetPort",
        explain: "返回 HTTP 服务器实际绑定的监听端口。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_INT,
        symbol: "internet_fnHttpServerGetPort",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let port = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpServerInner>(s) })
            .map(|srv| srv.port() as i32)
            .unwrap_or(0);
        write_i32(ret, port);
    }
}

pub mod register_route {
    use std::sync::Arc;
    use edk::abi::*;
    use crate::http_server::HttpServerInner;
    use crate::runtime::{
        clone_arc_slot, read_ptr_usize, read_text, set_arc_slot, write_bool, PfnManualRouteHandler,
    };

    edk::edk_raw_cmd! {
        name: "注册路由",
        eg: "RegisterRoute",
        explain: "手动注册一条 HTTP 路由规则及回调子程序。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHttpServerRegisterRoute",
        args: [
            edk::edk_arg!("请求方法", SDT_TEXT, ArgState::NONE, "如 GET、POST、PUT、DELETE 或 ANY。"),
            edk::edk_arg!("路径模板", SDT_TEXT, ArgState::NONE, "如 /api/user/:id。"),
            edk::edk_arg!("处理子程序", SDT_SUB_PTR, ArgState::NONE, "处理子程序指针（接收 请求句柄, 响应句柄 两个平台整数参数）。"),
            edk::edk_arg!("路由标签", SDT_TEXT, ArgState::OPTIONAL, "可选分组或权限标签。"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(self_arg) = args.first() else {
            write_bool(ret, false);
            return;
        };
        let fn_addr = read_ptr_usize(args, 3);
        if fn_addr == 0 {
            write_bool(ret, false);
            return;
        }
        let srv = unsafe { clone_arc_slot::<HttpServerInner>(self_arg) }.unwrap_or_else(|| {
            let s = Arc::new(HttpServerInner::new());
            unsafe { set_arc_slot(self_arg, Arc::clone(&s)) };
            s
        });
        let method = read_text(args, 1);
        let pattern = read_text(args, 2);
        let tags = read_text(args, 4);
        let func: PfnManualRouteHandler = unsafe { core::mem::transmute(fn_addr) };
        srv.add_manual_route(&method, &pattern, func, &tags);
        write_bool(ret, true);
    }
}

pub mod register_middleware {
    use std::sync::Arc;
    use edk::abi::*;
    use crate::http_server::HttpServerInner;
    use crate::runtime::{
        clone_arc_slot, read_ptr_usize, read_text, set_arc_slot, write_bool, PfnManualRouteHandler,
    };

    edk::edk_raw_cmd! {
        name: "注册中间件",
        eg: "RegisterMiddleware",
        explain: "注册前置中间件处理子程序（若中间件已写出响应，则自动中止后续路由）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHttpServerRegisterMiddleware",
        args: [
            edk::edk_arg!("处理子程序", SDT_SUB_PTR, ArgState::NONE, "中间件子程序指针（接收 请求句柄, 响应句柄）。"),
            edk::edk_arg!("路径前缀", SDT_TEXT, ArgState::OPTIONAL, "仅对匹配该前缀的请求生效，留空匹配所有请求。"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(self_arg) = args.first() else {
            write_bool(ret, false);
            return;
        };
        let fn_addr = read_ptr_usize(args, 1);
        if fn_addr == 0 {
            write_bool(ret, false);
            return;
        }
        let srv = unsafe { clone_arc_slot::<HttpServerInner>(self_arg) }.unwrap_or_else(|| {
            let s = Arc::new(HttpServerInner::new());
            unsafe { set_arc_slot(self_arg, Arc::clone(&s)) };
            s
        });
        let prefix = read_text(args, 2);
        let func: PfnManualRouteHandler = unsafe { core::mem::transmute(fn_addr) };
        srv.add_middleware(func, &prefix);
        write_bool(ret, true);
    }
}

pub mod mount_auto_routes {
    use std::sync::Arc;
    use edk::abi::*;
    use crate::http_server::HttpServerInner;
    use crate::runtime::{clone_arc_slot, set_arc_slot, write_i32};

    edk::edk_raw_cmd! {
        name: "挂载自动路由",
        eg: "MountAutoRoutes",
        explain: "将编译器自动收集的全部属性路由（@GET/@POST/@请求路由）挂载到当前服务器，返回新增挂载条数。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_INT,
        symbol: "internet_fnHttpServerMountAutoRoutes",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(self_arg) = args.first() else {
            write_i32(ret, 0);
            return;
        };
        let srv = unsafe { clone_arc_slot::<HttpServerInner>(self_arg) }.unwrap_or_else(|| {
            let s = Arc::new(HttpServerInner::new());
            unsafe { set_arc_slot(self_arg, Arc::clone(&s)) };
            s
        });
        write_i32(ret, srv.mount_auto_routes() as i32);
    }
}

pub mod set_feedback_keys {
    use edk::abi::*;
    use crate::http_server::HttpServerInner;
    use crate::runtime::{clone_arc_slot, read_text, write_bool};

    edk::edk_raw_cmd! {
        name: "置反馈键名",
        eg: "SetFeedbackKeys",
        explain: "自定义 写出成功/写出失败 的统一 JSON 字段键名（默认 code / msg / data）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHttpServerSetFeedbackKeys",
        args: [
            edk::edk_arg!("码键名", SDT_TEXT, ArgState::OPTIONAL, "状态码键名，默认 code。"),
            edk::edk_arg!("消息键名", SDT_TEXT, ArgState::OPTIONAL, "消息键名，默认 msg。"),
            edk::edk_arg!("数据键名", SDT_TEXT, ArgState::OPTIONAL, "数据键名，默认 data。"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(srv) = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpServerInner>(s) })
        else {
            write_bool(ret, false);
            return;
        };
        srv.set_feedback_keys(&read_text(args, 1), &read_text(args, 2), &read_text(args, 3));
        write_bool(ret, true);
    }
}

pub mod route_count {
    use edk::abi::*;
    use crate::http_server::HttpServerInner;
    use crate::runtime::{clone_arc_slot, write_i32};

    edk::edk_raw_cmd! {
        name: "取路由数量",
        eg: "GetRouteCount",
        explain: "返回当前服务器已挂载的路由总数。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_INT,
        symbol: "internet_fnHttpServerGetRouteCount",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let count = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpServerInner>(s) })
            .map(|srv| srv.route_count() as i32)
            .unwrap_or(0);
        write_i32(ret, count);
    }
}


// ============================================================================
// v2.0 Extended HTTPServer Methods (Slots 68..=77)
// ============================================================================

fn ensure_srv(self_arg: &edk::abi::MDataInf) -> std::sync::Arc<crate::http_server::HttpServerInner> {
    unsafe { crate::runtime::clone_arc_slot(self_arg) }.unwrap_or_else(|| {
        let s = std::sync::Arc::new(crate::http_server::HttpServerInner::new());
        unsafe { crate::runtime::set_arc_slot(self_arg, std::sync::Arc::clone(&s)) };
        s
    })
}

pub mod start_https {
    use edk::abi::*;
    use super::ensure_srv;
    use crate::runtime::{read_bool, read_i32, read_text, write_bool};

    edk::edk_raw_cmd! {
        name: "启动HTTPS",
        eg: "StartHttps",
        explain: "启动 TLS 1.2/1.3 加密 HTTPS 服务器（自动协商 HTTP/2 与 HTTP/1.1 ALPN）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHttpServerStartHttps",
        args: [
            edk::edk_arg!("端口", SDT_INT, ArgState::NONE, "监听端口（0 表示随机空闲端口）"),
            edk::edk_arg!("证书路径", SDT_TEXT, ArgState::NONE, "PEM 格式证书链文件路径"),
            edk::edk_arg!("私钥路径", SDT_TEXT, ArgState::NONE, "PEM 格式私钥文件路径（PKCS#8/PKCS#1/EC）"),
            edk::edk_arg!("监听地址", SDT_TEXT, ArgState::OPTIONAL, "绑定地址，默认 0.0.0.0"),
            edk::edk_arg!("挂载自动路由", SDT_BOOL, ArgState::OPTIONAL, "是否自动挂载属性路由与中间件，默认真"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_bool(ret, false);
            return;
        };
        let port = read_i32(args, 1, 0).clamp(0, 65535) as u16;
        let cert = read_text(args, 2);
        let key = read_text(args, 3);
        let host = read_text(args, 4);
        let auto_mount = read_bool(args, 5, true);
        write_bool(ret, ensure_srv(s).start_https(port, &cert, &key, &host, auto_mount));
    }
}

pub mod mount_auto_routes_by_tag {
    use edk::abi::*;
    use super::ensure_srv;
    use crate::runtime::{read_text, write_i32};

    edk::edk_raw_cmd! {
        name: "按标签挂载路由",
        eg: "MountAutoRoutesByTag",
        explain: "仅挂载包含指定 @路由标签 的属性路由与中间件（支持按服务分组拆分多个端口），返回新增挂载条数。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_INT,
        symbol: "internet_fnHttpServerMountByTag",
        args: [edk::edk_arg!("路由标签", SDT_TEXT, ArgState::NONE, "目标 @路由标签 名称")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i32(ret, 0);
            return;
        };
        let n = ensure_srv(s).mount_auto_routes_by_tag(&read_text(args, 1));
        write_i32(ret, n as i32);
    }
}

pub mod mount_static_dir {
    use edk::abi::*;
    use super::ensure_srv;
    use crate::runtime::{read_text, write_bool};

    edk::edk_raw_cmd! {
        name: "挂载静态目录",
        eg: "MountStaticDir",
        explain: "挂载本地静态文件目录（内置路径穿越防护、自动 MIME、ETag 304 缓存与 Range 206 断点续传）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHttpServerMountStaticDir",
        args: [
            edk::edk_arg!("路径前缀", SDT_TEXT, ArgState::NONE, "URL 挂载前缀，如 /static 或 /"),
            edk::edk_arg!("本地目录", SDT_TEXT, ArgState::NONE, "本地文件夹路径"),
            edk::edk_arg!("默认首页", SDT_TEXT, ArgState::OPTIONAL, "访问目录时的默认文件名，默认 index.html"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_bool(ret, false);
            return;
        };
        let ok = ensure_srv(s).mount_static_dir(
            &read_text(args, 1),
            &read_text(args, 2),
            &read_text(args, 3),
        );
        write_bool(ret, ok);
    }
}

pub mod enable_cors {
    use edk::abi::*;
    use super::ensure_srv;
    use crate::runtime::{read_bool, read_text, write_bool};

    edk::edk_raw_cmd! {
        name: "启用跨域",
        eg: "EnableCors",
        explain: "启用内置 CORS 跨域支持（自动处理 OPTIONS 预检请求与响应头注入）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHttpServerEnableCors",
        args: [
            edk::edk_arg!("允许来源", SDT_TEXT, ArgState::OPTIONAL, "Access-Control-Allow-Origin，默认 *"),
            edk::edk_arg!("允许方法", SDT_TEXT, ArgState::OPTIONAL, "默认 GET, POST, PUT, DELETE, PATCH, OPTIONS, HEAD"),
            edk::edk_arg!("允许请求头", SDT_TEXT, ArgState::OPTIONAL, "默认 Content-Type, Authorization, X-Requested-With, X-Token"),
            edk::edk_arg!("允许凭证", SDT_BOOL, ArgState::OPTIONAL, "是否允许携带 Cookie 凭证，默认假"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_bool(ret, false);
            return;
        };
        ensure_srv(s).enable_cors(
            &read_text(args, 1),
            &read_text(args, 2),
            &read_text(args, 3),
            read_bool(args, 4, false),
        );
        write_bool(ret, true);
    }
}

pub mod enable_session {
    use edk::abi::*;
    use super::ensure_srv;
    use crate::runtime::{read_i32, read_text, write_bool};

    edk::edk_raw_cmd! {
        name: "启用Session",
        eg: "EnableSession",
        explain: "启用内置服务端 Session 会话管理（自动下发 HttpOnly Cookie 与滑动过期）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHttpServerEnableSession",
        args: [
            edk::edk_arg!("Cookie名称", SDT_TEXT, ArgState::OPTIONAL, "会话 Cookie 名称，默认 ESESSIONID"),
            edk::edk_arg!("过期秒数", SDT_INT, ArgState::OPTIONAL, "会话空闲超时秒数，默认 3600"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_bool(ret, false);
            return;
        };
        let ttl = read_i32(args, 2, 3600).max(60) as u64;
        ensure_srv(s).enable_session(&read_text(args, 1), ttl);
        write_bool(ret, true);
    }
}

pub mod enable_gzip {
    use edk::abi::*;
    use super::ensure_srv;
    use crate::runtime::{read_bool, read_i32, write_bool};

    edk::edk_raw_cmd! {
        name: "启用Gzip压缩",
        eg: "EnableGzip",
        explain: "启用响应体自动 Gzip 压缩（仅当客户端支持 gzip 且文本/JSON 达到阈值时自动压缩）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHttpServerEnableGzip",
        args: [
            edk::edk_arg!("是否启用", SDT_BOOL, ArgState::OPTIONAL, "默认真"),
            edk::edk_arg!("最小字节数", SDT_INT, ArgState::OPTIONAL, "触发压缩的最小正文长度，默认 1024"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_bool(ret, false);
            return;
        };
        let enabled = read_bool(args, 1, true);
        let min_bytes = read_i32(args, 2, 1024).max(64) as usize;
        ensure_srv(s).enable_gzip(enabled, min_bytes);
        write_bool(ret, true);
    }
}

pub mod enable_rate_limit {
    use edk::abi::*;
    use super::ensure_srv;
    use crate::runtime::{read_f64, write_bool};

    edk::edk_raw_cmd! {
        name: "启用限流",
        eg: "EnableRateLimit",
        explain: "启用按客户端 IP 隔离的令牌桶限流器，超限时自动返回 429 Too Many Requests（速率 <= 0 关闭）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHttpServerEnableRateLimit",
        args: [
            edk::edk_arg!("每秒速率", SDT_DOUBLE, ArgState::NONE, "每个 IP 每秒补充的令牌数（<=0 关闭限流）"),
            edk::edk_arg!("突发容量", SDT_DOUBLE, ArgState::OPTIONAL, "令牌桶最大容量，默认等于每秒速率"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_bool(ret, false);
            return;
        };
        let rate = read_f64(args, 1, 0.0);
        let burst = read_f64(args, 2, rate);
        ensure_srv(s).enable_rate_limit(rate, burst);
        write_bool(ret, true);
    }
}

pub mod set_max_body_size {
    use edk::abi::*;
    use super::ensure_srv;
    use crate::runtime::{read_i64, write_bool};

    edk::edk_raw_cmd! {
        name: "置最大请求体",
        eg: "SetMaxBodySize",
        explain: "设置允许接收的最大 HTTP 请求体字节数（默认 64MB），超出自动返回 413。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHttpServerSetMaxBodySize",
        args: [edk::edk_arg!("最大字节数", SDT_INT64, ArgState::NONE, "最大允许请求体字节数")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_bool(ret, false);
            return;
        };
        let sz = read_i64(args, 1, 64 * 1024 * 1024).max(1024) as usize;
        ensure_srv(s).set_max_body_size(sz);
        write_bool(ret, true);
    }
}

pub mod graceful_stop {
    use edk::abi::*;
    use super::ensure_srv;
    use crate::runtime::{read_i32, write_bool};

    edk::edk_raw_cmd! {
        name: "优雅停止",
        eg: "GracefulStop",
        explain: "停止接受新连接，并等待当前处理中的请求排空后再退出（最多等待超时毫秒）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHttpServerGracefulStop",
        args: [edk::edk_arg!("超时毫秒", SDT_INT, ArgState::OPTIONAL, "最大等待排空毫秒数，默认 5000")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_bool(ret, false);
            return;
        };
        let ms = read_i32(args, 1, 5000).max(50) as u64;
        write_bool(ret, ensure_srv(s).graceful_stop(ms));
    }
}

pub mod generate_self_signed_cert {
    use edk::abi::*;
    use crate::http_server::generate_self_signed_cert as gen_cert;
    use crate::runtime::{read_text, write_json_from_str};

    edk::edk_raw_cmd! {
        name: "生成自签名证书",
        eg: "GenerateSelfSignedCert",
        explain: "快速生成用于开发测试或内网 HTTPS 的自签名 TLS 证书与私钥，返回包含 cert_pem/key_pem 的 JSON，并可选写入 PEM 文件。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: JSON_DATA_TYPE,
        symbol: "internet_fnHttpServerGenSelfSignedCert",
        args: [
            edk::edk_arg!("域名列表", SDT_TEXT, ArgState::OPTIONAL, "逗号分隔的域名或 IP，默认 localhost,127.0.0.1"),
            edk::edk_arg!("证书输出路径", SDT_TEXT, ArgState::OPTIONAL, "可选：将证书 PEM 保存到指定文件"),
            edk::edk_arg!("私钥输出路径", SDT_TEXT, ArgState::OPTIONAL, "可选：将私钥 PEM 保存到指定文件"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let hosts = read_text(args, 1);
        let cert_path = read_text(args, 2);
        let key_path = read_text(args, 3);
        match gen_cert(&hosts, &cert_path, &key_path) {
            Ok((cert_pem, key_pem)) => {
                let j = serde_json::json!({
                    "cert_pem": cert_pem,
                    "key_pem": key_pem,
                })
                .to_string();
                write_json_from_str(ret, &j);
            }
            Err(_) => write_json_from_str(ret, ""),
        }
    }
}

// ============================================================================
// v3.2 Production Backend Enhancements (Slots 321..=324)
// ============================================================================

pub mod generate_openapi_json {
    use edk::abi::*;
    use super::ensure_srv;
    use crate::runtime::{read_text, write_text};

    edk::edk_raw_cmd! {
        name: "生成OpenAPIJSON",
        eg: "GenerateOpenApiJson",
        explain: "自动扫描服务器已注册的静态路由与属性路由（@GET/@POST/@PUT/@DELETE/@请求路由/@路由标签/@中间件），提取路径参数与鉴权信息，生成标准 OpenAPI 3.0.3 规范 JSON 文本。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHttpServerGenOpenApiJson",
        args: [
            edk::edk_arg!("标题", SDT_TEXT, ArgState::OPTIONAL, "API 文档标题，默认 OpenEasy API"),
            edk::edk_arg!("版本", SDT_TEXT, ArgState::OPTIONAL, "API 版本号，默认 1.0.0"),
            edk::edk_arg!("描述", SDT_TEXT, ArgState::OPTIONAL, "API 接口说明文本，默认空"),
            edk::edk_arg!("服务地址", SDT_TEXT, ArgState::OPTIONAL, "OpenAPI servers[0].url，默认 /"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_text(ret, "{}");
            return;
        };
        let title = read_text(args, 1);
        let version = read_text(args, 2);
        let desc = read_text(args, 3);
        let server_url = read_text(args, 4);
        let spec = ensure_srv(s).generate_openapi_json(&title, &version, &desc, &server_url);
        write_text(ret, &spec);
    }
}

pub mod mount_openapi_docs {
    use edk::abi::*;
    use super::ensure_srv;
    use crate::runtime::{read_text, write_bool};

    edk::edk_raw_cmd! {
        name: "挂载OpenAPI文档",
        eg: "MountOpenApiDocs",
        explain: "挂载内网离线可用的交互式 OpenAPI 3.0.3 文档页面（默认 /docs）与自动规范接口（/openapi.json），支持按标签分组与在线 Try-it-out 调试，零外链 CDN 依赖。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHttpServerMountOpenApiDocs",
        args: [
            edk::edk_arg!("文档路径", SDT_TEXT, ArgState::OPTIONAL, "交互式文档访问路径，默认 /docs"),
            edk::edk_arg!("标题", SDT_TEXT, ArgState::OPTIONAL, "API 文档标题，默认 OpenEasy API"),
            edk::edk_arg!("版本", SDT_TEXT, ArgState::OPTIONAL, "API 版本号，默认 1.0.0"),
            edk::edk_arg!("描述", SDT_TEXT, ArgState::OPTIONAL, "API 接口说明文本，默认空"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_bool(ret, false);
            return;
        };
        let doc_path = read_text(args, 1);
        let title = read_text(args, 2);
        let version = read_text(args, 3);
        let desc = read_text(args, 4);
        let ok = ensure_srv(s).mount_openapi_docs(&doc_path, &title, &version, &desc);
        write_bool(ret, ok);
    }
}

pub mod enable_redis_session {
    use edk::abi::*;
    use super::ensure_srv;
    use crate::runtime::{read_i32, read_text, write_bool};

    edk::edk_raw_cmd! {
        name: "启用RedisSession",
        eg: "EnableRedisSession",
        explain: "启用基于 Redis 的分布式服务端 Session（支持 redis:// 与 rediss:// TLS），与 HTTP请求.取Session/置Session/删除Session 无缝兼容，Redis 断线时自动优雅降级到本地内存。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHttpServerEnableRedisSession",
        args: [
            edk::edk_arg!("Redis连接串", SDT_TEXT, ArgState::NONE, "格式：redis://[:密码@]主机:端口[/库号] 或 rediss://..."),
            edk::edk_arg!("Cookie名", SDT_TEXT, ArgState::OPTIONAL, "会话 Cookie 名称，默认 ESESSIONID"),
            edk::edk_arg!("过期秒数", SDT_INT, ArgState::OPTIONAL, "Session 过期秒数，默认 3600"),
            edk::edk_arg!("键前缀", SDT_TEXT, ArgState::OPTIONAL, "Redis 键前缀，默认 esess:"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_bool(ret, false);
            return;
        };
        let url = read_text(args, 1);
        let cookie_name = read_text(args, 2);
        let ttl = read_i32(args, 3, 3600).max(1) as u64;
        let prefix = read_text(args, 4);
        let ok = ensure_srv(s).enable_redis_session(&url, &cookie_name, ttl, &prefix);
        write_bool(ret, ok);
    }
}

pub mod enable_redis_rate_limit {
    use edk::abi::*;
    use super::ensure_srv;
    use crate::runtime::{read_f64, read_text, write_bool};

    edk::edk_raw_cmd! {
        name: "启用Redis限流",
        eg: "EnableRedisRateLimit",
        explain: "启用基于 Redis 的跨实例分布式按 IP 令牌桶限流（优先 Lua EVAL 原子脚本，不支持时自动回退 INCR+PEXPIRE），超限返回 429 与 Retry-After，断线时自动优雅降级到本地限流。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHttpServerEnableRedisRateLimit",
        args: [
            edk::edk_arg!("Redis连接串", SDT_TEXT, ArgState::NONE, "格式：redis://[:密码@]主机:端口[/库号] 或 rediss://..."),
            edk::edk_arg!("每秒速率", SDT_DOUBLE, ArgState::NONE, "每个 IP 每秒补充的令牌数（<=0 关闭限流）"),
            edk::edk_arg!("突发容量", SDT_DOUBLE, ArgState::NONE, "令牌桶最大突发容量"),
            edk::edk_arg!("键前缀", SDT_TEXT, ArgState::OPTIONAL, "Redis 限流键前缀，默认 erl:"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_bool(ret, false);
            return;
        };
        let url = read_text(args, 1);
        let rate = read_f64(args, 2, 0.0);
        let burst = read_f64(args, 3, rate);
        let prefix = read_text(args, 4);
        let ok = ensure_srv(s).enable_redis_rate_limit(&url, rate, burst, &prefix);
        write_bool(ret, ok);
    }
}
