//! 全局 gRPC 自动路由表（`@gRPC服务` + `@gRPC方法` via `AttrHookRegRef`）与自动处理器调用桥接。

use core::ffi::{c_char, c_void, CStr};
use core::mem::size_of;
use std::collections::{BTreeMap, HashMap};
use std::sync::{Arc, OnceLock, RwLock};

use edk::abi::{
    DataType, ErrorInfoData, MDataInf, PfnAttrHookInvoke, ReflectStructDesc, DT_IS_ARY, DT_IS_VAR,
    JSON_DATA_TYPE, SDT_BIN, SDT_BOOL, SDT_BYTE, SDT_DATE_TIME, SDT_DOUBLE, SDT_FLOAT, SDT_INT,
    SDT_INT64, SDT_INT_PTR, SDT_NULL, SDT_SHORT, SDT_TEXT, SDT_UINT16, SDT_UINT32, SDT_UINT64,
};
use edk::reflect::{AttrHookRegRef, StructDescRef};
use tokio::sync::oneshot;

use super::pb_decode::{alloc_and_decode_pb_struct, release_pb_struct_ptr};
use super::pb_encode::encode_pb_struct_ptr;
use super::wire::{
    alloc_json_box_from_bytes, free_json_box, map_error_code_to_grpc_status, metadata_map_to_json,
    stringify_json_box, GRPC_INTERNAL, GRPC_INVALID_ARGUMENT,
};

#[derive(Clone, Copy)]
struct SendStructDescPtr(*const ReflectStructDesc);
unsafe impl Send for SendStructDescPtr {}
unsafe impl Sync for SendStructDescPtr {}

impl SendStructDescPtr {
    #[inline]
    unsafe fn as_ref<'a>(self) -> Option<StructDescRef<'a>> {
        StructDescRef::from_ptr(self.0)
    }
}

#[derive(Clone)]
pub struct GrpcParamSpec {
    pub type_id: u32,
    struct_desc: Option<SendStructDescPtr>,
}

#[derive(Clone)]
pub struct GrpcAutoMethod {
    pub path: String,
    pub service: String,
    pub method: String,
    pub target_name: String,
    pub is_async: bool,
    pub is_fallible: bool,
    pub has_return: bool,
    pub return_type: u32,
    target_struct: Option<SendStructDescPtr>,
    pub params: Vec<GrpcParamSpec>,
    pub invoke_thunk: PfnAttrHookInvoke,
}

pub type CustomGrpcHandlerFn =
    Arc<dyn Fn(&[u8], &HashMap<String, String>) -> Result<Vec<u8>, (i32, String)> + Send + Sync>;

#[derive(Clone)]
pub enum GrpcHandler {
    Auto(Arc<GrpcAutoMethod>),
    Custom(CustomGrpcHandlerFn),
}

pub(super) fn global_grpc_handlers() -> &'static RwLock<BTreeMap<String, GrpcHandler>> {
    static MAP: OnceLock<RwLock<BTreeMap<String, GrpcHandler>>> = OnceLock::new();
    MAP.get_or_init(|| RwLock::new(BTreeMap::new()))
}

#[cfg(test)]
pub fn clear_global_grpc_handlers_for_test() {
    global_grpc_handlers()
        .write()
        .unwrap_or_else(|e| e.into_inner())
        .clear();
}

/// 规范化 gRPC 路径为 `/<service>/<method>` 形式。
pub fn normalize_grpc_path(raw: &str) -> String {
    let trimmed = raw.trim();
    if trimmed.is_empty() {
        return "/".to_string();
    }
    if trimmed.starts_with('/') {
        trimmed.to_string()
    } else {
        format!("/{trimmed}")
    }
}

