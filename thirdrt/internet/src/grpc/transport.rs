//! HTTP/2 gRPC 响应体（精确输出 DATA + HTTP/2 TRAILERS）与 Rustls ALPN `h2` 传输辅助。

use core::convert::Infallible;
use core::pin::Pin;
use core::task::{Context, Poll};
use std::fs::File;
use std::io::BufReader;
use std::sync::{Arc, OnceLock};

use bytes::Bytes;
use http::header::{HeaderMap, HeaderName, HeaderValue};
use http::{Response, StatusCode, Version};
use hyper::body::{Body, Frame};
use rustls::pki_types::ServerName;
use tokio_rustls::TlsAcceptor;

use crate::runtime::ensure_rustls_provider;

use super::wire::{encode_grpc_frame, grpc_percent_encode, GRPC_INTERNAL, GRPC_UNKNOWN};

pub(super) struct GrpcBody {
    pub(super) data: Option<Bytes>,
    pub(super) trailers: Option<HeaderMap>,
}

impl Body for GrpcBody {
    type Data = Bytes;
    type Error = Infallible;

    fn poll_frame(
        mut self: Pin<&mut Self>,
        _cx: &mut Context<'_>,
    ) -> Poll<Option<Result<Frame<Self::Data>, Self::Error>>> {
        if let Some(d) = self.data.take() {
            if !d.is_empty() {
                return Poll::Ready(Some(Ok(Frame::data(d))));
            }
        }
        if let Some(t) = self.trailers.take() {
            if !t.is_empty() {
                return Poll::Ready(Some(Ok(Frame::trailers(t))));
            }
        }
        Poll::Ready(None)
    }

    fn is_end_stream(&self) -> bool {
        let no_data = self.data.as_ref().map_or(true, |d| d.is_empty());
        let no_trailers = self.trailers.as_ref().map_or(true, |t| t.is_empty());
        no_data && no_trailers
    }
}

pub(super) fn build_grpc_ok_response(payload: &[u8]) -> Response<GrpcBody> {
    let frame = match encode_grpc_frame(payload, false) {
        Ok(f) => f,
        Err(e) => return build_grpc_error_response(GRPC_INTERNAL, &e),
    };
    let mut trailers = HeaderMap::new();
    trailers.insert(
        HeaderName::from_static("grpc-status"),
        HeaderValue::from_static("0"),
    );
    let mut resp = Response::new(GrpcBody {
        data: Some(Bytes::from(frame)),
        trailers: Some(trailers),
    });
    *resp.status_mut() = StatusCode::OK;
    *resp.version_mut() = Version::HTTP_2;
    let headers = resp.headers_mut();
    headers.insert(
        HeaderName::from_static("content-type"),
        HeaderValue::from_static("application/grpc"),
    );
    headers.insert(
        HeaderName::from_static("grpc-encoding"),
        HeaderValue::from_static("identity"),
    );
    resp
}

pub(super) fn build_grpc_error_response(code: i32, msg: &str) -> Response<GrpcBody> {
    let norm_code = if code == 0 { GRPC_UNKNOWN } else { code };
    let mut trailers = HeaderMap::new();
    if let Ok(v) = HeaderValue::from_str(&norm_code.to_string()) {
        trailers.insert(HeaderName::from_static("grpc-status"), v);
    } else {
        trailers.insert(
            HeaderName::from_static("grpc-status"),
            HeaderValue::from_static("2"),
        );
    }
    if !msg.is_empty() {
        let encoded = grpc_percent_encode(msg);
        if let Ok(v) = HeaderValue::from_str(&encoded) {
            trailers.insert(HeaderName::from_static("grpc-message"), v);
        }
    }
    let mut resp = Response::new(GrpcBody {
        data: None,
        trailers: Some(trailers),
    });
    *resp.status_mut() = StatusCode::OK;
    *resp.version_mut() = Version::HTTP_2;
    resp.headers_mut().insert(
        HeaderName::from_static("content-type"),
        HeaderValue::from_static("application/grpc"),
    );
    resp
}

