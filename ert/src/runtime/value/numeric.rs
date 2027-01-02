//! Fullwidth/halfwidth normalization, loose numeric parsing, rounding, and number formatting.

/// Normalizes fullwidth ASCII characters (`U+FF01..=U+FF5E`) and ideographic
/// space (`U+3000`) to halfwidth ASCII.
pub fn to_halfwidth(s: &str) -> String {
    let mut out = String::with_capacity(s.len());
    for ch in s.chars() {
        let u = ch as u32;
        if u == 0x3000 {
            out.push(' ');
        } else if (0xFF01..=0xFF5E).contains(&u) {
            out.push(char::from_u32(u - 0xFEE0).unwrap_or(ch));
        } else {
            out.push(ch);
        }
    }
    out
}

/// Converts ASCII (`0x21..=0x7E`) and space (`0x20`) to fullwidth equivalents.
pub fn to_fullwidth(s: &str) -> String {
    let mut out = String::with_capacity(s.len() * 2);
    for ch in s.chars() {
        let u = ch as u32;
        if u == 0x20 {
            out.push('\u{3000}');
        } else if (0x21..=0x7E).contains(&u) {
            out.push(char::from_u32(u + 0xFEE0).unwrap_or(ch));
        } else {
            out.push(ch);
        }
    }
    out
}

/// Parses a C `strtod`-compatible prefix after normalizing fullwidth digits.
pub fn parse_text_to_f64(s: &str) -> f64 {
    if s.is_empty() {
        return 0.0;
    }
    let norm = to_halfwidth(s);
    let trimmed = norm.trim_start();
    if trimmed.is_empty() {
        return 0.0;
    }
    let bytes = trimmed.as_bytes();
    let mut i = 0usize;
    if i < bytes.len() && (bytes[i] == b'+' || bytes[i] == b'-') {
        i += 1;
    }
    let mut has_digits = false;
    while i < bytes.len() && bytes[i].is_ascii_digit() {
        has_digits = true;
        i += 1;
    }
    if i < bytes.len() && bytes[i] == b'.' {
        i += 1;
        while i < bytes.len() && bytes[i].is_ascii_digit() {
            has_digits = true;
            i += 1;
        }
    }
    if !has_digits {
        return 0.0;
    }
    let mantissa_end = i;
    if i < bytes.len() && (bytes[i] == b'e' || bytes[i] == b'E') {
        let mut j = i + 1;
        if j < bytes.len() && (bytes[j] == b'+' || bytes[j] == b'-') {
            j += 1;
        }
        let exp_start = j;
        while j < bytes.len() && bytes[j].is_ascii_digit() {
            j += 1;
        }
        if j > exp_start {
            i = j;
        } else {
            i = mantissa_end;
        }
    }
    trimmed[..i].parse::<f64>().unwrap_or(0.0)
}

/// Parses a C `strtoll(..., 10)`-compatible prefix after normalizing fullwidth digits.
pub fn parse_text_to_i64(s: &str) -> i64 {
    if s.is_empty() {
        return 0;
    }
    let norm = to_halfwidth(s);
    let trimmed = norm.trim_start();
    if trimmed.is_empty() {
        return 0;
    }
    let bytes = trimmed.as_bytes();
    let mut i = 0usize;
    let mut neg = false;
    if bytes[i] == b'+' {
        i += 1;
    } else if bytes[i] == b'-' {
        neg = true;
        i += 1;
    }
    let start = i;
    let mut acc: u64 = 0;
    while i < bytes.len() && bytes[i].is_ascii_digit() {
        let d = (bytes[i] - b'0') as u64;
        acc = acc.saturating_mul(10).saturating_add(d);
        i += 1;
    }
    if i == start {
        return 0;
    }
    if neg {
        if acc >= (i64::MAX as u64) + 1 {
            i64::MIN
        } else {
            -(acc as i64)
        }
    } else if acc >= i64::MAX as u64 {
        i64::MAX
    } else {
        acc as i64
    }
}

#[inline]
pub fn process_double(db: f64) -> f64 {
    let ip = db.trunc();
    let frac = (db - ip).abs();
    if frac > 0.999_999_999_999 {
        // Just above -1, truncation produces -0.0, which compares equal to 0.
        ip + db.signum()
    } else {
        db
    }
}

pub fn round_double(mut db: f64, digits: i32) -> f64 {
    if db == 0.0 || !db.is_finite() {
        return db;
    }
    let neg = db < 0.0;
    if neg {
        db = -db;
    }
    let res = if digits < 0 {
        let scale = 10.0_f64.powi(-digits);
        let scaled = db / scale;
        let ip = (scaled + 1e-12).trunc();
        let frac = (scaled + 1e-12) - ip;
        (if frac >= 0.5 { ip + 1.0 } else { ip }) * scale
    } else if digits == 0 {
        let ip = (db + 1e-12).trunc();
        let frac = (db + 1e-12) - ip;
        if frac >= 0.5 { ip + 1.0 } else { ip }
    } else {
        let scale = 10.0_f64.powi(digits);
        let scaled = db * scale;
        let ip = (scaled + 1e-12).trunc();
        let frac = (scaled + 1e-12) - ip;
        (if frac >= 0.5 { ip + 1.0 } else { ip }) / scale
    };
    if neg { -res } else { res }
}

/// Formats `f64` like C `%.12g` / `%.15g`.
pub fn double_to_text(val: f64) -> String {
    if val.is_nan() {
        return "nan".to_string();
    }
    if val.is_infinite() {
        return if val.is_sign_negative() {
            "-inf".to_string()
        } else {
            "inf".to_string()
        };
    }
    if val == 0.0 {
        return "0".to_string();
    }
    let sig = if val.abs() >= 1e-4 && val.abs() < 1e15 {
        12usize
    } else {
        15usize
    };
    format_general_g(val, sig)
}