/// 解析编译器启动期传入的 `AttrHookRegistration` 并注册到全局 gRPC 方法路由表。
pub fn register_grpc_hook(reg: AttrHookRegRef<'_>) -> Result<String, String> {
    let Some(thunk) = reg.invoke_thunk() else {
        return Err(format!(
            "gRPC 方法「{}」缺少 invoke_thunk 回调指针",
            reg.target_name()
        ));
    };

    let raw_method = reg.attr_value().trim();
    let raw_service = reg
        .owner_attr("gRPC服务")
        .or_else(|| reg.owner_attr("grpc_service"))
        .unwrap_or("")
        .trim();

    let (full_path, service, method) = if raw_method.starts_with('/') {
        let trimmed = raw_method.trim_start_matches('/');
        let (s, m) = trimmed.split_once('/').unwrap_or(("", trimmed));
        (raw_method.to_string(), s.to_string(), m.to_string())
    } else if let Some((s, m)) = raw_method.split_once('/') {
        let s = s.trim_matches('/');
        let m = m.trim_matches('/');
        (format!("/{s}/{m}"), s.to_string(), m.to_string())
    } else {
        let svc = if !raw_service.is_empty() {
            raw_service.trim_matches('/')
        } else if !reg.owner_name().trim().is_empty() {
            reg.owner_name().trim().trim_matches('/')
        } else {
            "default"
        };
        let m = if !raw_method.is_empty() {
            raw_method.trim_matches('/')
        } else {
            reg.target_name().trim().trim_matches('/')
        };
        (format!("/{svc}/{m}"), svc.to_string(), m.to_string())
    };

    let mut params = Vec::with_capacity(reg.params().len());
    for p in reg.params() {
        let sdesc = if !p.struct_desc.is_null() {
            Some(SendStructDescPtr(p.struct_desc))
        } else {
            None
        };
        params.push(GrpcParamSpec {
            type_id: p.type_id,
            struct_desc: sdesc,
        });
    }

    let target_struct = reg
        .target_struct()
        .map(|d| SendStructDescPtr(d.as_raw()));

    let entry = Arc::new(GrpcAutoMethod {
        path: full_path.clone(),
        service,
        method,
        target_name: reg.target_name().to_string(),
        is_async: reg.is_async(),
        is_fallible: reg.is_fallible(),
        has_return: reg.has_return(),
        return_type: reg.return_type(),
        target_struct,
        params,
        invoke_thunk: thunk,
    });

    global_grpc_handlers()
        .write()
        .unwrap_or_else(|e| e.into_inner())
        .insert(full_path.clone(), GrpcHandler::Auto(entry));
    Ok(full_path)
}

pub fn global_grpc_method_count() -> usize {
    global_grpc_handlers()
        .read()
        .unwrap_or_else(|e| e.into_inner())
        .len()
}

/// 持有通过宿主堆分配的输入参数缓冲区，在处理器执行结束后统一安全释放。
enum OwnedInputArg {
    Text(*mut c_char),
    Bin(*mut u8),
    Json(*mut c_void),
    Struct {
        desc: SendStructDescPtr,
        ptr: *mut c_void,
    },
}

unsafe impl Send for OwnedInputArg {}

struct InputArgsGuard {
    args: Vec<MDataInf>,
    owned: Vec<OwnedInputArg>,
}

// `args` 里的裸指针全部指向 `owned` 中独立分配的宿主堆内存，在调用完成前只由此守卫独占拥有。
unsafe impl Send for InputArgsGuard {}

impl Drop for InputArgsGuard {
    fn drop(&mut self) {
        for item in self.owned.drain(..) {
            unsafe {
                match item {
                    OwnedInputArg::Text(p) if !p.is_null() => edk::host::free(p as *mut c_void),
                    OwnedInputArg::Bin(p) if !p.is_null() => edk::host::free(p as *mut c_void),
                    OwnedInputArg::Json(p) if !p.is_null() => free_json_box(p),
                    OwnedInputArg::Struct { desc, ptr } if !ptr.is_null() => {
                        if let Some(d) = desc.as_ref() {
                            release_pb_struct_ptr(d, ptr);
                        } else {
                            edk::host::free(ptr);
                        }
                    }
                    _ => {}
                }
            }
        }
    }
}

