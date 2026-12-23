//! MySQL 认证密码学原语（SHA-1/SHA-256、ASN.1 SPKI 与 RSA-OAEP-SHA1）。

use std::collections::hash_map::RandomState;
use std::hash::{BuildHasher, Hasher};
use std::sync::atomic::{AtomicU64, Ordering};
use std::time::{SystemTime, UNIX_EPOCH};

// ============================================================================
// 1. SHA-1 (RFC 3174)
// ============================================================================

pub fn sha1(data: &[u8]) -> [u8; 20] {
    let mut h0: u32 = 0x6745_2301;
    let mut h1: u32 = 0xEFCD_AB89;
    let mut h2: u32 = 0x98BA_DCFE;
    let mut h3: u32 = 0x1032_5476;
    let mut h4: u32 = 0xC3D2_E1F0;

    let bit_len = (data.len() as u64).wrapping_mul(8);
    let mut msg = Vec::with_capacity(data.len() + 72);
    msg.extend_from_slice(data);
    msg.push(0x80);
    while msg.len() % 64 != 56 {
        msg.push(0);
    }
    msg.extend_from_slice(&bit_len.to_be_bytes());

    let mut w = [0u32; 80];
    for chunk in msg.chunks_exact(64) {
        for (i, slot) in w.iter_mut().take(16).enumerate() {
            let b = &chunk[i * 4..i * 4 + 4];
            *slot = u32::from_be_bytes([b[0], b[1], b[2], b[3]]);
        }
        for i in 16..80 {
            w[i] = (w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16]).rotate_left(1);
        }

        let (mut a, mut b, mut c, mut d, mut e) = (h0, h1, h2, h3, h4);
        for (i, &wi) in w.iter().enumerate() {
            let (f, k) = match i {
                0..=19 => ((b & c) | ((!b) & d), 0x5A82_7999u32),
                20..=39 => (b ^ c ^ d, 0x6ED9_EBA1u32),
                40..=59 => ((b & c) | (b & d) | (c & d), 0x8F1B_BCDC),
                _ => (b ^ c ^ d, 0xCA62_C1D6),
            };
            let temp = a
                .rotate_left(5)
                .wrapping_add(f)
                .wrapping_add(e)
                .wrapping_add(k)
                .wrapping_add(wi);
            e = d;
            d = c;
            c = b.rotate_left(30);
            b = a;
            a = temp;
        }

        h0 = h0.wrapping_add(a);
        h1 = h1.wrapping_add(b);
        h2 = h2.wrapping_add(c);
        h3 = h3.wrapping_add(d);
        h4 = h4.wrapping_add(e);
    }

    let mut out = [0u8; 20];
    out[0..4].copy_from_slice(&h0.to_be_bytes());
    out[4..8].copy_from_slice(&h1.to_be_bytes());
    out[8..12].copy_from_slice(&h2.to_be_bytes());
    out[12..16].copy_from_slice(&h3.to_be_bytes());
    out[16..20].copy_from_slice(&h4.to_be_bytes());
    out
}

/// `mysql_native_password`: `SHA1(password) XOR SHA1(scramble || SHA1(SHA1(password)))`.
pub fn mysql_native_password(password: &[u8], scramble: &[u8]) -> Vec<u8> {
    if password.is_empty() {
        return Vec::new();
    }
    let stage1 = sha1(password);
    let stage2 = sha1(&stage1);
    let mut buf = Vec::with_capacity(scramble.len() + 20);
    buf.extend_from_slice(scramble);
    buf.extend_from_slice(&stage2);
    let stage3 = sha1(&buf);
    let mut out = vec![0u8; 20];
    for i in 0..20 {
        out[i] = stage1[i] ^ stage3[i];
    }
    out
}

// ============================================================================
// 2. SHA-256 (FIPS 180-4)
// ============================================================================

const SHA256_K: [u32; 64] = [
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
];

