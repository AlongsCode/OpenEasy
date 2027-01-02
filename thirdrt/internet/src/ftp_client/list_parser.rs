//! FTP LIST 目录响应解析（兼容 Unix 与 DOS 格式）及通配符过滤。

use chrono::{Datelike, Utc};
use serde_json::{json, Value};

fn find_nth_field_end(s: &str, n: usize) -> Option<usize> {
    let bytes = s.as_bytes();
    let mut i = 0usize;
    let mut count = 0usize;
    while i < bytes.len() {
        while i < bytes.len() && bytes[i].is_ascii_whitespace() {
            i += 1;
        }
        if i >= bytes.len() {
            break;
        }
        while i < bytes.len() && !bytes[i].is_ascii_whitespace() {
            i += 1;
        }
        count += 1;
        if count == n {
            return Some(i);
        }
    }
    None
}

fn wildcard_match(pattern: &str, text: &str) -> bool {
    if pattern.is_empty() || pattern == "*" || pattern == "*.*" {
        return true;
    }
    let p: Vec<char> = pattern.to_lowercase().chars().collect();
    let t: Vec<char> = text.to_lowercase().chars().collect();
    let (mut pi, mut ti) = (0usize, 0usize);
    let (mut star_pi, mut star_ti) = (None, 0usize);
    while ti < t.len() {
        if pi < p.len() && (p[pi] == '?' || p[pi] == t[ti]) {
            pi += 1;
            ti += 1;
        } else if pi < p.len() && p[pi] == '*' {
            star_pi = Some(pi);
            pi += 1;
            star_ti = ti;
        } else if let Some(sp) = star_pi {
            pi = sp + 1;
            star_ti += 1;
            ti = star_ti;
        } else {
            return false;
        }
    }
    while pi < p.len() && p[pi] == '*' {
        pi += 1;
    }
    pi == p.len()
}

fn parse_month(s: &str) -> u32 {
    match s.to_ascii_lowercase().as_str() {
        "jan" => 1,
        "feb" => 2,
        "mar" => 3,
        "apr" => 4,
        "may" => 5,
        "jun" => 6,
        "jul" => 7,
        "aug" => 8,
        "sep" => 9,
        "oct" => 10,
        "nov" => 11,
        "dec" => 12,
        _ => 1,
    }
}

pub(super) fn parse_list_item_json(line: &str, pattern: &str) -> Option<Value> {
    let trimmed = line.trim();
    if trimmed.is_empty() || trimmed.starts_with("total ") {
        return None;
    }
    let bytes = trimmed.as_bytes();
    if bytes.len() >= 10 && matches!(bytes[0], b'-' | b'd' | b'l' | b'c' | b'b') {
        let mut parts = trimmed.split_whitespace();
        let perms = parts.next()?;
        let _links = parts.next()?;
        let _owner = parts.next()?;
        let _group = parts.next()?;
        let size = parts.next()?.parse::<u64>().unwrap_or(0);
        let mon = parse_month(parts.next()?);
        let day = parts.next()?.parse::<u32>().unwrap_or(1);
        let ty = parts.next()?;
        let (yr, hr, mn) = if let Some((h, m)) = ty.split_once(':') {
            (
                Utc::now().year(),
                h.parse::<u32>().unwrap_or(0),
                m.parse::<u32>().unwrap_or(0),
            )
        } else {
            (ty.parse::<i32>().unwrap_or(Utc::now().year()), 0, 0)
        };
        let name_idx = find_nth_field_end(trimmed, 8)?;
        let mut name = trimmed[name_idx..].trim_start().to_string();
        if perms.starts_with('l') {
            if let Some((ln, _)) = name.split_once(" -> ") {
                name = ln.to_string();
            }
        }
        if name.is_empty() || name == "." || name == ".." || !wildcard_match(pattern, &name) {
            return None;
        }
        let is_dir = perms.starts_with('d');
        return Some(json!({
            "name": name,
            "is_dir": is_dir,
            "size": size,
            "mtime": format!("{yr:04}-{mon:02}-{day:02} {hr:02}:{mn:02}:00")
        }));
    }

    let parts: Vec<&str> = trimmed.split_whitespace().collect();
    if parts.len() >= 4 && parts[0].contains('-') {
        let dp: Vec<&str> = parts[0].split('-').collect();
        if dp.len() == 3 {
            let mon = dp[0].parse::<u32>().unwrap_or(1);
            let day = dp[1].parse::<u32>().unwrap_or(1);
            let mut yr = dp[2].parse::<i32>().unwrap_or(2000);
            if yr < 100 {
                yr += if yr >= 70 { 1900 } else { 2000 };
            }
            let is_dir = parts[2].eq_ignore_ascii_case("<DIR>");
            let size = if is_dir {
                0
            } else {
                parts[2].parse::<u64>().unwrap_or(0)
            };
            let name_idx = find_nth_field_end(trimmed, 3)?;
            let name = trimmed[name_idx..].trim_start().to_string();
            if name.is_empty() || name == "." || name == ".." || !wildcard_match(pattern, &name) {
                return None;
            }
            return Some(json!({
                "name": name,
                "is_dir": is_dir,
                "size": size,
                "mtime": format!("{yr:04}-{mon:02}-{day:02} 00:00:00")
            }));
        }
    }
    None
}