pub fn float_to_text(val: f32) -> String {
    if val.is_nan() {
        return "nan".to_string();
    }
    if val.is_infinite() {
        return if val.is_sign_negative() {
            "-inf".to_string()
        } else {
            "inf".to_string()
        };
    }
    if val == 0.0 {
        return "0".to_string();
    }
    format_general_g(val as f64, 7)
}

/// Pure-Rust implementation of C `printf("%.*g", sig, val)`.
fn format_general_g(val: f64, sig: usize) -> String {
    let neg = val.is_sign_negative();
    let abs = val.abs();
    let prec = sig.saturating_sub(1);
    let sci = format!("{abs:.prec$e}");
    let (mant, exp_str) = match sci.split_once('e') {
        Some(p) => p,
        None => return format!("{val}"),
    };
    let exp: i32 = exp_str.parse().unwrap_or(0);

    let mut digits = String::with_capacity(sig + 2);
    for ch in mant.chars() {
        if ch.is_ascii_digit() {
            digits.push(ch);
        }
    }

    let body = if exp < -4 || exp >= sig as i32 {
        // Scientific notation: trim trailing fractional zeros
        let mut frac = digits[1..].trim_end_matches('0').to_string();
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
                int_part.to_string()
            } else {
                format!("{int_part}.{frac_part}")
            }
        }
    } else {
        let leading_zeros = (-exp - 1) as usize;
        let trimmed = digits.trim_end_matches('0');
        if trimmed.is_empty() {
            "0".to_string()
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

/// `数值到格式文本` (`NumToText`) implementation.
pub fn format_num_to_text(mut val: f64, dec_opt: Option<i32>, use_comma: bool) -> String {
    if !val.is_finite() {
        return double_to_text(val);
    }
    let s = if let Some(dec) = dec_opt {
        val = round_double(val, dec);
        if val == 0.0 {
            val = 0.0;
        }
        if dec > 0 {
            let prec = (dec as usize).min(20);
            format!("{val:.prec$}")
        } else {
            format!("{val:.0}")
        }
    } else {
        double_to_text(val)
    };

    if !use_comma || s.contains('e') || s.contains('E') {
        return s;
    }
    let bytes = s.as_bytes();
    let sign_len = if !bytes.is_empty() && (bytes[0] == b'-' || bytes[0] == b'+') {
        1usize
    } else {
        0usize
    };
    let dot_pos = s.find('.');
    let int_end = dot_pos.unwrap_or(s.len());
    let int_len = int_end.saturating_sub(sign_len);
    if int_len <= 3 {
        return s;
    }
    let mut out = String::with_capacity(s.len() + int_len / 3);
    if sign_len > 0 {
        out.push(bytes[0] as char);
    }
    for i in 0..int_len {
        if i > 0 && (int_len - i) % 3 == 0 {
            out.push(',');
        }
        out.push(bytes[sign_len + i] as char);
    }
    if let Some(dp) = dot_pos {
        out.push_str(&s[dp..]);
    }
    out
}

/// Parses a hexadecimal literal string (supporting optional `0x`/`0X`/`&H`/`&h`,
/// fullwidth digits, and leading sign) into a 32-bit signed integer.
pub fn parse_hex_i32(s: &str) -> i32 {
    let norm = to_halfwidth(s);
    let mut t = norm.trim();
    let mut neg = false;
    if let Some(rest) = t.strip_prefix('-') {
        neg = true;
        t = rest.trim_start();
    } else if let Some(rest) = t.strip_prefix('+') {
        t = rest.trim_start();
    }
    if let Some(rest) = t
        .strip_prefix("0x")
        .or_else(|| t.strip_prefix("0X"))
        .or_else(|| t.strip_prefix("&H"))
        .or_else(|| t.strip_prefix("&h"))
    {
        t = rest;
    }
    let mut acc: u64 = 0;
    for b in t.bytes() {
        let d = match b {
            b'0'..=b'9' => (b - b'0') as u64,
            b'a'..=b'f' => (b - b'a' + 10) as u64,
            b'A'..=b'F' => (b - b'A' + 10) as u64,
            b'_' | b' ' => continue,
            _ => break,
        };
        acc = (acc << 4) | d;
    }
    if neg {
        (acc as u32).wrapping_neg() as i32
    } else {
        acc as u32 as i32
    }
}

/// Parses a binary literal string (supporting optional `0b`/`0B`, fullwidth digits,
/// spaces/underscores, and leading sign) into a 32-bit signed integer.
pub fn parse_binary_i32(s: &str) -> i32 {
    let norm = to_halfwidth(s);
    let mut t = norm.trim();
    let mut neg = false;
    if let Some(rest) = t.strip_prefix('-') {
        neg = true;
        t = rest.trim_start();
    } else if let Some(rest) = t.strip_prefix('+') {
        t = rest.trim_start();
    }
    if let Some(rest) = t.strip_prefix("0b").or_else(|| t.strip_prefix("0B")) {
        t = rest;
    }
    let mut acc: u64 = 0;
    for b in t.bytes() {
        match b {
            b'0' => acc <<= 1,
            b'1' => acc = (acc << 1) | 1,
            b'_' | b' ' => continue,
            _ => break,
        }
    }
    if neg {
        (acc as u32).wrapping_neg() as i32
    } else {
        acc as u32 as i32
    }
}
