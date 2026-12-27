/// Strict CP936 decoding for legacy archives. A failed conversion must never be saved as UTF-8.
pub(crate) fn decode_legacy_gbk(bytes: &[u8]) -> Option<String> {
    if bytes.is_ascii() {
        return String::from_utf8(bytes.to_vec()).ok();
    }
    #[cfg(windows)]
    {
        extern "system" {
            fn MultiByteToWideChar(page: u32, flags: u32, src: *const u8, len: i32, dst: *mut u16, cap: i32) -> i32;
        }
        const CP936: u32 = 936;
        const MB_ERR_INVALID_CHARS: u32 = 8;
        let len = i32::try_from(bytes.len()).ok()?;
        let mut wide = vec![0u16; bytes.len()];
        let count = unsafe {
            MultiByteToWideChar(CP936, MB_ERR_INVALID_CHARS, bytes.as_ptr(), len,
                                     wide.as_mut_ptr(), len)
        };
        if count == 0 {
            return None;
        }
        return String::from_utf16(&wide[..count as usize]).ok();
    }
    #[cfg(unix)]
    {
        extern "C" {
            fn oe_runtime_gbk_to_utf8(input: *const u8, len: usize, output: *mut u8, capacity: usize) -> usize;
        }
        let mut output = vec![0; bytes.len().checked_mul(3)?];
        let len = unsafe { oe_runtime_gbk_to_utf8(bytes.as_ptr(), bytes.len(), output.as_mut_ptr(), output.len()) };
        if len > output.len() {
            return None;
        }
        output.truncate(len);
        return String::from_utf8(output).ok();
    }
    #[cfg(not(any(windows, unix)))]
    None
}

#[cfg(windows)]
#[allow(dead_code)]
fn decode_code_page_lossy(code_page: u32, bytes: &[u8]) -> Option<String> {
    if bytes.is_empty() {
        return Some(String::new());
    }
    extern "system" {
        fn MultiByteToWideChar(
            page: u32,
            flags: u32,
            src: *const u8,
            len: i32,
            dst: *mut u16,
            cap: i32,
        ) -> i32;
    }
    let len = i32::try_from(bytes.len()).ok()?;
    let need = unsafe {
        MultiByteToWideChar(code_page, 0, bytes.as_ptr(), len, core::ptr::null_mut(), 0)
    };
    if need <= 0 {
        return None;
    }
    let mut wide = vec![0u16; need as usize];
    let got = unsafe {
        MultiByteToWideChar(code_page, 0, bytes.as_ptr(), len, wide.as_mut_ptr(), need)
    };
    if got <= 0 {
        return None;
    }
    Some(String::from_utf16_lossy(&wide[..got as usize]))
}

#[cfg(windows)]
#[allow(dead_code)]
fn encode_code_page_lossy(code_page: u32, text: &str) -> Option<Vec<u8>> {
    if text.is_empty() {
        return Some(Vec::new());
    }
    extern "system" {
        fn WideCharToMultiByte(
            page: u32,
            flags: u32,
            src: *const u16,
            len: i32,
            dst: *mut u8,
            cap: i32,
            default_char: *const u8,
            used_default: *mut i32,
        ) -> i32;
    }
    let wide: Vec<u16> = text.encode_utf16().collect();
    let wlen = i32::try_from(wide.len()).ok()?;
    let need = unsafe {
        WideCharToMultiByte(
            code_page,
            0,
            wide.as_ptr(),
            wlen,
            core::ptr::null_mut(),
            0,
            core::ptr::null(),
            core::ptr::null_mut(),
        )
    };
    if need <= 0 {
        return None;
    }
    let mut out = vec![0u8; need as usize];
    let got = unsafe {
        WideCharToMultiByte(
            code_page,
            0,
            wide.as_ptr(),
            wlen,
            out.as_mut_ptr(),
            need,
            core::ptr::null(),
            core::ptr::null_mut(),
        )
    };
    if got <= 0 {
        return None;
    }
    out.truncate(got as usize);
    Some(out)
}

#[allow(dead_code)]
pub(crate) fn decode_gbk_lossy(bytes: &[u8]) -> String {
    if bytes.is_empty() {
        return String::new();
    }
    if bytes.is_ascii() {
        return String::from_utf8_lossy(bytes).into_owned();
    }
    if let Some(s) = decode_legacy_gbk(bytes) {
        return s;
    }
    #[cfg(windows)]
    if let Some(s) = decode_code_page_lossy(936, bytes) {
        return s;
    }
    String::from_utf8_lossy(bytes).into_owned()
}

#[allow(dead_code)]
pub(crate) fn decode_ansi_lossy(bytes: &[u8]) -> String {
    if bytes.is_empty() {
        return String::new();
    }
    if bytes.is_ascii() {
        return String::from_utf8_lossy(bytes).into_owned();
    }
    #[cfg(windows)]
    if let Some(s) = decode_code_page_lossy(0, bytes) {
        return s;
    }
    String::from_utf8_lossy(bytes).into_owned()
}

#[allow(dead_code)]
pub(crate) fn encode_gbk_lossy(text: &str) -> Vec<u8> {
    if text.is_empty() {
        return Vec::new();
    }
    if text.is_ascii() {
        return text.as_bytes().to_vec();
    }
    #[cfg(windows)]
    if let Some(bytes) = encode_code_page_lossy(936, text) {
        return bytes;
    }
    #[cfg(unix)]
    {
        extern "C" {
            fn oe_runtime_utf8_to_gbk(
                input: *const u8,
                len: usize,
                output: *mut u8,
                capacity: usize,
            ) -> usize;
        }
        let raw = text.as_bytes();
        let cap = raw.len().saturating_mul(2).max(16);
        let mut out = vec![0u8; cap];
        let written =
            unsafe { oe_runtime_utf8_to_gbk(raw.as_ptr(), raw.len(), out.as_mut_ptr(), out.len()) };
        if written <= out.len() {
            out.truncate(written);
            return out;
        }
    }
    text.as_bytes().to_vec()
}

#[allow(dead_code)]
pub(crate) fn encode_ansi_lossy(text: &str) -> Vec<u8> {
    if text.is_empty() {
        return Vec::new();
    }
    if text.is_ascii() {
        return text.as_bytes().to_vec();
    }
    #[cfg(windows)]
    if let Some(bytes) = encode_code_page_lossy(0, text) {
        return bytes;
    }
    text.as_bytes().to_vec()
}
