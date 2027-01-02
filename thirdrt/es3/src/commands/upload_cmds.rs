//! `对象存储客户端` 生命周期、配置、创建桶与上传相关命令（槽位 `0..=11`）。

use std::sync::Arc;

use edk::abi::*;

use crate::client::S3ClientInner;

use super::helpers::{
    copy_arc_slot, drop_arc_slot, ensure_client, read_bin, read_bool_opt, read_opt_positive_i32,
    read_text, read_text_opt, set_arc_slot, write_bool, write_i64, OS_WL, OS_WL_ASYNC_FALLIBLE,
};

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
                ensure_client(s).put_bytes_sync(
                    &read_text(args, 1),
                    &read_bin(args, 2),
                    ct.as_deref(),
                )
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
