//! 摘要、对称/非对称加解密、JWT 与编码工具（网络加解密）。

use std::sync::RwLock;
use std::time::{SystemTime, UNIX_EPOCH};

use aes::Aes256;
use aes_gcm::aead::{Aead, Payload};
use aes_gcm::{Aes256Gcm, Nonce};
use base64::engine::general_purpose::{STANDARD as B64_STD, URL_SAFE_NO_PAD as B64_URL};
use base64::Engine as _;
use cipher::block_padding::Pkcs7;
use cipher::{BlockDecryptMut, BlockEncryptMut, KeyIvInit};
use hmac::{Hmac, Mac};
use md5::Md5;
use rand::rngs::OsRng;
use rand::RngCore;
use rsa::pkcs1::{DecodeRsaPrivateKey, DecodeRsaPublicKey};
use rsa::pkcs8::{DecodePrivateKey, DecodePublicKey, EncodePrivateKey, EncodePublicKey, LineEnding};
use rsa::{Oaep, Pkcs1v15Sign, RsaPrivateKey, RsaPublicKey};
use sha1::Sha1;
use sha2::{Digest, Sha256, Sha384, Sha512};

type HmacSha256 = Hmac<Sha256>;
type HmacSha384 = Hmac<Sha384>;
type HmacSha512 = Hmac<Sha512>;
type Aes256CbcEnc = cbc::Encryptor<Aes256>;
type Aes256CbcDec = cbc::Decryptor<Aes256>;

pub struct NetCryptoInner {
    last_error: RwLock<String>,
}

impl NetCryptoInner {
    pub fn new() -> Self {
        Self {
            last_error: RwLock::new(String::new()),
        }
    }

    fn set_err(&self, e: &str) {
        *self.last_error.write().unwrap_or_else(|er| er.into_inner()) = e.to_string();
    }

    pub fn last_error(&self) -> String {
        self.last_error.read().unwrap_or_else(|e| e.into_inner()).clone()
    }

    pub fn md5(&self, data: &[u8]) -> String {
        self.set_err("");
        hex::encode(Md5::digest(data))
    }

    pub fn sha1(&self, data: &[u8]) -> String {
        self.set_err("");
        hex::encode(Sha1::digest(data))
    }

    pub fn sha256(&self, data: &[u8]) -> String {
        self.set_err("");
        hex::encode(Sha256::digest(data))
    }

    pub fn sha512(&self, data: &[u8]) -> String {
        self.set_err("");
        hex::encode(Sha512::digest(data))
    }

    pub fn hmac_sha256(&self, data: &[u8], key: &[u8]) -> String {
        match HmacSha256::new_from_slice(key) {
            Ok(mut mac) => {
                mac.update(data);
                self.set_err("");
                hex::encode(mac.finalize().into_bytes())
            }
            Err(e) => {
                self.set_err(&format!("HMAC-SHA256 失败: {e}"));
                String::new()
            }
        }
    }

    pub fn hmac_sha512(&self, data: &[u8], key: &[u8]) -> String {
        match HmacSha512::new_from_slice(key) {
            Ok(mut mac) => {
                mac.update(data);
                self.set_err("");
                hex::encode(mac.finalize().into_bytes())
            }
            Err(e) => {
                self.set_err(&format!("HMAC-SHA512 失败: {e}"));
                String::new()
            }
        }
    }

    /// Derives a 32-byte AES-256 key (uses raw key directly if exactly 32 bytes, else SHA-256).
    fn derive_aes256_key(key: &[u8]) -> [u8; 32] {
        if key.len() == 32 {
            let mut k = [0u8; 32];
            k.copy_from_slice(key);
            k
        } else {
            let h = Sha256::digest(key);
            let mut k = [0u8; 32];
            k.copy_from_slice(&h);
            k
        }
    }

    /// AES-256-GCM AEAD encryption. Output is Base64(`12B nonce || ciphertext || 16B tag`).
    pub fn aes_gcm_encrypt(&self, plaintext: &[u8], key: &[u8], aad: &[u8]) -> String {
        let k = Self::derive_aes256_key(key);
        let cipher = <Aes256Gcm as aes_gcm::KeyInit>::new_from_slice(&k).expect("32-byte key");
        let mut nonce_bytes = [0u8; 12];
        OsRng.fill_bytes(&mut nonce_bytes);
        let nonce = Nonce::from_slice(&nonce_bytes);
        match cipher.encrypt(nonce, Payload { msg: plaintext, aad }) {
            Ok(ct) => {
                let mut combined = Vec::with_capacity(12 + ct.len());
                combined.extend_from_slice(&nonce_bytes);
                combined.extend_from_slice(&ct);
                self.set_err("");
                B64_STD.encode(combined)
            }
            Err(e) => {
                self.set_err(&format!("AES-GCM 加密失败: {e}"));
                String::new()
            }
        }
    }

