//! Genuine EDK `PfnExecuteCmd` commands for `openeasy-edk-sample-fne`.
//!
//! Every single dynamic allocation performed by these commands routes strictly
//! through the host-injected `PfnNotifySys` (`NRS_MALLOC`, `NRS_MREALLOC`,
//! `NRS_MFREE`) with zero Rust std heap allocations inside the command bodies.

use core::ffi::{c_char, CStr};
use core::ptr;
use core::slice;

use crate::edk_abi::{
    MDataInf, LANG_UTF8, SDT_BIN_HEADER_BYTES, SDT_BIN_HEADER_MAGIC, SDT_INT, SDT_TEXT,
};
use crate::{
    catch_edk_cmd, host_lang_id, host_malloc, host_mfree, host_mrealloc, host_report_err_cstr,
    is_host_bound,
};

/// RAII guard for a host-allocated buffer (`NRS_MALLOC` / `NRS_MREALLOC`) inside
/// an EDK command body. Releases the buffer via `NRS_MFREE` on early return or
/// panic unwind unless ownership is transferred via `into_raw`.
struct HostBufGuard {
    ptr: *mut u8,
}

impl HostBufGuard {
    #[inline]
    fn new(ptr: *mut u8) -> Self {
        Self { ptr }
    }

    #[inline]
    fn as_ptr(&self) -> *mut u8 {
        self.ptr
    }

    #[inline]
    fn replace(&mut self, next: *mut u8) {
        self.ptr = next;
    }

    #[inline]
    fn into_raw(mut self) -> *mut u8 {
        let ptr = self.ptr;
        self.ptr = ptr::null_mut();
        ptr
    }
}

impl Drop for HostBufGuard {
    fn drop(&mut self) {
        if !self.ptr.is_null() {
            let ptr = self.ptr;
            self.ptr = ptr::null_mut();
            let _ = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
                host_mfree(ptr);
            }));
        }
    }
}

/// Initial deliberately tiny buffer capacity used by `edk_cmd_join_grow_text`
/// so real calls exercise `NRS_MREALLOC` growth + zero-tail verification.
const JOIN_INITIAL_CAP: usize = 4;

/// 4-byte magic tag for records produced by `edk_cmd_pack_record_bin`.
pub const RECORD_MAGIC: [u8; 4] = *b"OER1";
/// Fixed record header length inside the `SDT_BIN` payload (`magic + lang_id + score + tag_len`).
pub const RECORD_HEADER_BYTES: usize = 16;

/// Borrowed view of a decoded record payload created by `edk_cmd_pack_record_bin`.
#[derive(Copy, Clone, Debug, PartialEq, Eq)]
pub struct PackedRecord<'a> {
    pub lang_id: u32,
    pub score: i32,
    pub tag: &'a str,
}

/// Parses the payload bytes (after the 8-byte Easy `SDT_BIN` header) produced
/// by `edk_cmd_pack_record_bin`.
pub fn parse_packed_record(payload: &[u8]) -> Option<PackedRecord<'_>> {
    if payload.len() < RECORD_HEADER_BYTES {
        return None;
    }
    if payload[0..4] != RECORD_MAGIC {
        return None;
    }
    let lang_id = u32::from_le_bytes(payload[4..8].try_into().ok()?);
    let score = i32::from_le_bytes(payload[8..12].try_into().ok()?);
    let tag_len = u32::from_le_bytes(payload[12..16].try_into().ok()?) as usize;
    if payload.len() != RECORD_HEADER_BYTES.checked_add(tag_len)? {
        return None;
    }
    let tag = core::str::from_utf8(&payload[RECORD_HEADER_BYTES..]).ok()?;
    Some(PackedRecord {
        lang_id,
        score,
        tag,
    })
}

/// Safely reads slot `idx` from a packed `MDataInf` argument array.
#[inline]
unsafe fn read_arg_slot(arg_inf: *mut MDataInf, arg_count: i32, idx: usize) -> Option<MDataInf> {
    if arg_inf.is_null() || arg_count <= 0 || idx >= arg_count as usize {
        return None;
    }
    Some(ptr::read_unaligned(arg_inf.add(idx)))
}

