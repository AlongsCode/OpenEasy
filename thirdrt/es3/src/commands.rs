//! 对象存储支持库命令表（槽位 0..=26，均为 `对象存储客户端` 成员方法）及安全 `MDataInf` 编解码助手。

use core::ffi::{c_char, c_void, CStr};
use core::mem::size_of;
use core::ptr;
use core::slice;
use std::sync::Arc;

use edk::abi::*;
use serde_json::Value;

use crate::client::S3ClientInner;

const OS_WL: CommandState = CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw());
const OS_WL_ASYNC_FALLIBLE: CommandState = CommandState(
    CommandState::ASYNC.raw()
        | CommandState::FALLIBLE.raw()
        | CommandState::OS_WIN.raw()
        | CommandState::OS_LINUX.raw(),
);

// ============================================================================
// Object Slot & MDataInf Helpers
// ============================================================================

#[inline]
fn slot_from_arg(args: &[MDataInf], idx: usize) -> Option<MDataInf> {
    args.get(idx)
        .map(|a| unsafe { ptr::read_unaligned(a as *const MDataInf) })
}

unsafe fn get_self_slot_ptr(self_arg: &MDataInf) -> *mut *mut c_void {
    let slot = ptr::read_unaligned(self_arg as *const MDataInf);
    let base = slot.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    if base == SDT_NULL {
        return ptr::null_mut();
    }
    let p_obj = if (slot.dt_data_type & DT_IS_VAR) != 0 {
        let pp = slot.value.pp_compound_data;
        if pp.is_null() {
            return ptr::null_mut();
        }
        *pp
    } else {
        slot.value.compound_data
    };
    if p_obj.is_null() {
        return ptr::null_mut();
    }
    p_obj as *mut *mut c_void
}

unsafe fn set_arc_slot<T>(self_arg: &MDataInf, val: Arc<T>) {
    let slot = get_self_slot_ptr(self_arg);
    if slot.is_null() {
        return;
    }
    let old = *slot;
    *slot = Arc::into_raw(val) as *mut c_void;
    if !old.is_null() {
        drop(Arc::from_raw(old as *const T));
    }
}

unsafe fn drop_arc_slot<T>(self_arg: &MDataInf) {
    let slot = get_self_slot_ptr(self_arg);
    if slot.is_null() {
        return;
    }
    let old = *slot;
    *slot = ptr::null_mut();
    if !old.is_null() {
        drop(Arc::from_raw(old as *const T));
    }
}

unsafe fn clone_arc_slot<T>(self_arg: &MDataInf) -> Option<Arc<T>> {
    let slot = get_self_slot_ptr(self_arg);
    if slot.is_null() {
        return None;
    }
    let raw = *slot;
    if raw.is_null() {
        return None;
    }
    Arc::increment_strong_count(raw as *const T);
    Some(Arc::from_raw(raw as *const T))
}

/// `OBJECT_COPY` 在按位 memcpy 之后调用，`*dst` 为未持有的浅拷贝，不得先 drop。
unsafe fn copy_arc_slot<T>(dst_arg: &MDataInf, src_arg: &MDataInf) {
    let dst = get_self_slot_ptr(dst_arg);
    if dst.is_null() {
        return;
    }
    *dst = ptr::null_mut();
    if let Some(arc) = clone_arc_slot::<T>(src_arg) {
        *dst = Arc::into_raw(arc) as *mut c_void;
    }
}

#[inline]
fn ensure_client(self_arg: &MDataInf) -> Arc<S3ClientInner> {
    if let Some(a) = unsafe { clone_arc_slot::<S3ClientInner>(self_arg) } {
        return a;
    }
    let fresh = Arc::new(S3ClientInner::new());
    unsafe { set_arc_slot(self_arg, Arc::clone(&fresh)) };
    fresh
}

fn read_text(args: &[MDataInf], idx: usize) -> String {
    let Some(a) = slot_from_arg(args, idx) else {
        return String::new();
    };
    let is_var = (a.dt_data_type & DT_IS_VAR) != 0;
    let base = a.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    if base != SDT_TEXT {
        return String::new();
    }
    unsafe {
        let p = if is_var {
            if a.value.pp_text.is_null() {
                ptr::null()
            } else {
                *a.value.pp_text as *const c_char
            }
        } else {
            a.value.text_ptr as *const c_char
        };
        if p.is_null() {
            String::new()
        } else {
            CStr::from_ptr(p).to_string_lossy().into_owned()
        }
    }
}

