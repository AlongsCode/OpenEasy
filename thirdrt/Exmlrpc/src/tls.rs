//! TLS 1.3 / mTLS 安全传输配置模块（基于 Rustls 0.23 + Ring + tokio-rustls 0.26）。
//!
//! - 服务端：支持单向 TLS（服务端 PEM 证书链 + 私钥）及可选 mTLS 双向认证（提供客户端 CA PEM 路径时启用）。
//! - 客户端：支持内置 WebPKI 根证书、自定义 CA 根证书、开发期跳过证书校验、mTLS 客户端证书 + 私钥以及 SNI 主机名覆盖。

use std::fs::File;
use std::io::BufReader;
use std::net::IpAddr;
use std::sync::Arc;

use rustls::pki_types::{CertificateDer, PrivateKeyDer, ServerName};
use rustls::server::WebPkiClientVerifier;
use rustls::{ClientConfig, RootCertStore, ServerConfig};
use tokio_rustls::TlsAcceptor;

#[inline]
pub fn ensure_rustls_provider() {
    edk::tokio_rt::ensure_rustls_ring_provider();
}

#[inline]
#[allow(deprecated)]
fn ring_provider() -> Arc<rustls::crypto::CryptoProvider> {
    Arc::new(rustls::crypto::ring::default_provider())
}

fn load_certs_from_pem(path: &str) -> Result<Vec<CertificateDer<'static>>, String> {
    let file = File::open(path).map_err(|e| format!("打开证书文件失败 ({path}): {e}"))?;
    let mut reader = BufReader::new(file);
    let certs: Vec<CertificateDer<'static>> = rustls_pemfile::certs(&mut reader)
        .collect::<Result<_, _>>()
        .map_err(|e| format!("解析 PEM 证书失败 ({path}): {e}"))?;
    if certs.is_empty() {
        return Err(format!("PEM 证书文件为空或未包含有效证书: {path}"));
    }
    Ok(certs)
}

fn load_private_key_from_pem(path: &str) -> Result<PrivateKeyDer<'static>, String> {
    let file = File::open(path).map_err(|e| format!("打开私钥文件失败 ({path}): {e}"))?;
    let mut reader = BufReader::new(file);
    rustls_pemfile::private_key(&mut reader)
        .map_err(|e| format!("解析 PEM 私钥失败 ({path}): {e}"))?
        .ok_or_else(|| format!("PEM 私钥文件中未找到有效私钥: {path}"))
}

fn load_root_store_from_pem(path: &str) -> Result<RootCertStore, String> {
    let certs = load_certs_from_pem(path)?;
    let mut roots = RootCertStore::empty();
    let (added, _) = roots.add_parsable_certificates(certs);
    if added == 0 {
        return Err(format!("CA 证书文件中未包含可解析的根证书: {path}"));
    }
    Ok(roots)
}

/// 构造服务端 `TlsAcceptor`（优先协商 TLS 1.3；提供 `client_ca_path` 时启用 mTLS 客户端证书校验）。
pub fn build_server_tls_acceptor(
    cert_path: &str,
    key_path: &str,
    client_ca_path: Option<&str>,
) -> Result<TlsAcceptor, String> {
    ensure_rustls_provider();
    let cert_p = cert_path.trim();
    let key_p = key_path.trim();
    if cert_p.is_empty() || key_p.is_empty() {
        return Err("服务端证书文件路径与私钥文件路径不能为空".to_string());
    }
    let certs = load_certs_from_pem(cert_p)?;
    let key = load_private_key_from_pem(key_p)?;

    let provider = ring_provider();
    let cfg = if let Some(ca_p) = client_ca_path.map(str::trim).filter(|s| !s.is_empty()) {
        let ca_roots = load_root_store_from_pem(ca_p)?;
        let verifier = WebPkiClientVerifier::builder_with_provider(
            Arc::new(ca_roots),
            Arc::clone(&provider),
        )
        .build()
        .map_err(|e| format!("构造 mTLS 客户端证书校验器失败: {e}"))?;
        ServerConfig::builder_with_provider(provider)
            .with_safe_default_protocol_versions()
            .map_err(|e| format!("构造 mTLS 协议版本配置失败: {e}"))?
            .with_client_cert_verifier(verifier)
            .with_single_cert(certs, key)
            .map_err(|e| format!("构造 mTLS 服务端配置失败: {e}"))?
    } else {
        ServerConfig::builder_with_provider(provider)
            .with_safe_default_protocol_versions()
            .map_err(|e| format!("构造 TLS 协议版本配置失败: {e}"))?
            .with_no_client_auth()
            .with_single_cert(certs, key)
            .map_err(|e| format!("构造 TLS 服务端配置失败: {e}"))?
    };

    Ok(TlsAcceptor::from(Arc::new(cfg)))
}

#[derive(Debug)]
struct InsecureServerCertVerifier;

