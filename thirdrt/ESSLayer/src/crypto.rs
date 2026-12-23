//! 与原版 ESSLayer.fne 字节级兼容的密码学原语：
//! - MD5 (RFC 1321，32 字符小写十六进制文本)
//! - RSA 大整数模幂 (对齐 FreeLIP `zhsread` / `zexpmod` / `zhswrite`，解密结果左补 `'0'` 至 32 字符)
//! - RC4 流加密 (每包按会话密钥重新初始化状态，与原版 `desrc4.obj` 一致)
//! - DES-ECB 块加密 (FIPS 46-3 标准 `d3des` + `getKey` 8 字节异或折叠 + 4 字节小端明文长度头与零填充)

use md5::{Digest, Md5};
use num_bigint_dig::BigUint;
use rand::Rng;

/// 对称加密算法模式（对齐 `置加密方式`：0 = RC4，非 0 = DES，默认 DES）。
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum CipherStyle {
    Rc4 = 0,
    Des = 1,
}

impl CipherStyle {
    #[inline]
    pub fn from_i32(v: i32) -> Self {
        if v == 0 {
            Self::Rc4
        } else {
            Self::Des
        }
    }

    #[inline]
    pub fn wire_tag(self) -> u8 {
        match self {
            Self::Rc4 => b'R',
            Self::Des => b'D',
        }
    }

    #[inline]
    pub fn from_wire_tag(tag: u8) -> Self {
        if tag == b'R' {
            Self::Rc4
        } else {
            Self::Des
        }
    }
}

/// 生成密码学安全的随机可见 ASCII 字节串（不含 NUL 与控制字符，确保兼容原版 `StrToHex` / `strlen`）。
pub fn generate_random_ascii(len: usize) -> Vec<u8> {
    const ALPHABET: &[u8] =
        b"0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ!@#$%^&*()-_+=<>?/";
    let mut rng = rand::thread_rng();
    (0..len)
        .map(|_| ALPHABET[rng.gen_range(0..ALPHABET.len())])
        .collect()
}

/// 计算字节切片的 MD5，返回 32 字符小写十六进制字符串（对齐 `GetMD5`）。
pub fn md5_hex(data: &[u8]) -> String {
    let digest = Md5::digest(data);
    bytes_to_hex_lower(&digest)
}

/// 将任意字节切片编码为小写十六进制字符串（每字节 2 位，对齐 `StrToHex`）。
pub fn bytes_to_hex_lower(bytes: &[u8]) -> String {
    const HEX: &[u8; 16] = b"0123456789abcdef";
    let mut out = String::with_capacity(bytes.len() * 2);
    for &b in bytes {
        out.push(HEX[(b >> 4) as usize] as char);
        out.push(HEX[(b & 0x0F) as usize] as char);
    }
    out
}

/// 将偶数长度十六进制字符串解码为原始字节（对齐 `HexToStr` / `GetIntFromHexchar`）。
pub fn hex_to_bytes(hex: &str) -> Option<Vec<u8>> {
    let trimmed = hex.trim();
    if trimmed.is_empty() || (trimmed.len() % 2) != 0 {
        return None;
    }
    let bytes = trimmed.as_bytes();
    let mut out = Vec::with_capacity(bytes.len() / 2);
    let mut i = 0;
    while i < bytes.len() {
        let hi = hex_nibble(bytes[i])?;
        let lo = hex_nibble(bytes[i + 1])?;
        out.push((hi << 4) | lo);
        i += 2;
    }
    Some(out)
}

#[inline]
fn hex_nibble(b: u8) -> Option<u8> {
    match b {
        b'0'..=b'9' => Some(b - b'0'),
        b'a'..=b'f' => Some(b - b'a' + 10),
        b'A'..=b'F' => Some(b - b'A' + 10),
        _ => None,
    }
}

/// 清理十六进制大数文本（去除前后空白及可选 `0x`/`0X` 前缀）并解析为 `BigUint`。
pub fn parse_rsa_hex(hex: &str) -> Option<BigUint> {
    let s = hex.trim();
    let s = s.strip_prefix("0x").or_else(|| s.strip_prefix("0X")).unwrap_or(s);
    if s.is_empty() || !s.bytes().all(|b| b.is_ascii_hexdigit()) {
        return None;
    }
    BigUint::parse_bytes(s.as_bytes(), 16)
}