fn prepare_auto_method_args(
    method: &GrpcAutoMethod,
    req_bytes: &[u8],
    metadata: &HashMap<String, String>,
) -> Result<InputArgsGuard, (i32, String)> {
    let mut guard = InputArgsGuard {
        args: Vec::with_capacity(method.params.len()),
        owned: Vec::new(),
    };

    for (idx, p) in method.params.iter().enumerate() {
        let mut md = MDataInf::zeroed();
        let base_ty = p.type_id & !(DT_IS_VAR | DT_IS_ARY);
        if idx == 0 {
            if let Some(sdesc_ptr) = p.struct_desc {
                let desc = unsafe { sdesc_ptr.as_ref() }.ok_or_else(|| {
                    (
                        GRPC_INTERNAL,
                        format!("gRPC 方法「{}」首参结构体描述表无效", method.path),
                    )
                })?;
                let obj_ptr = unsafe { alloc_and_decode_pb_struct(req_bytes, desc) }
                    .map_err(|e| (GRPC_INVALID_ARGUMENT, format!("请求 Protobuf 解码失败: {e}")))?;
                md.dt_data_type = p.type_id;
                md.value.compound_data = obj_ptr;
                guard.owned.push(OwnedInputArg::Struct {
                    desc: sdesc_ptr,
                    ptr: obj_ptr,
                });
            } else {
                match base_ty {
                    SDT_BIN => {
                        let bp = edk::host::clone_bin(req_bytes);
                        md.dt_data_type = SDT_BIN;
                        md.value.bin_ptr = bp;
                        guard.owned.push(OwnedInputArg::Bin(bp));
                    }
                    SDT_TEXT => {
                        let s = String::from_utf8_lossy(req_bytes);
                        let tp = edk::host::clone_text(&s);
                        md.dt_data_type = SDT_TEXT;
                        md.value.text_ptr = tp;
                        guard.owned.push(OwnedInputArg::Text(tp));
                    }
                    JSON_DATA_TYPE => {
                        let jp = unsafe { alloc_json_box_from_bytes(req_bytes) };
                        md.dt_data_type = JSON_DATA_TYPE;
                        md.value.compound_data = jp;
                        guard.owned.push(OwnedInputArg::Json(jp));
                    }
                    SDT_INT => {
                        let s = String::from_utf8_lossy(req_bytes);
                        md.dt_data_type = SDT_INT;
                        md.value.int_val = s.trim().parse::<i32>().unwrap_or(0);
                    }
                    SDT_INT64 => {
                        let s = String::from_utf8_lossy(req_bytes);
                        md.dt_data_type = SDT_INT64;
                        md.value.int64_val = s.trim().parse::<i64>().unwrap_or(0);
                    }
                    SDT_DOUBLE => {
                        let s = String::from_utf8_lossy(req_bytes);
                        md.dt_data_type = SDT_DOUBLE;
                        md.value.double_val = s.trim().parse::<f64>().unwrap_or(0.0);
                    }
                    SDT_FLOAT => {
                        let s = String::from_utf8_lossy(req_bytes);
                        md.dt_data_type = SDT_FLOAT;
                        md.value.float_val = s.trim().parse::<f32>().unwrap_or(0.0);
                    }
                    SDT_BOOL => {
                        let s = String::from_utf8_lossy(req_bytes);
                        let t = s.trim();
                        md.dt_data_type = SDT_BOOL;
                        md.value.bool_val =
                            if t == "1" || t.eq_ignore_ascii_case("true") || t == "真" {
                                1
                            } else {
                                0
                            };
                    }
                    _ => {
                        md.dt_data_type = p.type_id;
                    }
                }
            }
        } else if idx == 1 && (base_ty == SDT_TEXT || base_ty == JSON_DATA_TYPE) {
            let meta_json = metadata_map_to_json(metadata);
            if base_ty == SDT_TEXT {
                let tp = edk::host::clone_text(&meta_json);
                md.dt_data_type = SDT_TEXT;
                md.value.text_ptr = tp;
                guard.owned.push(OwnedInputArg::Text(tp));
            } else {
                let jp = unsafe { alloc_json_box_from_bytes(meta_json.as_bytes()) };
                md.dt_data_type = JSON_DATA_TYPE;
                md.value.compound_data = jp;
                guard.owned.push(OwnedInputArg::Json(jp));
            }
        } else {
            md.dt_data_type = p.type_id;
        }
        guard.args.push(md);
    }

    Ok(guard)
}