    pub fn aes_gcm_decrypt(&self, b64_cipher: &str, key: &[u8], aad: &[u8]) -> Option<Vec<u8>> {
        let combined = match B64_STD.decode(b64_cipher.trim()) {
            Ok(b) => b,
            Err(e) => {
                self.set_err(&format!("Base64 解码失败: {e}"));
                return None;
            }
        };
        if combined.len() < 12 + 16 {
            self.set_err("AES-GCM 密文长度不足");
            return None;
        }
        let k = Self::derive_aes256_key(key);
        let cipher = <Aes256Gcm as aes_gcm::KeyInit>::new_from_slice(&k).expect("32-byte key");
        let nonce = Nonce::from_slice(&combined[..12]);
        match cipher.decrypt(nonce, Payload { msg: &combined[12..], aad }) {
            Ok(pt) => {
                self.set_err("");
                Some(pt)
            }
            Err(_) => {
                self.set_err("AES-GCM 解密或认证标签校验失败");
                None
            }
        }
    }

    /// AES-256-CBC (PKCS#7). If `iv` is empty, generates a random 16B IV and prepends it before Base64.
    pub fn aes_cbc_encrypt(&self, plaintext: &[u8], key: &[u8], iv: &[u8]) -> String {
        let k = Self::derive_aes256_key(key);
        let prepend_iv = iv.is_empty();
        let mut iv_bytes = [0u8; 16];
        if prepend_iv {
            OsRng.fill_bytes(&mut iv_bytes);
        } else if iv.len() >= 16 {
            iv_bytes.copy_from_slice(&iv[..16]);
        } else {
            iv_bytes[..iv.len()].copy_from_slice(iv);
        }
        let enc = Aes256CbcEnc::new(&k.into(), &iv_bytes.into());
        let mut buf = vec![0u8; plaintext.len() + 16];
        buf[..plaintext.len()].copy_from_slice(plaintext);
        let ct = match enc.encrypt_padded_mut::<Pkcs7>(&mut buf, plaintext.len()) {
            Ok(slice) => slice.to_vec(),
            Err(_) => {
                self.set_err("AES-CBC 加密填充失败");
                return String::new();
            }
        };
        self.set_err("");
        if prepend_iv {
            let mut out = Vec::with_capacity(16 + ct.len());
            out.extend_from_slice(&iv_bytes);
            out.extend_from_slice(&ct);
            B64_STD.encode(out)
        } else {
            B64_STD.encode(ct)
        }
    }

    pub fn aes_cbc_decrypt(&self, b64_cipher: &str, key: &[u8], iv: &[u8]) -> Option<Vec<u8>> {
        let raw = match B64_STD.decode(b64_cipher.trim()) {
            Ok(b) => b,
            Err(e) => {
                self.set_err(&format!("Base64 解码失败: {e}"));
                return None;
            }
        };
        let k = Self::derive_aes256_key(key);
        let (iv_bytes, ct_slice) = if iv.is_empty() {
            if raw.len() < 32 {
                self.set_err("AES-CBC 密文长度不足");
                return None;
            }
            let mut iv_b = [0u8; 16];
            iv_b.copy_from_slice(&raw[..16]);
            (iv_b, &raw[16..])
        } else {
            let mut iv_b = [0u8; 16];
            if iv.len() >= 16 {
                iv_b.copy_from_slice(&iv[..16]);
            } else {
                iv_b[..iv.len()].copy_from_slice(iv);
            }
            (iv_b, raw.as_slice())
        };
        let mut buf = ct_slice.to_vec();
        let dec = Aes256CbcDec::new(&k.into(), &iv_bytes.into());
        match dec.decrypt_padded_mut::<Pkcs7>(&mut buf) {
            Ok(pt) => {
                self.set_err("");
                Some(pt.to_vec())
            }
            Err(_) => {
                self.set_err("AES-CBC 解密或 PKCS7 填充校验失败");
                None
            }
        }
    }

