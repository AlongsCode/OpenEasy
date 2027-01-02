//! 异步协程任务等待桥与服务端统一声明式方法/中间件/事件分派入口。

use core::ffi::{c_void, CStr};
use std::sync::atomic::Ordering;
use std::sync::Arc;

use edk::abi::*;
use serde_json::{json, Value};

use super::context::{insert_rpc_ctx, remove_rpc_ctx, RpcCtxGuard, RpcCtxInner};
use super::mdata::free_owned_mdata;
use super::registry::{
    has_any_declarative_methods, has_middlewares, lookup_rpc_method, matching_events,
    matching_middlewares, PfnAutoRpcThunk,
};

enum AsyncTaskOutcome {
    Ok(MDataInf),
    Err(i32, String, String),
}

fn consume_completed_task_sync(avt: &edk::abi::AsyncVTable, tid: i64) -> AsyncTaskOutcome {
    let mut err_info = ErrorInfoData::zeroed();
    let has_err = unsafe { (avt.take_error)(tid, &mut err_info) };
    if has_err != 0 {
        let code = { err_info.code };
        let msg = unsafe {
            if err_info.msg.is_null() {
                String::new()
            } else {
                let s = CStr::from_ptr(err_info.msg).to_string_lossy().into_owned();
                edk::host::free(err_info.msg as *mut c_void);
                s
            }
        };
        let src = unsafe {
            if err_info.source.is_null() {
                String::new()
            } else {
                let s = CStr::from_ptr(err_info.source)
                    .to_string_lossy()
                    .into_owned();
                edk::host::free(err_info.source as *mut c_void);
                s
            }
        };
        let trace_raw = unsafe {
            if err_info.trace.is_null() {
                String::new()
            } else {
                let s = CStr::from_ptr(err_info.trace)
                    .to_string_lossy()
                    .into_owned();
                edk::host::free(err_info.trace as *mut c_void);
                s
            }
        };
        let trace = if trace_raw.is_empty() { src } else { trace_raw };
        unsafe {
            (avt.release_task)(tid);
        }
        return AsyncTaskOutcome::Err(code, msg, trace);
    }

    let mut out_val = MDataInf::zeroed();
    unsafe {
        (avt.take_result)(tid, &mut out_val);
        (avt.release_task)(tid);
    }
    AsyncTaskOutcome::Ok(out_val)
}

async fn await_krnln_task(tid: i64) -> AsyncTaskOutcome {
    if tid <= 0 {
        return AsyncTaskOutcome::Ok(MDataInf::zeroed());
    }
    let Some(avt) = (unsafe { edk::host::async_vtable().as_ref() }) else {
        return AsyncTaskOutcome::Ok(MDataInf::zeroed());
    };
    if unsafe { (avt.is_done)(tid) == 0 } {
        let (tx, rx) = tokio::sync::oneshot::channel::<()>();
        let tx_box = Box::into_raw(Box::new(tx)) as *mut c_void;
        unsafe extern "C" fn on_done(_tid: i64, ctx: *mut c_void) {
            let _ = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
                if !ctx.is_null() {
                    let tx =
                        unsafe { Box::from_raw(ctx as *mut tokio::sync::oneshot::Sender<()>) };
                    let _ = tx.send(());
                }
            }));
        }
        let already_done = unsafe { (avt.on_complete)(tid, on_done, tx_box) };
        if already_done != 0 {
            unsafe { drop(Box::from_raw(tx_box as *mut tokio::sync::oneshot::Sender<()>)) };
        } else {
            let _ = rx.await;
        }
    }

    consume_completed_task_sync(avt, tid)
}

async fn run_thunk(
    thunk: PfnAutoRpcThunk,
    is_async: bool,
    ctx_id: i64,
) -> Option<AsyncTaskOutcome> {
    if is_async {
        let tid = match std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| unsafe {
            thunk(ctx_id)
        })) {
            Ok(t) => t,
            Err(_) => {
                return Some(AsyncTaskOutcome::Err(
                    500,
                    "RPC方法内部发生异常".to_string(),
                    String::new(),
                ));
            }
        };
        if tid > 0 {
            Some(await_krnln_task(tid).await)
        } else {
            None
        }
    } else {
        let res = tokio::task::spawn_blocking(move || {
            std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| unsafe {
                let _ = thunk(ctx_id);
            }))
        })
        .await;
        match res {
            Ok(Ok(())) => None,
            Ok(Err(_)) | Err(_) => Some(AsyncTaskOutcome::Err(
                500,
                "RPC方法内部发生异常".to_string(),
                String::new(),
            )),
        }
    }
}

/// 同步快路径结果：允许服务端读循环对无中间件的 `@异步` `@eRPC方法` 零 spawn 就地完成。
pub enum FastRpcDispatch {
    /// 非快路径（含中间件、同步方法、非 JSON-RPC、或未命中需走常规异步分支）。
    Fallback,
    /// 已就地执行完毕并产出响应字节。
    Done(Vec<u8>),
    /// `@异步` 方法已启动但尚未完成（挂起在 I/O），需由异步任务等待 `tid` 完成后写出。
    Pending {
        tid: i64,
        ctx: Arc<RpcCtxInner>,
        ctx_id: i64,
    },
}