unsafe fn extract_error_info(err: &ErrorInfoData) -> (i32, String) {
    let ecode = { err.code };
    let msg_ptr = { err.msg };
    let src_ptr = { err.source };
    let trace_ptr = { err.trace };

    let emsg = if msg_ptr.is_null() {
        String::new()
    } else {
        let s = CStr::from_ptr(msg_ptr).to_string_lossy().into_owned();
        edk::host::free(msg_ptr as *mut c_void);
        s
    };
    if !src_ptr.is_null() {
        edk::host::free(src_ptr as *mut c_void);
    }
    if !trace_ptr.is_null() {
        edk::host::free(trace_ptr as *mut c_void);
    }
    let grpc_code = map_error_code_to_grpc_status(ecode);
    (grpc_code, emsg)
}

/// 将处理器返回的 `MDataInf` 编码为 gRPC 响应体字节，并释放返回值占用的宿主堆资源。
unsafe fn encode_and_free_return_mdata(
    ret: MDataInf,
    target_struct: Option<SendStructDescPtr>,
    declared_ret_type: u32,
) -> Result<Vec<u8>, (i32, String)> {
    let dt = { ret.dt_data_type };
    let is_var = (dt & DT_IS_VAR) != 0;
    let base: DataType = dt & !(DT_IS_VAR | DT_IS_ARY);

    if let Some(sdesc_ptr) = target_struct {
        let obj_ptr = if is_var && !ret.value.pp_compound_data.is_null() {
            *ret.value.pp_compound_data
        } else {
            ret.value.compound_data
        };
        if obj_ptr.is_null() {
            return Ok(Vec::new());
        }
        let desc = sdesc_ptr.as_ref().ok_or_else(|| {
            (
                GRPC_INTERNAL,
                "gRPC 响应结构体描述表无效".to_string(),
            )
        })?;
        let encoded = encode_pb_struct_ptr(desc, obj_ptr)
            .map_err(|e| (GRPC_INTERNAL, format!("响应结构体 Protobuf 编码失败: {e}")));
        release_pb_struct_ptr(desc, obj_ptr);
        return encoded;
    }

    let effective = if base != SDT_NULL {
        base
    } else {
        declared_ret_type & !(DT_IS_VAR | DT_IS_ARY)
    };

    match effective {
        SDT_NULL => Ok(Vec::new()),
        SDT_BIN => {
            let bp = if is_var && !ret.value.pp_bin.is_null() {
                *ret.value.pp_bin
            } else {
                ret.value.bin_ptr
            };
            let out = edk::marshal::bin_to_slice(bp).to_vec();
            if !bp.is_null() && !is_var {
                edk::host::free(bp as *mut c_void);
            }
            Ok(out)
        }
        SDT_TEXT => {
            let tp = if is_var && !ret.value.pp_text.is_null() {
                *ret.value.pp_text
            } else {
                ret.value.text_ptr
            };
            let out = if tp.is_null() {
                Vec::new()
            } else {
                CStr::from_ptr(tp).to_bytes().to_vec()
            };
            if !tp.is_null() && !is_var {
                edk::host::free(tp as *mut c_void);
            }
            Ok(out)
        }
        JSON_DATA_TYPE => {
            let jp = if is_var && !ret.value.pp_compound_data.is_null() {
                *ret.value.pp_compound_data
            } else {
                ret.value.compound_data
            };
            let out = stringify_json_box(jp).unwrap_or_default();
            if !jp.is_null() && !is_var {
                free_json_box(jp);
            }
            Ok(out)
        }
        SDT_INT => {
            let v = if is_var && !ret.value.p_int.is_null() {
                *ret.value.p_int
            } else {
                ret.value.int_val
            };
            Ok(v.to_string().into_bytes())
        }
        SDT_INT64 => {
            let v = if is_var && !ret.value.p_int64.is_null() {
                *ret.value.p_int64
            } else {
                ret.value.int64_val
            };
            Ok(v.to_string().into_bytes())
        }
        SDT_UINT32 => {
            let v = if is_var && !ret.value.p_uint.is_null() {
                *ret.value.p_uint
            } else {
                ret.value.uint_val
            };
            Ok(v.to_string().into_bytes())
        }
        SDT_UINT64 => {
            let v = if is_var && !ret.value.p_uint64.is_null() {
                *ret.value.p_uint64
            } else {
                ret.value.uint64_val
            };
            Ok(v.to_string().into_bytes())
        }
        SDT_SHORT => {
            let v = if is_var && !ret.value.p_short.is_null() {
                *ret.value.p_short
            } else {
                ret.value.short_val
            };
            Ok(v.to_string().into_bytes())
        }
        SDT_UINT16 => {
            let v = if is_var && !ret.value.p_uint16.is_null() {
                *ret.value.p_uint16
            } else {
                ret.value.uint16_val
            };
            Ok(v.to_string().into_bytes())
        }
        SDT_BYTE => {
            let v = if is_var && !ret.value.p_byte.is_null() {
                *ret.value.p_byte
            } else {
                ret.value.byte_val
            };
            Ok(v.to_string().into_bytes())
        }
        SDT_FLOAT => {
            let v = if is_var && !ret.value.p_float.is_null() {
                *ret.value.p_float
            } else {
                ret.value.float_val
            };
            Ok(v.to_string().into_bytes())
        }
        SDT_DOUBLE | SDT_DATE_TIME => {
            let v = if is_var && !ret.value.p_double.is_null() {
                *ret.value.p_double
            } else {
                ret.value.double_val
            };
            Ok(v.to_string().into_bytes())
        }
        SDT_BOOL => {
            let v = if is_var && !ret.value.p_bool.is_null() {
                *ret.value.p_bool != 0
            } else {
                ret.value.bool_val != 0
            };
            Ok((if v { "true" } else { "false" }).as_bytes().to_vec())
        }
        SDT_INT_PTR => {
            let v = if is_var && !ret.value.p_intptr.is_null() {
                *ret.value.p_intptr
            } else {
                ret.value.intptr_val
            };
            Ok(v.to_string().into_bytes())
        }
        _ => Ok(Vec::new()),
    }
}

