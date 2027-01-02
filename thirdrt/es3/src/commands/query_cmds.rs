//! `对象存储客户端` 下载、删除、查询、列举、预签名与错误查询命令（槽位 `12..=26`）。

use edk::abi::*;

use super::helpers::{
    ensure_client, read_opt_positive_i32, read_text, read_text_opt, write_bin, write_bool,
    write_i64, write_json_value, write_text, OS_WL, OS_WL_ASYNC_FALLIBLE,
};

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
                ensure_client(s)
                    .presign_get_url(&read_text(args, 1), read_opt_positive_i32(args, 2))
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
