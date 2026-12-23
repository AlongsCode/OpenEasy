use std::borrow::Cow;
use std::fs;
use std::io::Write;
use std::path::Path;

fn trim_ascii_ws(s: &str) -> &str {
    s.trim_matches(|c| matches!(c, ' ' | '\t' | '\r' | '\n'))
}

fn ieq_utf8(a: &str, b: &str) -> bool {
    if a.len() != b.len() {
        return false;
    }
    a.bytes()
        .zip(b.bytes())
        .all(|(x, y)| x.to_ascii_lowercase() == y.to_ascii_lowercase())
}

fn decode_u16le(bytes: &[u8]) -> String {
    let units: Vec<u16> = bytes
        .chunks_exact(2)
        .map(|c| u16::from_le_bytes([c[0], c[1]]))
        .collect();
    String::from_utf16_lossy(&units)
}

fn decode_ini(raw: &[u8]) -> Cow<'_, str> {
    if let Some(bytes) = raw.strip_prefix(&[0xFF, 0xFE]) {
        return Cow::Owned(decode_u16le(bytes));
    }
    String::from_utf8_lossy(raw.strip_prefix(&[0xEF, 0xBB, 0xBF]).unwrap_or(raw))
}

// Only edits need an owned copy of each line. Queries scan the file buffer directly.
fn load_lines_for_write(path_utf8: &str) -> Option<Vec<String>> {
    if path_utf8.is_empty() {
        return None;
    }
    let p = Path::new(path_utf8);
    if !p.exists() {
        return Some(Vec::new());
    }
    let raw = fs::read(p).ok()?;
    let content = decode_ini(&raw);

    let mut lines = Vec::new();
    let mut start = 0usize;
    let bytes = content.as_bytes();
    while start <= bytes.len() {
        if let Some(rel_nl) = bytes[start..].iter().position(|&b| b == b'\n') {
            let mut end = start + rel_nl;
            if end > start && bytes[end - 1] == b'\r' {
                end -= 1;
            }
            lines.push(content[start..end].to_string());
            start = start + rel_nl + 1;
        } else {
            if start < bytes.len() {
                let mut end = bytes.len();
                if end > start && bytes[end - 1] == b'\r' {
                    end -= 1;
                }
                lines.push(content[start..end].to_string());
            }
            break;
        }
    }
    Some(lines)
}

fn save_lines(path_utf8: &str, lines: &[String]) -> bool {
    if path_utf8.is_empty() {
        return false;
    }
    let Ok(mut f) = fs::File::create(Path::new(path_utf8)) else {
        return false;
    };
    #[cfg(windows)]
    let eol = b"\r\n";
    #[cfg(not(windows))]
    let eol = b"\n";
    for line in lines {
        if f.write_all(line.as_bytes()).is_err() || f.write_all(eol).is_err() {
            return false;
        }
    }
    f.flush().is_ok()
}

fn parse_section_header(line: &str) -> Option<&str> {
    let t = trim_ascii_ws(line);
    if t.len() >= 2 && t.starts_with('[') && t.ends_with(']') {
        Some(trim_ascii_ws(&t[1..t.len() - 1]))
    } else {
        None
    }
}

fn parse_key_value(line: &str) -> Option<(&str, &str)> {
    let t = trim_ascii_ws(line);
    if t.is_empty() || t.starts_with(';') || t.starts_with('#') || t.starts_with('[') {
        return None;
    }
    let eq = t.find('=')?;
    let key = trim_ascii_ws(&t[..eq]);
    if key.is_empty() {
        return None;
    }
    let mut val = trim_ascii_ws(&t[eq + 1..]);
    if val.len() >= 2 && val.starts_with('"') && val.ends_with('"') {
        val = &val[1..val.len() - 1];
    }
    Some((key, val))
}

pub fn read_key(path_utf8: &str, section: &str, key: &str, def_val: &str) -> String {
    let Ok(raw) = fs::read(path_utf8) else {
        return def_val.to_string();
    };
    let want_sec = trim_ascii_ws(section);
    let want_key = trim_ascii_ws(key);
    let mut in_sec = false;
    for line in decode_ini(&raw).lines() {
        if let Some(sec_name) = parse_section_header(line) {
            in_sec = ieq_utf8(sec_name, want_sec);
            continue;
        }
        if !in_sec {
            continue;
        }
        if let Some((k, v)) = parse_key_value(line) {
            if ieq_utf8(k, want_key) {
                return v.to_string();
            }
        }
    }
    def_val.to_string()
}

pub fn write_key(
    path_utf8: &str,
    section: &str,
    key: Option<&str>,
    value: Option<&str>,
) -> bool {
    let Some(mut lines) = load_lines_for_write(path_utf8) else {
        return false;
    };
    let want_sec = trim_ascii_ws(section);
    let mut sec_idx: Option<usize> = None;
    let mut sec_end = lines.len();
    for (i, line) in lines.iter().enumerate() {
        if let Some(s) = parse_section_header(line) {
            if sec_idx.is_some() {
                sec_end = i;
                break;
            }
            if ieq_utf8(s, want_sec) {
                sec_idx = Some(i);
            }
        }
    }

    // Mode 1: Delete entire section when key is omitted
    let Some(raw_key) = key else {
        if let Some(si) = sec_idx {
            lines.drain(si..sec_end);
            return save_lines(path_utf8, &lines);
        }
        return true;
    };

    let want_key = trim_ascii_ws(raw_key);

    // Mode 2: Delete single key when value is omitted
    let Some(raw_val) = value else {
        if let Some(si) = sec_idx {
            for i in (si + 1)..sec_end {
                if let Some((k, _)) = parse_key_value(&lines[i]) {
                    if ieq_utf8(k, want_key) {
                        lines.remove(i);
                        return save_lines(path_utf8, &lines);
                    }
                }
            }
        }
        return true;
    };

    // Mode 3: Update or insert key=value
    let kv_line = format!("{want_key}={raw_val}");
    if let Some(si) = sec_idx {
        for i in (si + 1)..sec_end {
            if let Some((k, _)) = parse_key_value(&lines[i]) {
                if ieq_utf8(k, want_key) {
                    lines[i] = kv_line;
                    return save_lines(path_utf8, &lines);
                }
            }
        }
        let mut ins = sec_end;
        while ins > si + 1 && trim_ascii_ws(&lines[ins - 1]).is_empty() {
            ins -= 1;
        }
        lines.insert(ins, kv_line);
    } else {
        lines.push(format!("[{want_sec}]"));
        lines.push(kv_line);
    }
    save_lines(path_utf8, &lines)
}

pub fn list_sections(path_utf8: &str) -> Vec<String> {
    let Ok(raw) = fs::read(path_utf8) else {
        return Vec::new();
    };
    decode_ini(&raw)
        .lines()
        .filter_map(parse_section_header)
        .map(str::to_owned)
        .collect()
}
