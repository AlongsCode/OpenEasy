//! Self-contained native cryptography & biomechanics algorithms for MiniERT.
//!
//! Zero external crate dependencies:
//! - RFC 6234 / FIPS 180-4 compliant SHA-256 (`Sha256`, `sha256_bytes`, `sha256_hex`)
//! - Native posture assessment algorithm (`eval_posture_score`, `eval_posture_score_json`)

// ============================================================================
// Pure-Rust RFC 6234 / FIPS 180-4 SHA-256
// ============================================================================

const INITIAL_H: [u32; 8] = [
    0x6a09_e667,
    0xbb67_ae85,
    0x3c6e_f372,
    0xa54f_f53a,
    0x510e_527f,
    0x9b05_688c,
    0x1f83_d9ab,
    0x5be0_cd19,
];

const K: [u32; 64] = [
    0x428a_2f98, 0x7137_4491, 0xb5c0_fbcf, 0xe9b5_dba5,
    0x3956_c25b, 0x59f1_11f1, 0x923f_82a4, 0xab1c_5ed5,
    0xd807_aa98, 0x1283_5b01, 0x2431_85be, 0x550c_7dc3,
    0x72be_5d74, 0x80de_b1fe, 0x9bdc_06a7, 0xc19b_f174,
    0xe49b_69c1, 0xefbe_4786, 0x0fc1_9dc6, 0x240c_a1cc,
    0x2de9_2c6f, 0x4a74_84aa, 0x5cb0_a9dc, 0x76f9_88da,
    0x983e_5152, 0xa831_c66d, 0xb003_27c8, 0xbf59_7fc7,
    0xc6e0_0bf3, 0xd5a7_9147, 0x06ca_6351, 0x1429_2967,
    0x27b7_0a85, 0x2e1b_2138, 0x4d2c_6dfc, 0x5338_0d13,
    0x650a_7354, 0x766a_0abb, 0x81c2_c92e, 0x9272_2c85,
    0xa2bf_e8a1, 0xa81a_664b, 0xc24b_8b70, 0xc76c_51a3,
    0xd192_e819, 0xd699_0624, 0xf40e_3585, 0x106a_a070,
    0x19a4_c116, 0x1e37_6c08, 0x2748_774c, 0x34b0_bcb5,
    0x391c_0cb3, 0x4ed8_aa4a, 0x5b9c_ca4f, 0x682e_6ff3,
    0x748f_82ee, 0x78a5_636f, 0x84c8_7814, 0x8cc7_0208,
    0x90be_fffa, 0xa450_6ceb, 0xbef9_a3f7, 0xc671_78f2,
];

/// Streaming SHA-256 hasher.
#[derive(Clone)]
pub struct Sha256 {
    state: [u32; 8],
    buffer: [u8; 64],
    buf_len: usize,
    total_bits: u64,
}

impl Sha256 {
    #[inline]
    pub const fn new() -> Self {
        Self {
            state: INITIAL_H,
            buffer: [0u8; 64],
            buf_len: 0,
            total_bits: 0,
        }
    }

    pub fn update(&mut self, mut input: &[u8]) {
        self.total_bits = self.total_bits.wrapping_add((input.len() as u64).wrapping_mul(8));

        if self.buf_len > 0 {
            let needed = 64 - self.buf_len;
            if input.len() < needed {
                self.buffer[self.buf_len..self.buf_len + input.len()].copy_from_slice(input);
                self.buf_len += input.len();
                return;
            }
            self.buffer[self.buf_len..64].copy_from_slice(&input[..needed]);
            let block = self.buffer;
            Self::compress(&mut self.state, &block);
            self.buf_len = 0;
            input = &input[needed..];
        }

        let mut chunks = input.chunks_exact(64);
        for chunk in &mut chunks {
            let mut block = [0u8; 64];
            block.copy_from_slice(chunk);
            Self::compress(&mut self.state, &block);
        }

        let rem = chunks.remainder();
        if !rem.is_empty() {
            self.buffer[..rem.len()].copy_from_slice(rem);
            self.buf_len = rem.len();
        }
    }