pub(super) fn load_h2_tls_acceptor(cert_path: &str, key_path: &str) -> Result<TlsAcceptor, String> {
    ensure_rustls_provider();
    let cert_file = File::open(cert_path).map_err(|e| format!("打开证书文件失败: {e}"))?;
    let mut cert_reader = BufReader::new(cert_file);
    let certs: Vec<_> = rustls_pemfile::certs(&mut cert_reader)
        .collect::<Result<_, _>>()
        .map_err(|e| format!("解析证书 PEM 失败: {e}"))?;
    if certs.is_empty() {
        return Err("证书 PEM 文件为空".to_string());
    }

    let key_file = File::open(key_path).map_err(|e| format!("打开私钥文件失败: {e}"))?;
    let mut key_reader = BufReader::new(key_file);
    let key = rustls_pemfile::private_key(&mut key_reader)
        .map_err(|e| format!("解析私钥 PEM 失败: {e}"))?
        .ok_or_else(|| "私钥 PEM 文件中未找到有效私钥".to_string())?;

    let mut cfg = rustls::ServerConfig::builder()
        .with_no_client_auth()
        .with_single_cert(certs, key)
        .map_err(|e| format!("构造 TLS 服务端配置失败: {e}"))?;
    cfg.alpn_protocols = vec![b"h2".to_vec()];
    Ok(TlsAcceptor::from(Arc::new(cfg)))
}

#[derive(Debug)]
struct GrpcInsecureCertVerifier;

impl rustls::client::danger::ServerCertVerifier for GrpcInsecureCertVerifier {
    fn verify_server_cert(
        &self,
        _end_entity: &rustls::pki_types::CertificateDer<'_>,
        _intermediates: &[rustls::pki_types::CertificateDer<'_>],
        _server_name: &ServerName<'_>,
        _ocsp_response: &[u8],
        _now: rustls::pki_types::UnixTime,
    ) -> Result<rustls::client::danger::ServerCertVerified, rustls::Error> {
        Ok(rustls::client::danger::ServerCertVerified::assertion())
    }

    fn verify_tls12_signature(
        &self,
        _message: &[u8],
        _cert: &rustls::pki_types::CertificateDer<'_>,
        _dss: &rustls::DigitallySignedStruct,
    ) -> Result<rustls::client::danger::HandshakeSignatureValid, rustls::Error> {
        Ok(rustls::client::danger::HandshakeSignatureValid::assertion())
    }

    fn verify_tls13_signature(
        &self,
        _message: &[u8],
        _cert: &rustls::pki_types::CertificateDer<'_>,
        _dss: &rustls::DigitallySignedStruct,
    ) -> Result<rustls::client::danger::HandshakeSignatureValid, rustls::Error> {
        Ok(rustls::client::danger::HandshakeSignatureValid::assertion())
    }

    fn supported_verify_schemes(&self) -> Vec<rustls::SignatureScheme> {
        #[allow(deprecated)]
        rustls::crypto::ring::default_provider()
            .signature_verification_algorithms
            .supported_schemes()
    }
}

pub(super) fn build_h2_tls_client_config(insecure: bool) -> Arc<rustls::ClientConfig> {
    ensure_rustls_provider();
    if insecure {
        static INSECURE_H2: OnceLock<Arc<rustls::ClientConfig>> = OnceLock::new();
        return Arc::clone(INSECURE_H2.get_or_init(|| {
            let mut cfg = rustls::ClientConfig::builder()
                .dangerous()
                .with_custom_certificate_verifier(Arc::new(GrpcInsecureCertVerifier))
                .with_no_client_auth();
            cfg.alpn_protocols = vec![b"h2".to_vec()];
            Arc::new(cfg)
        }));
    }
    static SECURE_H2: OnceLock<Arc<rustls::ClientConfig>> = OnceLock::new();
    Arc::clone(SECURE_H2.get_or_init(|| {
        let mut roots = rustls::RootCertStore::empty();
        roots.extend(webpki_roots::TLS_SERVER_ROOTS.iter().cloned());
        let mut cfg = rustls::ClientConfig::builder()
            .with_root_certificates(roots)
            .with_no_client_auth();
        cfg.alpn_protocols = vec![b"h2".to_vec()];
        Arc::new(cfg)
    }))
}

pub(super) fn normalize_listen_addr(raw: &str) -> String {
    let s = raw.trim();
    if s.is_empty() {
        return "0.0.0.0:50051".to_string();
    }
    if s.starts_with(':') {
        return format!("0.0.0.0{s}");
    }
    if s.chars().all(|c| c.is_ascii_digit()) {
        return format!("0.0.0.0:{s}");
    }
    s.to_string()
}
