//! `HTTP响应` 类方法（槽位 29..=40）。

crate::define_arc_lifecycle! {
    ty: crate::runtime::HttpResponseInner,
    init: crate::runtime::HttpResponseInner::new("code", "msg", "data"),
    ctor: ("_HTTP响应构造", "HttpRespCtor", "构造 HTTP响应 对象。", "internet_fnHttpRespCtor"),
    dtor: ("_HTTP响应析构", "HttpRespDtor", "析构 HTTP响应 对象。", "internet_fnHttpRespDtor"),
    copy: ("_HTTP响应拷贝", "HttpRespCopy", "拷贝 HTTP响应 对象引用。", "internet_fnHttpRespCopy", [edk::edk_arg!("源对象", SDT_ALL, ArgState::NONE, "源 HTTP响应")]),
}

pub mod set_status {
    use edk::abi::*;
    use crate::runtime::{clone_arc_slot, read_i32, write_bool, HttpResponseInner};

    edk::edk_raw_cmd! {
        name: "置状态码",
        eg: "SetStatus",
        explain: "设置 HTTP 响应状态码（如 200、201、400、404、500）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHttpRespSetStatus",
        args: [edk::edk_arg!("状态码", SDT_INT, ArgState::NONE, "HTTP 状态码")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(r) = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpResponseInner>(s) })
        else {
            write_bool(ret, false);
            return;
        };
        let code = read_i32(args, 1, 200).clamp(100, 599) as u16;
        r.state.lock().unwrap_or_else(|e| e.into_inner()).status = code;
        write_bool(ret, true);
    }
}

pub mod set_header {
    use edk::abi::*;
    use crate::runtime::{clone_arc_slot, read_text, write_bool, HttpResponseInner};

    edk::edk_raw_cmd! {
        name: "置响应头",
        eg: "SetHeader",
        explain: "设置一个 HTTP 响应头。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHttpRespSetHeader",
        args: [
            edk::edk_arg!("名称", SDT_TEXT, ArgState::NONE, "响应头名"),
            edk::edk_arg!("值", SDT_TEXT, ArgState::NONE, "响应头值"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(r) = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpResponseInner>(s) })
        else {
            write_bool(ret, false);
            return;
        };
        r.set_header(&read_text(args, 1), &read_text(args, 2));
        write_bool(ret, true);
    }
}

pub mod set_cookie {
    use edk::abi::*;
    use crate::runtime::{clone_arc_slot, read_text, write_bool, HttpResponseInner};

    edk::edk_raw_cmd! {
        name: "置Cookie",
        eg: "SetCookie",
        explain: "向响应添加 Set-Cookie 头。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHttpRespSetCookie",
        args: [
            edk::edk_arg!("名称", SDT_TEXT, ArgState::NONE, "Cookie 名称"),
            edk::edk_arg!("值", SDT_TEXT, ArgState::NONE, "Cookie 值"),
            edk::edk_arg!("选项", SDT_TEXT, ArgState::OPTIONAL, "附加选项，如 Path=/; HttpOnly"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(r) = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpResponseInner>(s) })
        else {
            write_bool(ret, false);
            return;
        };
        let name = read_text(args, 1);
        let val = read_text(args, 2);
        let opts = read_text(args, 3);
        let full = if opts.is_empty() {
            format!("{name}={val}; Path=/")
        } else {
            format!("{name}={val}; {opts}")
        };
        r.set_header("Set-Cookie", &full);
        write_bool(ret, true);
    }
}

pub mod write_text_cmd {
    use edk::abi::*;
    use crate::runtime::{clone_arc_slot, read_text_bytes, write_bool, HttpResponseInner};

    edk::edk_raw_cmd! {
        name: "写出文本",
        eg: "WriteText",
        explain: "向客户端写出 UTF-8 文本响应体。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHttpRespWriteText",
        args: [
            edk::edk_arg!("内容", SDT_TEXT, ArgState::NONE, "响应文本内容"),
            edk::edk_arg!("内容类型", SDT_TEXT, ArgState::OPTIONAL, "默认 text/plain; charset=utf-8"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(r) = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpResponseInner>(s) })
        else {
            write_bool(ret, false);
            return;
        };
        r.write_text_bytes(read_text_bytes(args, 1), read_text_bytes(args, 2));
        write_bool(ret, true);
    }
}

