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