fn finalize_rpc_outcome(ctx: &RpcCtxInner, outcome: Option<AsyncTaskOutcome>) -> Vec<u8> {
    match outcome {
        Some(AsyncTaskOutcome::Err(code, msg, trace)) => {
            ctx.write_error_with_trace(code, &msg, &trace, false);
        }
        Some(AsyncTaskOutcome::Ok(val)) => {
            if !ctx.written.load(Ordering::Acquire) {
                ctx.write_return_mdata(&val as *const MDataInf, false);
            }
            unsafe { free_owned_mdata(&val) };
        }
        None => {}
    }
    if !ctx.written.load(Ordering::Acquire) {
        ctx.write_ok_value(Value::Null);
    }
    ctx.take_response_bytes().unwrap_or_default()
}

/// 尝试在服务端读循环内联分派无中间件的 `@异步` `@eRPC方法`（零 `tokio::spawn`）。
pub fn try_dispatch_rpc_fast(
    client_handle: i32,
    peer_ip: &str,
    proto_ver: i32,
    msg_id: &str,
    payload: &[u8],
) -> FastRpcDispatch {
    if has_middlewares() || !has_any_declarative_methods() {
        return FastRpcDispatch::Fallback;
    }
    let trimmed = payload
        .iter()
        .position(|b| !b.is_ascii_whitespace())
        .map(|i| &payload[i..])
        .unwrap_or(&[]);
    if !trimmed.starts_with(b"{") {
        return FastRpcDispatch::Fallback;
    }
    let Ok(Value::Object(mut obj)) = serde_json::from_slice::<Value>(trimmed) else {
        return FastRpcDispatch::Fallback;
    };
    let method_name = match obj.get("method").and_then(|v| v.as_str()) {
        Some(m) if !m.trim().is_empty() => m.trim().to_string(),
        _ => return FastRpcDispatch::Fallback,
    };
    let Some(entry) = lookup_rpc_method(&method_name) else {
        return FastRpcDispatch::Fallback;
    };
    if !entry.is_async {
        return FastRpcDispatch::Fallback;
    }
    let params_json = obj
        .remove("params")
        .unwrap_or_else(|| Value::Object(Default::default()));
    let ctx = Arc::new(RpcCtxInner::new(
        client_handle,
        peer_ip.to_string(),
        proto_ver,
        method_name,
        2,
        format!("{client_handle}:{msg_id}"),
        payload.to_vec(),
        params_json,
    ));
    let ctx_id = insert_rpc_ctx(Arc::clone(&ctx));
    let tid = match std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| unsafe {
        (entry.thunk)(ctx_id)
    })) {
        Ok(t) => t,
        Err(_) => {
            remove_rpc_ctx(ctx_id);
            ctx.write_error(500, "RPC方法内部发生异常", false);
            return FastRpcDispatch::Done(ctx.take_response_bytes().unwrap_or_default());
        }
    };
    if tid <= 0 {
        remove_rpc_ctx(ctx_id);
        return FastRpcDispatch::Done(finalize_rpc_outcome(&ctx, None));
    }
    if let Some(avt) = unsafe { edk::host::async_vtable().as_ref() } {
        if unsafe { (avt.is_done)(tid) != 0 } {
            let outcome = consume_completed_task_sync(avt, tid);
            remove_rpc_ctx(ctx_id);
            return FastRpcDispatch::Done(finalize_rpc_outcome(&ctx, Some(outcome)));
        }
    }
    FastRpcDispatch::Pending { tid, ctx, ctx_id }
}

pub async fn finish_pending_rpc_fast(tid: i64, ctx: Arc<RpcCtxInner>, ctx_id: i64) -> Vec<u8> {
    let _guard = RpcCtxGuard(ctx_id);
    let outcome = await_krnln_task(tid).await;
    finalize_rpc_outcome(&ctx, Some(outcome))
}