    pub fn generate_rsa_keypair(&self, bits: usize) -> Option<(String, String)> {
        let bits = match bits {
            1024 | 2048 | 3072 | 4096 => bits,
            _ => 2048,
        };
        let priv_key = match RsaPrivateKey::new(&mut OsRng, bits) {
            Ok(k) => k,
            Err(e) => {
                self.set_err(&format!("RSA 密钥生成失败: {e}"));
                return None;
            }
        };
        let pub_key = RsaPublicKey::from(&priv_key);
        let priv_pem = match priv_key.to_pkcs8_pem(LineEnding::LF) {
            Ok(p) => p.to_string(),
            Err(e) => {
                self.set_err(&format!("RSA 私钥编码失败: {e}"));
                return None;
            }
        };
        let pub_pem = match pub_key.to_public_key_pem(LineEnding::LF) {
            Ok(p) => p,
            Err(e) => {
                self.set_err(&format!("RSA 公钥编码失败: {e}"));
                return None;
            }
        };
        self.set_err("");
        Some((pub_pem, priv_pem))
    }

    fn parse_public_pem(pem: &str) -> Result<RsaPublicKey, String> {
        RsaPublicKey::from_public_key_pem(pem)
            .or_else(|_| RsaPublicKey::from_pkcs1_pem(pem))
            .map_err(|e| format!("无效 RSA 公钥 PEM: {e}"))
    }

    fn parse_private_pem(pem: &str) -> Result<RsaPrivateKey, String> {
        RsaPrivateKey::from_pkcs8_pem(pem)
            .or_else(|_| RsaPrivateKey::from_pkcs1_pem(pem))
            .map_err(|e| format!("无效 RSA 私钥 PEM: {e}"))
    }

    pub fn rsa_encrypt(&self, plaintext: &[u8], pub_pem: &str) -> String {
        let pub_key = match Self::parse_public_pem(pub_pem) {
            Ok(k) => k,
            Err(e) => {
                self.set_err(&e);
                return String::new();
            }
        };
        match pub_key.encrypt(&mut OsRng, Oaep::new::<Sha256>(), plaintext) {
            Ok(ct) => {
                self.set_err("");
                B64_STD.encode(ct)
            }
            Err(e) => {
                self.set_err(&format!("RSA 加密失败: {e}"));
                String::new()
            }
        }
    }

    pub fn rsa_decrypt(&self, b64_cipher: &str, priv_pem: &str) -> Option<Vec<u8>> {
        let priv_key = match Self::parse_private_pem(priv_pem) {
            Ok(k) => k,
            Err(e) => {
                self.set_err(&e);
                return None;
            }
        };
        let ct = match B64_STD.decode(b64_cipher.trim()) {
            Ok(b) => b,
            Err(e) => {
                self.set_err(&format!("Base64 解码失败: {e}"));
                return None;
            }
        };
        match priv_key.decrypt(Oaep::new::<Sha256>(), &ct) {
            Ok(pt) => {
                self.set_err("");
                Some(pt)
            }
            Err(e) => {
                self.set_err(&format!("RSA 解密失败: {e}"));
                None
            }
        }
    }

    pub fn rsa_sign(&self, data: &[u8], priv_pem: &str) -> String {
        let priv_key = match Self::parse_private_pem(priv_pem) {
            Ok(k) => k,
            Err(e) => {
                self.set_err(&e);
                return String::new();
            }
        };
        let digest = Sha256::digest(data);
        match priv_key.sign(Pkcs1v15Sign::new::<Sha256>(), &digest) {
            Ok(sig) => {
                self.set_err("");
                B64_STD.encode(sig)
            }
            Err(e) => {
                self.set_err(&format!("RSA 签名失败: {e}"));
                String::new()
            }
        }
    }

    pub fn rsa_verify(&self, data: &[u8], sig_b64: &str, pub_pem: &str) -> bool {
        let pub_key = match Self::parse_public_pem(pub_pem) {
            Ok(k) => k,
            Err(e) => {
                self.set_err(&e);
                return false;
            }
        };
        let sig = match B64_STD.decode(sig_b64.trim()) {
            Ok(b) => b,
            Err(e) => {
                self.set_err(&format!("签名 Base64 解码失败: {e}"));
                return false;
            }
        };
        let digest = Sha256::digest(data);
        match pub_key.verify(Pkcs1v15Sign::new::<Sha256>(), &digest, &sig) {
            Ok(()) => {
                self.set_err("");
                true
            }
            Err(_) => {
                self.set_err("RSA 验签未通过");
                false
            }
        }
    }