/// Extracts a borrowed UTF-8 `&str` from an `SDT_TEXT` argument slot.
///
/// Returns `Ok(s)` when `dt == SDT_TEXT` and the pointer is either null
/// (interpreted as empty string `""`) or points to a valid NUL-terminated UTF-8 string.
#[inline]
unsafe fn extract_text_arg<'a>(slot: MDataInf) -> Result<&'a str, &'static [u8]> {
    let dt = { slot.dt_data_type };
    if dt != SDT_TEXT {
        return Err(b"expected SDT_TEXT argument\0");
    }
    let val = { slot.value };
    let text_ptr = val.text_ptr;
    if text_ptr.is_null() {
        return Ok("");
    }
    CStr::from_ptr(text_ptr)
        .to_str()
        .map_err(|_| &b"invalid UTF-8 bytes in SDT_TEXT argument\0"[..])
}

/// Appends `bytes` into a host-managed buffer allocated via `NRS_MALLOC`,
/// growing dynamically through `NRS_MREALLOC` and validating that every newly
/// grown tail byte is zero-initialized.
///
/// On failure, frees `*buf` via `NRS_MFREE`, sets `*buf = null`, and reports
/// the error via `NRS_RUNTIME_ERR`.
unsafe fn grow_and_append(
    buf: &mut HostBufGuard,
    cap: &mut usize,
    len: &mut usize,
    bytes: &[u8],
) -> Result<(), ()> {
    let Some(needed) = len
        .checked_add(bytes.len())
        .and_then(|n| n.checked_add(1))
    else {
        host_report_err_cstr(b"edk_cmd_join_grow_text: output length overflow\0");
        return Err(());
    };

    if needed > *cap {
        let old_cap = *cap;
        let mut new_cap = old_cap.max(JOIN_INITIAL_CAP);
        while new_cap < needed {
            match new_cap.checked_mul(2) {
                Some(doubled) => new_cap = doubled,
                None => {
                    new_cap = needed;
                    break;
                }
            }
        }

        let grown = host_mrealloc(buf.as_ptr(), new_cap);
        if grown.is_null() {
            host_report_err_cstr(b"edk_cmd_join_grow_text: NRS_MREALLOC failed\0");
            return Err(());
        }
        buf.replace(grown);

        // Enforce the ERT / MiniERT zero-tail contract on every realloc grow.
        let tail = slice::from_raw_parts(grown.add(old_cap), new_cap - old_cap);
        if tail.iter().any(|&b| b != 0) {
            host_report_err_cstr(
                b"edk_cmd_join_grow_text: NRS_MREALLOC zero-tail contract violated\0",
            );
            return Err(());
        }

        *cap = new_cap;
    }

    if !bytes.is_empty() {
        ptr::copy_nonoverlapping(bytes.as_ptr(), buf.as_ptr().add(*len), bytes.len());
        *len += bytes.len();
    }
    Ok(())
}

// ============================================================================
// Command 1: `edk_cmd_reverse_utf8`
// ============================================================================

