//! `HTTP客户端` 类方法（槽位 41..=53、104..=126、325、340）。

mod config;
mod requests;
mod transfer;

pub use config::*;
pub use requests::*;
pub use transfer::*;

crate::define_arc_lifecycle! {
    ty: crate::http_client::HttpClientInner,
    init: crate::http_client::HttpClientInner::new(),
    ctor: ("_HTTP客户端构造", "HttpClientCtor", "构造 HTTP客户端 对象。", "internet_fnHttpClientCtor"),
    dtor: ("_HTTP客户端析构", "HttpClientDtor", "析构 HTTP客户端 对象。", "internet_fnHttpClientDtor"),
    copy: ("_HTTP客户端拷贝", "HttpClientCopy", "拷贝 HTTP客户端 对象引用。", "internet_fnHttpClientCopy", [edk::edk_arg!("源对象", SDT_ALL, ArgState::NONE, "源 HTTP客户端")]),
}

fn ensure_client(self_arg: &edk::abi::MDataInf) -> std::sync::Arc<crate::http_client::HttpClientInner> {
    crate::runtime::ensure_arc_slot(self_arg, || crate::http_client::HttpClientInner::new())
}

fn post_compat_ct(ct: &str, body: &[u8], kind: crate::runtime::BodyKind) -> String {
    if !ct.is_empty() {
        return ct.to_string();
    }
    if kind == crate::runtime::BodyKind::Text {
        let trimmed = std::str::from_utf8(body).unwrap_or("").trim_start();
        if trimmed.starts_with('{') || trimmed.starts_with('[') {
            return "application/json; charset=utf-8".to_string();
        }
    }
    String::new()
}
