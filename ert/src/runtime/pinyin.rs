//! Unicode BMP Pinyin lookup, phonetic comparison, and quick-code matching.

mod quick_code;
mod table_hanzi;
mod table_phonetics;
#[cfg(all(test, not(feature = "win32-provider")))]
mod tests;

pub use quick_code::comp_quick_code;

use table_hanzi::PY_UNICODE_TAB;
use table_phonetics::{MANY_PY_TAB, PY_NAME_TAB};

#[inline]
fn lookup_hanzi(ch: char) -> u16 {
    let cp = ch as u32;
    if cp > 0xFFFF {
        return 0;
    }
    match PY_UNICODE_TAB.binary_search_by_key(&(cp as u16), |&(k, _)| k) {
        Ok(idx) => PY_UNICODE_TAB[idx].1,
        Err(_) => 0,
    }
}

#[inline]
pub(self) fn py_type(code: u8) -> u8 {
    if code == 0 || code > 55 {
        0
    } else if code <= 23 {
        1
    } else if code <= 35 {
        2
    } else {
        3
    }
}

#[inline]
fn find_py_name(code: u8) -> &'static str {
    for &(c, name) in PY_NAME_TAB {
        if c == code {
            return name;
        }
    }
    ""
}

#[inline]
pub(self) fn convert_nanfang_py(value: u8, previous: u8, fuzzy: bool) -> u8 {
    if !fuzzy || value == 0 {
        return value;
    }
    if matches!(previous, 15 | 16 | 17 | 22) {
        match value {
            50 => return 39,
            55 => return 54,
            44 => return 42,
            _ => {}
        }
    }
    match value {
        1 => return 19,
        2 => return 20,
        3 => return 21,
        11 => return 10,
        47 => return 48,
        49 => return 39,
        31 => return 25,
        _ => {}
    }
    if previous == 10 && value == 55 {
        return 54;
    }
    if previous == 22 && value == 26 {
        return 42;
    }
    value
}

#[inline]
pub(self) fn normalize_quick_initial(value: u8) -> u8 {
    if (1..=3).contains(&value) {
        value + 18
    } else {
        value
    }
}

pub(self) fn raw_readings(ch: char) -> ([u16; 3], usize) {
    let w = lookup_hanzi(ch);
    if w == 0 {
        return ([0; 3], 0);
    }
    if (w & 0x8000) != 0 {
        let base = 3 * ((w & 0x7FFF) as usize);
        let mut out = [0u16; 3];
        let mut cnt = 0usize;
        for i in 0..3 {
            if base + i < MANY_PY_TAB.len() {
                let mw = MANY_PY_TAB[base + i];
                if mw == 0 {
                    break;
                }
                out[cnt] = mw;
                cnt += 1;
            }
        }
        (out, cnt)
    } else {
        ([w, 0, 0], 1)
    }
}

/// Formats a syllable code `w`:
/// - `mode == 0`: full pinyin (`声母 + 韵母`)
/// - `mode == 1`: initial consonant only (`声母`; empty for zero-initial vowels like "啊" / "安")
/// - `mode == 2`: final vowel only (`韵母`; full vowel for zero-initial syllables)
fn format_syllable(w: u16, mode: u8) -> String {
    let lo = (w & 0xFF) as u8;
    let hi = (w >> 8) as u8;
    let has_initial = (1..=23).contains(&lo);
    match mode {
        1 => {
            if has_initial {
                find_py_name(lo).to_string()
            } else {
                String::new()
            }
        }
        2 => {
            if has_initial {
                if hi != 0 {
                    find_py_name(hi).to_string()
                } else {
                    String::new()
                }
            } else if lo != 0 {
                find_py_name(lo).to_string()
            } else {
                String::new()
            }
        }
        _ => {
            let mut s = String::with_capacity(8);
            if lo != 0 {
                s.push_str(find_py_name(lo));
            }
            if hi != 0 {
                s.push_str(find_py_name(hi));
            }
            s
        }
    }
}

/// `[69] 取所有发音`: returns all Pinyin readings of the first character in `text`.
pub fn get_all_py(text: &str) -> Vec<String> {
    let Some(ch) = text.chars().next() else {
        return Vec::new();
    };
    let (codes, cnt) = raw_readings(ch);
    let mut out = Vec::with_capacity(cnt);
    for &w in &codes[..cnt] {
        out.push(format_syllable(w, 0));
    }
    out
}

/// `[70] 取发音数目`: returns number of Pinyin readings (`0..=3`) of the first character.
pub fn get_py_count(text: &str) -> i32 {
    let Some(ch) = text.chars().next() else {
        return 0;
    };
    let (_, cnt) = raw_readings(ch);
    cnt as i32
}

fn get_py_part(text: &str, index: i32, mode: u8) -> String {
    let Some(ch) = text.chars().next() else {
        return String::new();
    };
    let idx = if index > 1 { (index - 1) as usize } else { 0 };
    let (codes, cnt) = raw_readings(ch);
    if idx >= cnt {
        return String::new();
    }
    format_syllable(codes[idx], mode)
}

/// `[71] 取拼音`: full Pinyin of the `index`-th (1-based) reading of the first character.
pub fn get_py(text: &str, index: i32) -> String {
    get_py_part(text, index, 0)
}

/// `[72] 取声母`: initial consonant of the `index`-th (1-based) reading (empty if zero-initial).
pub fn get_sm(text: &str, index: i32) -> String {
    get_py_part(text, index, 1)
}

/// `[73] 取韵母`: final vowel part of the `index`-th (1-based) reading.
pub fn get_ym(text: &str, index: i32) -> String {
    get_py_part(text, index, 2)
}

/// `[74] 发音比较`: compares two UTF-8 texts phonetically (with optional southern fuzzy accents & prefix match).
pub fn comp_py(text1: &str, text2: &str, fuzzy: bool, prefix: bool) -> bool {
    let c1: Vec<char> = text1.chars().collect();
    let c2: Vec<char> = text2.chars().collect();
    if prefix {
        if c1.len() > c2.len() {
            return false;
        }
    } else if c1.len() != c2.len() {
        return false;
    }

    for (&ch1, &ch2) in c1.iter().zip(c2.iter()) {
        if ch1 == ch2 {
            continue;
        }
        let (r1, n1) = raw_readings(ch1);
        let (r2, n2) = raw_readings(ch2);
        if n1 == 0 || n2 == 0 {
            return false;
        }
        let mut norm1 = [(0u8, 0u8); 3];
        for i in 0..n1 {
            let lo = convert_nanfang_py((r1[i] & 0xFF) as u8, 0, fuzzy);
            let hi = convert_nanfang_py((r1[i] >> 8) as u8, lo, fuzzy);
            norm1[i] = (lo, hi);
        }
        let mut matched = false;
        for &w2 in &r2[..n2] {
            let lo = convert_nanfang_py((w2 & 0xFF) as u8, 0, fuzzy);
            let hi = convert_nanfang_py((w2 >> 8) as u8, lo, fuzzy);
            if norm1[..n1].contains(&(lo, hi)) {
                matched = true;
                break;
            }
        }
        if !matched {
            return false;
        }
    }
    true
}