/// EDK command `reverse_utf8(text: SDT_TEXT) -> SDT_TEXT`.
///
/// Reverses all Unicode scalar values (preserving multi-byte UTF-8 sequences such
/// as Chinese characters cleanly), allocates the output buffer exclusively via
/// host `NRS_MALLOC(2024)`, and writes an owned `SDT_TEXT` return value.
///
/// # Safety
/// - `ret_data` must be null or point to a valid writable `MDataInf` slot.
/// - If `arg_count > 0`, `arg_inf` must point to `arg_count` valid `MDataInf` slots.
#[no_mangle]
pub unsafe extern "C" fn edk_cmd_reverse_utf8(
    ret_data: *mut MDataInf,
    arg_count: i32,
    arg_inf: *mut MDataInf,
) {
    catch_edk_cmd(
        ret_data,
        b"edk_cmd_reverse_utf8: internal panic caught at FFI boundary\0",
        || {
            if ret_data.is_null() {
                return;
            }
            ptr::write_unaligned(ret_data, MDataInf::zeroed());

            if !is_host_bound() {
                return;
            }

            if arg_count != 1 || arg_inf.is_null() {
                host_report_err_cstr(
                    b"edk_cmd_reverse_utf8: expected exactly 1 SDT_TEXT argument\0",
                );
                return;
            }

            let Some(arg0) = read_arg_slot(arg_inf, arg_count, 0) else {
                host_report_err_cstr(b"edk_cmd_reverse_utf8: missing argument 0\0");
                return;
            };
            let input = match extract_text_arg(arg0) {
                Ok(s) => s,
                Err(msg) => {
                    host_report_err_cstr(msg);
                    return;
                }
            };

            // Reversing Unicode scalar values preserves total UTF-8 byte length exactly.
            let Some(alloc_bytes) = input.len().checked_add(1) else {
                host_report_err_cstr(b"edk_cmd_reverse_utf8: string length overflow\0");
                return;
            };

            let out_ptr = host_malloc(alloc_bytes);
            if out_ptr.is_null() {
                host_report_err_cstr(b"edk_cmd_reverse_utf8: NRS_MALLOC returned null\0");
                return;
            }
            let out_buf = HostBufGuard::new(out_ptr);

            let mut cursor = 0usize;
            let mut enc = [0u8; 4];
            for ch in input.chars().rev() {
                let bytes = ch.encode_utf8(&mut enc).as_bytes();
                ptr::copy_nonoverlapping(bytes.as_ptr(), out_buf.as_ptr().add(cursor), bytes.len());
                cursor += bytes.len();
            }
            *out_buf.as_ptr().add(cursor) = 0;

            ptr::write_unaligned(ret_data, MDataInf::from_text(out_buf.into_raw() as *mut c_char));
        },
    );
}

// ============================================================================
// Command 2: `edk_cmd_join_grow_text`
// ============================================================================

/// EDK command `join_grow_text(separator: SDT_TEXT, part1: SDT_TEXT, ...) -> SDT_TEXT`.
///
/// Accepts 2 or more `SDT_TEXT` arguments (`argv[0]` is the separator,
/// `argv[1..argc]` are the parts to join). Deliberately starts with a tiny
/// 4-byte `NRS_MALLOC(2024)` buffer and grows dynamically through
/// `NRS_MREALLOC(2026)`, validating zero-tail initialization on every growth
/// step.
///
/// # Safety
/// - `ret_data` must be null or point to a valid writable `MDataInf` slot.
/// - If `arg_count > 0`, `arg_inf` must point to `arg_count` valid `MDataInf` slots.
#[no_mangle]
pub unsafe extern "C" fn edk_cmd_join_grow_text(
    ret_data: *mut MDataInf,
    arg_count: i32,
    arg_inf: *mut MDataInf,
) {
    catch_edk_cmd(
        ret_data,
        b"edk_cmd_join_grow_text: internal panic caught at FFI boundary\0",
        || {
            if ret_data.is_null() {
                return;
            }
            ptr::write_unaligned(ret_data, MDataInf::zeroed());

            if !is_host_bound() {
                return;
            }

            if arg_count < 2 || arg_inf.is_null() {
                host_report_err_cstr(
                    b"edk_cmd_join_grow_text: expected at least 2 SDT_TEXT arguments (separator, part1, ...)\0",
                );
                return;
            }

            let argc = arg_count as usize;

            // Validate all arguments before allocating so malformed input cannot leak.
            for idx in 0..argc {
                let Some(slot) = read_arg_slot(arg_inf, arg_count, idx) else {
                    host_report_err_cstr(b"edk_cmd_join_grow_text: argument index out of range\0");
                    return;
                };
                if let Err(msg) = extract_text_arg(slot) {
                    host_report_err_cstr(msg);
                    return;
                }
            }

            let sep = match read_arg_slot(arg_inf, arg_count, 0)
                .ok_or(&b"edk_cmd_join_grow_text: missing separator\0"[..])
                .and_then(|s| extract_text_arg(s))
            {
                Ok(s) => s,
                Err(msg) => {
                    host_report_err_cstr(msg);
                    return;
                }
            };

            let mut cap = JOIN_INITIAL_CAP;
            let mut len = 0usize;
            let init_ptr = host_malloc(cap);
            if init_ptr.is_null() {
                host_report_err_cstr(b"edk_cmd_join_grow_text: initial NRS_MALLOC failed\0");
                return;
            }
            let mut buf = HostBufGuard::new(init_ptr);

            // Verify `NRS_MALLOC` zero-initialization guarantee on the initial block.
            if slice::from_raw_parts(buf.as_ptr(), cap).iter().any(|&b| b != 0) {
                host_report_err_cstr(
                    b"edk_cmd_join_grow_text: NRS_MALLOC buffer was not zeroed\0",
                );
                return;
            }

            for idx in 1..argc {
                if idx > 1
                    && !sep.is_empty()
                    && grow_and_append(&mut buf, &mut cap, &mut len, sep.as_bytes()).is_err()
                {
                    return;
                }
                let part = match read_arg_slot(arg_inf, arg_count, idx)
                    .ok_or(&b"edk_cmd_join_grow_text: missing part\0"[..])
                    .and_then(|s| extract_text_arg(s))
                {
                    Ok(s) => s,
                    Err(msg) => {
                        host_report_err_cstr(msg);
                        return;
                    }
                };
                if grow_and_append(&mut buf, &mut cap, &mut len, part.as_bytes()).is_err() {
                    return;
                }
            }

            // Ensure final NUL terminator is present.
            *buf.as_ptr().add(len) = 0;
            ptr::write_unaligned(ret_data, MDataInf::from_text(buf.into_raw() as *mut c_char));
        },
    );
}

