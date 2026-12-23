//! 与原版 ESSLayer.fne 字节级兼容的线路帧协议与异步握手编解码。
//!
//! 1. 外层帧：
//!    - 普通消息：`"MSG"` (3B) + `len` (i32 LE, 4B) + `payload` (len B) + `"/MSG"` (4B)
//!    - 优雅关闭：`"CMG"` (3B)
//! 2. RSA 握手（超时 15s，对齐原版 150 × 100ms）：
//!    - C -> S: 10 字节随机 ASCII 挑战 `chal`
//!    - S -> C: `RSAEncrypt(priv_key, modulus, md5_hex(chal))`
//!    - C 验证: `RSADecrypt(pub_key, modulus, sig)`（左补 `'0'` 至 32 字符）与 `md5_hex(chal)` 不区分大小写一致
//!    - C -> S: `RSAEncrypt(pub_key, modulus, hex(session_key_16B))` + (`'R'` | `'D'`)
//!    - S 解密: 取末字节判定 RC4/DES，其余 `RSADecrypt` + `HexToStr` 得 16 字节会话密钥
//! 3. 业务数据帧（注意原版双端不对称格式）：
//!    - C -> S: `RunEncrypt([seq: i32 LE (4B)][md5_hex(data): 32B][data])`
//!    - S -> C: `RunEncrypt([md5_hex(data): 32B][data])`（无 4 字节序号）

use std::io;
use std::time::Duration;

use tokio::io::{AsyncRead, AsyncReadExt, AsyncWrite, AsyncWriteExt};
use tokio::time::timeout;

use crate::crypto::{
    bytes_to_hex_lower, generate_random_ascii, hex_to_bytes, md5_hex, rsa_decrypt_hex_32,
    rsa_encrypt_hex, run_decrypt, run_encrypt, CipherStyle,
};

pub const FRAME_HEAD: &[u8; 3] = b"MSG";
pub const FRAME_TAIL: &[u8; 4] = b"/MSG";
pub const CLOSE_FRAME: &[u8; 3] = b"CMG";

/// 单帧最大负载上限（64 MiB），防止恶意畸形包触发 OOM。
pub const MAX_FRAME_LEN: usize = 64 * 1024 * 1024;
/// 握手单步最大负载上限（64 KiB，足够容纳 16384-bit RSA 十六进制串）。
pub const MAX_HANDSHAKE_LEN: usize = 64 * 1024;
/// 握手总超时（对齐原版 `150 * 100ms = 15s`）。
pub const HANDSHAKE_TIMEOUT: Duration = Duration::from_secs(15);

#[derive(Debug, PartialEq, Eq)]
pub enum WireFrame {
    Msg(Vec<u8>),
    Close,
    Eof,
}

/// 将任意字节负载封装为 `"MSG" + len(LE u32) + payload + "/MSG"` 帧。
pub fn encode_msg_frame(payload: &[u8]) -> Vec<u8> {
    let mut out = Vec::with_capacity(payload.len() + 11);
    out.extend_from_slice(FRAME_HEAD);
    out.extend_from_slice(&(payload.len() as u32).to_le_bytes());
    out.extend_from_slice(payload);
    out.extend_from_slice(FRAME_TAIL);
    out
}

/// 异步写入一个 `"MSG"... "/MSG"` 帧并 flush。
pub async fn write_msg_frame<W: AsyncWrite + Unpin>(
    writer: &mut W,
    payload: &[u8],
) -> io::Result<()> {
    let frame = encode_msg_frame(payload);
    writer.write_all(&frame).await?;
    writer.flush().await
}

