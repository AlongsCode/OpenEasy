//! 纯 Rust NATS Core + JetStream 线协议解析器、编码器、URL 配置与主题匹配引擎。
//!
//! 完整支持 NATS 客户端协议：
//! - 服务端帧：`INFO`、`MSG`、`HMSG`、`PING`、`PONG`、`+OK`、`-ERR`
//! - 客户端帧：`CONNECT`、`PUB`、`HPUB`、`SUB`、`UNSUB`、`PING`、`PONG`
//! - NATS/1.0 消息头状态行解析（404 / 408 / 503 / 100 等 JetStream 状态码与键值头）
//! - URL 解析：`nats://`、`tls://`、`nats+tls://`、token / user:pass 认证、多节点、自定义 CA/mTLS PEM 参数
//! - NATS 主题通配符匹配（`*` 单段通配，`>` 尾部多段通配）

use std::fmt;

mod config;
mod types;
mod wire;

pub use config::{parse_nats_url, NatsConfig, ServerEndpoint};
pub use types::{parse_js_ack_sequence, NatsHeaders, NatsMessage, ServerInfo, ServerOp};
pub use wire::{
    encode_connect, encode_hpub, encode_ping, encode_pong, encode_pub, encode_sub, encode_unsub,
    nats_subject_match, read_server_op, validate_subject, validate_token,
};

// ============================================================================
// Unified Error Type
// ============================================================================

#[derive(Clone, Debug)]
pub struct EmqError {
    pub code: i32,
    pub message: String,
    pub is_io: bool,
}

impl EmqError {
    pub fn io(msg: impl Into<String>) -> Self {
        Self {
            code: -101,
            message: msg.into(),
            is_io: true,
        }
    }

    pub fn timeout(msg: impl Into<String>) -> Self {
        Self {
            code: -102,
            message: msg.into(),
            is_io: true,
        }
    }

    pub fn protocol(msg: impl Into<String>) -> Self {
        Self {
            code: -103,
            message: msg.into(),
            is_io: true,
        }
    }

    pub fn server(msg: impl Into<String>) -> Self {
        Self {
            code: -104,
            message: msg.into(),
            is_io: false,
        }
    }

    pub fn invalid(msg: impl Into<String>) -> Self {
        Self {
            code: -105,
            message: msg.into(),
            is_io: false,
        }
    }

    pub fn not_connected() -> Self {
        Self {
            code: -106,
            message: "消息队列客户端尚未连接或连接已关闭".to_string(),
            is_io: true,
        }
    }

    pub fn no_responders(subject: &str) -> Self {
        Self {
            code: -107,
            message: format!("主题「{subject}」没有可用的响应者 (503 No Responders)"),
            is_io: false,
        }
    }

    pub fn jetstream(code: i32, msg: impl Into<String>) -> Self {
        Self {
            code: if code == 0 { -108 } else { code },
            message: msg.into(),
            is_io: false,
        }
    }
}

impl fmt::Display for EmqError {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(f, "{}", self.message)
    }
}

impl std::error::Error for EmqError {}
