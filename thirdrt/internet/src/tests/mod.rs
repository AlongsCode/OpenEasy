//! `internet` 支持库集成与 ABI 单元测试入口（按协议与能力域拆分）。

mod abi_metadata;
mod grpc;
mod harness;
mod http_client;
mod http_server;
mod legacy_and_mail_ftp;
mod redis_distributed;
mod utilities;
mod websocket;