/// 异步读取一帧（支持 `"CMG"` 3 字节关闭帧与 `"MSG" + len + payload + "/MSG"` 数据帧）。
pub async fn read_wire_frame<R: AsyncRead + Unpin>(
    reader: &mut R,
    max_len: usize,
) -> io::Result<WireFrame> {
    let mut tag = [0u8; 3];
    // 首个字节遇到 UnexpectedEof 视为正常连接关闭
    let n0 = reader.read(&mut tag[0..1]).await?;
    if n0 == 0 {
        return Ok(WireFrame::Eof);
    }
    reader.read_exact(&mut tag[1..3]).await?;

    if &tag == CLOSE_FRAME {
        return Ok(WireFrame::Close);
    }
    if &tag != FRAME_HEAD {
        return Err(io::Error::new(
            io::ErrorKind::InvalidData,
            "invalid ESSLayer frame header",
        ));
    }

    let mut len_buf = [0u8; 4];
    reader.read_exact(&mut len_buf).await?;
    let payload_len_i32 = i32::from_le_bytes(len_buf);
    if payload_len_i32 < 0 || (payload_len_i32 as usize) > max_len {
        return Err(io::Error::new(
            io::ErrorKind::InvalidData,
            "ESSLayer frame length out of bounds",
        ));
    }
    let payload_len = payload_len_i32 as usize;

    let mut payload = vec![0u8; payload_len];
    if payload_len > 0 {
        reader.read_exact(&mut payload).await?;
    }

    let mut tail = [0u8; 4];
    reader.read_exact(&mut tail).await?;
    if &tail != FRAME_TAIL {
        return Err(io::Error::new(
            io::ErrorKind::InvalidData,
            "invalid ESSLayer frame trailer",
        ));
    }

    Ok(WireFrame::Msg(payload))
}

/// 服务端异步 RSA 握手（对齐原版 `RSAShankHand`）。
pub async fn server_handshake<S: AsyncRead + AsyncWrite + Unpin>(
    stream: &mut S,
    priv_key_hex: &str,
    modulus_hex: &str,
) -> io::Result<(Vec<u8>, CipherStyle)> {
    timeout(HANDSHAKE_TIMEOUT, async {
        // 1. 接收客户端 10 字节随机挑战
        let chal = match read_wire_frame(stream, MAX_HANDSHAKE_LEN).await? {
            WireFrame::Msg(v) if v.len() == 10 => v,
            _ => {
                return Err(io::Error::new(
                    io::ErrorKind::InvalidData,
                    "invalid handshake challenge length",
                ))
            }
        };

        // 2. 计算 MD5 并用服务端私钥 RSA 签名发回
        let digest_hex = md5_hex(&chal);
        let sig_hex = rsa_encrypt_hex(priv_key_hex, modulus_hex, &digest_hex).ok_or_else(|| {
            io::Error::new(io::ErrorKind::InvalidInput, "RSA private key signing failed")
        })?;
        write_msg_frame(stream, sig_hex.as_bytes()).await?;

        // 3. 接收客户端发来的 RSA 加密会话密钥 + 末尾算法标识（'R' = RC4，其余 = DES）
        let key_pkt = match read_wire_frame(stream, MAX_HANDSHAKE_LEN).await? {
            WireFrame::Msg(v) if v.len() >= 2 => v,
            _ => {
                return Err(io::Error::new(
                    io::ErrorKind::InvalidData,
                    "invalid handshake session key packet",
                ))
            }
        };
        let style = CipherStyle::from_wire_tag(*key_pkt.last().unwrap());
        let cipher_hex = std::str::from_utf8(&key_pkt[..key_pkt.len() - 1]).map_err(|_| {
            io::Error::new(io::ErrorKind::InvalidData, "non-ASCII session key cipher")
        })?;

        let key_hex_32 = rsa_decrypt_hex_32(priv_key_hex, modulus_hex, cipher_hex).ok_or_else(
            || io::Error::new(io::ErrorKind::InvalidData, "RSA decrypt session key failed"),
        )?;
        let session_key = hex_to_bytes(&key_hex_32).ok_or_else(|| {
            io::Error::new(io::ErrorKind::InvalidData, "invalid decrypted session key hex")
        })?;
        if session_key.is_empty() {
            return Err(io::Error::new(
                io::ErrorKind::InvalidData,
                "empty session key",
            ));
        }

        Ok((session_key, style))
    })
    .await
    .map_err(|_| io::Error::new(io::ErrorKind::TimedOut, "ESSLayer server handshake timeout"))?
}

/// 客户端异步 RSA 握手（对齐原版 `ClientShankHand`）。
pub async fn client_handshake<S: AsyncRead + AsyncWrite + Unpin>(
    stream: &mut S,
    pub_key_hex: &str,
    modulus_hex: &str,
    style: CipherStyle,
) -> io::Result<Vec<u8>> {
    client_handshake_until(stream, pub_key_hex, modulus_hex, style, None).await
}

