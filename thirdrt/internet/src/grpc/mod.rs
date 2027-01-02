//! 原生 HTTP/2 gRPC 协议引擎（服务端 + 客户端 + Protobuf Wire ↔ `ReflectStructDesc` v2 桥接
//! + 基于 EDK `AttrSchema` v2 `hook_cmd_slot` 的 `@gRPC服务` / `@gRPC方法` 启动期自动挂载）。
//!
//! 零重型 proc-macro 依赖，完全复用 `internet` 现有 Hyper 1.x HTTP/2、Rustls 0.23（ALPN `h2`）、
//! `flate2` gzip 压缩与单例 Tokio 异步运行时。

mod client;
mod pb_decode;
mod pb_encode;
mod registry;
mod server;
mod transport;
mod wire;

pub use client::GrpcClientInner;
pub use pb_decode::{alloc_and_decode_pb_struct, decode_pb_struct_arg, release_pb_struct_ptr};
pub use pb_encode::{encode_pb_struct_arg, encode_pb_struct_ptr};
#[cfg(test)]
pub use registry::clear_global_grpc_handlers_for_test;
pub use registry::{
    global_grpc_method_count, normalize_grpc_path, register_grpc_hook, CustomGrpcHandlerFn,
    GrpcAutoMethod, GrpcHandler, GrpcParamSpec,
};
pub use server::GrpcServerInner;
pub use wire::{
    decode_grpc_frame, decode_grpc_frame_with_encoding, encode_grpc_frame, grpc_percent_decode,
    grpc_percent_encode, map_error_code_to_grpc_status, GRPC_ABORTED, GRPC_ALREADY_EXISTS,
    GRPC_CANCELLED, GRPC_DATA_LOSS, GRPC_DEADLINE_EXCEEDED, GRPC_FAILED_PRECONDITION,
    GRPC_INTERNAL, GRPC_INVALID_ARGUMENT, GRPC_NOT_FOUND, GRPC_OK, GRPC_OUT_OF_RANGE,
    GRPC_PERMISSION_DENIED, GRPC_RESOURCE_EXHAUSTED, GRPC_UNAUTHENTICATED, GRPC_UNAVAILABLE,
    GRPC_UNIMPLEMENTED, GRPC_UNKNOWN, MAX_GRPC_MESSAGE_BYTES,
};