fn read_text_opt(args: &[MDataInf], idx: usize) -> Option<String> {
    let a = slot_from_arg(args, idx)?;
    let base = a.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    if base == SDT_NULL {
        return None;
    }
    Some(read_text(args, idx))
}

fn read_bin(args: &[MDataInf], idx: usize) -> Vec<u8> {
    let Some(a) = slot_from_arg(args, idx) else {
        return Vec::new();
    };
    let is_var = (a.dt_data_type & DT_IS_VAR) != 0;
    let base = a.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    if base != SDT_BIN {
        return Vec::new();
    }
    unsafe {
        let p = if is_var {
            if a.value.pp_bin.is_null() {
                ptr::null()
            } else {
                *a.value.pp_bin as *const u8
            }
        } else {
            a.value.bin_ptr as *const u8
        };
        if p.is_null() {
            return Vec::new();
        }
        let len = ptr::read_unaligned(p.add(4) as *const i32);
        if len <= 0 {
            Vec::new()
        } else {
            slice::from_raw_parts(p.add(8), len as usize).to_vec()
        }
    }
}

fn read_i32_opt(args: &[MDataInf], idx: usize) -> Option<i32> {
    let a = slot_from_arg(args, idx)?;
    let is_var = (a.dt_data_type & DT_IS_VAR) != 0;
    let base = a.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    unsafe {
        match base {
            SDT_NULL => None,
            SDT_INT | SDT_BOOL => Some(if is_var && !a.value.p_int.is_null() {
                *a.value.p_int
            } else {
                a.value.int_val
            }),
            SDT_INT64 => Some(if is_var && !a.value.p_int64.is_null() {
                *a.value.p_int64 as i32
            } else {
                a.value.int64_val as i32
            }),
            SDT_UINT32 => Some(if is_var && !a.value.p_uint.is_null() {
                *a.value.p_uint as i32
            } else {
                a.value.uint_val as i32
            }),
            SDT_SHORT => Some(if is_var && !a.value.p_short.is_null() {
                *a.value.p_short as i32
            } else {
                a.value.short_val as i32
            }),
            SDT_UINT16 => Some(if is_var && !a.value.p_uint16.is_null() {
                *a.value.p_uint16 as i32
            } else {
                a.value.uint16_val as i32
            }),
            SDT_BYTE => Some(if is_var && !a.value.p_byte.is_null() {
                *a.value.p_byte as i32
            } else {
                a.value.byte_val as i32
            }),
            _ => None,
        }
    }
}

fn read_opt_positive_i32(args: &[MDataInf], idx: usize) -> Option<i32> {
    read_i32_opt(args, idx).filter(|&v| v > 0)
}

fn read_bool_opt(args: &[MDataInf], idx: usize) -> Option<bool> {
    read_i32_opt(args, idx).map(|v| v != 0)
}

#[inline]
fn write_bool(ret: *mut MDataInf, v: bool) {
    if ret.is_null() {
        return;
    }
    let mut out = MDataInf::zeroed();
    out.dt_data_type = SDT_BOOL;
    out.value.bool_val = if v { 1 } else { 0 };
    unsafe { ptr::write_unaligned(ret, out) };
}

#[inline]
fn write_i64(ret: *mut MDataInf, v: i64) {
    if ret.is_null() {
        return;
    }
    let mut out = MDataInf::zeroed();
    out.dt_data_type = SDT_INT64;
    out.value.int64_val = v;
    unsafe { ptr::write_unaligned(ret, out) };
}

#[inline]
fn write_text(ret: *mut MDataInf, s: &str) {
    if ret.is_null() {
        return;
    }
    let mut out = MDataInf::zeroed();
    out.dt_data_type = SDT_TEXT;
    out.value.text_ptr = edk::host::clone_text(s);
    unsafe { ptr::write_unaligned(ret, out) };
}

#[inline]
fn write_bin(ret: *mut MDataInf, data: &[u8]) {
    if ret.is_null() {
        return;
    }
    let mut out = MDataInf::zeroed();
    out.dt_data_type = SDT_BIN;
    out.value.bin_ptr = edk::host::clone_bin(data);
    unsafe { ptr::write_unaligned(ret, out) };
}