    pub fn finalize(mut self) -> [u8; 32] {
        let bit_len = self.total_bits;

        // Append 0x80 delimiter
        self.buffer[self.buf_len] = 0x80;
        self.buf_len += 1;

        // If fewer than 8 bytes remain for length, pad and compress now
        if self.buf_len > 56 {
            self.buffer[self.buf_len..64].fill(0);
            let block = self.buffer;
            Self::compress(&mut self.state, &block);
            self.buf_len = 0;
        }

        self.buffer[self.buf_len..56].fill(0);
        self.buffer[56..64].copy_from_slice(&bit_len.to_be_bytes());
        let final_block = self.buffer;
        Self::compress(&mut self.state, &final_block);

        let mut out = [0u8; 32];
        for (i, word) in self.state.iter().enumerate() {
            out[i * 4..i * 4 + 4].copy_from_slice(&word.to_be_bytes());
        }
        out
    }

    #[inline]
    fn compress(state: &mut [u32; 8], block: &[u8; 64]) {
        let mut w = [0u32; 64];
        for i in 0..16 {
            let j = i * 4;
            w[i] = u32::from_be_bytes([block[j], block[j + 1], block[j + 2], block[j + 3]]);
        }
        for i in 16..64 {
            let s0 = w[i - 15].rotate_right(7) ^ w[i - 15].rotate_right(18) ^ (w[i - 15] >> 3);
            let s1 = w[i - 2].rotate_right(17) ^ w[i - 2].rotate_right(19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16]
                .wrapping_add(s0)
                .wrapping_add(w[i - 7])
                .wrapping_add(s1);
        }

        let [mut a, mut b, mut c, mut d, mut e, mut f, mut g, mut h] = *state;

        for i in 0..64 {
            let s1 = e.rotate_right(6) ^ e.rotate_right(11) ^ e.rotate_right(25);
            let ch = (e & f) ^ ((!e) & g);
            let temp1 = h
                .wrapping_add(s1)
                .wrapping_add(ch)
                .wrapping_add(K[i])
                .wrapping_add(w[i]);
            let s0 = a.rotate_right(2) ^ a.rotate_right(13) ^ a.rotate_right(22);
            let maj = (a & b) ^ (a & c) ^ (b & c);
            let temp2 = s0.wrapping_add(maj);

            h = g;
            g = f;
            f = e;
            e = d.wrapping_add(temp1);
            d = c;
            c = b;
            b = a;
            a = temp1.wrapping_add(temp2);
        }

        state[0] = state[0].wrapping_add(a);
        state[1] = state[1].wrapping_add(b);
        state[2] = state[2].wrapping_add(c);
        state[3] = state[3].wrapping_add(d);
        state[4] = state[4].wrapping_add(e);
        state[5] = state[5].wrapping_add(f);
        state[6] = state[6].wrapping_add(g);
        state[7] = state[7].wrapping_add(h);
    }
}

impl Default for Sha256 {
    fn default() -> Self {
        Self::new()
    }
}

/// Computes the 32-byte SHA-256 digest of `data`.
pub fn sha256_bytes(data: &[u8]) -> [u8; 32] {
    let mut hasher = Sha256::new();
    hasher.update(data);
    hasher.finalize()
}

/// Computes the lowercase 64-character hexadecimal SHA-256 digest of `data`.
pub fn sha256_hex(data: &[u8]) -> String {
    const HEX: &[u8; 16] = b"0123456789abcdef";
    let digest = sha256_bytes(data);
    let mut out = String::with_capacity(64);
    for byte in digest {
        out.push(HEX[(byte >> 4) as usize] as char);
        out.push(HEX[(byte & 0x0F) as usize] as char);
    }
    out
}

// ============================================================================
// Native Biomechanics Posture Evaluator
// ============================================================================

/// Structured posture evaluation result produced by MiniERT's native engine.
#[derive(Clone, Debug, PartialEq)]
pub struct PostureScore {
    pub overall: f64,
    pub front: f64,
    pub side: f64,
    pub grade: &'static str,
    pub engine: &'static str,
}