// ============================================================================
// Command 3: `edk_cmd_pack_record_bin`
// ============================================================================

/// EDK command `pack_record_bin(tag: SDT_TEXT, score: SDT_INT) -> SDT_BIN`.
///
/// Verifies that the host reports `NAS_GET_LANG_ID == 5 (LANG_UTF8)`, allocates
/// a real OpenEasy `SDT_BIN` buffer (`[u32 header = 1][u32 byte_len][payload]`)
/// via `NRS_MALLOC(2024)`, writes the structured record payload directly into
/// host heap memory, and returns `SDT_BIN`.
///
/// Triggers `NRS_RUNTIME_ERR(2027)` gracefully if the argument count or types
/// are invalid, or if the host language ID is not `LANG_UTF8`.
///
/// # Safety
/// - `ret_data` must be null or point to a valid writable `MDataInf` slot.
/// - If `arg_count > 0`, `arg_inf` must point to `arg_count` valid `MDataInf` slots.
#[no_mangle]
pub unsafe extern "C" fn edk_cmd_pack_record_bin(
    ret_data: *mut MDataInf,
    arg_count: i32,
    arg_inf: *mut MDataInf,
) {
    catch_edk_cmd(
        ret_data,
        b"edk_cmd_pack_record_bin: internal panic caught at FFI boundary\0",
        || {
            if ret_data.is_null() {
                return;
            }
            ptr::write_unaligned(ret_data, MDataInf::zeroed());

            if !is_host_bound() {
                return;
            }

            if arg_count != 2 || arg_inf.is_null() {
                host_report_err_cstr(
                    b"edk_cmd_pack_record_bin: invalid arg count, expected 2 (tag: SDT_TEXT, score: SDT_INT)\0",
                );
                return;
            }

            let lang_id = host_lang_id();
            if lang_id != LANG_UTF8 {
                host_report_err_cstr(
                    b"edk_cmd_pack_record_bin: host NAS_GET_LANG_ID must be LANG_UTF8 (5)\0",
                );
                return;
            }

            let Some(arg0) = read_arg_slot(arg_inf, arg_count, 0) else {
                host_report_err_cstr(b"edk_cmd_pack_record_bin: missing tag argument\0");
                return;
            };
            let Some(arg1) = read_arg_slot(arg_inf, arg_count, 1) else {
                host_report_err_cstr(b"edk_cmd_pack_record_bin: missing score argument\0");
                return;
            };

            let tag = match extract_text_arg(arg0) {
                Ok(s) => s,
                Err(msg) => {
                    host_report_err_cstr(msg);
                    return;
                }
            };

            let dt1 = { arg1.dt_data_type };
            if dt1 != SDT_INT {
                host_report_err_cstr(b"edk_cmd_pack_record_bin: argument 1 must be SDT_INT\0");
                return;
            }
            let val1 = { arg1.value };
            let score = val1.int_val;

            let tag_bytes = tag.as_bytes();
            let Some(payload_len) = RECORD_HEADER_BYTES.checked_add(tag_bytes.len()) else {
                host_report_err_cstr(b"edk_cmd_pack_record_bin: payload length overflow\0");
                return;
            };
            if payload_len > i32::MAX as usize {
                host_report_err_cstr(b"edk_cmd_pack_record_bin: payload exceeds SDT_BIN limit\0");
                return;
            }
            let Some(total_bytes) = SDT_BIN_HEADER_BYTES.checked_add(payload_len) else {
                host_report_err_cstr(b"edk_cmd_pack_record_bin: total allocation overflow\0");
                return;
            };

            let raw_buf = host_malloc(total_bytes);
            if raw_buf.is_null() {
                host_report_err_cstr(b"edk_cmd_pack_record_bin: NRS_MALLOC returned null\0");
                return;
            }
            let bin_buf = HostBufGuard::new(raw_buf);

            // Standard OpenEasy SDT_BIN header: [u32 header = 1][u32 byte_len]
            let header_magic = SDT_BIN_HEADER_MAGIC.to_ne_bytes();
            let header_len = (payload_len as u32).to_ne_bytes();
            ptr::copy_nonoverlapping(header_magic.as_ptr(), bin_buf.as_ptr(), 4);
            ptr::copy_nonoverlapping(header_len.as_ptr(), bin_buf.as_ptr().add(4), 4);

            // Structured payload: [magic="OER1"][lang_id: u32 LE][score: i32 LE][tag_len: u32 LE][tag UTF-8]
            let payload = bin_buf.as_ptr().add(SDT_BIN_HEADER_BYTES);
            ptr::copy_nonoverlapping(RECORD_MAGIC.as_ptr(), payload, 4);
            ptr::copy_nonoverlapping((lang_id as u32).to_le_bytes().as_ptr(), payload.add(4), 4);
            ptr::copy_nonoverlapping(score.to_le_bytes().as_ptr(), payload.add(8), 4);
            ptr::copy_nonoverlapping(
                (tag_bytes.len() as u32).to_le_bytes().as_ptr(),
                payload.add(12),
                4,
            );
            if !tag_bytes.is_empty() {
                ptr::copy_nonoverlapping(
                    tag_bytes.as_ptr(),
                    payload.add(RECORD_HEADER_BYTES),
                    tag_bytes.len(),
                );
            }

            ptr::write_unaligned(ret_data, MDataInf::from_bin(bin_buf.into_raw()));
        },
    );
}