/// 校验一对 RSA 十六进制参数（公钥/私钥 + 公共模数）合法性。
pub fn validate_rsa_pair(exp_hex: &str, mod_hex: &str) -> bool {
    let Some(exp) = parse_rsa_hex(exp_hex) else {
        return false;
    };
    let Some(modulus) = parse_rsa_hex(mod_hex) else {
        return false;
    };
    exp > BigUint::from(0u32) && modulus > BigUint::from(1u32)
}

/// 对齐原版 `RSAEncrypt(key_hex, mod_hex, input_hex)`：计算 `input^key mod modulus`，返回十六进制文本。
pub fn rsa_encrypt_hex(key_hex: &str, mod_hex: &str, input_hex: &str) -> Option<String> {
    let key = parse_rsa_hex(key_hex)?;
    let modulus = parse_rsa_hex(mod_hex)?;
    let msg = parse_rsa_hex(input_hex)?;
    if modulus <= BigUint::from(1u32) {
        return None;
    }
    let res = msg.modpow(&key, &modulus);
    Some(res.to_str_radix(16))
}

/// 对齐原版 `RSADecrypt(key_hex, mod_hex, cipher_hex)`：
/// 计算 `cipher^key mod modulus`，并在长度不足 32 个十六进制字符时左侧补 `'0'` 至 32 位
/// （严格还原 `RSA.obj:0xC3..0xD6` 避免前导零丢失导致 MD5 / 16 字节会话密钥不匹配）。
pub fn rsa_decrypt_hex_32(key_hex: &str, mod_hex: &str, cipher_hex: &str) -> Option<String> {
    let raw = rsa_encrypt_hex(key_hex, mod_hex, cipher_hex)?;
    if raw.len() < 32 {
        let mut padded = String::with_capacity(32);
        for _ in 0..(32 - raw.len()) {
            padded.push('0');
        }
        padded.push_str(&raw);
        Some(padded)
    } else if raw.len() > 32 {
        // 原版 `rep movsd (8)` + `movsb` 只取前 32 字节（若模幂失败/错密钥则返回原串供上层比较失败）
        Some(raw)
    } else {
        Some(raw)
    }
}

// ============================================================================
// RC4 流加密（对齐原版 `desrc4.obj`：每包独立初始化 S-box）
// ============================================================================

pub fn rc4_crypt(key: &[u8], data: &[u8]) -> Vec<u8> {
    let mut s = [0u8; 256];
    for (i, slot) in s.iter_mut().enumerate() {
        *slot = i as u8;
    }
    if !key.is_empty() {
        let mut j: u8 = 0;
        let klen = key.len();
        for i in 0..256 {
            j = j.wrapping_add(s[i]).wrapping_add(key[i % klen]);
            s.swap(i, j as usize);
        }
    }

    let mut out = data.to_vec();
    let mut x: u8 = 0;
    let mut y: u8 = 0;
    for byte in &mut out {
        x = x.wrapping_add(1);
        y = y.wrapping_add(s[x as usize]);
        s.swap(x as usize, y as usize);
        let idx = s[x as usize].wrapping_add(s[y as usize]);
        *byte ^= s[idx as usize];
    }
    out
}

// ============================================================================
// DES-ECB 块加密（FIPS 46-3 标准，对齐原版 `d3des.obj` + `desrc4.obj`）
// ============================================================================

/// 对齐原版 `getKey(out8, 8, key_cstr)`：将密钥字节以 8 字节为周期逐字节异或折叠。
pub fn des_derive_key8(key: &[u8]) -> [u8; 8] {
    let mut out = [0u8; 8];
    let mut pos = 0usize;
    for &b in key {
        if b == 0 {
            break;
        }
        out[pos] ^= b;
        pos += 1;
        if pos == 8 {
            pos = 0;
        }
    }
    out
}

const IP: [u8; 64] = [
    58, 50, 42, 34, 26, 18, 10, 2, 60, 52, 44, 36, 28, 20, 12, 4, 62, 54, 46, 38, 30, 22, 14, 6,
    64, 56, 48, 40, 32, 24, 16, 8, 57, 49, 41, 33, 25, 17, 9, 1, 59, 51, 43, 35, 27, 19, 11, 3,
    61, 53, 45, 37, 29, 21, 13, 5, 63, 55, 47, 39, 31, 23, 15, 7,
];