    /// RFC 7519 JWT signing supporting `HS256`, `HS384`, `HS512`, and `RS256`.
    pub fn jwt_sign(&self, payload_json: &str, secret_or_pem: &str, exp_secs: i64, alg: &str) -> String {
        let alg_up = if alg.trim().is_empty() {
            "HS256".to_string()
        } else {
            alg.trim().to_ascii_uppercase()
        };
        let mut claims: serde_json::Value = match serde_json::from_str(payload_json) {
            Ok(v @ serde_json::Value::Object(_)) => v,
            _ => serde_json::json!({}),
        };
        let now = SystemTime::now()
            .duration_since(UNIX_EPOCH)
            .map(|d| d.as_secs() as i64)
            .unwrap_or(0);
        if let Some(obj) = claims.as_object_mut() {
            obj.entry("iat").or_insert_with(|| serde_json::json!(now));
            if exp_secs > 0 && !obj.contains_key("exp") {
                obj.insert("exp".to_string(), serde_json::json!(now + exp_secs));
            }
        }
        let header_json = format!("{{\"alg\":\"{alg_up}\",\"typ\":\"JWT\"}}");
        let h_b64 = B64_URL.encode(header_json.as_bytes());
        let p_b64 = B64_URL.encode(claims.to_string().as_bytes());
        let signing_input = format!("{h_b64}.{p_b64}");

        let sig_bytes = match alg_up.as_str() {
            "HS256" => {
                let Ok(mut mac) = HmacSha256::new_from_slice(secret_or_pem.as_bytes()) else {
                    self.set_err("JWT HS256 密钥无效");
                    return String::new();
                };
                mac.update(signing_input.as_bytes());
                mac.finalize().into_bytes().to_vec()
            }
            "HS384" => {
                let Ok(mut mac) = HmacSha384::new_from_slice(secret_or_pem.as_bytes()) else {
                    self.set_err("JWT HS384 密钥无效");
                    return String::new();
                };
                mac.update(signing_input.as_bytes());
                mac.finalize().into_bytes().to_vec()
            }
            "HS512" => {
                let Ok(mut mac) = HmacSha512::new_from_slice(secret_or_pem.as_bytes()) else {
                    self.set_err("JWT HS512 密钥无效");
                    return String::new();
                };
                mac.update(signing_input.as_bytes());
                mac.finalize().into_bytes().to_vec()
            }
            "RS256" => {
                let priv_key = match Self::parse_private_pem(secret_or_pem) {
                    Ok(k) => k,
                    Err(e) => {
                        self.set_err(&e);
                        return String::new();
                    }
                };
                let digest = Sha256::digest(signing_input.as_bytes());
                match priv_key.sign(Pkcs1v15Sign::new::<Sha256>(), &digest) {
                    Ok(s) => s,
                    Err(e) => {
                        self.set_err(&format!("JWT RS256 签名失败: {e}"));
                        return String::new();
                    }
                }
            }
            _ => {
                self.set_err(&format!("不支持的 JWT 算法: {alg_up}"));
                return String::new();
            }
        };

        self.set_err("");
        format!("{signing_input}.{}", B64_URL.encode(sig_bytes))
    }