pub(crate) async fn client_handshake_until<S: AsyncRead + AsyncWrite + Unpin>(
    stream: &mut S,
    pub_key_hex: &str,
    modulus_hex: &str,
    style: CipherStyle,
    deadline: Option<tokio::time::Instant>,
) -> io::Result<Vec<u8>> {
    let deadline = deadline.unwrap_or_else(|| tokio::time::Instant::now() + HANDSHAKE_TIMEOUT);
    tokio::time::timeout_at(deadline, async {
        // 1. 生成 16 字节随机 ASCII 会话密钥与 10 字节随机挑战
        let session_key = generate_random_ascii(16);
        let chal = generate_random_ascii(10);
        let expected_md5 = md5_hex(&chal);

        // 2. 发送 10 字节挑战
        write_msg_frame(stream, &chal).await?;

        // 3. 接收服务端 RSA 签名并用公钥验签
        let sig_bytes = match read_wire_frame(stream, MAX_HANDSHAKE_LEN).await? {
            WireFrame::Msg(v) if !v.is_empty() => v,
            _ => {
                return Err(io::Error::new(
                    io::ErrorKind::InvalidData,
                    "invalid handshake server signature",
                ))
            }
        };
        let sig_hex = std::str::from_utf8(&sig_bytes).map_err(|_| {
            io::Error::new(io::ErrorKind::InvalidData, "non-ASCII server signature")
        })?;
        let decrypted_md5 =
            rsa_decrypt_hex_32(pub_key_hex, modulus_hex, sig_hex).ok_or_else(|| {
                io::Error::new(io::ErrorKind::InvalidData, "RSA verify server signature failed")
            })?;
        if !decrypted_md5.eq_ignore_ascii_case(&expected_md5) {
            return Err(io::Error::new(
                io::ErrorKind::PermissionDenied,
                "server RSA identity verification failed",
            ));
        }

        // 4. 将 16 字节会话密钥转为 32 字符 hex，公钥加密并追加 'R'/'D' 标志发送
        let key_hex = bytes_to_hex_lower(&session_key);
        let mut enc_key = rsa_encrypt_hex(pub_key_hex, modulus_hex, &key_hex)
            .ok_or_else(|| {
                io::Error::new(io::ErrorKind::InvalidInput, "RSA encrypt session key failed")
            })?
            .into_bytes();
        enc_key.push(style.wire_tag());
        write_msg_frame(stream, &enc_key).await?;

        Ok(session_key)
    })
    .await
    .map_err(|_| io::Error::new(io::ErrorKind::TimedOut, "ESSLayer client handshake timeout"))?
}

/// 客户端防重放序号递增（对齐原版 `ClientMakeData`：初始 1，发前递增为 2..=9999，到 9999 回绕至 1）。
#[inline]
pub fn next_client_seq(cur: &mut i32) -> i32 {
    if *cur >= 9999 {
        *cur = 1;
    } else {
        *cur += 1;
    }
    *cur
}

/// 客户端封包（C -> S，含 4 字节防重放序号 + 32 字节 MD5 hex + 业务数据，对齐 `ClientMakeData`）。
pub fn client_pack_data(seq: i32, payload: &[u8], key: &[u8], style: CipherStyle) -> Vec<u8> {
    let digest = md5_hex(payload);
    let mut plain = Vec::with_capacity(36 + payload.len());
    plain.extend_from_slice(&seq.to_le_bytes());
    plain.extend_from_slice(digest.as_bytes());
    plain.extend_from_slice(payload);
    run_encrypt(&plain, key, style)
}

/// 服务端解包（C -> S，校验防重放序号与 MD5，对齐 `UnMakeData`）。
pub fn server_unpack_data(
    cipher: &[u8],
    last_seq: &mut i32,
    key: &[u8],
    style: CipherStyle,
) -> Option<Vec<u8>> {
    let plain = run_decrypt(cipher, key, style)?;
    if plain.len() < 36 {
        return None;
    }
    let seq = i32::from_le_bytes(plain[0..4].try_into().ok()?);
    // 对齐原版 `UnMakeData:0x53..0x64`：seq > last_seq 或 (last_seq > 9990 && seq < 10)
    if seq <= *last_seq && !(*last_seq > 9990 && seq < 10) {
        return None;
    }
    let recv_md5 = std::str::from_utf8(&plain[4..36]).ok()?;
    let data = &plain[36..];
    let calc_md5 = md5_hex(data);
    if !recv_md5.eq_ignore_ascii_case(&calc_md5) {
        return None;
    }
    *last_seq = seq;
    Some(data.to_vec())
}