const FP: [u8; 64] = [
    40, 8, 48, 16, 56, 24, 64, 32, 39, 7, 47, 15, 55, 23, 63, 31, 38, 6, 46, 14, 54, 22, 62, 30,
    37, 5, 45, 13, 53, 21, 61, 29, 36, 4, 44, 12, 52, 20, 60, 28, 35, 3, 43, 11, 51, 19, 59, 27,
    34, 2, 42, 10, 50, 18, 58, 26, 33, 1, 41, 9, 49, 17, 57, 25,
];

const PC1: [u8; 56] = [
    57, 49, 41, 33, 25, 17, 9, 1, 58, 50, 42, 34, 26, 18, 10, 2, 59, 51, 43, 35, 27, 19, 11, 3,
    60, 52, 44, 36, 63, 55, 47, 39, 31, 23, 15, 7, 62, 54, 46, 38, 30, 22, 14, 6, 61, 53, 45, 37,
    29, 21, 13, 5, 28, 20, 12, 4,
];

const PC2: [u8; 48] = [
    14, 17, 11, 24, 1, 5, 3, 28, 15, 6, 21, 10, 23, 19, 12, 4, 26, 8, 16, 7, 27, 20, 13, 2, 41,
    52, 31, 37, 47, 55, 30, 40, 51, 45, 33, 48, 44, 49, 39, 56, 34, 53, 46, 42, 50, 36, 29, 32,
];

const SHIFTS: [u32; 16] = [1, 1, 2, 2, 2, 2, 2, 2, 1, 2, 2, 2, 2, 2, 2, 1];

const E_TABLE: [u8; 48] = [
    32, 1, 2, 3, 4, 5, 4, 5, 6, 7, 8, 9, 8, 9, 10, 11, 12, 13, 12, 13, 14, 15, 16, 17, 16, 17, 18,
    19, 20, 21, 20, 21, 22, 23, 24, 25, 24, 25, 26, 27, 28, 29, 28, 29, 30, 31, 32, 1,
];

const P_TABLE: [u8; 32] = [
    16, 7, 20, 21, 29, 12, 28, 17, 1, 15, 23, 26, 5, 18, 31, 10, 2, 8, 24, 14, 32, 27, 3, 9, 19,
    13, 30, 6, 22, 11, 4, 25,
];