pub mod write_bin_cmd {
    use edk::abi::*;
    use crate::runtime::{clone_arc_slot, read_bin, read_text, write_bool, HttpResponseInner};

    edk::edk_raw_cmd! {
        name: "写出字节集",
        eg: "WriteBin",
        explain: "向客户端写出二进制字节集响应体。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHttpRespWriteBin",
        args: [
            edk::edk_arg!("数据", SDT_BIN, ArgState::NONE, "响应字节集"),
            edk::edk_arg!("内容类型", SDT_TEXT, ArgState::OPTIONAL, "默认 application/octet-stream"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(r) = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpResponseInner>(s) })
        else {
            write_bool(ret, false);
            return;
        };
        let ct = read_text(args, 2);
        let ct_str = if ct.is_empty() {
            "application/octet-stream"
        } else {
            &ct
        };
        r.write_body(read_bin(args, 1), ct_str);
        write_bool(ret, true);
    }
}

pub mod write_json_cmd {
    use edk::abi::*;
    use crate::runtime::{clone_arc_slot, read_text_bytes, write_bool, HttpResponseInner};

    edk::edk_raw_cmd! {
        name: "写出JSON",
        eg: "WriteJson",
        explain: "写出 application/json; charset=utf-8 格式响应。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHttpRespWriteJson",
        args: [edk::edk_arg!("JSON文本", SDT_TEXT, ArgState::NONE, "JSON 字符串")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(r) = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpResponseInner>(s) })
        else {
            write_bool(ret, false);
            return;
        };
        r.write_json_bytes(read_text_bytes(args, 1).to_vec());
        write_bool(ret, true);
    }
}

pub mod write_ok_cmd {
    use edk::abi::*;
    use crate::runtime::{clone_arc_slot, json_escape, read_text, write_bool, HttpResponseInner};

    edk::edk_raw_cmd! {
        name: "写出成功",
        eg: "WriteOk",
        explain: "按统一 JSON 反馈模板写出成功响应：{code:0, msg:\"ok\", data:...}。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHttpRespWriteOk",
        args: [
            edk::edk_arg!("数据文本", SDT_TEXT, ArgState::OPTIONAL, "原始 JSON 片段或普通文本"),
            edk::edk_arg!("消息", SDT_TEXT, ArgState::OPTIONAL, "提示消息，默认 ok"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(r) = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpResponseInner>(s) })
        else {
            write_bool(ret, false);
            return;
        };
        let data = read_text(args, 1);
        let msg = {
            let m = read_text(args, 2);
            if m.is_empty() { "ok".to_string() } else { m }
        };
        let (ck, mk, dk) = {
            let st = r.state.lock().unwrap_or_else(|e| e.into_inner());
            (st.code_key.clone(), st.msg_key.clone(), st.data_key.clone())
        };
        let trimmed = data.trim();
        let data_json = if trimmed.is_empty() {
            "null".to_string()
        } else if trimmed.starts_with('{')
            || trimmed.starts_with('[')
            || trimmed == "true"
            || trimmed == "false"
            || trimmed == "null"
            || trimmed.parse::<f64>().is_ok()
        {
            trimmed.to_string()
        } else {
            json_escape(&data)
        };
        let body = format!(
            "{{{}:0,{}:{},{}:{}}}",
            json_escape(&ck),
            json_escape(&mk),
            json_escape(&msg),
            json_escape(&dk),
            data_json
        );
        r.write_json(&body);
        write_bool(ret, true);
    }
}

pub mod write_err_cmd {
    use edk::abi::*;
    use crate::runtime::{clone_arc_slot, json_escape, read_i32, read_text, write_bool, HttpResponseInner};

