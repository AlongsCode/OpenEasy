//! 槽位 51「_RPC运行」 (ExmlrpcRuntimeOp, HIDDEN — easycl 编译器声明式 RPC 桥接槽位)。
//!
//! args[0] = op (SDT_INT):
//!   1 = register_rpc_method(method: text, thunk_ptr: ptr, is_async: i32) -> i32
//!   2 = register_rpc_middleware(prefix: text, thunk_ptr: ptr, is_async: i32) -> i32
//!   3 = register_rpc_event(event_kind: i32, thunk_ptr: ptr, is_async: i32) -> i32
//!   4 = ctx_get_param_text(ctx_id: i64, name: text) -> text
//!   5 = ctx_get_param_json_text(ctx_id: i64, name: text) -> text
//!   6 = ctx_get_raw_bin(ctx_id: i64) -> bin
//!   7 = ctx_get_ctx_handle(ctx_id: i64) -> int_ptr (retained Arc<RpcCtxInner>)
//!   8 = ctx_write_return(ctx_id: i64, val: MDataInf, raw_mode: i32) -> i32
//!   9 = ctx_abort_middleware(ctx_id: i64) -> i32
//!  10 = ctx_write_error(ctx_id: i64, code: i32, msg: text, is_mw: i32 [, trace: text]) -> i32
//!  11 = ctx_write_json_text_return(ctx_id: i64, json_text: text) -> i32

use std::sync::Arc;
use edk::abi::*;

use crate::rpc_dispatch::{
    get_rpc_ctx, register_rpc_event, register_rpc_method, register_rpc_middleware, PfnAutoRpcThunk,
};
use crate::runtime::{
    arg_i32, arg_i64, arg_ptr_usize, arg_text_lossy, write_bin_bytes, write_i32, write_intptr,
    write_text_str,
};

edk::edk_raw_cmd! {
    name: "_RPC运行",
    eg: "ExmlrpcRuntimeOp",
    explain: "内部命令：供 easycl 编译器生成的声明式 @eRPC方法 / @eRPC中间件 / @eRPC事件 注册与参数绑定 Thunk 调用。",
    category: 1,
    state: CommandState(
        CommandState::HIDDEN.raw()
            | CommandState::ALLOW_APPEND_NEW_ARG.raw()
            | CommandState::OS_WIN.raw()
            | CommandState::OS_LINUX.raw()
    ),
    ret: SDT_ALL,
    symbol: "exmlrpc_fnRpcOp",
    args: [
        edk::edk_arg!("操作码", SDT_INT, ArgState::NONE, "内部操作码 1..11"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let op = arg_i32(args, 0, 0);
    match op {
        1 => {
            let method = arg_text_lossy(args, 1);
            let thunk_addr = arg_ptr_usize(args, 2);
            let is_async = arg_i32(args, 3, 0) != 0;
            if thunk_addr == 0 {
                write_i32(ret, 0);
                return;
            }
            let thunk: PfnAutoRpcThunk = unsafe { core::mem::transmute(thunk_addr) };
            write_i32(ret, register_rpc_method(&method, thunk, is_async) as i32);
        }
        2 => {
            let prefix = arg_text_lossy(args, 1);
            let thunk_addr = arg_ptr_usize(args, 2);
            let is_async = arg_i32(args, 3, 0) != 0;
            if thunk_addr == 0 {
                write_i32(ret, 0);
                return;
            }
            let thunk: PfnAutoRpcThunk = unsafe { core::mem::transmute(thunk_addr) };
            write_i32(ret, register_rpc_middleware(&prefix, thunk, is_async) as i32);
        }
        3 => {
            let event_kind = arg_i32(args, 1, 2);
            let thunk_addr = arg_ptr_usize(args, 2);
            let is_async = arg_i32(args, 3, 0) != 0;
            if thunk_addr == 0 {
                write_i32(ret, 0);
                return;
            }
            let thunk: PfnAutoRpcThunk = unsafe { core::mem::transmute(thunk_addr) };
            write_i32(ret, register_rpc_event(event_kind, thunk, is_async) as i32);
        }
        4 => {
            let ctx_id = arg_i64(args, 1, 0);
            let name = arg_text_lossy(args, 2);
            let val = get_rpc_ctx(ctx_id)
                .map(|c| c.get_param_text(&name))
                .unwrap_or_default();
            write_text_str(ret, &val);
        }
        5 => {
            let ctx_id = arg_i64(args, 1, 0);
            let name = arg_text_lossy(args, 2);
            let val = get_rpc_ctx(ctx_id)
                .map(|c| c.get_param_json_text(&name))
                .unwrap_or_else(|| "{}".to_string());
            write_text_str(ret, &val);
        }
        6 => {
            let ctx_id = arg_i64(args, 1, 0);
            let bytes = get_rpc_ctx(ctx_id)
                .map(|c| c.raw_payload.clone())
                .unwrap_or_default();
            write_bin_bytes(ret, &bytes);
        }
        7 => {
            let ctx_id = arg_i64(args, 1, 0);
            let ptr = get_rpc_ctx(ctx_id)
                .map(|c| Arc::into_raw(c) as isize)
                .unwrap_or(0);
            write_intptr(ret, ptr);
        }
        8 => {
            let ctx_id = arg_i64(args, 1, 0);
            let raw_mode = arg_i32(args, 3, 0) != 0;
            if let Some(c) = get_rpc_ctx(ctx_id) {
                if let Some(val) = args.get(2) {
                    c.write_return_mdata(val as *const MDataInf, raw_mode);
                }
                write_i32(ret, 1);
            } else {
                write_i32(ret, 0);
            }
        }
        9 => {
            let ctx_id = arg_i64(args, 1, 0);
            if let Some(c) = get_rpc_ctx(ctx_id) {
                c.aborted.store(true, std::sync::atomic::Ordering::Release);
                write_i32(ret, 1);
            } else {
                write_i32(ret, 0);
            }
        }
        10 => {
            let ctx_id = arg_i64(args, 1, 0);
            let code = arg_i32(args, 2, 500);
            let msg = arg_text_lossy(args, 3);
            let is_mw = arg_i32(args, 4, 0) != 0;
            let trace = arg_text_lossy(args, 5);
            if let Some(c) = get_rpc_ctx(ctx_id) {
                c.write_error_with_trace(code, &msg, &trace, is_mw);
                write_i32(ret, 1);
            } else {
                write_i32(ret, 0);
            }
        }
        11 => {
            let ctx_id = arg_i64(args, 1, 0);
            let json_text = arg_text_lossy(args, 2);
            if let Some(c) = get_rpc_ctx(ctx_id) {
                c.write_ok_json_raw(&json_text);
                write_i32(ret, 1);
            } else {
                write_i32(ret, 0);
            }
        }
        _ => write_i32(ret, 0),
    }
}