const SBOX: [[u8; 64]; 8] = [
    [
        14, 4, 13, 1, 2, 15, 11, 8, 3, 10, 6, 12, 5, 9, 0, 7, 0, 15, 7, 4, 14, 2, 13, 1, 10, 6,
        12, 11, 9, 5, 3, 8, 4, 1, 14, 8, 13, 6, 2, 11, 15, 12, 9, 7, 3, 10, 5, 0, 15, 12, 8, 2, 4,
        9, 1, 7, 5, 11, 3, 14, 10, 0, 6, 13,
    ],
    [
        15, 1, 8, 14, 6, 11, 3, 4, 9, 7, 2, 13, 12, 0, 5, 10, 3, 13, 4, 7, 15, 2, 8, 14, 12, 0, 1,
        10, 6, 9, 11, 5, 0, 14, 7, 11, 10, 4, 13, 1, 5, 8, 12, 6, 9, 3, 2, 15, 13, 8, 10, 1, 3,
        15, 4, 2, 11, 6, 7, 12, 0, 5, 14, 9,
    ],
    [
        10, 0, 9, 14, 6, 3, 15, 5, 1, 13, 12, 7, 11, 4, 2, 8, 13, 7, 0, 9, 3, 4, 6, 10, 2, 8, 5,
        14, 12, 11, 15, 1, 13, 6, 4, 9, 8, 15, 3, 0, 11, 1, 2, 12, 5, 10, 14, 7, 1, 10, 13, 0, 6,
        9, 8, 7, 4, 15, 14, 3, 11, 5, 2, 12,
    ],
    [
        7, 13, 14, 3, 0, 6, 9, 10, 1, 2, 8, 5, 11, 12, 4, 15, 13, 8, 11, 5, 6, 15, 0, 3, 4, 7, 2,
        12, 1, 10, 14, 9, 10, 6, 9, 0, 12, 11, 7, 13, 15, 1, 3, 14, 5, 2, 8, 4, 3, 15, 0, 6, 10,
        1, 13, 8, 9, 4, 5, 11, 12, 7, 2, 14,
    ],
    [
        2, 12, 4, 1, 7, 10, 11, 6, 8, 5, 3, 15, 13, 0, 14, 9, 14, 11, 2, 12, 4, 7, 13, 1, 5, 0,
        15, 10, 3, 9, 8, 6, 4, 2, 1, 11, 10, 13, 7, 8, 15, 9, 12, 5, 6, 3, 0, 14, 11, 8, 12, 7, 1,
        14, 2, 13, 6, 15, 0, 9, 10, 4, 5, 3,
    ],
    [
        12, 1, 10, 15, 9, 2, 6, 8, 0, 13, 3, 4, 14, 7, 5, 11, 10, 15, 4, 2, 7, 12, 9, 5, 6, 1, 13,
        14, 0, 11, 3, 8, 9, 14, 15, 5, 2, 8, 12, 3, 7, 0, 4, 10, 1, 13, 11, 6, 4, 3, 2, 12, 9, 5,
        15, 10, 11, 14, 1, 7, 6, 0, 8, 13,
    ],
    [
        4, 11, 2, 14, 15, 0, 8, 13, 3, 12, 9, 7, 5, 10, 6, 1, 13, 0, 11, 7, 4, 9, 1, 10, 14, 3, 5,
        12, 2, 15, 8, 6, 1, 4, 11, 13, 12, 3, 7, 14, 10, 15, 6, 8, 0, 5, 9, 2, 6, 11, 13, 8, 1, 4,
        10, 7, 9, 5, 0, 15, 14, 2, 3, 12,
    ],
    [
        13, 2, 8, 4, 6, 15, 11, 1, 10, 9, 3, 14, 5, 0, 12, 7, 1, 15, 13, 8, 10, 3, 7, 4, 12, 5, 6,
        11, 0, 14, 9, 2, 7, 11, 4, 1, 9, 12, 14, 2, 0, 6, 10, 13, 15, 3, 5, 8, 2, 1, 14, 7, 4, 10,
        8, 13, 15, 12, 9, 0, 3, 5, 6, 11,
    ],
];

#[inline]
fn permute(val: u64, in_bits: u32, table: &[u8]) -> u64 {
    let mut out = 0u64;
    for &pos in table {
        out = (out << 1) | ((val >> (in_bits - pos as u32)) & 1);
    }
    out
}

fn des_subkeys(key8: [u8; 8]) -> [u64; 16] {
    let k64 = u64::from_be_bytes(key8);
    let k56 = permute(k64, 64, &PC1);
    let mut c = ((k56 >> 28) & 0x0FFF_FFFF) as u32;
    let mut d = (k56 & 0x0FFF_FFFF) as u32;

    let mut subkeys = [0u64; 16];
    for (round, &shift) in SHIFTS.iter().enumerate() {
        c = ((c << shift) | (c >> (28 - shift))) & 0x0FFF_FFFF;
        d = ((d << shift) | (d >> (28 - shift))) & 0x0FFF_FFFF;
        let cd = ((c as u64) << 28) | (d as u64);
        subkeys[round] = permute(cd, 56, &PC2);
    }
    subkeys
}

#[inline]
fn des_feistel(r: u32, subkey: u64) -> u32 {
    let expanded = permute(r as u64, 32, &E_TABLE) ^ subkey;
    let mut s_out = 0u32;
    for i in 0..8 {
        let chunk = ((expanded >> (42 - i * 6)) & 0x3F) as usize;
        let row = ((chunk & 0x20) >> 4) | (chunk & 0x01);
        let col = (chunk >> 1) & 0x0F;
        let val = SBOX[i][row * 16 + col] as u32;
        s_out = (s_out << 4) | val;
    }
    permute(s_out as u64, 32, &P_TABLE) as u32
}