    edk::edk_raw_cmd! {
        name: "写出失败",
        eg: "WriteError",
        explain: "按统一 JSON 反馈模板写出失败响应。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHttpRespWriteError",
        args: [
            edk::edk_arg!("消息", SDT_TEXT, ArgState::NONE, "错误提示消息"),
            edk::edk_arg!("错误码", SDT_INT, ArgState::OPTIONAL, "业务错误码，默认 400"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(r) = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpResponseInner>(s) })
        else {
            write_bool(ret, false);
            return;
        };
        let msg = read_text(args, 1);
        let code = read_i32(args, 2, 400);
        let (ck, mk, dk) = {
            let st = r.state.lock().unwrap_or_else(|e| e.into_inner());
            (st.code_key.clone(), st.msg_key.clone(), st.data_key.clone())
        };
        let body = format!(
            "{{{}:{},{}:{},{}:null}}",
            json_escape(&ck),
            code,
            json_escape(&mk),
            json_escape(&msg),
            json_escape(&dk)
        );
        r.write_json(&body);
        write_bool(ret, true);
    }
}

pub mod redirect_cmd {
    use edk::abi::*;
    use crate::runtime::{clone_arc_slot, read_i32, read_text, write_bool, HttpResponseInner};

    edk::edk_raw_cmd! {
        name: "重定向",
        eg: "Redirect",
        explain: "返回 HTTP 重定向响应（默认 302）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHttpRespRedirect",
        args: [
            edk::edk_arg!("目标地址", SDT_TEXT, ArgState::NONE, "重定向目标 URL"),
            edk::edk_arg!("状态码", SDT_INT, ArgState::OPTIONAL, "301 / 302 / 307 / 308，默认 302"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(r) = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpResponseInner>(s) })
        else {
            write_bool(ret, false);
            return;
        };
        let target = read_text(args, 1);
        let code = read_i32(args, 2, 302).clamp(300, 399) as u16;
        {
            let mut st = r.state.lock().unwrap_or_else(|e| e.into_inner());
            st.status = code;
        }
        r.set_header("Location", &target);
        r.write_text("", "text/plain; charset=utf-8");
        write_bool(ret, true);
    }
}


// ============================================================================
// v2.0 Extended HTTPResponse Methods (Slots 95..=103)
// ============================================================================

pub mod write_file_cmd {
    use edk::abi::*;
    use crate::runtime::{clone_arc_slot, read_text, write_bool, HttpResponseInner};

    edk::edk_raw_cmd! {
        name: "写出文件",
        eg: "WriteFile",
        explain: "将本地文件作为响应输出（自动识别 MIME、支持 ETag 304 与 Range 206 断点续传，可选强制下载文件名）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHttpRespWriteFile",
        args: [
            edk::edk_arg!("文件路径", SDT_TEXT, ArgState::NONE, "本地文件路径"),
            edk::edk_arg!("下载文件名", SDT_TEXT, ArgState::OPTIONAL, "非空时自动添加 Content-Disposition: attachment"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpResponseInner>(s) })
            .map(|r| r.write_file(&read_text(args, 1), &read_text(args, 2)))
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod set_content_type_by_ext {
    use edk::abi::*;
    use crate::runtime::{clone_arc_slot, read_text, write_bool, HttpResponseInner};

    edk::edk_raw_cmd! {
        name: "置文档类型按后缀",
        eg: "SetContentTypeByExt",
        explain: "根据文件扩展名或文件名自动设置标准 Content-Type 响应头（如 .png、.html、.wasm）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHttpRespSetContentTypeByExt",
        args: [edk::edk_arg!("后缀或文件名", SDT_TEXT, ArgState::NONE, "如 html、.json 或 demo.png")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(r) = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpResponseInner>(s) })
        else {
            write_bool(ret, false);
            return;
        };
        let raw = read_text(args, 1);
        let mime = if raw.contains('.') {
            mime_guess::from_path(&raw).first_or_octet_stream()
        } else {
            mime_guess::from_ext(&raw).first_or_octet_stream()
        };
        let ess = mime.essence_str();
        let ct = if ess.starts_with("text/") || ess == "application/json" || ess == "application/javascript" {
            format!("{ess}; charset=utf-8")
        } else {
            ess.to_string()
        };
        r.set_header("Content-Type", &ct);
        write_bool(ret, true);
    }
}

pub mod get_status {
    use edk::abi::*;
    use crate::runtime::{clone_arc_slot, write_i32, HttpResponseInner};