pub fn sha256(data: &[u8]) -> [u8; 32] {
    let mut h: [u32; 8] = [
        0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
        0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19,
    ];

    let bit_len = (data.len() as u64).wrapping_mul(8);
    let mut msg = Vec::with_capacity(data.len() + 72);
    msg.extend_from_slice(data);
    msg.push(0x80);
    while msg.len() % 64 != 56 {
        msg.push(0);
    }
    msg.extend_from_slice(&bit_len.to_be_bytes());

    let mut w = [0u32; 64];
    for chunk in msg.chunks_exact(64) {
        for (i, slot) in w.iter_mut().take(16).enumerate() {
            let b = &chunk[i * 4..i * 4 + 4];
            *slot = u32::from_be_bytes([b[0], b[1], b[2], b[3]]);
        }
        for i in 16..64 {
            let s0 = w[i - 15].rotate_right(7) ^ w[i - 15].rotate_right(18) ^ (w[i - 15] >> 3);
            let s1 = w[i - 2].rotate_right(17) ^ w[i - 2].rotate_right(19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16]
                .wrapping_add(s0)
                .wrapping_add(w[i - 7])
                .wrapping_add(s1);
        }

        let [mut a, mut b, mut c, mut d, mut e, mut f, mut g, mut hh] = h;
        for i in 0..64 {
            let s1 = e.rotate_right(6) ^ e.rotate_right(11) ^ e.rotate_right(25);
            let ch = (e & f) ^ ((!e) & g);
            let temp1 = hh
                .wrapping_add(s1)
                .wrapping_add(ch)
                .wrapping_add(SHA256_K[i])
                .wrapping_add(w[i]);
            let s0 = a.rotate_right(2) ^ a.rotate_right(13) ^ a.rotate_right(22);
            let maj = (a & b) ^ (a & c) ^ (b & c);
            let temp2 = s0.wrapping_add(maj);

            hh = g;
            g = f;
            f = e;
            e = d.wrapping_add(temp1);
            d = c;
            c = b;
            b = a;
            a = temp1.wrapping_add(temp2);
        }

        h[0] = h[0].wrapping_add(a);
        h[1] = h[1].wrapping_add(b);
        h[2] = h[2].wrapping_add(c);
        h[3] = h[3].wrapping_add(d);
        h[4] = h[4].wrapping_add(e);
        h[5] = h[5].wrapping_add(f);
        h[6] = h[6].wrapping_add(g);
        h[7] = h[7].wrapping_add(hh);
    }

    let mut out = [0u8; 32];
    for (i, word) in h.iter().enumerate() {
        out[i * 4..i * 4 + 4].copy_from_slice(&word.to_be_bytes());
    }
    out
}

/// `caching_sha2_password` fast auth scramble:
/// `XOR(SHA256(password), SHA256(SHA256(SHA256(password)) || scramble))`.
pub fn caching_sha2_password(password: &[u8], scramble: &[u8]) -> Vec<u8> {
    if password.is_empty() {
        return Vec::new();
    }
    let stage1 = sha256(password);
    let stage2 = sha256(&stage1);
    let mut buf = Vec::with_capacity(32 + scramble.len());
    buf.extend_from_slice(&stage2);
    buf.extend_from_slice(scramble);
    let stage3 = sha256(&buf);
    let mut out = vec![0u8; 32];
    for i in 0..32 {
        out[i] = stage1[i] ^ stage3[i];
    }
    out
}

// ============================================================================
// 3. Minimal BigUint + PEM/DER RSA Public Key + RSAES-OAEP-SHA1
// ============================================================================

#[derive(Clone, Debug, PartialEq, Eq)]
struct BigUint {
    /// Little-endian base-2^32 limbs (no trailing zero limbs).
    limbs: Vec<u32>,
}

impl BigUint {
    fn zero() -> Self {
        Self { limbs: Vec::new() }
    }

    fn one() -> Self {
        Self { limbs: vec![1] }
    }

    fn trim(&mut self) {
        while self.limbs.last() == Some(&0) {
            self.limbs.pop();
        }
    }

    fn from_be_bytes(bytes: &[u8]) -> Self {
        let mut limbs = Vec::with_capacity((bytes.len() + 3) / 4);
        let mut i = bytes.len();
        while i > 0 {
            let start = i.saturating_sub(4);
            let mut val = 0u32;
            for &b in &bytes[start..i] {
                val = (val << 8) | (b as u32);
            }
            limbs.push(val);
            i = start;
        }
        let mut n = Self { limbs };
        n.trim();
        n
    }

    fn to_be_bytes_padded(&self, len: usize) -> Vec<u8> {
        let mut out = vec![0u8; len];
        for (i, &limb) in self.limbs.iter().enumerate() {
            let be = limb.to_be_bytes();
            for j in 0..4 {
                let byte_idx = i * 4 + (3 - j);
                if byte_idx < len {
                    out[len - 1 - byte_idx] = be[j];
                }
            }
        }
        out
    }