pub fn des_crypt_block(subkeys: &[u64; 16], block: [u8; 8], decrypt: bool) -> [u8; 8] {
    let ip = permute(u64::from_be_bytes(block), 64, &IP);
    let mut l = (ip >> 32) as u32;
    let mut r = ip as u32;

    if decrypt {
        for round in (0..16).rev() {
            let next_l = r;
            r = l ^ des_feistel(r, subkeys[round]);
            l = next_l;
        }
    } else {
        for &sk in subkeys.iter() {
            let next_l = r;
            r = l ^ des_feistel(r, sk);
            l = next_l;
        }
    }

    let pre = ((r as u64) << 32) | (l as u64);
    permute(pre, 64, &FP).to_be_bytes()
}

/// 原版 `ESSLayer` 编译的 `d3des.obj` 中 `bytebit[8]` 表顺序为 `{ 0x01, 0x02, ..., 0x80 }`
///（而非标准 `d3des.c` 的 `{ 0x80, 0x40, ..., 0x01 }`），导致 `deskey` 的 PC-1 按每字节低位优先取位，
/// 数学上严格等价于先对 8 字节 DES 密钥的每个字节做 `reverse_bits()` 再执行标准 FIPS 46-3 DES。
#[inline]
fn des_esslayer_subkeys(key: &[u8]) -> [u64; 16] {
    let key8 = des_derive_key8(key).map(u8::reverse_bits);
    des_subkeys(key8)
}

/// 对齐原版 `RunEncrypt(..., is_encrypt = 1)`。
pub fn run_encrypt(data: &[u8], key: &[u8], style: CipherStyle) -> Vec<u8> {
    if data.is_empty() {
        return Vec::new();
    }
    match style {
        CipherStyle::Rc4 => rc4_crypt(key, data),
        CipherStyle::Des => {
            let rem = (data.len() + 4) & 7;
            let pad = if rem > 0 { 8 - rem } else { 0 };
            let total = data.len() + 4 + pad;
            let mut buf = vec![0u8; total];
            buf[0..4].copy_from_slice(&(data.len() as u32).to_le_bytes());
            buf[4..4 + data.len()].copy_from_slice(data);

            let subkeys = des_esslayer_subkeys(key);
            for chunk in buf.chunks_exact_mut(8) {
                let block: [u8; 8] = chunk.try_into().unwrap();
                let enc = des_crypt_block(&subkeys, block, false);
                chunk.copy_from_slice(&enc);
            }
            buf
        }
    }
}