/// 构造宿主分配的核心库原生 `JSON` (`JSON_DATA_TYPE`) 返回值。
fn write_json_value(ret: *mut MDataInf, val: &Value) {
    if ret.is_null() {
        return;
    }
    let json_text = serde_json::to_string(val).unwrap_or_else(|_| "null".to_string());
    unsafe {
        let box_ptr = edk::host::alloc(size_of::<*mut JsonHandle>()) as *mut *mut JsonHandle;
        let mut mv = MDataValue::zeroed();
        if !box_ptr.is_null() {
            *box_ptr = ptr::null_mut();
            if let Some(jvt) = edk::host::json_vtable().as_ref() {
                if !json_text.is_empty() {
                    let ok = (jvt.parse)(
                        box_ptr,
                        json_text.as_ptr() as *const c_char,
                        json_text.len(),
                        None,
                        ptr::null_mut(),
                    );
                    if ok == 0 && (*box_ptr).is_null() {
                        *box_ptr = (jvt.create_null)();
                    }
                } else {
                    *box_ptr = (jvt.create_null)();
                }
            }
            mv.compound_data = box_ptr as *mut c_void;
        }
        let out = MDataInf {
            value: mv,
            dt_data_type: JSON_DATA_TYPE,
        };
        ptr::write_unaligned(ret, out);
    }
}

// ============================================================================
// 0..=2: 隐藏构造 / 析构 / 复制
// ============================================================================

pub mod ctor {
    use super::*;
    edk::edk_raw_cmd! {
        name: "_对象存储客户端构造",
        eg: "S3ClientCtor",
        explain: "构造 对象存储客户端 对象。",
        category: -1,
        state: CommandState(CommandState::OBJECT_CONSTRUCT.raw() | CommandState::HIDDEN.raw() | OS_WL.raw()),
        ret: SDT_NULL,
        symbol: "es3_fnClientCtor",
        args: [],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            unsafe { set_arc_slot(s, Arc::new(S3ClientInner::new())) };
        }
    }
}

pub mod dtor {
    use super::*;
    edk::edk_raw_cmd! {
        name: "_对象存储客户端析构",
        eg: "S3ClientDtor",
        explain: "析构 对象存储客户端 对象并释放内部连接引用。",
        category: -1,
        state: CommandState(CommandState::OBJECT_FREE.raw() | CommandState::HIDDEN.raw() | OS_WL.raw()),
        ret: SDT_NULL,
        symbol: "es3_fnClientDtor",
        args: [],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            unsafe { drop_arc_slot::<S3ClientInner>(s) };
        }
    }
}

pub mod copy {
    use super::*;
    edk::edk_raw_cmd! {
        name: "_对象存储客户端复制",
        eg: "S3ClientCopy",
        explain: "复制 对象存储客户端 对象引用（共享底层线程安全 HTTP 连接池与配置）。",
        category: -1,
        state: CommandState(CommandState::OBJECT_COPY.raw() | CommandState::HIDDEN.raw() | OS_WL.raw()),
        ret: SDT_NULL,
        symbol: "es3_fnClientCopy",
        args: [edk::edk_arg!("源对象", SDT_ALL, ArgState::NONE, "源 对象存储客户端")],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if args.len() >= 2 {
            unsafe { copy_arc_slot::<S3ClientInner>(&args[0], &args[1]) };
        }
    }
}

// ============================================================================
// 3: 配置
// ============================================================================