    fn bit_len(&self) -> usize {
        match self.limbs.last() {
            None => 0,
            Some(&top) => (self.limbs.len() - 1) * 32 + (32 - top.leading_zeros() as usize),
        }
    }

    fn get_bit(&self, bit: usize) -> bool {
        let limb_idx = bit / 32;
        if limb_idx >= self.limbs.len() {
            return false;
        }
        ((self.limbs[limb_idx] >> (bit % 32)) & 1) != 0
    }

    fn cmp_mag(&self, other: &Self) -> std::cmp::Ordering {
        if self.limbs.len() != other.limbs.len() {
            return self.limbs.len().cmp(&other.limbs.len());
        }
        for i in (0..self.limbs.len()).rev() {
            if self.limbs[i] != other.limbs[i] {
                return self.limbs[i].cmp(&other.limbs[i]);
            }
        }
        std::cmp::Ordering::Equal
    }

    fn shl1_add_bit(&mut self, bit: bool) {
        let mut carry = if bit { 1u32 } else { 0u32 };
        for limb in &mut self.limbs {
            let next_carry = *limb >> 31;
            *limb = (*limb << 1) | carry;
            carry = next_carry;
        }
        if carry != 0 {
            self.limbs.push(carry);
        }
    }

    fn sub_assign(&mut self, rhs: &Self) {
        let mut borrow: i64 = 0;
        for i in 0..self.limbs.len() {
            let a = self.limbs[i] as i64;
            let b = *rhs.limbs.get(i).unwrap_or(&0) as i64;
            let mut diff = a - b - borrow;
            if diff < 0 {
                diff += 1i64 << 32;
                borrow = 1;
            } else {
                borrow = 0;
            }
            self.limbs[i] = diff as u32;
        }
        self.trim();
    }

    fn mul(&self, rhs: &Self) -> Self {
        if self.limbs.is_empty() || rhs.limbs.is_empty() {
            return Self::zero();
        }
        let mut out = vec![0u32; self.limbs.len() + rhs.limbs.len()];
        for (i, &a) in self.limbs.iter().enumerate() {
            let mut carry = 0u64;
            for (j, &b) in rhs.limbs.iter().enumerate() {
                let prod = (a as u64) * (b as u64) + (out[i + j] as u64) + carry;
                out[i + j] = prod as u32;
                carry = prod >> 32;
            }
            out[i + rhs.limbs.len()] = carry as u32;
        }
        let mut res = Self { limbs: out };
        res.trim();
        res
    }

    fn rem(&self, modulus: &Self) -> Self {
        if modulus.limbs.is_empty() {
            return Self::zero();
        }
        if self.cmp_mag(modulus) == std::cmp::Ordering::Less {
            return self.clone();
        }
        let mut r = Self::zero();
        for bit in (0..self.bit_len()).rev() {
            r.shl1_add_bit(self.get_bit(bit));
            if r.cmp_mag(modulus) != std::cmp::Ordering::Less {
                r.sub_assign(modulus);
            }
        }
        r
    }

    fn modpow(&self, exp: &Self, modulus: &Self) -> Self {
        if modulus.limbs.is_empty() {
            return Self::zero();
        }
        let mut result = Self::one().rem(modulus);
        let mut base = self.rem(modulus);
        let bits = exp.bit_len();
        for bit in 0..bits {
            if exp.get_bit(bit) {
                result = result.mul(&base).rem(modulus);
            }
            if bit + 1 < bits {
                base = base.mul(&base).rem(modulus);
            }
        }
        result
    }
}

fn base64_decode(input: &[u8]) -> Option<Vec<u8>> {
    fn val(b: u8) -> Option<u8> {
        match b {
            b'A'..=b'Z' => Some(b - b'A'),
            b'a'..=b'z' => Some(b - b'a' + 26),
            b'0'..=b'9' => Some(b - b'0' + 52),
            b'+' => Some(62),
            b'/' => Some(63),
            _ => None,
        }
    }
    let mut out = Vec::with_capacity(input.len() * 3 / 4);
    let mut buf = [0u8; 4];
    let mut n = 0usize;
    let mut pad = 0usize;
    for &b in input {
        if b.is_ascii_whitespace() {
            continue;
        }
        if b == b'=' {
            buf[n] = 0;
            n += 1;
            pad += 1;
        } else if let Some(v) = val(b) {
            if pad > 0 {
                return None;
            }
            buf[n] = v;
            n += 1;
        } else {
            return None;
        }
        if n == 4 {
            let triple = ((buf[0] as u32) << 18)
                | ((buf[1] as u32) << 12)
                | ((buf[2] as u32) << 6)
                | (buf[3] as u32);
            out.push((triple >> 16) as u8);
            if pad < 2 {
                out.push((triple >> 8) as u8);
            }
            if pad < 1 {
                out.push(triple as u8);
            }
            n = 0;
            pad = 0;
        }
    }
    if n != 0 {
        return None;
    }
    Some(out)
}

