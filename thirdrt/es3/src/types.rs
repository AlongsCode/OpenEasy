//! 对象存储支持库数据类型定义（类型 0：`对象存储客户端`，单隐藏 `SDT_INT_PTR` 成员持有 `Arc<S3ClientInner>`）。

use edk::abi::*;

static S3_CLIENT_CMDS: [i32; 27] = [
    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25,
    26,
];

static HANDLE_ELEMENT: [LibDataTypeElement; 1] = [edk::edk_struct_field!(
    "内部句柄指针",
    "InternalPtr",
    SDT_INT_PTR,
    "内部 S3 对象存储客户端 Arc 智能指针（32/64位自动对齐）",
    ElementState(ElementState::HAS_DEFAULT_VALUE.raw() | ElementState::HIDDEN.raw()),
    0
)];

const OS_BOTH: DataTypeState =
    DataTypeState(DataTypeState::OS_WIN.raw() | DataTypeState::OS_LINUX.raw());

pub static TYPES: [LibDataTypeInfo; 1] = [LibDataTypeInfo {
    name: edk::cstr!("对象存储客户端"),
    eg_name: edk::cstr!("S3Client"),
    explain: edk::cstr!(
        "跨平台 S3 v4 兼容对象存储客户端（AWS S3 / 阿里云 OSS / 腾讯云 COS / 华为云 OBS / 七牛云 / Cloudflare R2 / MinIO）：内置纯 Rust SigV4 请求头与预签名 URL 引擎，支持 Path-Style 与 Virtual-Hosted-Style，提供同步与 @异步/@可错误 协程双接口、大文件自动分片上传（异常自动 Abort）及流式下载。"
    ),
    cmd_count: S3_CLIENT_CMDS.len() as i32,
    cmds_index: S3_CLIENT_CMDS.as_ptr(),
    state: OS_BOTH,
    unit_bmp_id: 0,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 0,
    property_begin: core::ptr::null(),
    get_interface: None,
    element_count: 1,
    element_begin: HANDLE_ELEMENT.as_ptr(),
}];