/// 尝试将收到的请求载荷作为 JSON-RPC 信封分派给声明式 `@eRPC方法`。
/// 返回 `Some(reply_bytes)` 表示已由声明式 eRPC 处理完毕（无论成功或返回错误帧）；
/// 返回 `None` 表示非声明式 eRPC 载荷，应交回传统回调或 `@eRPC事件 消息`。
pub async fn try_dispatch_rpc_method(
    client_handle: i32,
    peer_ip: String,
    proto_ver: i32,
    req_code: String,
    payload: &[u8],
    has_legacy_cb: bool,
) -> Option<Vec<u8>> {
    if !has_any_declarative_methods() {
        return None;
    }
    // 快速预检：必须是 JSON 对象且包含字符串字段 "method"
    let trimmed = payload
        .iter()
        .position(|b| !b.is_ascii_whitespace())
        .map(|i| &payload[i..])
        .unwrap_or(&[]);
    if !trimmed.starts_with(b"{") {
        return None;
    }
    let Ok(Value::Object(mut obj)) = serde_json::from_slice::<Value>(trimmed) else {
        return None;
    };
    let method_name = match obj.get("method").and_then(|v| v.as_str()) {
        Some(m) if !m.trim().is_empty() => m.trim().to_string(),
        _ => return None,
    };

    let Some(entry) = lookup_rpc_method(&method_name) else {
        if has_legacy_cb {
            return None;
        }
        let body = serde_json::to_vec(&json!({
            "ok": false,
            "code": 404,
            "error": format!("未找到RPC方法: {}", method_name),
            "trace": format!("RPC[{}]", method_name)
        }))
        .unwrap_or_default();
        return Some(body);
    };

    let params_json = obj
        .remove("params")
        .unwrap_or_else(|| Value::Object(Default::default()));

    let ctx = Arc::new(RpcCtxInner::new(
        client_handle,
        peer_ip,
        proto_ver,
        method_name.clone(),
        2,
        req_code,
        payload.to_vec(),
        params_json,
    ));
    let ctx_id = insert_rpc_ctx(Arc::clone(&ctx));
    let _guard = RpcCtxGuard(ctx_id);

    // 1. 顺序执行匹配的 @eRPC中间件
    let mws = matching_middlewares(&method_name);
    for mw in mws {
        match run_thunk(mw.thunk, mw.is_async, ctx_id).await {
            Some(AsyncTaskOutcome::Err(code, msg, trace)) => {
                ctx.write_error_with_trace(code, &msg, &trace, true);
                break;
            }
            Some(AsyncTaskOutcome::Ok(val)) => {
                let base = val.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
                if base == SDT_BOOL && unsafe { val.value.bool_val } == 0 {
                    ctx.aborted.store(true, Ordering::Release);
                }
                unsafe { free_owned_mdata(&val) };
                if ctx.aborted.load(Ordering::Acquire) {
                    break;
                }
            }
            None => {
                if ctx.aborted.load(Ordering::Acquire) {
                    break;
                }
            }
        }
    }

    if ctx.aborted.load(Ordering::Acquire) {
        if !ctx.written.load(Ordering::Acquire) {
            ctx.write_error(403, "中间件拒绝访问", true);
        }
        return Some(ctx.take_response_bytes().unwrap_or_default());
    }

    // 2. 执行 @eRPC方法 本体
    match run_thunk(entry.thunk, entry.is_async, ctx_id).await {
        Some(AsyncTaskOutcome::Err(code, msg, trace)) => {
            ctx.write_error_with_trace(code, &msg, &trace, false);
        }
        Some(AsyncTaskOutcome::Ok(val)) => {
            if !ctx.written.load(Ordering::Acquire) {
                ctx.write_return_mdata(&val as *const MDataInf, false);
            }
            unsafe { free_owned_mdata(&val) };
        }
        None => {}
    }

    if !ctx.written.load(Ordering::Acquire) {
        ctx.write_ok_value(Value::Null);
    }
    Some(ctx.take_response_bytes().unwrap_or_default())
}

/// 分派声明式 `@eRPC事件`（0=上线, 1=断开, 2=原始消息）。
/// 对 `event_kind == 2`，若事件子程序有返回值，则返回需要回写给客户端的原始字节。
pub async fn dispatch_rpc_events(
    event_kind: i32,
    client_handle: i32,
    peer_ip: String,
    proto_ver: i32,
    req_code: String,
    payload: Vec<u8>,
) -> Option<Vec<u8>> {
    let evs = matching_events(event_kind);
    if evs.is_empty() {
        return None;
    }
    let ctx = Arc::new(RpcCtxInner::new(
        client_handle,
        peer_ip,
        proto_ver,
        String::new(),
        event_kind,
        req_code,
        payload,
        Value::Object(Default::default()),
    ));
    let ctx_id = insert_rpc_ctx(Arc::clone(&ctx));
    let _guard = RpcCtxGuard(ctx_id);

    for ev in evs {
        match run_thunk(ev.thunk, ev.is_async, ctx_id).await {
            Some(AsyncTaskOutcome::Err(code, msg, trace)) => {
                if event_kind == 2 && !ctx.written.load(Ordering::Acquire) {
                    ctx.write_error_with_trace(code, &msg, &trace, false);
                }
            }
            Some(AsyncTaskOutcome::Ok(val)) => {
                if event_kind == 2 && !ctx.written.load(Ordering::Acquire) {
                    ctx.write_return_mdata(&val as *const MDataInf, true);
                }
                unsafe { free_owned_mdata(&val) };
            }
            None => {}
        }
    }

    if event_kind == 2 {
        ctx.take_response_bytes()
    } else {
        None
    }
}