fn read_der_tlv(data: &[u8]) -> Option<(u8, &[u8], &[u8])> {
    if data.len() < 2 {
        return None;
    }
    let tag = data[0];
    let first = data[1];
    let (len, hdr_len) = if first & 0x80 == 0 {
        (first as usize, 2usize)
    } else {
        let count = (first & 0x7F) as usize;
        if count == 0 || count > 4 || data.len() < 2 + count {
            return None;
        }
        let mut l = 0usize;
        for &b in &data[2..2 + count] {
            l = (l << 8) | (b as usize);
        }
        (l, 2 + count)
    };
    if data.len() < hdr_len + len {
        return None;
    }
    Some((tag, &data[hdr_len..hdr_len + len], &data[hdr_len + len..]))
}

pub struct RsaPublicKey {
    n: BigUint,
    e: BigUint,
    key_bytes: usize,
}

impl RsaPublicKey {
    /// Parses a PEM-encoded `PUBLIC KEY` (SubjectPublicKeyInfo) or `RSA PUBLIC KEY` (PKCS#1).
    pub fn from_pem(pem: &[u8]) -> Option<Self> {
        let text = core::str::from_utf8(pem).ok()?;
        let mut b64 = Vec::new();
        let mut in_body = false;
        let mut is_pkcs1 = false;
        for line in text.lines() {
            let trimmed = line.trim();
            if trimmed.starts_with("-----BEGIN ") {
                in_body = true;
                is_pkcs1 = trimmed.contains("RSA PUBLIC KEY");
                continue;
            }
            if trimmed.starts_with("-----END ") {
                break;
            }
            if in_body {
                b64.extend_from_slice(trimmed.as_bytes());
            }
        }
        let der = base64_decode(&b64)?;
        let (tag, outer, _) = read_der_tlv(&der)?;
        if tag != 0x30 {
            return None;
        }

        let rsa_seq = if is_pkcs1 {
            outer
        } else {
            // SubjectPublicKeyInfo: SEQUENCE { AlgorithmIdentifier, BIT STRING }
            let (alg_tag, _, rest) = read_der_tlv(outer)?;
            if alg_tag != 0x30 {
                return None;
            }
            let (bs_tag, bs_val, _) = read_der_tlv(rest)?;
            if bs_tag != 0x03 || bs_val.is_empty() || bs_val[0] != 0 {
                return None;
            }
            let (inner_tag, inner_seq, _) = read_der_tlv(&bs_val[1..])?;
            if inner_tag != 0x30 {
                return None;
            }
            inner_seq
        };

        let (n_tag, n_bytes, rest) = read_der_tlv(rsa_seq)?;
        let (e_tag, e_bytes, _) = read_der_tlv(rest)?;
        if n_tag != 0x02 || e_tag != 0x02 {
            return None;
        }
        let n_trimmed = if !n_bytes.is_empty() && n_bytes[0] == 0 {
            &n_bytes[1..]
        } else {
            n_bytes
        };
        let e_trimmed = if !e_bytes.is_empty() && e_bytes[0] == 0 {
            &e_bytes[1..]
        } else {
            e_bytes
        };
        let n = BigUint::from_be_bytes(n_trimmed);
        let e = BigUint::from_be_bytes(e_trimmed);
        let key_bytes = (n.bit_len() + 7) / 8;
        if key_bytes < 42 || e.limbs.is_empty() {
            return None;
        }
        Some(Self { n, e, key_bytes })
    }