#[cfg(test)]
mod guard_tests {
    use super::*;
    use crate::edk_abi::{NL_FREE_LIB_DATA, NL_SYS_NOTIFY_FUNCTION, NRS_MFREE, NR_OK, NotifyParam, NotifyRet};
    use crate::NotifyLib;
    use core::sync::atomic::{AtomicUsize, Ordering};

    static LAST_FREED_ADDR: AtomicUsize = AtomicUsize::new(0);

    unsafe extern "C" fn mock_free_tracking_host(
        msg: i32,
        param1: NotifyParam,
        _param2: NotifyParam,
    ) -> NotifyRet {
        if msg == NRS_MFREE {
            LAST_FREED_ADDR.store(param1, Ordering::SeqCst);
        }
        NR_OK
    }

    #[test]
    fn test_host_buf_guard_releases_on_panic_unwind() {
        let _lock = crate::tests::SAMPLE_TEST_LOCK
            .lock()
            .unwrap_or_else(|e| e.into_inner());
        LAST_FREED_ADDR.store(0, Ordering::SeqCst);
        let sentinel_ptr = 0x1234_5678usize as *mut u8;

        unsafe {
            assert_eq!(
                NotifyLib(
                    NL_SYS_NOTIFY_FUNCTION,
                    mock_free_tracking_host as *const () as usize,
                    0
                ),
                NR_OK
            );
            let mut ret = MDataInf::from_int(7);
            catch_edk_cmd(&mut ret, b"simulated panic\0", || {
                let _guard = HostBufGuard::new(sentinel_ptr);
                panic!("unwind with host buffer live");
            });
            assert_eq!(LAST_FREED_ADDR.load(Ordering::SeqCst), sentinel_ptr as usize);
            assert_eq!({ ret.dt_data_type }, crate::edk_abi::SDT_NULL);
            assert_eq!(NotifyLib(NL_FREE_LIB_DATA, 0, 0), NR_OK);
        }
    }
}
