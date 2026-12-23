//! `网络加解密` 类方法（槽位 177..=205）。


fn ensure_crypto(self_arg: &edk::abi::MDataInf) -> std::sync::Arc<crate::crypto::NetCryptoInner> {
    crate::runtime::ensure_arc_slot(self_arg, || crate::crypto::NetCryptoInner::new())
}

crate::define_arc_lifecycle! {
    ty: crate::crypto::NetCryptoInner,
    init: crate::crypto::NetCryptoInner::new(),
    ctor: ("_网络加解密构造", "NetCryptoCtor", "构造 网络加解密 对象。", "internet_fnCryptoCtor"),
    dtor: ("_网络加解密析构", "NetCryptoDtor", "析构 网络加解密 对象。", "internet_fnCryptoDtor"),
    copy: ("_网络加解密拷贝", "NetCryptoCopy", "拷贝 网络加解密 对象引用。", "internet_fnCryptoCopy", [edk::edk_arg!("源对象", SDT_ALL, ArgState::NONE, "源 网络加解密")]),
}

pub mod md5 {
    use edk::abi::*;
    use super::ensure_crypto;
    use crate::runtime::{read_bytes_any, write_text};

    edk::edk_raw_cmd! {
        name: "MD5",
        eg: "Md5",
        explain: "计算文本或字节集的 32 位小写十六进制 MD5 摘要。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnCryptoMd5",
        args: [edk::edk_arg!("数据", SDT_ALL, ArgState::RECEIVE_ALL_TYPE, "文本或字节集")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let out = args
            .first()
            .map(|s| ensure_crypto(s).md5(&read_bytes_any(args, 1)))
            .unwrap_or_default();
        write_text(ret, &out);
    }
}

pub mod sha1 {
    use edk::abi::*;
    use super::ensure_crypto;
    use crate::runtime::{read_bytes_any, write_text};

    edk::edk_raw_cmd! {
        name: "SHA1",
        eg: "Sha1",
        explain: "计算文本或字节集的 SHA-1 小写十六进制摘要。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnCryptoSha1",
        args: [edk::edk_arg!("数据", SDT_ALL, ArgState::RECEIVE_ALL_TYPE, "文本或字节集")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let out = args
            .first()
            .map(|s| ensure_crypto(s).sha1(&read_bytes_any(args, 1)))
            .unwrap_or_default();
        write_text(ret, &out);
    }
}

pub mod sha256 {
    use edk::abi::*;
    use super::ensure_crypto;
    use crate::runtime::{read_bytes_any, write_text};

    edk::edk_raw_cmd! {
        name: "SHA256",
        eg: "Sha256",
        explain: "计算文本或字节集的 SHA-256 小写十六进制摘要。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnCryptoSha256",
        args: [edk::edk_arg!("数据", SDT_ALL, ArgState::RECEIVE_ALL_TYPE, "文本或字节集")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let out = args
            .first()
            .map(|s| ensure_crypto(s).sha256(&read_bytes_any(args, 1)))
            .unwrap_or_default();
        write_text(ret, &out);
    }
}

pub mod sha512 {
    use edk::abi::*;
    use super::ensure_crypto;
    use crate::runtime::{read_bytes_any, write_text};

    edk::edk_raw_cmd! {
        name: "SHA512",
        eg: "Sha512",
        explain: "计算文本或字节集的 SHA-512 小写十六进制摘要。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnCryptoSha512",
        args: [edk::edk_arg!("数据", SDT_ALL, ArgState::RECEIVE_ALL_TYPE, "文本或字节集")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let out = args
            .first()
            .map(|s| ensure_crypto(s).sha512(&read_bytes_any(args, 1)))
            .unwrap_or_default();
        write_text(ret, &out);
    }
}

pub mod hmac_sha256 {
    use edk::abi::*;
    use super::ensure_crypto;
    use crate::runtime::{read_bytes_any, write_text};

