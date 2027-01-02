use core::ffi::c_char;

use crate::runtime::datetime;
use crate::runtime::ui_common::{self, PropReader, PropWriter};
use crate::runtime::value;

/// Exact `CPIEdit v1/v2` wire layout (`krnl2.cpp:740-792`).
#[derive(Clone, Debug)]
pub(super) struct EditBoxProps {
    pub(super) text: String,
    pub(super) source: String,
    pub(super) column: String,
    pub(super) font: Vec<u8>,
    pub(super) values: [u32; 18],
    pub(super) password_char: u16,
}

impl Default for EditBoxProps {
    fn default() -> Self {
        let mut p = Self {
            text: String::new(),
            source: String::new(),
            column: String::new(),
            font: Vec::new(),
            values: [0u32; 18],
            password_char: b'*' as u16,
        };
        p.values[1] = 1; // 凹入式
        p.values[3] = 0x00FF_FFFF; // 白
        p.values[5] = 1; // 隐藏选择 = 真
        p.values[15] = 100; // 调节器上限值 = 100
        p
    }
}

impl EditBoxProps {
    pub(super) fn reset(&mut self) {
        *self = Self::default();
    }

    pub(super) unsafe fn load_raw(&mut self, data: *const u8, size: i32) -> bool {
        self.reset();
        if data.is_null() || size <= 0 {
            return true;
        }
        let mut rd = PropReader::from_raw(data, size);
        let Some(version) = rd.read_u32() else {
            self.reset();
            return false;
        };
        if version > 2 {
            self.reset();
            return false;
        }
        for idx in 1..=17 {
            if idx == 4 {
                continue; // font blob follows numeric properties
            }
            if idx == 11 {
                if let Some(ch) = rd.read_u16() {
                    self.password_char = ch;
                }
            } else if let Some(v) = rd.read_u32() {
                self.values[idx] = v;
            }
        }
        if let Some(f) = rd.read_blob() {
            self.font = f;
        }
        if let Some(t) = rd.read_string(false) {
            self.text = t;
        }
        if version == 2 {
            if let Some(s) = rd.read_string(false) {
                self.source = s;
            }
            if let Some(c) = rd.read_string(false) {
                self.column = c;
            }
        }
        if !rd.is_ok() {
            self.reset();
            return false;
        }
        true
    }

    pub(super) fn save(&self, wr: &mut PropWriter) {
        wr.write_u32(2);
        for idx in 1..=17 {
            if idx == 4 {
                continue;
            }
            if idx == 11 {
                wr.write_u16(self.password_char);
            } else {
                wr.write_u32(self.values[idx]);
            }
        }
        wr.write_blob(&self.font);
        wr.write_string(&self.text);
        wr.write_string(&self.source);
        wr.write_string(&self.column);
    }
}

/// Decodes the first UTF-16 BMP code unit from a UTF-8 string (0 when empty).
/// Preserves multi-byte BMP symbols such as `'●'` (`U+25CF`) in the 2-byte wire slot.
#[inline]
pub(super) fn decode_first_bmp_codepoint(s: &str) -> u16 {
    s.encode_utf16().next().unwrap_or(0)
}

/// Encodes a 16-bit BMP code unit into `cache` as NUL-terminated UTF-8.
#[inline]
pub(super) fn encode_bmp_codepoint_utf8(cp: u16, cache: &mut Vec<u8>) -> *mut c_char {
    if cp == 0 {
        ui_common::write_cstring_cache(cache, "")
    } else {
        let s = String::from_utf16_lossy(&[cp]);
        ui_common::write_cstring_cache(cache, &s)
    }
}

/// Pure-Rust C `printf("%.*g", sig, val)` matching `EN_KILLFOCUS` modes 9 (`%.7g`) & 10 (`%.15g`).
fn format_general_g(val: f64, sig: usize) -> String {
    if !val.is_finite() || val == 0.0 {
        return "0".to_owned();
    }
    let neg = val.is_sign_negative();
    let abs = val.abs();
    let prec = sig.saturating_sub(1);
    let sci = format!("{abs:.prec$e}");
    let Some((mant, exp_str)) = sci.split_once('e') else {
        return format!("{val}");
    };
    let exp: i32 = exp_str.parse().unwrap_or(0);

    let mut digits = String::with_capacity(sig + 2);
    for ch in mant.chars() {
        if ch.is_ascii_digit() {
            digits.push(ch);
        }
    }

    let body = if exp < -4 || exp >= sig as i32 {
        let mut frac = digits[1..].trim_end_matches('0').to_owned();
        let sign_char = if exp < 0 { '-' } else { '+' };
        let exp_abs = exp.unsigned_abs();
        if frac.is_empty() {
            format!("{}e{}{:02}", &digits[..1], sign_char, exp_abs)
        } else {
            frac.insert(0, '.');
            format!("{}{}e{}{:02}", &digits[..1], frac, sign_char, exp_abs)
        }
    } else if exp >= 0 {
        let int_len = (exp + 1) as usize;
        if int_len >= digits.len() {
            let mut s = digits;
            for _ in 0..(int_len - s.len()) {
                s.push('0');
            }
            s
        } else {
            let int_part = &digits[..int_len];
            let frac_part = digits[int_len..].trim_end_matches('0');
            if frac_part.is_empty() {
                int_part.to_owned()
            } else {
                format!("{int_part}.{frac_part}")
            }
        }
    } else {
        let leading_zeros = (-exp - 1) as usize;
        let trimmed = digits.trim_end_matches('0');
        if trimmed.is_empty() {
            "0".to_owned()
        } else {
            let mut s = String::with_capacity(2 + leading_zeros + trimmed.len());
            s.push_str("0.");
            for _ in 0..leading_zeros {
                s.push('0');
            }
            s.push_str(trimmed);
            s
        }
    };

    if neg && body != "0" {
        format!("-{body}")
    } else {
        body
    }
}

/// Exact `krnln` `CUEdit::GetConvertContext` (`krnl2.cpp:890-932`) for input modes `5..=11`.
pub(super) fn convert_text_for_mode(mode: u32, cur: &str) -> Option<String> {
    if !(5..=11).contains(&mode) {
        return None;
    }
    let mut converted = match mode {
        5..=8 => {
            let mut num = value::parse_text_to_i64(cur);
            match mode {
                5 => num = num.clamp(0, 255),
                6 => num = num.clamp(-32_768, 32_767),
                7 => num = num.clamp(i32::MIN as i64, i32::MAX as i64),
                _ => {}
            }
            num.to_string()
        }
        9 => {
            let num = value::parse_text_to_f64(cur);
            let f = if num.is_finite() { num as f32 } else { 0.0f32 };
            let v = if f == 0.0 || !f.is_finite() {
                0.0
            } else {
                f as f64
            };
            format_general_g(v, 7)
        }
        10 => {
            let num = value::parse_text_to_f64(cur);
            let v = if num == 0.0 || !num.is_finite() {
                0.0
            } else {
                num
            };
            format_general_g(v, 15)
        }
        11 => match datetime::parse_datetime_utf8(cur) {
            Some(ole) if ole != 0.0 => datetime::format_datetime_utf8(ole, 1),
            _ => String::new(),
        },
        _ => return None,
    };

    if mode != 11 && (converted == "0" || converted == "-0") {
        converted.clear();
    }
    if converted != cur {
        Some(converted)
    } else {
        None
    }
}