    edk::edk_raw_cmd! {
        name: "取状态码",
        eg: "GetStatus",
        explain: "返回当前响应已设置的 HTTP 状态码。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_INT,
        symbol: "internet_fnHttpRespGetStatus",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let code = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpResponseInner>(s) })
            .map(|r| r.state.lock().unwrap_or_else(|e| e.into_inner()).status as i32)
            .unwrap_or(200);
        write_i32(ret, code);
    }
}

pub mod clear_cmd {
    use edk::abi::*;
    use crate::runtime::{clone_arc_slot, write_bool, HttpResponseInner};

    edk::edk_raw_cmd! {
        name: "清空",
        eg: "Clear",
        explain: "清空已设置的响应头与响应正文并重置状态码为 200。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHttpRespClear",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(r) = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpResponseInner>(s) })
        else {
            write_bool(ret, false);
            return;
        };
        r.clear();
        write_bool(ret, true);
    }
}

pub mod write_html_cmd {
    use edk::abi::*;
    use crate::runtime::{clone_arc_slot, read_text_bytes, write_bool, HttpResponseInner};

    edk::edk_raw_cmd! {
        name: "写出HTML",
        eg: "WriteHtml",
        explain: "以 text/html; charset=utf-8 写出 HTML 网页响应。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHttpRespWriteHtml",
        args: [edk::edk_arg!("HTML内容", SDT_TEXT, ArgState::NONE, "HTML 文本")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(r) = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpResponseInner>(s) })
        else {
            write_bool(ret, false);
            return;
        };
        r.write_html_bytes(read_text_bytes(args, 1));
        write_bool(ret, true);
    }
}

pub mod write_json_val_cmd {
    use edk::abi::*;
    use crate::runtime::{clone_arc_slot, read_json_bytes, write_bool, HttpResponseInner};

    edk::edk_raw_cmd! {
        name: "写出JSON对象",
        eg: "WriteJsonValue",
        explain: "直接写出核心库原生 JSON 对象（或 JSON 文本）作为 application/json 响应。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHttpRespWriteJsonVal",
        args: [edk::edk_arg!("JSON数据", SDT_ALL, ArgState::RECEIVE_ALL_TYPE, "原生 JSON 对象或 JSON 文本")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(r) = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpResponseInner>(s) })
        else {
            write_bool(ret, false);
            return;
        };
        let bytes = read_json_bytes(args, 1);
        if bytes.is_empty() {
            r.write_json_bytes(b"null".to_vec());
        } else {
            r.write_json_bytes(bytes);
        }
        write_bool(ret, true);
    }
}

pub mod start_sse {
    use edk::abi::*;
    use crate::runtime::{clone_arc_slot, write_bool, HttpResponseInner};

    edk::edk_raw_cmd! {
        name: "开始SSE",
        eg: "StartSse",
        explain: "切换当前响应为实时 Server-Sent Events 流（text/event-stream），适用于大模型流式输出与实时推送。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHttpRespStartSse",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpResponseInner>(s) })
            .map(|r| r.start_sse())
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod send_sse_event {
    use edk::abi::*;
    use crate::runtime::{clone_arc_slot, read_text, write_bool, HttpResponseInner};

    edk::edk_raw_cmd! {
        name: "发送SSE事件",
        eg: "SendSseEvent",
        explain: "向已开启的 SSE 流立即推送一条实时事件帧（支持多行数据、自定义 event 与 id）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHttpRespSendSseEvent",
        args: [
            edk::edk_arg!("数据", SDT_TEXT, ArgState::NONE, "事件数据内容"),
            edk::edk_arg!("事件名", SDT_TEXT, ArgState::OPTIONAL, "可选 event 字段名称"),
            edk::edk_arg!("事件ID", SDT_TEXT, ArgState::OPTIONAL, "可选 id 字段"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpResponseInner>(s) })
            .map(|r| r.send_sse_event(&read_text(args, 1), &read_text(args, 2), &read_text(args, 3)))
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod end_sse {
    use edk::abi::*;
    use crate::runtime::{clone_arc_slot, write_bool, HttpResponseInner};

    edk::edk_raw_cmd! {
        name: "结束SSE",
        eg: "EndSse",
        explain: "主动关闭当前 SSE 流式响应通道。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHttpRespEndSse",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .and_then(|s| unsafe { clone_arc_slot::<HttpResponseInner>(s) })
            .map(|r| r.end_sse())
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}