unsafe fn consume_completed_grpc_task(
    avt: &edk::abi::AsyncVTable,
    tid: i64,
    target_struct: Option<SendStructDescPtr>,
    declared_ret_type: u32,
) -> Result<Vec<u8>, (i32, String)> {
    let mut err_res: Option<(i32, String)> = None;
    if (avt.struct_size as usize) >= size_of::<edk::abi::AsyncVTable>() {
        let mut err = ErrorInfoData::zeroed();
        if (avt.take_error)(tid, &mut err) != 0 {
            err_res = Some(extract_error_info(&err));
        }
    }
    if let Some(e) = err_res {
        Err(e)
    } else {
        let mut val = MDataInf::zeroed();
        if (avt.take_result)(tid, &mut val) != 0 {
            encode_and_free_return_mdata(val, target_struct, declared_ret_type)
        } else {
            Ok(Vec::new())
        }
    }
}

/// 异步等待 `ert` 协程任务 `task_id` 完成（经 `AsyncVTable::on_complete` 零线程阻塞桥接）。
async fn await_grpc_async_task(
    task_id: i64,
    target_struct: Option<SendStructDescPtr>,
    declared_ret_type: u32,
) -> Result<Vec<u8>, (i32, String)> {
    let avt = unsafe { edk::host::async_vtable().as_ref() }.ok_or_else(|| {
        (
            GRPC_INTERNAL,
            "宿主未提供 AsyncVTable，无法等待异步 gRPC 处理器".to_string(),
        )
    })?;

    if unsafe { (avt.is_done)(task_id) != 0 } {
        let res = unsafe {
            consume_completed_grpc_task(avt, task_id, target_struct, declared_ret_type)
        };
        unsafe { (avt.release_task)(task_id) };
        return res;
    }

    struct CbCtx {
        tx: Option<oneshot::Sender<Result<Vec<u8>, (i32, String)>>>,
        target_struct: Option<SendStructDescPtr>,
        declared_ret_type: u32,
    }

    unsafe extern "C" fn on_done(tid: i64, user: *mut c_void) {
        let _ = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| unsafe {
            if user.is_null() {
                return;
            }
            let mut ctx = Box::from_raw(user as *mut CbCtx);
            let outcome = if let Some(avt2) = edk::host::async_vtable().as_ref() {
                consume_completed_grpc_task(avt2, tid, ctx.target_struct, ctx.declared_ret_type)
            } else {
                Err((GRPC_INTERNAL, "AsyncVTable 不可用".to_string()))
            };
            if let Some(tx) = ctx.tx.take() {
                let _ = tx.send(outcome);
            }
        }));
    }

    let (tx, rx) = oneshot::channel::<Result<Vec<u8>, (i32, String)>>();
    let raw = Box::into_raw(Box::new(CbCtx {
        tx: Some(tx),
        target_struct,
        declared_ret_type,
    })) as *mut c_void;
    let already_done = unsafe { (avt.on_complete)(task_id, on_done, raw) };
    if already_done != 0 {
        unsafe { on_done(task_id, raw) };
    }
    let res = rx
        .await
        .unwrap_or_else(|_| Err((GRPC_INTERNAL, "异步 gRPC 处理器通道意外关闭".to_string())));
    unsafe { (avt.release_task)(task_id) };
    res
}