    /// RFC 7519 JWT verification (`HS256`/`HS384`/`HS512`/`RS256`), checks signature + `exp` + `nbf`.
    pub fn jwt_verify(&self, token: &str, secret_or_pem: &str, expected_alg: &str) -> Option<String> {
        let parts: Vec<&str> = token.trim().split('.').collect();
        if parts.len() != 3 {
            self.set_err("JWT 格式错误（应为三段点分隔）");
            return None;
        }
        let header_bytes = match B64_URL.decode(parts[0]) {
            Ok(b) => b,
            Err(_) => {
                self.set_err("JWT Header 解码失败");
                return None;
            }
        };
        let header_val: serde_json::Value = match serde_json::from_slice(&header_bytes) {
            Ok(v) => v,
            Err(_) => {
                self.set_err("JWT Header 非法 JSON");
                return None;
            }
        };
        let token_alg = header_val
            .get("alg")
            .and_then(|v| v.as_str())
            .unwrap_or("")
            .to_ascii_uppercase();
        let alg = if expected_alg.trim().is_empty() {
            token_alg.clone()
        } else {
            let exp_up = expected_alg.trim().to_ascii_uppercase();
            if token_alg != exp_up {
                self.set_err(&format!("JWT 算法不匹配: 期望 {exp_up}, 实际 {token_alg}"));
                return None;
            }
            exp_up
        };

        let sig = match B64_URL.decode(parts[2]) {
            Ok(b) => b,
            Err(_) => {
                self.set_err("JWT 签名段解码失败");
                return None;
            }
        };
        let signing_input = format!("{}.{}", parts[0], parts[1]);

        let sig_ok = match alg.as_str() {
            "HS256" => HmacSha256::new_from_slice(secret_or_pem.as_bytes())
                .map(|mut m| {
                    m.update(signing_input.as_bytes());
                    m.verify_slice(&sig).is_ok()
                })
                .unwrap_or(false),
            "HS384" => HmacSha384::new_from_slice(secret_or_pem.as_bytes())
                .map(|mut m| {
                    m.update(signing_input.as_bytes());
                    m.verify_slice(&sig).is_ok()
                })
                .unwrap_or(false),
            "HS512" => HmacSha512::new_from_slice(secret_or_pem.as_bytes())
                .map(|mut m| {
                    m.update(signing_input.as_bytes());
                    m.verify_slice(&sig).is_ok()
                })
                .unwrap_or(false),
            "RS256" => match Self::parse_public_pem(secret_or_pem) {
                Ok(pk) => {
                    let digest = Sha256::digest(signing_input.as_bytes());
                    pk.verify(Pkcs1v15Sign::new::<Sha256>(), &digest, &sig).is_ok()
                }
                Err(e) => {
                    self.set_err(&e);
                    return None;
                }
            },
            _ => {
                self.set_err(&format!("不支持的 JWT 算法: {alg}"));
                return None;
            }
        };

        if !sig_ok {
            self.set_err("JWT 签名验证失败");
            return None;
        }

        let payload_bytes = match B64_URL.decode(parts[1]) {
            Ok(b) => b,
            Err(_) => {
                self.set_err("JWT Payload 解码失败");
                return None;
            }
        };
        let claims: serde_json::Value = match serde_json::from_slice(&payload_bytes) {
            Ok(v) => v,
            Err(_) => {
                self.set_err("JWT Payload 非法 JSON");
                return None;
            }
        };
        let now = SystemTime::now()
            .duration_since(UNIX_EPOCH)
            .map(|d| d.as_secs() as i64)
            .unwrap_or(0);
        if let Some(exp) = claims.get("exp").and_then(|v| v.as_i64()) {
            if now > exp {
                self.set_err("JWT 令牌已过期");
                return None;
            }
        }
        if let Some(nbf) = claims.get("nbf").and_then(|v| v.as_i64()) {
            if now < nbf {
                self.set_err("JWT 令牌尚未生效");
                return None;
            }
        }
        self.set_err("");
        Some(claims.to_string())
    }

    pub fn base64_encode(&self, data: &[u8]) -> String {
        B64_STD.encode(data)
    }

    pub fn base64_decode(&self, s: &str) -> Vec<u8> {
        B64_STD.decode(s.trim()).unwrap_or_default()
    }

    pub fn base64url_encode(&self, data: &[u8]) -> String {
        B64_URL.encode(data)
    }

    pub fn base64url_decode(&self, s: &str) -> Vec<u8> {
        B64_URL.decode(s.trim()).unwrap_or_default()
    }

    pub fn url_encode(&self, s: &str) -> String {
        urlencoding::encode(s).into_owned()
    }

    pub fn url_decode(&self, s: &str) -> String {
        urlencoding::decode(s)
            .map(|c| c.into_owned())
            .unwrap_or_else(|_| s.to_string())
    }

    pub fn uuid_v4(&self) -> String {
        uuid::Uuid::new_v4().to_string()
    }

    pub fn random_bytes(&self, len: usize) -> Vec<u8> {
        let clamped = len.min(16 * 1024 * 1024);
        let mut out = vec![0u8; clamped];
        OsRng.fill_bytes(&mut out);
        out
    }
}
