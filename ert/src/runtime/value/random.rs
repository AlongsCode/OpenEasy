//! Thread-safe deterministic MT19937 PRNG (`置随机数种子` / `取随机数`).

use std::sync::{Mutex, OnceLock};
use std::time::{SystemTime, UNIX_EPOCH};

struct Mt19937 {
    mt: [u32; 624],
    index: usize,
    seed_step: u32,
}

impl Mt19937 {
    fn new(seed: u32) -> Self {
        let mut s = Self {
            mt: [0u32; 624],
            index: 624,
            seed_step: 0,
        };
        s.reseed(seed);
        s
    }

    fn reseed(&mut self, seed: u32) {
        self.mt[0] = seed;
        for i in 1..624 {
            let prev = self.mt[i - 1];
            self.mt[i] = 1812433253u32
                .wrapping_mul(prev ^ (prev >> 30))
                .wrapping_add(i as u32);
        }
        self.index = 624;
    }

    fn twist(&mut self) {
        const MATRIX_A: u32 = 0x9908_B0DF;
        const UPPER_MASK: u32 = 0x8000_0000;
        const LOWER_MASK: u32 = 0x7FFF_FFFF;
        for i in 0..624 {
            let y = (self.mt[i] & UPPER_MASK) | (self.mt[(i + 1) % 624] & LOWER_MASK);
            let mut x = self.mt[(i + 397) % 624] ^ (y >> 1);
            if (y & 1) != 0 {
                x ^= MATRIX_A;
            }
            self.mt[i] = x;
        }
        self.index = 0;
    }

    fn next_u32(&mut self) -> u32 {
        if self.index >= 624 {
            self.twist();
        }
        let mut y = self.mt[self.index];
        self.index += 1;
        y ^= y >> 11;
        y ^= (y << 7) & 0x9D2C_5680;
        y ^= (y << 15) & 0xEFC6_0000;
        y ^= y >> 18;
        y
    }
}

fn rng_instance() -> &'static Mutex<Mt19937> {
    static RNG: OnceLock<Mutex<Mt19937>> = OnceLock::new();
    RNG.get_or_init(|| Mutex::new(Mt19937::new(0x5489)))
}

pub fn seed_random(seed: Option<i32>) {
    let mut g = rng_instance().lock().unwrap_or_else(|e| e.into_inner());
    match seed {
        Some(s) => g.reseed(s as u32),
        None => {
            let ticks = SystemTime::now()
                .duration_since(UNIX_EPOCH)
                .map(|d| d.as_nanos() as u32)
                .unwrap_or(0x1234_5678);
            let v = ticks.wrapping_add(g.seed_step);
            g.seed_step = g.seed_step.wrapping_add((v & 0xFF).wrapping_add(100));
            g.reseed(v);
        }
    }
}

pub fn next_random_range(mut lo: i32, mut hi: i32) -> i32 {
    if lo < 0 {
        lo = 0;
    }
    if hi < 0 {
        hi = 0;
    }
    if lo > hi {
        core::mem::swap(&mut lo, &mut hi);
    }
    if lo == hi {
        return lo;
    }
    let span = (hi as u64) - (lo as u64) + 1;
    let mut g = rng_instance().lock().unwrap_or_else(|e| e.into_inner());
    let limit = (u32::MAX as u64) - ((u32::MAX as u64) % span);
    loop {
        let r = g.next_u32() as u64;
        if r < limit {
            return lo + (r % span) as i32;
        }
    }
}