/// 服务端封包（S -> C，含 32 字节 MD5 hex + 业务数据，无序号，对齐 `MakeData`）。
pub fn server_pack_data(payload: &[u8], key: &[u8], style: CipherStyle) -> Vec<u8> {
    let digest = md5_hex(payload);
    let mut plain = Vec::with_capacity(32 + payload.len());
    plain.extend_from_slice(digest.as_bytes());
    plain.extend_from_slice(payload);
    run_encrypt(&plain, key, style)
}

/// 客户端解包（S -> C，校验 32 字节 MD5，对齐 `ClientUnMakeData`）。
pub fn client_unpack_data(cipher: &[u8], key: &[u8], style: CipherStyle) -> Option<Vec<u8>> {
    let plain = run_decrypt(cipher, key, style)?;
    if plain.len() < 32 {
        return None;
    }
    let recv_md5 = std::str::from_utf8(&plain[0..32]).ok()?;
    let data = &plain[32..];
    let calc_md5 = md5_hex(data);
    if !recv_md5.eq_ignore_ascii_case(&calc_md5) {
        return None;
    }
    Some(data.to_vec())
}

#[cfg(test)]
mod tests {
    use super::*;
    use num_bigint_dig::{BigInt, BigUint, Sign};

    fn test_rsa_keypair() -> (String, String, String) {
        let p = BigUint::parse_bytes(b"ffffffffffffffffffffffffffffff61", 16).unwrap();
        let q = BigUint::parse_bytes(b"ffffffffffffffffffffffffffffff53", 16).unwrap();
        let n = &p * &q;
        let phi = (&p - 1u32) * (&q - 1u32);
        let e = BigUint::from(65537u32);
        let mut t = BigInt::from(0);
        let mut new_t = BigInt::from(1);
        let mut r = BigInt::from_biguint(Sign::Plus, phi.clone());
        let mut new_r = BigInt::from_biguint(Sign::Plus, e.clone());
        while new_r != BigInt::from(0) {
            let quot = &r / &new_r;
            let nt = &t - &quot * &new_t;
            t = new_t;
            new_t = nt;
            let nr = &r - &quot * &new_r;
            r = new_r;
            new_r = nr;
        }
        if t < BigInt::from(0) {
            t += BigInt::from_biguint(Sign::Plus, phi);
        }
        let d = t.to_biguint().unwrap();
        (e.to_str_radix(16), d.to_str_radix(16), n.to_str_radix(16))
    }

    #[tokio::test]
    async fn handshake_and_bidirectional_packets_rc4_and_des() {
        let (e_hex, d_hex, n_hex) = test_rsa_keypair();
        for style in [CipherStyle::Rc4, CipherStyle::Des] {
            let (mut s_io, mut c_io) = tokio::io::duplex(4096);
            let d_cl = d_hex.clone();
            let n_cl = n_hex.clone();
            let srv_task = tokio::spawn(async move { server_handshake(&mut s_io, &d_cl, &n_cl).await });
            let cli_key = client_handshake(&mut c_io, &e_hex, &n_hex, style)
                .await
                .expect("client handshake");
            let (srv_key, srv_style) = srv_task.await.unwrap().expect("server handshake");
            assert_eq!(srv_key, cli_key);
            assert_eq!(srv_style, style);

            // C -> S packet with replay check & wrap-around
            let mut c_seq = 1;
            let mut s_last = 0;
            let s1 = next_client_seq(&mut c_seq);
            let pkt = client_pack_data(s1, b"hello server", &cli_key, style);
            let unpacked = server_unpack_data(&pkt, &mut s_last, &srv_key, srv_style).unwrap();
            assert_eq!(unpacked, b"hello server");
            // Replay rejected!
            assert!(server_unpack_data(&pkt, &mut s_last, &srv_key, srv_style).is_none());

            // Wrap-around check: last=9999 -> next=1 accepted
            c_seq = 9999;
            s_last = 9999;
            let s_wrap = next_client_seq(&mut c_seq);
            assert_eq!(s_wrap, 1);
            let pkt2 = client_pack_data(s_wrap, b"wrapped", &cli_key, style);
            assert_eq!(
                server_unpack_data(&pkt2, &mut s_last, &srv_key, srv_style).unwrap(),
                b"wrapped"
            );

            // S -> C packet (no seq)
            let spkt = server_pack_data(b"hello client!", &srv_key, srv_style);
            let c_unpacked = client_unpack_data(&spkt, &cli_key, style).unwrap();
            assert_eq!(c_unpacked, b"hello client!");
        }
    }
}