pub mod configure {
    use super::*;
    edk::edk_raw_cmd! {
        name: "配置",
        eg: "Configure",
        explain: "配置 S3 兼容对象存储端点、凭证与默认存储桶（兼容 AWS S3 / OSS / COS / OBS / 七牛 / R2 / MinIO）。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "es3_fnConfigure",
        args: [
            edk::edk_arg!("Endpoint", SDT_TEXT, ArgState::NONE, "服务端点，如 https://oss-cn-hangzhou.aliyuncs.com 或 http://127.0.0.1:9000"),
            edk::edk_arg!("AccessKey", SDT_TEXT, ArgState::NONE, "访问密钥 ID（AccessKeyId）"),
            edk::edk_arg!("SecretKey", SDT_TEXT, ArgState::NONE, "访问密钥 Secret（SecretAccessKey）"),
            edk::edk_arg!("桶名", SDT_TEXT, ArgState::NONE, "默认存储桶名称（Bucket）"),
            edk::edk_arg!("区域", SDT_TEXT, ArgState::OPTIONAL, "存储区域 Region，默认 us-east-1"),
            edk::edk_arg!("路径风格", SDT_BOOL, ArgState::OPTIONAL, "真=Path-Style（MinIO/本地默认），假=Virtual-Hosted-Style（OSS/COS/AWS）"),
            edk::edk_arg!("超时毫秒", SDT_INT, ArgState::OPTIONAL, "请求超时毫秒数，默认 30000"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| {
                let region = read_text_opt(args, 5);
                ensure_client(s).configure(
                    &read_text(args, 1),
                    &read_text(args, 2),
                    &read_text(args, 3),
                    &read_text(args, 4),
                    region.as_deref(),
                    read_bool_opt(args, 6),
                    read_opt_positive_i32(args, 7),
                )
            })
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

// ============================================================================
// 4..=5: 创建桶 / 异步创建桶
// ============================================================================

pub mod create_bucket {
    use super::*;
    edk::edk_raw_cmd! {
        name: "创建桶",
        eg: "CreateBucket",
        explain: "同步创建对象存储桶（省略桶名时使用配置中的默认桶名）。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "es3_fnCreateBucket",
        args: [edk::edk_arg!("桶名", SDT_TEXT, ArgState::OPTIONAL, "欲创建的桶名，省略时使用默认桶名")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| {
                let b = read_text_opt(args, 1);
                ensure_client(s).create_bucket_sync(b.as_deref())
            })
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod async_create_bucket {
    use super::*;
    edk::edk_raw_cmd! {
        name: "异步创建桶",
        eg: "AsyncCreateBucket",
        explain: "非阻塞协程方式创建对象存储桶（@异步 + @可错误）。",
        category: -1,
        state: OS_WL_ASYNC_FALLIBLE,
        ret: SDT_BOOL,
        symbol: "es3_fnAsyncCreateBucket",
        args: [edk::edk_arg!("桶名", SDT_TEXT, ArgState::OPTIONAL, "欲创建的桶名，省略时使用默认桶名")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_client(s).create_bucket_async(read_text_opt(args, 1));
        write_i64(ret, tid);
    }
}

// ============================================================================
// 6..=7: 上传字节集 / 异步上传字节集
// ============================================================================

pub mod put_bytes {
    use super::*;
    edk::edk_raw_cmd! {
        name: "上传字节集",
        eg: "PutBytes",
        explain: "同步上传字节集数据到指定对象键（PutObject）。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "es3_fnPutBytes",
        args: [
            edk::edk_arg!("对象键", SDT_TEXT, ArgState::NONE, "对象键路径，如 docs/hello.txt"),
            edk::edk_arg!("数据", SDT_BIN, ArgState::NONE, "欲上传的字节集内容"),
            edk::edk_arg!("内容类型", SDT_TEXT, ArgState::OPTIONAL, "Content-Type，默认 application/octet-stream"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| {
                let ct = read_text_opt(args, 3);
                ensure_client(s).put_bytes_sync(&read_text(args, 1), &read_bin(args, 2), ct.as_deref())
            })
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod async_put_bytes {
    use super::*;
    edk::edk_raw_cmd! {
        name: "异步上传字节集",
        eg: "AsyncPutBytes",
        explain: "非阻塞协程方式上传字节集到指定对象键（@异步 + @可错误）。",
        category: -1,
        state: OS_WL_ASYNC_FALLIBLE,
        ret: SDT_BOOL,
        symbol: "es3_fnAsyncPutBytes",
        args: [
            edk::edk_arg!("对象键", SDT_TEXT, ArgState::NONE, "对象键路径"),
            edk::edk_arg!("数据", SDT_BIN, ArgState::NONE, "欲上传的字节集内容"),
            edk::edk_arg!("内容类型", SDT_TEXT, ArgState::OPTIONAL, "Content-Type，默认 application/octet-stream"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_client(s).put_bytes_async(
            read_text(args, 1),
            read_bin(args, 2),
            read_text_opt(args, 3),
        );
        write_i64(ret, tid);
    }
}

// ============================================================================
// 8..=9: 上传文件 / 异步上传文件
// ============================================================================

pub mod put_file {
    use super::*;
    edk::edk_raw_cmd! {
        name: "上传文件",
        eg: "PutFile",
        explain: "同步上传本地文件到指定对象键（省略内容类型时自动按扩展名推断）。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "es3_fnPutFile",
        args: [
            edk::edk_arg!("对象键", SDT_TEXT, ArgState::NONE, "目标对象键路径"),
            edk::edk_arg!("本地文件路径", SDT_TEXT, ArgState::NONE, "欲上传的本地文件路径"),
            edk::edk_arg!("内容类型", SDT_TEXT, ArgState::OPTIONAL, "Content-Type，省略时按扩展名自动推断"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| {
                let ct = read_text_opt(args, 3);
                ensure_client(s).put_file_sync(
                    &read_text(args, 1),
                    &read_text(args, 2),
                    ct.as_deref(),
                )
            })
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod async_put_file {
    use super::*;
    edk::edk_raw_cmd! {
        name: "异步上传文件",
        eg: "AsyncPutFile",
        explain: "非阻塞协程方式上传本地文件到指定对象键（@异步 + @可错误）。",
        category: -1,
        state: OS_WL_ASYNC_FALLIBLE,
        ret: SDT_BOOL,
        symbol: "es3_fnAsyncPutFile",
        args: [
            edk::edk_arg!("对象键", SDT_TEXT, ArgState::NONE, "目标对象键路径"),
            edk::edk_arg!("本地文件路径", SDT_TEXT, ArgState::NONE, "欲上传的本地文件路径"),
            edk::edk_arg!("内容类型", SDT_TEXT, ArgState::OPTIONAL, "Content-Type，省略时按扩展名自动推断"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_client(s).put_file_async(
            read_text(args, 1),
            read_text(args, 2),
            read_text_opt(args, 3),
        );
        write_i64(ret, tid);
    }
}

// ============================================================================
// 10..=11: 分片上传文件 / 异步分片上传文件
// ============================================================================

pub mod multipart_upload_file {
    use super::*;
    edk::edk_raw_cmd! {
        name: "分片上传文件",
        eg: "MultipartUploadFile",
        explain: "同步执行 S3 Multipart 分片上传大文件（Initiate -> 逐片上传 -> Complete；出错自动 Abort 清理）。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "es3_fnMultipartUploadFile",
        args: [
            edk::edk_arg!("对象键", SDT_TEXT, ArgState::NONE, "目标对象键路径"),
            edk::edk_arg!("本地文件路径", SDT_TEXT, ArgState::NONE, "本地大文件路径"),
            edk::edk_arg!("分片大小MB", SDT_INT, ArgState::OPTIONAL, "每片大小（MB），默认 5"),
            edk::edk_arg!("内容类型", SDT_TEXT, ArgState::OPTIONAL, "Content-Type，省略时按扩展名自动推断"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| {
                let ct = read_text_opt(args, 4);
                ensure_client(s).multipart_upload_file_sync(
                    &read_text(args, 1),
                    &read_text(args, 2),
                    read_opt_positive_i32(args, 3),
                    ct.as_deref(),
                )
            })
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod async_multipart_upload_file {
    use super::*;
    edk::edk_raw_cmd! {
        name: "异步分片上传文件",
        eg: "AsyncMultipartUploadFile",
        explain: "非阻塞协程方式执行 S3 Multipart 分片上传大文件（@异步 + @可错误；出错自动 Abort 清理）。",
        category: -1,
        state: OS_WL_ASYNC_FALLIBLE,
        ret: SDT_BOOL,
        symbol: "es3_fnAsyncMultipartUploadFile",
        args: [
            edk::edk_arg!("对象键", SDT_TEXT, ArgState::NONE, "目标对象键路径"),
            edk::edk_arg!("本地文件路径", SDT_TEXT, ArgState::NONE, "本地大文件路径"),
            edk::edk_arg!("分片大小MB", SDT_INT, ArgState::OPTIONAL, "每片大小（MB），默认 5"),
            edk::edk_arg!("内容类型", SDT_TEXT, ArgState::OPTIONAL, "Content-Type，省略时按扩展名自动推断"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_client(s).multipart_upload_file_async(
            read_text(args, 1),
            read_text(args, 2),
            read_opt_positive_i32(args, 3),
            read_text_opt(args, 4),
        );
        write_i64(ret, tid);
    }
}

// ============================================================================
// 12..=13: 下载字节集 / 异步下载字节集
// ============================================================================

pub mod get_bytes {
    use super::*;
    edk::edk_raw_cmd! {
        name: "下载字节集",
        eg: "GetBytes",
        explain: "同步下载指定对象键的完整内容为字节集（GetObject）。",
        category: -1,
        state: OS_WL,
        ret: SDT_BIN,
        symbol: "es3_fnGetBytes",
        args: [edk::edk_arg!("对象键", SDT_TEXT, ArgState::NONE, "对象键路径")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let bytes = args
            .first()
            .map(|s| ensure_client(s).get_bytes_sync(&read_text(args, 1)))
            .unwrap_or_default();
        write_bin(ret, &bytes);
    }
}

pub mod async_get_bytes {
    use super::*;
    edk::edk_raw_cmd! {
        name: "异步下载字节集",
        eg: "AsyncGetBytes",
        explain: "非阻塞协程方式下载指定对象内容为字节集（@异步 + @可错误）。",
        category: -1,
        state: OS_WL_ASYNC_FALLIBLE,
        ret: SDT_BIN,
        symbol: "es3_fnAsyncGetBytes",
        args: [edk::edk_arg!("对象键", SDT_TEXT, ArgState::NONE, "对象键路径")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_client(s).get_bytes_async(read_text(args, 1));
        write_i64(ret, tid);
    }
}

// ============================================================================
// 14..=15: 下载文件 / 异步下载文件
// ============================================================================

pub mod get_file {
    use super::*;
    edk::edk_raw_cmd! {
        name: "下载文件",
        eg: "GetFile",
        explain: "同步流式下载指定对象并保存到本地文件路径。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "es3_fnGetFile",
        args: [
            edk::edk_arg!("对象键", SDT_TEXT, ArgState::NONE, "对象键路径"),
            edk::edk_arg!("保存路径", SDT_TEXT, ArgState::NONE, "本地目标保存路径"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| ensure_client(s).get_file_sync(&read_text(args, 1), &read_text(args, 2)))
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod async_get_file {
    use super::*;
    edk::edk_raw_cmd! {
        name: "异步下载文件",
        eg: "AsyncGetFile",
        explain: "非阻塞协程方式流式下载指定对象到本地文件（@异步 + @可错误）。",
        category: -1,
        state: OS_WL_ASYNC_FALLIBLE,
        ret: SDT_BOOL,
        symbol: "es3_fnAsyncGetFile",
        args: [
            edk::edk_arg!("对象键", SDT_TEXT, ArgState::NONE, "对象键路径"),
            edk::edk_arg!("保存路径", SDT_TEXT, ArgState::NONE, "本地目标保存路径"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_client(s).get_file_async(read_text(args, 1), read_text(args, 2));
        write_i64(ret, tid);
    }
}

// ============================================================================
// 16..=17: 删除对象 / 异步删除对象
// ============================================================================

pub mod delete_object {
    use super::*;
    edk::edk_raw_cmd! {
        name: "删除对象",
        eg: "DeleteObject",
        explain: "同步删除指定对象键（DeleteObject）。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "es3_fnDeleteObject",
        args: [edk::edk_arg!("对象键", SDT_TEXT, ArgState::NONE, "对象键路径")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| ensure_client(s).delete_object_sync(&read_text(args, 1)))
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod async_delete_object {
    use super::*;
    edk::edk_raw_cmd! {
        name: "异步删除对象",
        eg: "AsyncDeleteObject",
        explain: "非阻塞协程方式删除指定对象键（@异步 + @可错误）。",
        category: -1,
        state: OS_WL_ASYNC_FALLIBLE,
        ret: SDT_BOOL,
        symbol: "es3_fnAsyncDeleteObject",
        args: [edk::edk_arg!("对象键", SDT_TEXT, ArgState::NONE, "对象键路径")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_client(s).delete_object_async(read_text(args, 1));
        write_i64(ret, tid);
    }
}

// ============================================================================
// 18..=19: 对象是否存在 / 异步对象是否存在
// ============================================================================

pub mod object_exists {
    use super::*;
    edk::edk_raw_cmd! {
        name: "对象是否存在",
        eg: "ObjectExists",
        explain: "同步发送 HEAD 请求探测指定对象是否存在。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "es3_fnObjectExists",
        args: [edk::edk_arg!("对象键", SDT_TEXT, ArgState::NONE, "对象键路径")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| ensure_client(s).object_exists_sync(&read_text(args, 1)))
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod async_object_exists {
    use super::*;
    edk::edk_raw_cmd! {
        name: "异步对象是否存在",
        eg: "AsyncObjectExists",
        explain: "非阻塞协程方式探测指定对象是否存在（@异步 + @可错误）。",
        category: -1,
        state: OS_WL_ASYNC_FALLIBLE,
        ret: SDT_BOOL,
        symbol: "es3_fnAsyncObjectExists",
        args: [edk::edk_arg!("对象键", SDT_TEXT, ArgState::NONE, "对象键路径")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_client(s).object_exists_async(read_text(args, 1));
        write_i64(ret, tid);
    }
}

// ============================================================================
// 20..=21: 取对象元信息 / 异步取对象元信息 -> JSON
// ============================================================================

pub mod head_object {
    use super::*;
    edk::edk_raw_cmd! {
        name: "取对象元信息",
        eg: "HeadObject",
        explain: "同步发送 HEAD 请求查询对象元信息，返回原生 JSON {exists, size, etag, content_type, last_modified}。",
        category: -1,
        state: OS_WL,
        ret: JSON_DATA_TYPE,
        symbol: "es3_fnHeadObject",
        args: [edk::edk_arg!("对象键", SDT_TEXT, ArgState::NONE, "对象键路径")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let val = args
            .first()
            .map(|s| ensure_client(s).head_object_sync(&read_text(args, 1)))
            .unwrap_or_else(|| {
                serde_json::json!({
                    "exists": false,
                    "size": 0,
                    "etag": "",
                    "content_type": "",
                    "last_modified": ""
                })
            });
        write_json_value(ret, &val);
    }
}

pub mod async_head_object {
    use super::*;
    edk::edk_raw_cmd! {
        name: "异步取对象元信息",
        eg: "AsyncHeadObject",
        explain: "非阻塞协程方式查询对象元信息，返回原生 JSON {exists, size, etag, content_type, last_modified}（@异步 + @可错误）。",
        category: -1,
        state: OS_WL_ASYNC_FALLIBLE,
        ret: JSON_DATA_TYPE,
        symbol: "es3_fnAsyncHeadObject",
        args: [edk::edk_arg!("对象键", SDT_TEXT, ArgState::NONE, "对象键路径")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_client(s).head_object_async(read_text(args, 1));
        write_i64(ret, tid);
    }
}

// ============================================================================
// 22..=23: 列举对象 / 异步列举对象 -> JSON
// ============================================================================

pub mod list_objects {
    use super::*;
    edk::edk_raw_cmd! {
        name: "列举对象",
        eg: "ListObjects",
        explain: "同步调用 ListObjectsV2 列举存储桶对象，返回原生 JSON {items:[{key,size,etag,last_modified}], is_truncated, next_token}。",
        category: -1,
        state: OS_WL,
        ret: JSON_DATA_TYPE,
        symbol: "es3_fnListObjects",
        args: [
            edk::edk_arg!("前缀", SDT_TEXT, ArgState::OPTIONAL, "仅列举该前缀开头的对象键"),
            edk::edk_arg!("最大数量", SDT_INT, ArgState::OPTIONAL, "单页最大返回条数（1..=1000）"),
            edk::edk_arg!("续传标记", SDT_TEXT, ArgState::OPTIONAL, "上一页返回的 next_token（ContinuationToken）"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let val = args
            .first()
            .map(|s| {
                let prefix = read_text_opt(args, 1);
                let token = read_text_opt(args, 3);
                ensure_client(s).list_objects_sync(
                    prefix.as_deref(),
                    read_opt_positive_i32(args, 2),
                    token.as_deref(),
                )
            })
            .unwrap_or_else(|| {
                serde_json::json!({
                    "items": [],
                    "is_truncated": false,
                    "next_token": ""
                })
            });
        write_json_value(ret, &val);
    }
}

pub mod async_list_objects {
    use super::*;
    edk::edk_raw_cmd! {
        name: "异步列举对象",
        eg: "AsyncListObjects",
        explain: "非阻塞协程方式调用 ListObjectsV2 列举对象，返回原生 JSON（@异步 + @可错误）。",
        category: -1,
        state: OS_WL_ASYNC_FALLIBLE,
        ret: JSON_DATA_TYPE,
        symbol: "es3_fnAsyncListObjects",
        args: [
            edk::edk_arg!("前缀", SDT_TEXT, ArgState::OPTIONAL, "仅列举该前缀开头的对象键"),
            edk::edk_arg!("最大数量", SDT_INT, ArgState::OPTIONAL, "单页最大返回条数（1..=1000）"),
            edk::edk_arg!("续传标记", SDT_TEXT, ArgState::OPTIONAL, "上一页返回的 next_token（ContinuationToken）"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_client(s).list_objects_async(
            read_text_opt(args, 1),
            read_opt_positive_i32(args, 2),
            read_text_opt(args, 3),
        );
        write_i64(ret, tid);
    }
}

// ============================================================================
// 24..=26: 预签名下载/上传 URL & 取最后错误
// ============================================================================

pub mod presign_get_url {
    use super::*;
    edk::edk_raw_cmd! {
        name: "生成预签名下载URL",
        eg: "PresignGetUrl",
        explain: "纯本地计算 AWS SigV4 预签名 GET 下载 URL（零网络开销），默认有效期 3600 秒。",
        category: -1,
        state: OS_WL,
        ret: SDT_TEXT,
        symbol: "es3_fnPresignGetUrl",
        args: [
            edk::edk_arg!("对象键", SDT_TEXT, ArgState::NONE, "对象键路径"),
            edk::edk_arg!("有效秒数", SDT_INT, ArgState::OPTIONAL, "链接有效时长（秒，1..=604800），默认 3600"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let url = args
            .first()
            .map(|s| {
                ensure_client(s).presign_get_url(&read_text(args, 1), read_opt_positive_i32(args, 2))
            })
            .unwrap_or_default();
        write_text(ret, &url);
    }
}

pub mod presign_put_url {
    use super::*;
    edk::edk_raw_cmd! {
        name: "生成预签名上传URL",
        eg: "PresignPutUrl",
        explain: "纯本地计算 AWS SigV4 预签名 PUT 上传 URL（零网络开销），默认有效期 3600 秒；传入内容类型时自动纳入签名头。",
        category: -1,
        state: OS_WL,
        ret: SDT_TEXT,
        symbol: "es3_fnPresignPutUrl",
        args: [
            edk::edk_arg!("对象键", SDT_TEXT, ArgState::NONE, "对象键路径"),
            edk::edk_arg!("有效秒数", SDT_INT, ArgState::OPTIONAL, "链接有效时长（秒，1..=604800），默认 3600"),
            edk::edk_arg!("内容类型", SDT_TEXT, ArgState::OPTIONAL, "可选 Content-Type，指定后上传请求需携带一致的 Content-Type 头"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let url = args
            .first()
            .map(|s| {
                let ct = read_text_opt(args, 3);
                ensure_client(s).presign_put_url(
                    &read_text(args, 1),
                    read_opt_positive_i32(args, 2),
                    ct.as_deref(),
                )
            })
            .unwrap_or_default();
        write_text(ret, &url);
    }
}

pub mod get_last_error {
    use super::*;
    edk::edk_raw_cmd! {
        name: "取最后错误",
        eg: "GetLastError",
        explain: "返回最近一次对象存储操作失败的详细错误信息。",
        category: -1,
        state: OS_WL,
        ret: SDT_TEXT,
        symbol: "es3_fnGetLastError",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let msg = args
            .first()
            .map(|s| ensure_client(s).last_error())
            .unwrap_or_default();
        write_text(ret, &msg);
    }
}

// ============================================================================
// 命令导出表（严格对应 commands.tsv 槽位 0..=26）
// ============================================================================

pub const COMMANDS: [edk::CmdEntry; 27] = [
    ctor::CMD,                        // 0
    dtor::CMD,                        // 1
    copy::CMD,                        // 2
    configure::CMD,                   // 3
    create_bucket::CMD,               // 4
    async_create_bucket::CMD,         // 5
    put_bytes::CMD,                   // 6
    async_put_bytes::CMD,             // 7
    put_file::CMD,                    // 8
    async_put_file::CMD,              // 9
    multipart_upload_file::CMD,       // 10
    async_multipart_upload_file::CMD, // 11
    get_bytes::CMD,                   // 12
    async_get_bytes::CMD,             // 13
    get_file::CMD,                    // 14
    async_get_file::CMD,              // 15
    delete_object::CMD,               // 16
    async_delete_object::CMD,         // 17
    object_exists::CMD,               // 18
    async_object_exists::CMD,         // 19
    head_object::CMD,                 // 20
    async_head_object::CMD,           // 21
    list_objects::CMD,                // 22
    async_list_objects::CMD,          // 23
    presign_get_url::CMD,             // 24
    presign_put_url::CMD,             // 25
    get_last_error::CMD,              // 26
];
