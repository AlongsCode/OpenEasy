#[inline]
const fn rotl32(x: u32, n: u32) -> u32 {
    x.rotate_left(n)
}

fn md5_transform(state: &mut [u32; 4], block: &[u8; 64]) {
    const K: [u32; 64] = [
        0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613,
        0xfd469501, 0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193,
        0xa679438e, 0x49b40821, 0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d,
        0x02441453, 0xd8a1e681, 0xe7d3fbc8, 0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed,
        0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a, 0xfffa3942, 0x8771f681, 0x6d9d6122,
        0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70, 0x289b7ec6, 0xeaa127fa,
        0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665, 0xf4292244,
        0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
        0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb,
        0xeb86d391,
    ];
    const S: [u32; 64] = [
        7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 5, 9, 14, 20, 5, 9, 14, 20,
        5, 9, 14, 20, 5, 9, 14, 20, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
        6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21,
    ];

    let mut x = [0u32; 16];
    for i in 0..16 {
        x[i] = u32::from_le_bytes([
            block[i * 4],
            block[i * 4 + 1],
            block[i * 4 + 2],
            block[i * 4 + 3],
        ]);
    }

    let (mut a, mut b, mut c, mut d) = (state[0], state[1], state[2], state[3]);
    for i in 0..64 {
        let (f, g) = if i < 16 {
            ((b & c) | ((!b) & d), i)
        } else if i < 32 {
            ((d & b) | ((!d) & c), (5 * i + 1) & 15)
        } else if i < 48 {
            (b ^ c ^ d, (3 * i + 5) & 15)
        } else {
            (c ^ (b | (!d)), (7 * i) & 15)
        };
        let tmp = d;
        d = c;
        c = b;
        b = b.wrapping_add(rotl32(
            a.wrapping_add(f).wrapping_add(K[i]).wrapping_add(x[g]),
            S[i],
        ));
        a = tmp;
    }
    state[0] = state[0].wrapping_add(a);
    state[1] = state[1].wrapping_add(b);
    state[2] = state[2].wrapping_add(c);
    state[3] = state[3].wrapping_add(d);
}

pub fn md5_hex_lower(data: &[u8]) -> [u8; 32] {
    let mut state = [0x67452301u32, 0xEFCDAB89u32, 0x98BADCFEu32, 0x10325476u32];
    let bit_len = (data.len() as u64).wrapping_mul(8);

    let mut off = 0usize;
    while off + 64 <= data.len() {
        let mut blk = [0u8; 64];
        blk.copy_from_slice(&data[off..off + 64]);
        md5_transform(&mut state, &blk);
        off += 64;
    }

    let mut tail = [0u8; 128];
    let rem = data.len() - off;
    if rem > 0 {
        tail[..rem].copy_from_slice(&data[off..]);
    }
    tail[rem] = 0x80;
    let pad_len = if rem < 56 { 64usize } else { 128usize };
    tail[pad_len - 8..pad_len].copy_from_slice(&bit_len.to_le_bytes());

    let mut b0 = [0u8; 64];
    b0.copy_from_slice(&tail[..64]);
    md5_transform(&mut state, &b0);
    if pad_len == 128 {
        let mut b1 = [0u8; 64];
        b1.copy_from_slice(&tail[64..128]);
        md5_transform(&mut state, &b1);
    }

    const HEX: &[u8; 16] = b"0123456789abcdef";
    let mut out = [0u8; 32];
    for i in 0..4 {
        let bytes = state[i].to_le_bytes();
        for b in 0..4 {
            let v = bytes[b];
            out[(i * 4 + b) * 2] = HEX[(v >> 4) as usize];
            out[(i * 4 + b) * 2 + 1] = HEX[(v & 0x0F) as usize];
        }
    }
    out
}

/// Exact Easy Language `CCryptFile::NewGetMD5` (swap adjacent hex pairs, then reverse 32 chars).
pub fn easy_password_md5(data: &[u8]) -> [u8; 32] {
    let mut out = md5_hex_lower(data);
    let mut i = 0;
    while i < 32 {
        out.swap(i, i + 1);
        i += 2;
    }
    out.reverse();
    out
}

#[derive(Clone, Copy, PartialEq, Eq)]
pub struct Rc4Key {
    pub state: [u8; 256],
    pub x: u8,
    pub y: u8,
}