pub(super) async fn invoke_auto_method(
    method: Arc<GrpcAutoMethod>,
    req_bytes: Vec<u8>,
    metadata: HashMap<String, String>,
) -> Result<Vec<u8>, (i32, String)> {
    let args_guard = prepare_auto_method_args(&method, &req_bytes, &metadata)?;
    let thunk = method.invoke_thunk;
    let target_struct = method.target_struct;
    let return_type = method.return_type;
    let is_async = method.is_async;

    if !is_async {
        let res = tokio::task::spawn_blocking(move || {
            let _keep_alive = &args_guard;
            let mut out_ret = MDataInf::zeroed();
            let mut out_err = ErrorInfoData::zeroed();
            let status = unsafe {
                thunk(
                    args_guard.args.len() as i32,
                    args_guard.args.as_ptr(),
                    &mut out_ret as *mut MDataInf,
                    &mut out_err as *mut ErrorInfoData as *mut c_void,
                )
            };
            if status == 1 {
                return Err(unsafe { extract_error_info(&out_err) });
            }
            if status < 0 {
                return Err((
                    GRPC_INTERNAL,
                    format!("gRPC 处理器调用参数不匹配或内部异常 (status={status})"),
                ));
            }
            unsafe { encode_and_free_return_mdata(out_ret, target_struct, return_type) }
        })
        .await
        .map_err(|e| (GRPC_INTERNAL, format!("gRPC 处理器执行线程异常: {e}")))?;
        return res;
    }

    // 异步处理器：先同步启动协程拿 task_id，再非阻塞 await，期间保留 args_guard 存活！
    let start_res: Result<i64, (i32, String)> = {
        let mut out_ret = MDataInf::zeroed();
        let mut out_err = ErrorInfoData::zeroed();
        let status = unsafe {
            thunk(
                args_guard.args.len() as i32,
                args_guard.args.as_ptr(),
                &mut out_ret as *mut MDataInf,
                &mut out_err as *mut ErrorInfoData as *mut c_void,
            )
        };
        if status == 1 {
            Err(unsafe { extract_error_info(&out_err) })
        } else if status < 0 {
            Err((
                GRPC_INTERNAL,
                format!("异步 gRPC 处理器启动失败 (status={status})"),
            ))
        } else {
            let tid = unsafe { out_ret.value.int64_val };
            if tid <= 0 {
                Err((GRPC_INTERNAL, "异步 gRPC 处理器未返回有效任务 ID".to_string()))
            } else {
                Ok(tid)
            }
        }
    };
    let task_id = match start_res {
        Ok(tid) => tid,
        Err(e) => {
            drop(args_guard);
            return Err(e);
        }
    };
    let outcome = await_grpc_async_task(task_id, target_struct, return_type).await;
    drop(args_guard);
    outcome
}