impl rustls::client::danger::ServerCertVerifier for InsecureServerCertVerifier {
    fn verify_server_cert(
        &self,
        _end_entity: &CertificateDer<'_>,
        _intermediates: &[CertificateDer<'_>],
        _server_name: &ServerName<'_>,
        _ocsp_response: &[u8],
        _now: rustls::pki_types::UnixTime,
    ) -> Result<rustls::client::danger::ServerCertVerified, rustls::Error> {
        Ok(rustls::client::danger::ServerCertVerified::assertion())
    }

    fn verify_tls12_signature(
        &self,
        _message: &[u8],
        _cert: &CertificateDer<'_>,
        _dss: &rustls::DigitallySignedStruct,
    ) -> Result<rustls::client::danger::HandshakeSignatureValid, rustls::Error> {
        Ok(rustls::client::danger::HandshakeSignatureValid::assertion())
    }

    fn verify_tls13_signature(
        &self,
        _message: &[u8],
        _cert: &CertificateDer<'_>,
        _dss: &rustls::DigitallySignedStruct,
    ) -> Result<rustls::client::danger::HandshakeSignatureValid, rustls::Error> {
        Ok(rustls::client::danger::HandshakeSignatureValid::assertion())
    }

    fn supported_verify_schemes(&self) -> Vec<rustls::SignatureScheme> {
        ring_provider()
            .signature_verification_algorithms
            .supported_schemes()
    }
}

pub struct ClientTlsState {
    pub config: Arc<ClientConfig>,
    pub sni_override: Option<ServerName<'static>>,
}

impl ClientTlsState {
    pub fn resolve_server_name(&self, host: &str) -> Result<ServerName<'static>, (i32, String)> {
        if let Some(ref sni) = self.sni_override {
            return Ok(sni.clone());
        }
        parse_server_name(host).map_err(|e| (400, e))
    }
}

pub fn parse_server_name(raw: &str) -> Result<ServerName<'static>, String> {
    let trimmed = raw.trim();
    let unbracketed = trimmed
        .strip_prefix('[')
        .and_then(|s| s.strip_suffix(']'))
        .unwrap_or(trimmed);
    if unbracketed.is_empty() {
        return Err("TLS SNI 主机名不能为空".to_string());
    }
    if let Ok(ip) = unbracketed.parse::<IpAddr>() {
        return Ok(ServerName::IpAddress(ip.into()));
    }
    ServerName::try_from(unbracketed.to_owned())
        .map_err(|_| format!("无效的 TLS SNI 主机名: {raw}"))
}

/// 构造客户端 TLS / mTLS 配置状态。
pub fn build_client_tls_state(
    ca_cert_path: Option<&str>,
    skip_verify: bool,
    client_cert_path: Option<&str>,
    client_key_path: Option<&str>,
    sni_hostname: Option<&str>,
) -> Result<Arc<ClientTlsState>, String> {
    ensure_rustls_provider();

    let sni_override = match sni_hostname.map(str::trim).filter(|s| !s.is_empty()) {
        Some(sni) => Some(parse_server_name(sni)?),
        None => None,
    };

    let cli_cert_p = client_cert_path.map(str::trim).filter(|s| !s.is_empty());
    let cli_key_p = client_key_path.map(str::trim).filter(|s| !s.is_empty());
    let client_identity = match (cli_cert_p, cli_key_p) {
        (Some(cp), Some(kp)) => Some((load_certs_from_pem(cp)?, load_private_key_from_pem(kp)?)),
        (None, None) => None,
        _ => {
            return Err(
                "配置 mTLS 客户端认证时必须同时提供客户端证书路径与客户端私钥路径".to_string(),
            )
        }
    };

    let provider = ring_provider();
    let cfg = if skip_verify {
        let builder = ClientConfig::builder_with_provider(provider)
            .with_safe_default_protocol_versions()
            .map_err(|e| format!("构造客户端 TLS 协议版本配置失败: {e}"))?
            .dangerous()
            .with_custom_certificate_verifier(Arc::new(InsecureServerCertVerifier));
        match client_identity {
            Some((certs, key)) => builder
                .with_client_auth_cert(certs, key)
                .map_err(|e| format!("配置 mTLS 客户端证书失败: {e}"))?,
            None => builder.with_no_client_auth(),
        }
    } else {
        let roots = match ca_cert_path.map(str::trim).filter(|s| !s.is_empty()) {
            Some(ca_p) => load_root_store_from_pem(ca_p)?,
            None => {
                let mut store = RootCertStore::empty();
                store.extend(webpki_roots::TLS_SERVER_ROOTS.iter().cloned());
                store
            }
        };
        let builder = ClientConfig::builder_with_provider(provider)
            .with_safe_default_protocol_versions()
            .map_err(|e| format!("构造客户端 TLS 协议版本配置失败: {e}"))?
            .with_root_certificates(roots);
        match client_identity {
            Some((certs, key)) => builder
                .with_client_auth_cert(certs, key)
                .map_err(|e| format!("配置 mTLS 客户端证书失败: {e}"))?,
            None => builder.with_no_client_auth(),
        }
    };

    Ok(Arc::new(ClientTlsState {
        config: Arc::new(cfg),
        sni_override,
    }))
}