impl Default for Rc4Key {
    fn default() -> Self {
        Self {
            state: [0u8; 256],
            x: 0,
            y: 0,
        }
    }
}

pub fn rc4_prepare_key(bytes: &[u8]) -> Rc4Key {
    let mut key = Rc4Key::default();
    for i in 0..256 {
        key.state[i] = i as u8;
    }
    if bytes.is_empty() {
        return key;
    }
    let mut pos = 0usize;
    let mut idx = 0u8;
    for i in 0..256 {
        idx = idx.wrapping_add(key.state[i]).wrapping_add(bytes[pos]);
        key.state.swap(i, idx as usize);
        pos = (pos + 1) % bytes.len();
    }
    key
}

#[inline]
fn rc4_next_byte(key: &mut Rc4Key) -> u8 {
    key.x = key.x.wrapping_add(1);
    key.y = key.y.wrapping_add(key.state[key.x as usize]);
    key.state.swap(key.x as usize, key.y as usize);
    let idx = key.state[key.x as usize].wrapping_add(key.state[key.y as usize]);
    key.state[idx as usize]
}

#[inline]
pub fn rc4_skip(count: usize, key: &mut Rc4Key) {
    for _ in 0..count {
        let _ = rc4_next_byte(key);
    }
}

#[inline]
pub fn rc4_xor(bytes: &mut [u8], key: &mut Rc4Key) {
    for b in bytes.iter_mut() {
        *b ^= rc4_next_byte(key);
    }
}

#[derive(Clone, Default)]
pub struct BlockRc4Codec {
    pub encryption_offset: i64,
    pub read_hash: [u8; 32],
    pub read_key: Rc4Key,
    pub write_hash: [u8; 32],
    pub write_key: Rc4Key,
}

impl BlockRc4Codec {
    pub fn set_password(&mut self, password: &str, plain_offset: i32) {
        self.encryption_offset = (plain_offset.max(0)) as i64;
        self.read_hash = [0u8; 32];
        self.write_hash = [0u8; 32];
        self.read_key = Rc4Key::default();
        self.write_key = Rc4Key::default();
        if password.is_empty() {
            return;
        }
        let bytes = password.as_bytes();
        self.read_key = rc4_prepare_key(bytes);
        self.read_hash = easy_password_md5(bytes);
        self.write_hash = self.read_hash;
        self.write_key = self.read_key;
    }

    #[inline]
    pub fn read_active(&self) -> bool {
        self.read_hash[0] != 0
    }

    #[inline]
    pub fn write_active(&self) -> bool {
        self.write_hash[0] != 0
    }

    /// Exact `CCryptFile::CallRC4` 4096-byte random-access block transform.
    pub fn transform(&self, mut position: i64, mut buf: &mut [u8], reading: bool) {
        let active_hash = if reading {
            &self.read_hash
        } else {
            &self.write_hash
        };
        if active_hash[0] == 0 || buf.is_empty() {
            return;
        }

        if position < self.encryption_offset {
            let prefix = (self.encryption_offset - position) as usize;
            if prefix >= buf.len() {
                return;
            }
            buf = &mut buf[prefix..];
            position = self.encryption_offset;
        }

        const BLOCK_SIZE: i64 = 4096;
        let mut stream = if reading {
            self.read_key
        } else {
            self.write_key
        };

        let mut block = position / BLOCK_SIZE;
        let mut off = (position % BLOCK_SIZE) as usize;
        rc4_skip((block as usize).saturating_mul(4), &mut stream);

        let mut bkey = [0u8; 40];
        bkey[4..36].copy_from_slice(active_hash);

        let mut slice = buf;
        while !slice.is_empty() {
            let mut seed_bytes = [0u8; 4];
            rc4_xor(&mut seed_bytes, &mut stream);
            let seed = u32::from_le_bytes(seed_bytes);
            let block_seed = seed ^ (block as u32);
            block += 1;
            bkey[0..4].copy_from_slice(&seed_bytes);
            bkey[36..40].copy_from_slice(&block_seed.to_le_bytes());

            let mut working = rc4_prepare_key(&bkey);
            rc4_skip(36 + off, &mut working);
            let chunk = slice.len().min((BLOCK_SIZE as usize) - off);
            rc4_xor(&mut slice[..chunk], &mut working);
            slice = &mut slice[chunk..];
            off = 0;
        }
    }
}