impl PostureScore {
    /// Serializes to compact JSON matching:
    /// `{"overall":..,"front":..,"side":..,"grade":"..","engine":"MiniERT-Rust-Native"}`
    pub fn to_json(&self) -> String {
        format!(
            "{{\"overall\":{:.1},\"front\":{:.1},\"side\":{:.1},\"grade\":\"{}\",\"engine\":\"{}\"}}",
            self.overall, self.front, self.side, self.grade, self.engine
        )
    }
}

#[inline]
fn sanitize(value: f64, fallback: f64) -> f64 {
    if value.is_finite() {
        value
    } else {
        fallback
    }
}

#[inline]
fn round1(value: f64) -> f64 {
    (value * 10.0).round() / 10.0
}

/// Evaluates front-view and side-view posture metrics using standard clinical
/// thresholds:
///
/// - `head_tilt_deg`: lateral head tilt in degrees (ideal `0°`, tolerance `±1°`)
/// - `shoulder_diff_pct`: left/right shoulder height asymmetry in percent (ideal `0%`, tolerance `±1%`)
/// - `cva_deg`: craniovertebral angle in degrees (healthy `>= 50°`, forward head `< 48°`)
/// - `kyphosis_deg`: thoracic kyphosis angle in degrees (normal range `20°..=40°`)
/// - `pelvic_deg`: pelvic tilt angle in degrees (normal anterior tilt `0°..=12°`)
pub fn eval_posture_score(
    head_tilt_deg: f64,
    shoulder_diff_pct: f64,
    cva_deg: f64,
    kyphosis_deg: f64,
    pelvic_deg: f64,
) -> PostureScore {
    let head_tilt = sanitize(head_tilt_deg, 0.0).abs();
    let shoulder_diff = sanitize(shoulder_diff_pct, 0.0).abs();
    let cva = sanitize(cva_deg, 50.0);
    let kyphosis = sanitize(kyphosis_deg, 32.0);
    let pelvic = sanitize(pelvic_deg, 8.0);

    // Front-view alignment penalties
    let head_penalty = ((head_tilt - 1.0).max(0.0) * 3.2).min(50.0);
    let shoulder_penalty = ((shoulder_diff - 1.0).max(0.0) * 4.5).min(50.0);
    let front_raw = (100.0 - head_penalty - shoulder_penalty).clamp(0.0, 100.0);

    // Side-view sagittal alignment penalties
    let cva_forward_penalty = ((50.0 - cva).max(0.0) * 2.2).min(40.0);
    let cva_hyper_penalty = ((cva - 65.0).max(0.0) * 0.8).min(10.0);
    let cva_penalty = (cva_forward_penalty + cva_hyper_penalty).min(40.0);

    let kyphosis_penalty = if kyphosis > 40.0 {
        ((kyphosis - 40.0) * 1.6).min(35.0)
    } else if kyphosis < 20.0 {
        ((20.0 - kyphosis) * 1.2).min(35.0)
    } else {
        0.0
    };

    let pelvic_penalty = if pelvic > 12.0 {
        ((pelvic - 12.0) * 1.8).min(25.0)
    } else if pelvic < 0.0 {
        ((-pelvic) * 1.8).min(25.0)
    } else {
        0.0
    };

    let side_raw = (100.0 - cva_penalty - kyphosis_penalty - pelvic_penalty).clamp(0.0, 100.0);
    let overall_raw = (front_raw * 0.45 + side_raw * 0.55).clamp(0.0, 100.0);

    let front = round1(front_raw);
    let side = round1(side_raw);
    let overall = round1(overall_raw);

    let grade = if overall >= 90.0 {
        "A"
    } else if overall >= 80.0 {
        "B"
    } else if overall >= 70.0 {
        "C"
    } else if overall >= 60.0 {
        "D"
    } else {
        "E"
    };

    PostureScore {
        overall,
        front,
        side,
        grade,
        engine: "MiniERT-Rust-Native",
    }
}

/// Evaluates posture metrics and returns the compact JSON payload directly.
pub fn eval_posture_score_json(
    head_tilt_deg: f64,
    shoulder_diff_pct: f64,
    cva_deg: f64,
    kyphosis_deg: f64,
    pelvic_deg: f64,
) -> String {
    eval_posture_score(
        head_tilt_deg,
        shoulder_diff_pct,
        cva_deg,
        kyphosis_deg,
        pelvic_deg,
    )
    .to_json()
}
