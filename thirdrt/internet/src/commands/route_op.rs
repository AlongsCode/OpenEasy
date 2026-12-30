//! 槽位 92「_路由运行」 (InternetRouteRuntimeOp, HIDDEN — 编译器自动路由注册与参数绑定桥接槽位)。
//!
//! 统一通过单条隐藏命令同时支持动态 `.fne` 与静态 `_static.lib` / `libenet_static.a`：
//! args[0] = op (SDT_INT):
//!   1 = register_auto_route(method: text, pattern: text, thunk_ptr: ptr, is_async: i32, tags: text) -> i32 (total count)
//!   2 = ctx_get_param(ctx_id: i64, source_kind: i32, name: text) -> text
//!       source_kind: 1=路径参数, 2=查询参数, 3=请求头, 4=Cookie, 5=正文文本, 6=自动(路径->查询->表单), 7=请求方法, 8=请求路径
//!   3 = ctx_get_body_bytes(ctx_id: i64) -> bin
//!   4 = ctx_get_req_handle(ctx_id: i64) -> int_ptr (retained Arc<HttpRequestInner> raw pointer)
//!   5 = ctx_get_resp_handle(ctx_id: i64) -> int_ptr (retained Arc<HttpResponseInner> raw pointer)
//!   6 = ctx_write_return(ctx_id: i64, val: MDataInf) -> i32 (1=ok)

use std::sync::Arc;
use edk::abi::*;

use crate::runtime::{
    get_http_ctx, read_i32, read_i64, read_ptr_usize, read_text, register_auto_middleware,
    register_auto_route, write_bin, write_i32, write_intptr, write_text, PfnAutoRouteThunk,
};

edk::edk_raw_cmd! {
    name: "_路由运行",
    eg: "InternetRouteRuntimeOp",
    explain: "内部命令：供 easycl 编译器生成的属性路由注册与参数绑定 Thunk 调用。",
    category: 2,
    state: CommandState(CommandState::HIDDEN.raw() | CommandState::ALLOW_APPEND_NEW_ARG.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_ALL,
    symbol: "internet_fnRouteOp",
    args: [
        edk::edk_arg!("操作码", SDT_INT, ArgState::NONE, "内部操作码 1..6"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let op = read_i32(args, 0, 0);
    match op {
        1 => {
            let method = read_text(args, 1);
            let pattern = read_text(args, 2);
            let thunk_addr = read_ptr_usize(args, 3);
            let is_async = read_i32(args, 4, 0) != 0;
            let tags = read_text(args, 5);
            if thunk_addr == 0 {
                write_i32(ret, 0);
                return;
            }
            let thunk: PfnAutoRouteThunk = unsafe { core::mem::transmute(thunk_addr) };
            let total = register_auto_route(&method, &pattern, thunk, is_async, &tags);
            write_i32(ret, total as i32);
        }
        2 => {
            let ctx_id = read_i64(args, 1, 0);
            let source_kind = read_i32(args, 2, 6);
            let name = read_text(args, 3);
            let val = get_http_ctx(ctx_id)
                .map(|(req, _)| match source_kind {
                    1 => req.path_params.get(&name).cloned().unwrap_or_default(),
                    2 => req.query_params.get(&name).cloned().unwrap_or_default(),
                    3 => req.get_header(&name),
                    4 => req.get_cookie(&name).unwrap_or_default(),
                    5 => String::from_utf8_lossy(&req.body).into_owned(),
                    6 => req.get_param_auto(&name).unwrap_or_default(),
                    7 => req.method_str().to_string(),
                    8 => req.path().to_string(),
                    _ => String::new(),
                })
                .unwrap_or_default();
            write_text(ret, &val);
        }
        3 => {
            let ctx_id = read_i64(args, 1, 0);
            let bytes = get_http_ctx(ctx_id)
                .map(|(req, _)| req.body.clone())
                .unwrap_or_default();
            write_bin(ret, &bytes);
        }
        4 => {
            let ctx_id = read_i64(args, 1, 0);
            let ptr = get_http_ctx(ctx_id)
                .map(|(req, _)| Arc::into_raw(req) as isize)
                .unwrap_or(0);
            write_intptr(ret, ptr);
        }
        5 => {
            let ctx_id = read_i64(args, 1, 0);
            let ptr = get_http_ctx(ctx_id)
                .map(|(_, resp)| Arc::into_raw(resp) as isize)
                .unwrap_or(0);
            write_intptr(ret, ptr);
        }
        6 => {
            let ctx_id = read_i64(args, 1, 0);
            if let Some((_, resp)) = get_http_ctx(ctx_id) {
                if let Some(val) = args.get(2) {
                    resp.write_return_mdata_if_unwritten(val as *const MDataInf);
                }
                write_i32(ret, 1);
            } else {
                write_i32(ret, 0);
            }
        }
        7 => {
            // register_auto_middleware(prefix: text, thunk_ptr: ptr, is_async: i32, tags: text) -> i32
            let prefix = read_text(args, 1);
            let thunk_addr = read_ptr_usize(args, 2);
            let is_async = read_i32(args, 3, 0) != 0;
            let tags = read_text(args, 4);
            if thunk_addr == 0 {
                write_i32(ret, 0);
                return;
            }
            let thunk: PfnAutoRouteThunk = unsafe { core::mem::transmute(thunk_addr) };
            let total = register_auto_middleware(&prefix, thunk, is_async, &tags);
            write_i32(ret, total as i32);
        }
        8 => {
            // ctx_abort_middleware(ctx_id: i64) -> i32
            let ctx_id = read_i64(args, 1, 0);
            if let Some((_, resp)) = get_http_ctx(ctx_id) {
                resp.mark_aborted();
                write_i32(ret, 1);
            } else {
                write_i32(ret, 0);
            }
        }
        9 => {
            // ctx_write_error(ctx_id: i64, code: i32, msg: text, abort_mw: i32) -> i32
            let ctx_id = read_i64(args, 1, 0);
            let code = read_i32(args, 2, -1);
            let msg = read_text(args, 3);
            let abort_mw = read_i32(args, 4, 0) != 0;
            if let Some((_, resp)) = get_http_ctx(ctx_id) {
                let status = if (400..=599).contains(&code) {
                    code as u16
                } else {
                    500u16
                };
                let body = serde_json::json!({
                    "code": code,
                    "error": msg,
                })
                .to_string();
                resp.set_status(status);
                resp.write_json(&body);
                if abort_mw {
                    resp.mark_aborted();
                }
                write_i32(ret, 1);
            } else {
                write_i32(ret, 0);
            }
        }
        _ => {
            write_i32(ret, 0);
        }
    }
}