    edk::edk_raw_cmd! {
        name: "HMAC_SHA256",
        eg: "HmacSha256",
        explain: "计算 HMAC-SHA256 消息认证码（小写十六进制）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnCryptoHmacSha256",
        args: [
            edk::edk_arg!("数据", SDT_ALL, ArgState::RECEIVE_ALL_TYPE, "原始文本或字节集"),
            edk::edk_arg!("密钥", SDT_ALL, ArgState::RECEIVE_ALL_TYPE, "签名密钥"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let out = args
            .first()
            .map(|s| ensure_crypto(s).hmac_sha256(&read_bytes_any(args, 1), &read_bytes_any(args, 2)))
            .unwrap_or_default();
        write_text(ret, &out);
    }
}

pub mod hmac_sha512 {
    use edk::abi::*;
    use super::ensure_crypto;
    use crate::runtime::{read_bytes_any, write_text};

    edk::edk_raw_cmd! {
        name: "HMAC_SHA512",
        eg: "HmacSha512",
        explain: "计算 HMAC-SHA512 消息认证码（小写十六进制）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnCryptoHmacSha512",
        args: [
            edk::edk_arg!("数据", SDT_ALL, ArgState::RECEIVE_ALL_TYPE, "原始文本或字节集"),
            edk::edk_arg!("密钥", SDT_ALL, ArgState::RECEIVE_ALL_TYPE, "签名密钥"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let out = args
            .first()
            .map(|s| ensure_crypto(s).hmac_sha512(&read_bytes_any(args, 1), &read_bytes_any(args, 2)))
            .unwrap_or_default();
        write_text(ret, &out);
    }
}

pub mod aes_gcm_encrypt {
    use edk::abi::*;
    use super::ensure_crypto;
    use crate::runtime::{read_bytes_any, write_text};

    edk::edk_raw_cmd! {
        name: "AES_GCM加密",
        eg: "AesGcmEncrypt",
        explain: "使用现代认证加密算法 AES-256-GCM 加密明文（自动生成 96-bit 随机 Nonce，输出 Base64）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnCryptoAesGcmEncrypt",
        args: [
            edk::edk_arg!("明文", SDT_ALL, ArgState::RECEIVE_ALL_TYPE, "待加密文本或字节集"),
            edk::edk_arg!("密钥", SDT_ALL, ArgState::RECEIVE_ALL_TYPE, "任意长度密钥（非 32 字节时自动 SHA-256 派生）"),
            edk::edk_arg!("附加认证数据", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::OPTIONAL.raw()), "可选 AAD"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let out = args
            .first()
            .map(|s| {
                ensure_crypto(s).aes_gcm_encrypt(
                    &read_bytes_any(args, 1),
                    &read_bytes_any(args, 2),
                    &read_bytes_any(args, 3),
                )
            })
            .unwrap_or_default();
        write_text(ret, &out);
    }
}

pub mod aes_gcm_decrypt {
    use edk::abi::*;
    use super::ensure_crypto;
    use crate::runtime::{read_bytes_any, read_text, write_text};

    edk::edk_raw_cmd! {
        name: "AES_GCM解密",
        eg: "AesGcmDecrypt",
        explain: "解密 AES-256-GCM Base64 密文并校验完整性和防篡改认证标签，返回 UTF-8 明文。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnCryptoAesGcmDecrypt",
        args: [
            edk::edk_arg!("密文Base64", SDT_TEXT, ArgState::NONE, "AES_GCM加密 返回的 Base64 密文"),
            edk::edk_arg!("密钥", SDT_ALL, ArgState::RECEIVE_ALL_TYPE, "加密时使用的密钥"),
            edk::edk_arg!("附加认证数据", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::OPTIONAL.raw()), "可选 AAD"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let out = args
            .first()
            .and_then(|s| {
                ensure_crypto(s).aes_gcm_decrypt(
                    &read_text(args, 1),
                    &read_bytes_any(args, 2),
                    &read_bytes_any(args, 3),
                )
            })
            .map(|b| String::from_utf8_lossy(&b).into_owned())
            .unwrap_or_default();
        write_text(ret, &out);
    }
}

pub mod aes_cbc_encrypt {
    use edk::abi::*;
    use super::ensure_crypto;
    use crate::runtime::{read_bytes_any, write_text};

    edk::edk_raw_cmd! {
        name: "AES_CBC加密",
        eg: "AesCbcEncrypt",
        explain: "使用 AES-256-CBC (PKCS#7 填充) 加密明文并输出 Base64（IV 留空时自动随机生成并前置写入）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnCryptoAesCbcEncrypt",
        args: [
            edk::edk_arg!("明文", SDT_ALL, ArgState::RECEIVE_ALL_TYPE, "待加密文本或字节集"),
            edk::edk_arg!("密钥", SDT_ALL, ArgState::RECEIVE_ALL_TYPE, "密钥（非 32 字节时自动 SHA-256 派生）"),
            edk::edk_arg!("IV向量", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::OPTIONAL.raw()), "可选 16 字节 IV，留空自动随机"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let out = args
            .first()
            .map(|s| {
                ensure_crypto(s).aes_cbc_encrypt(
                    &read_bytes_any(args, 1),
                    &read_bytes_any(args, 2),
                    &read_bytes_any(args, 3),
                )
            })
            .unwrap_or_default();
        write_text(ret, &out);
    }
}

pub mod aes_cbc_decrypt {
    use edk::abi::*;
    use super::ensure_crypto;
    use crate::runtime::{read_bytes_any, read_text, write_text};

    edk::edk_raw_cmd! {
        name: "AES_CBC解密",
        eg: "AesCbcDecrypt",
        explain: "解密 AES-256-CBC (PKCS#7) Base64 密文并返回 UTF-8 明文。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnCryptoAesCbcDecrypt",
        args: [
            edk::edk_arg!("密文Base64", SDT_TEXT, ArgState::NONE, "AES_CBC加密 返回的 Base64 密文"),
            edk::edk_arg!("密钥", SDT_ALL, ArgState::RECEIVE_ALL_TYPE, "密钥"),
            edk::edk_arg!("IV向量", SDT_ALL, ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::OPTIONAL.raw()), "若加密时显式传入 IV 则在此传入同一 IV"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let out = args
            .first()
            .and_then(|s| {
                ensure_crypto(s).aes_cbc_decrypt(
                    &read_text(args, 1),
                    &read_bytes_any(args, 2),
                    &read_bytes_any(args, 3),
                )
            })
            .map(|b| String::from_utf8_lossy(&b).into_owned())
            .unwrap_or_default();
        write_text(ret, &out);
    }
}

pub mod generate_rsa_keypair {
    use edk::abi::*;
    use super::ensure_crypto;
    use crate::runtime::{read_i32, write_json_from_str};

    edk::edk_raw_cmd! {
        name: "生成RSA密钥对",
        eg: "GenerateRsaKeyPair",
        explain: "生成标准 PKCS#8 PEM 格式 RSA 密钥对，返回包含 public_key / private_key 的原生 JSON 对象。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: JSON_DATA_TYPE,
        symbol: "internet_fnCryptoGenRsaKeyPair",
        args: [edk::edk_arg!("密钥位数", SDT_INT, ArgState::OPTIONAL, "支持 1024 / 2048 / 3072 / 4096，默认 2048")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let bits = read_i32(args, 1, 2048) as usize;
        let json = args
            .first()
            .and_then(|s| ensure_crypto(s).generate_rsa_keypair(bits))
            .map(|(pub_pem, priv_pem)| {
                serde_json::json!({
                    "public_key": pub_pem,
                    "private_key": priv_pem,
                })
                .to_string()
            })
            .unwrap_or_default();
        write_json_from_str(ret, &json);
    }
}

pub mod rsa_encrypt {
    use edk::abi::*;
    use super::ensure_crypto;
    use crate::runtime::{read_bytes_any, read_text, write_text};

    edk::edk_raw_cmd! {
        name: "RSA公钥加密",
        eg: "RsaEncrypt",
        explain: "使用 RSA-OAEP-SHA256 公钥加密明文，返回 Base64 密文。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnCryptoRsaEncrypt",
        args: [
            edk::edk_arg!("明文", SDT_ALL, ArgState::RECEIVE_ALL_TYPE, "待加密数据"),
            edk::edk_arg!("公钥PEM", SDT_TEXT, ArgState::NONE, "PKCS#8 或 PKCS#1 PEM 公钥"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let out = args
            .first()
            .map(|s| ensure_crypto(s).rsa_encrypt(&read_bytes_any(args, 1), &read_text(args, 2)))
            .unwrap_or_default();
        write_text(ret, &out);
    }
}

pub mod rsa_decrypt {
    use edk::abi::*;
    use super::ensure_crypto;
    use crate::runtime::{read_text, write_text};

    edk::edk_raw_cmd! {
        name: "RSA私钥解密",
        eg: "RsaDecrypt",
        explain: "使用 RSA-OAEP-SHA256 私钥解密 Base64 密文，返回明文文本。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnCryptoRsaDecrypt",
        args: [
            edk::edk_arg!("密文Base64", SDT_TEXT, ArgState::NONE, "Base64 密文"),
            edk::edk_arg!("私钥PEM", SDT_TEXT, ArgState::NONE, "PKCS#8 或 PKCS#1 PEM 私钥"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let out = args
            .first()
            .and_then(|s| ensure_crypto(s).rsa_decrypt(&read_text(args, 1), &read_text(args, 2)))
            .map(|b| String::from_utf8_lossy(&b).into_owned())
            .unwrap_or_default();
        write_text(ret, &out);
    }
}

pub mod rsa_sign {
    use edk::abi::*;
    use super::ensure_crypto;
    use crate::runtime::{read_bytes_any, read_text, write_text};

    edk::edk_raw_cmd! {
        name: "RSA签名",
        eg: "RsaSign",
        explain: "使用 RSA-PKCS1v15-SHA256 私钥对数据签名，返回 Base64 签名。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnCryptoRsaSign",
        args: [
            edk::edk_arg!("数据", SDT_ALL, ArgState::RECEIVE_ALL_TYPE, "待签名文本或字节集"),
            edk::edk_arg!("私钥PEM", SDT_TEXT, ArgState::NONE, "PEM 格式私钥"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let out = args
            .first()
            .map(|s| ensure_crypto(s).rsa_sign(&read_bytes_any(args, 1), &read_text(args, 2)))
            .unwrap_or_default();
        write_text(ret, &out);
    }
}

pub mod rsa_verify {
    use edk::abi::*;
    use super::ensure_crypto;
    use crate::runtime::{read_bytes_any, read_text, write_bool};

    edk::edk_raw_cmd! {
        name: "RSA验签",
        eg: "RsaVerify",
        explain: "使用 RSA-PKCS1v15-SHA256 公钥校验数据与 Base64 签名是否匹配。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnCryptoRsaVerify",
        args: [
            edk::edk_arg!("数据", SDT_ALL, ArgState::RECEIVE_ALL_TYPE, "原始数据"),
            edk::edk_arg!("签名Base64", SDT_TEXT, ArgState::NONE, "Base64 签名字符串"),
            edk::edk_arg!("公钥PEM", SDT_TEXT, ArgState::NONE, "PEM 格式公钥"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| {
                ensure_crypto(s).rsa_verify(
                    &read_bytes_any(args, 1),
                    &read_text(args, 2),
                    &read_text(args, 3),
                )
            })
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod jwt_sign {
    use edk::abi::*;
    use super::ensure_crypto;
    use crate::runtime::{read_i64, read_json_text, read_text, write_text};

    edk::edk_raw_cmd! {
        name: "签发JWT",
        eg: "JwtSign",
        explain: "签发标准 RFC 7519 JWT 令牌（支持 HS256 / HS384 / HS512 / RS256，自动填充 iat 与 exp）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnCryptoJwtSign",
        args: [
            edk::edk_arg!("载荷", SDT_ALL, ArgState::RECEIVE_ALL_TYPE, "载荷数据（原生 JSON 对象或 JSON 文本）"),
            edk::edk_arg!("密钥", SDT_TEXT, ArgState::NONE, "HS* 共享密钥或 RS256 私钥 PEM"),
            edk::edk_arg!("过期秒数", SDT_INT64, ArgState::OPTIONAL, "有效期秒数，默认 3600（0 表示不写入 exp）"),
            edk::edk_arg!("算法", SDT_TEXT, ArgState::OPTIONAL, "HS256 / HS384 / HS512 / RS256，默认 HS256"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let payload = read_json_text(args, 1);
        let secret = read_text(args, 2);
        let exp = read_i64(args, 3, 3600);
        let alg = read_text(args, 4);
        let tok = args
            .first()
            .map(|s| ensure_crypto(s).jwt_sign(&payload, &secret, exp, &alg))
            .unwrap_or_default();
        write_text(ret, &tok);
    }
}

pub mod jwt_verify {
    use edk::abi::*;
    use super::ensure_crypto;
    use crate::runtime::{read_text, write_json_from_str};

    edk::edk_raw_cmd! {
        name: "验证JWT",
        eg: "JwtVerify",
        explain: "验证 JWT 签名及 exp/nbf 有效期，成功返回解码后的载荷原生 JSON，失败返回空 JSON（可通过 取最后错误 查看原因）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: JSON_DATA_TYPE,
        symbol: "internet_fnCryptoJwtVerify",
        args: [
            edk::edk_arg!("令牌", SDT_TEXT, ArgState::NONE, "JWT 令牌字符串"),
            edk::edk_arg!("密钥", SDT_TEXT, ArgState::NONE, "HS* 共享密钥或 RS256 公钥 PEM"),
            edk::edk_arg!("算法", SDT_TEXT, ArgState::OPTIONAL, "期望算法（如 HS256 / RS256），留空按 Header 自动校验"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let json = args
            .first()
            .and_then(|s| {
                ensure_crypto(s).jwt_verify(
                    &read_text(args, 1),
                    &read_text(args, 2),
                    &read_text(args, 3),
                )
            })
            .unwrap_or_default();
        write_json_from_str(ret, &json);
    }
}

pub mod base64_encode {
    use edk::abi::*;
    use super::ensure_crypto;
    use crate::runtime::{read_bytes_any, write_text};

    edk::edk_raw_cmd! {
        name: "Base64编码",
        eg: "Base64Encode",
        explain: "将文本或字节集编码为标准 Base64 字符串。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnCryptoBase64Encode",
        args: [edk::edk_arg!("数据", SDT_ALL, ArgState::RECEIVE_ALL_TYPE, "原始文本或字节集")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let out = args
            .first()
            .map(|s| ensure_crypto(s).base64_encode(&read_bytes_any(args, 1)))
            .unwrap_or_default();
        write_text(ret, &out);
    }
}

pub mod base64_decode {
    use edk::abi::*;
    use super::ensure_crypto;
    use crate::runtime::{read_text, write_bin};

    edk::edk_raw_cmd! {
        name: "Base64解码",
        eg: "Base64Decode",
        explain: "将标准 Base64 字符串解码为字节集。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BIN,
        symbol: "internet_fnCryptoBase64Decode",
        args: [edk::edk_arg!("编码文本", SDT_TEXT, ArgState::NONE, "Base64 字符串")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let out = args
            .first()
            .map(|s| ensure_crypto(s).base64_decode(&read_text(args, 1)))
            .unwrap_or_default();
        write_bin(ret, &out);
    }
}

pub mod base64url_encode {
    use edk::abi::*;
    use super::ensure_crypto;
    use crate::runtime::{read_bytes_any, write_text};

    edk::edk_raw_cmd! {
        name: "Base64URL编码",
        eg: "Base64UrlEncode",
        explain: "将文本或字节集编码为无填充 URL 安全 Base64URL 字符串。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnCryptoBase64UrlEncode",
        args: [edk::edk_arg!("数据", SDT_ALL, ArgState::RECEIVE_ALL_TYPE, "原始文本或字节集")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let out = args
            .first()
            .map(|s| ensure_crypto(s).base64url_encode(&read_bytes_any(args, 1)))
            .unwrap_or_default();
        write_text(ret, &out);
    }
}

pub mod base64url_decode {
    use edk::abi::*;
    use super::ensure_crypto;
    use crate::runtime::{read_text, write_bin};

    edk::edk_raw_cmd! {
        name: "Base64URL解码",
        eg: "Base64UrlDecode",
        explain: "将 URL 安全 Base64URL 字符串解码为字节集。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BIN,
        symbol: "internet_fnCryptoBase64UrlDecode",
        args: [edk::edk_arg!("编码文本", SDT_TEXT, ArgState::NONE, "Base64URL 字符串")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let out = args
            .first()
            .map(|s| ensure_crypto(s).base64url_decode(&read_text(args, 1)))
            .unwrap_or_default();
        write_bin(ret, &out);
    }
}

pub mod url_encode {
    use edk::abi::*;
    use super::ensure_crypto;
    use crate::runtime::{read_text, write_text};

    edk::edk_raw_cmd! {
        name: "URL编码",
        eg: "UrlEncode",
        explain: "对 UTF-8 字符串执行标准百分号 URL 编码。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnCryptoUrlEncode",
        args: [edk::edk_arg!("文本", SDT_TEXT, ArgState::NONE, "待编码字符串")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let out = args
            .first()
            .map(|s| ensure_crypto(s).url_encode(&read_text(args, 1)))
            .unwrap_or_default();
        write_text(ret, &out);
    }
}

pub mod url_decode {
    use edk::abi::*;
    use super::ensure_crypto;
    use crate::runtime::{read_text, write_text};

    edk::edk_raw_cmd! {
        name: "URL解码",
        eg: "UrlDecode",
        explain: "解码百分号 URL 编码字符串。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnCryptoUrlDecode",
        args: [edk::edk_arg!("文本", SDT_TEXT, ArgState::NONE, "已编码字符串")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let out = args
            .first()
            .map(|s| ensure_crypto(s).url_decode(&read_text(args, 1)))
            .unwrap_or_default();
        write_text(ret, &out);
    }
}

pub mod uuid_v4 {
    use edk::abi::*;
    use super::ensure_crypto;
    use crate::runtime::write_text;

    edk::edk_raw_cmd! {
        name: "生成UUID",
        eg: "UuidV4",
        explain: "生成密码学安全的随机 UUID v4 字符串。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnCryptoUuidV4",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let out = args.first().map(|s| ensure_crypto(s).uuid_v4()).unwrap_or_default();
        write_text(ret, &out);
    }
}

pub mod random_bytes {
    use edk::abi::*;
    use super::ensure_crypto;
    use crate::runtime::{read_i32, write_bin};

    edk::edk_raw_cmd! {
        name: "随机字节集",
        eg: "RandomBytes",
        explain: "使用操作系统密码学安全随机源（CSPRNG）生成指定长度的随机字节集。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BIN,
        symbol: "internet_fnCryptoRandomBytes",
        args: [edk::edk_arg!("长度", SDT_INT, ArgState::NONE, "字节长度")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let len = read_i32(args, 1, 16).max(0) as usize;
        let out = args
            .first()
            .map(|s| ensure_crypto(s).random_bytes(len))
            .unwrap_or_default();
        write_bin(ret, &out);
    }
}

pub mod get_last_error {
    use edk::abi::*;
    use super::ensure_crypto;
    use crate::runtime::write_text;

    edk::edk_raw_cmd! {
        name: "取最后错误",
        eg: "GetLastError",
        explain: "返回最近一次加解密/验签/JWT 校验失败的详细错误描述。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnCryptoGetLastError",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let e = args.first().map(|s| ensure_crypto(s).last_error()).unwrap_or_default();
        write_text(ret, &e);
    }
}