    /// Encrypts `plaintext` with RFC 8017 RSAES-OAEP using SHA-1 and MGF1-SHA1
    /// (the exact scheme required by MySQL `caching_sha2_password` and `sha256_password`).
    pub fn encrypt_oaep_sha1(&self, plaintext: &[u8]) -> Option<Vec<u8>> {
        let k = self.key_bytes;
        let h_len = 20usize;
        if plaintext.len() > k.checked_sub(2 * h_len + 2)? {
            return None;
        }

        let l_hash = sha1(&[]);
        let ps_len = k - plaintext.len() - 2 * h_len - 2;
        let mut db = Vec::with_capacity(k - h_len - 1);
        db.extend_from_slice(&l_hash);
        db.resize(db.len() + ps_len, 0);
        db.push(0x01);
        db.extend_from_slice(plaintext);

        let seed = random_bytes_20();
        let db_mask = mgf1_sha1(&seed, db.len());
        let mut masked_db = vec![0u8; db.len()];
        for i in 0..db.len() {
            masked_db[i] = db[i] ^ db_mask[i];
        }

        let seed_mask = mgf1_sha1(&masked_db, h_len);
        let mut masked_seed = [0u8; 20];
        for i in 0..h_len {
            masked_seed[i] = seed[i] ^ seed_mask[i];
        }

        let mut em = Vec::with_capacity(k);
        em.push(0x00);
        em.extend_from_slice(&masked_seed);
        em.extend_from_slice(&masked_db);

        let m = BigUint::from_be_bytes(&em);
        let c = m.modpow(&self.e, &self.n);
        Some(c.to_be_bytes_padded(k))
    }
}

fn mgf1_sha1(seed: &[u8], out_len: usize) -> Vec<u8> {
    let mut out = Vec::with_capacity(out_len + 20);
    let mut buf = Vec::with_capacity(seed.len() + 4);
    let mut counter = 0u32;
    while out.len() < out_len {
        buf.clear();
        buf.extend_from_slice(seed);
        buf.extend_from_slice(&counter.to_be_bytes());
        out.extend_from_slice(&sha1(&buf));
        counter = counter.wrapping_add(1);
    }
    out.truncate(out_len);
    out
}

fn random_bytes_20() -> [u8; 20] {
    static COUNTER: AtomicU64 = AtomicU64::new(1);
    let mut entropy = Vec::with_capacity(64);
    for _ in 0..4 {
        let mut h = RandomState::new().build_hasher();
        h.write_u64(COUNTER.fetch_add(1, Ordering::Relaxed));
        entropy.extend_from_slice(&h.finish().to_le_bytes());
    }
    if let Ok(dur) = SystemTime::now().duration_since(UNIX_EPOCH) {
        entropy.extend_from_slice(&dur.as_nanos().to_le_bytes());
    }
    let stack_addr = &entropy as *const _ as usize;
    entropy.extend_from_slice(&stack_addr.to_le_bytes());
    let digest = sha256(&entropy);
    let mut out = [0u8; 20];
    out.copy_from_slice(&digest[..20]);
    out
}

/// XORs `(password + \0)` cyclically with `scramble` and encrypts with RSA-OAEP-SHA1.
pub fn rsa_encrypt_password(pem: &[u8], password: &[u8], scramble: &[u8]) -> Option<Vec<u8>> {
    let key = RsaPublicKey::from_pem(pem)?;
    let mut plain = Vec::with_capacity(password.len() + 1);
    plain.extend_from_slice(password);
    plain.push(0);
    if !scramble.is_empty() {
        for (i, b) in plain.iter_mut().enumerate() {
            *b ^= scramble[i % scramble.len()];
        }
    }
    key.encrypt_oaep_sha1(&plain)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn sha1_standard_vectors() {
        assert_eq!(
            hex(&sha1(b"")),
            "da39a3ee5e6b4b0d3255bfef95601890afd80709"
        );
        assert_eq!(
            hex(&sha1(b"abc")),
            "a9993e364706816aba3e25717850c26c9cd0d89d"
        );
    }

    #[test]
    fn sha256_standard_vectors() {
        assert_eq!(
            hex(&sha256(b"")),
            "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"
        );
        assert_eq!(
            hex(&sha256(b"abc")),
            "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"
        );
    }

    #[test]
    fn biguint_modpow_check() {
        let base = BigUint::from_be_bytes(&4u32.to_be_bytes());
        let exp = BigUint::from_be_bytes(&13u32.to_be_bytes());
        let modulus = BigUint::from_be_bytes(&497u32.to_be_bytes());
        let res = base.modpow(&exp, &modulus);
        assert_eq!(res, BigUint::from_be_bytes(&445u32.to_be_bytes()));
    }

    fn hex(bytes: &[u8]) -> String {
        let mut s = String::with_capacity(bytes.len() * 2);
        for &b in bytes {
            s.push_str(&format!("{:02x}", b));
        }
        s
    }
}
