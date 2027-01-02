use crate::runtime::command_buffer::HostText;

pub(crate) fn utf8_to_str(arg1: &[u8]) -> HostText {
    let len = memx::memchr(arg1, 0).unwrap_or(arg1.len());
    HostText::copy(String::from_utf8_lossy(&arg1[..len]).as_bytes())
}

pub(crate) fn str_to_utf16(arg1: &str) -> edk::Bytes {
    let mut out = Vec::with_capacity((arg1.len() + 1) * 2);
    for unit in arg1.encode_utf16() {
        out.extend_from_slice(&unit.to_le_bytes());
    }
    out.extend_from_slice(&[0, 0]);
    edk::Bytes(out)
}

pub(crate) fn utf16_to_str(arg1: &[u8]) -> String {
    let units_len = arg1.len() / 2;
    let mut units = Vec::with_capacity(units_len);
    for chunk in arg1.chunks_exact(2) {
        let u = u16::from_le_bytes([chunk[0], chunk[1]]);
        if u == 0 {
            break;
        }
        units.push(u);
    }
    String::from_utf16_lossy(&units)
}

pub(crate) fn code_point_at(arg1: &str, arg2: Option<i32>) -> u32 {
    let pos = arg2.unwrap_or(1);
    if pos < 1 {
        return 0;
    }
    arg1.chars()
        .nth((pos - 1) as usize)
        .map(|ch| ch as u32)
        .unwrap_or(0)
}

pub(crate) fn from_code_point(arg1: u32) -> HostText {
    if arg1 == 0 {
        return HostText::copy(b"");
    }
    match char::from_u32(arg1) {
        Some(ch) => {
            let mut buf = [0u8; 4];
            let s = ch.encode_utf8(&mut buf);
            HostText::copy(s.as_bytes())
        }
        None => HostText::copy(b""),
    }
}

pub(crate) fn char_len(arg1: &str) -> i32 {
    arg1.chars().count().min(i32::MAX as usize) as i32
}

pub(crate) fn char_mid(arg1: &str, arg2: i32, arg3: i32) -> HostText {
    if arg2 < 1 || arg3 <= 0 {
        return HostText::copy(b"");
    }
    let skip = (arg2 - 1) as usize;
    let take = arg3 as usize;
    let mut iter = arg1.char_indices().skip(skip);
    let Some((start, first_ch)) = iter.next() else {
        return HostText::copy(b"");
    };
    let mut end = start + first_ch.len_utf8();
    for (idx, ch) in iter.take(take - 1) {
        end = idx + ch.len_utf8();
    }
    HostText::slice(arg1, start..end)
}