/// 对齐原版 `RunEncrypt(..., is_encrypt = 0)`。
pub fn run_decrypt(data: &[u8], key: &[u8], style: CipherStyle) -> Option<Vec<u8>> {
    if data.is_empty() {
        return None;
    }
    match style {
        CipherStyle::Rc4 => Some(rc4_crypt(key, data)),
        CipherStyle::Des => {
            if (data.len() & 7) != 0 {
                return None;
            }
            let mut buf = data.to_vec();
            let subkeys = des_esslayer_subkeys(key);
            for chunk in buf.chunks_exact_mut(8) {
                let block: [u8; 8] = chunk.try_into().unwrap();
                let dec = des_crypt_block(&subkeys, block, true);
                chunk.copy_from_slice(&dec);
            }
            let orig_len = i32::from_le_bytes(buf[0..4].try_into().ok()?);
            let in_len = buf.len() as i32;
            // 原版校验：`orig_len > 0 && in_len < orig_len + 12 && orig_len <= in_len - 4`
            if orig_len <= 0 || in_len >= orig_len.saturating_add(12) || orig_len > in_len - 4 {
                return None;
            }
            Some(buf[4..4 + orig_len as usize].to_vec())
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn nist_des_official_vector() {
        // FIPS 46-3 / NIST classic vector:
        // Key:       0123456789ABCDEF
        // Plaintext: 0123456789ABCDEF
        // Cipher:    56CC09E7CFDC4CEF (Wait: standard NBS vector below!)
        // Standard NBS/FIPS-81 vector:
        // Key = 133457799BBCDFF1, Plain = 0123456789ABCDEF -> Cipher = 85E813540F0AB405
        let key = [0x13, 0x34, 0x57, 0x79, 0x9B, 0xBC, 0xDF, 0xF1];
        let plain = [0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF];
        let expected = [0x85, 0xE8, 0x13, 0x54, 0x0F, 0x0A, 0xB4, 0x05];
        let sk = des_subkeys(key);
        let enc = des_crypt_block(&sk, plain, false);
        assert_eq!(enc, expected);
        let dec = des_crypt_block(&sk, enc, true);
        assert_eq!(dec, plain);
    }

    #[test]
    fn rc4_rfc6229_known_vector() {
        // Key = "Key", Plaintext = "Plaintext" -> BBF316E8D940AF0AD3
        let ct = rc4_crypt(b"Key", b"Plaintext");
        assert_eq!(bytes_to_hex_lower(&ct), "bbf316e8d940af0ad3");
        assert_eq!(rc4_crypt(b"Key", &ct), b"Plaintext");
    }

    #[test]
    fn des_and_rc4_run_encrypt_roundtrip_all_alignments() {
        let key = b"AbCdEfGh01234567";
        for len in [1usize, 3, 4, 5, 7, 8, 9, 15, 16, 32, 36, 37, 1024] {
            let msg: Vec<u8> = (0..len).map(|i| (i.wrapping_mul(37) & 0xFF) as u8).collect();
            for style in [CipherStyle::Rc4, CipherStyle::Des] {
                let enc = run_encrypt(&msg, key, style);
                if style == CipherStyle::Des {
                    assert_eq!(enc.len() % 8, 0);
                } else {
                    assert_eq!(enc.len(), msg.len());
                }
                let dec = run_decrypt(&enc, key, style).expect("decrypt failed");
                assert_eq!(dec, msg);
            }
        }
    }

    #[test]
    fn rsa_encrypt_decrypt_with_leading_zero_padding() {
        // 256-bit RSA test keypair:
        // p = 0xE297F3B5A79D1B3F7B5D41C9A3C7E1B3 (not prime? Use real small primes big enough > 128-bit!)
        // p = 2^64 - 59 = 0xFFFFFFFFFFFFFFC5
        // q = 2^64 - 83 = 0xFFFFFFFFFFFFFFAD
        // n = p * q = 0xFFFFFFFFFFFFFF720000000000001321 (> 2^127)
        // Use 256-bit safe primes: p = 2^128 - 159 = 0xFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF61
        // q = 2^128 - 173 = 0xFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF53
        // Let's verify p, q: actually for unit test compute n, e, d directly with known small prime 128+ bit pair:
        // p = 340282366920938463463374607431768211297 (2^128 - 159, prime)
        // q = 340282366920938463463374607431768211283 (2^128 - 173, prime)
        let p = BigUint::parse_bytes(b"ffffffffffffffffffffffffffffff61", 16).unwrap();
        let q = BigUint::parse_bytes(b"ffffffffffffffffffffffffffffff53", 16).unwrap();
        let n = &p * &q;
        let phi = (&p - 1u32) * (&q - 1u32);
        let e = BigUint::from(65537u32);
        // Extended Euclidean algorithm for d = e^-1 mod phi
        let d = mod_inverse(&e, &phi).unwrap();

        let n_hex = n.to_str_radix(16);
        let e_hex = e.to_str_radix(16);
        let d_hex = d.to_str_radix(16);

        // Leading zero test (first byte 0x00 -> 32 hex chars starting with "00")
        let md5_like = "000102030405060708090a0b0c0d0e0f";
        let sig = rsa_encrypt_hex(&d_hex, &n_hex, md5_like).unwrap();
        let back = rsa_decrypt_hex_32(&e_hex, &n_hex, &sig).unwrap();
        assert_eq!(back, md5_like);
    }

    fn mod_inverse(a: &BigUint, m: &BigUint) -> Option<BigUint> {
        use num_bigint_dig::{BigInt, Sign};
        let mut t = BigInt::from(0);
        let mut new_t = BigInt::from(1);
        let mut r = BigInt::from_biguint(Sign::Plus, m.clone());
        let mut new_r = BigInt::from_biguint(Sign::Plus, a.clone());
        while new_r != BigInt::from(0) {
            let q = &r / &new_r;
            let next_t = &t - &q * &new_t;
            t = new_t;
            new_t = next_t;
            let next_r = &r - &q * &new_r;
            r = new_r;
            new_r = next_r;
        }
        if r != BigInt::from(1) {
            return None;
        }
        if t < BigInt::from(0) {
            t += BigInt::from_biguint(Sign::Plus, m.clone());
        }
        t.to_biguint()
    }
}
