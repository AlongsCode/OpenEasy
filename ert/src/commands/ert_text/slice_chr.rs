use core::ffi::{c_char, CStr};
use core::ptr;
use crate::runtime::command_buffer::HostText;
use crate::runtime::value;
use edk::abi::*;

pub(crate) fn fn_len_impl(ret: *mut MDataInf, args: &[MDataInf]) {
    let len = value::arg_at(args, 0).map_or(0, |slot| unsafe {
        let p = slot.value.text_ptr;
        if p.is_null() {
            return 0;
        }
        #[cfg(any(target_arch = "x86", target_arch = "x86_64"))]
        if std::is_x86_feature_detected!("avx2") {
            return avx2_len::validated_len(p.cast()) as i32;
        }
        CStr::from_ptr(p).to_str().map_or(0, |s| s.len() as i32)
    });
    value::write_int(ret, len);
}

#[cfg(any(target_arch = "x86", target_arch = "x86_64"))]
mod avx2_len {
    #[cfg(target_arch = "x86")]
    use core::arch::x86::*;
    #[cfg(target_arch = "x86_64")]
    use core::arch::x86_64::*;

    // The ABI supplies a C string without an allocation length. This native load stays
    // within one mapped page. Prefix and suffix lanes outside the string are discarded;
    // never create a Rust slice spanning bytes outside the allocation.
    #[inline]
    #[target_feature(enable = "avx2")]
    unsafe fn load_aligned(p: *const u8) -> __m256i {
        let block;
        core::arch::asm!("vmovdqa {v}, [{p}]", v = out(ymm_reg) block, p = in(reg) p,
            options(readonly, nostack, preserves_flags));
        block
    }

    #[inline]
    #[target_feature(enable = "avx2")]
    fn at_least(v: __m256i, lower: u8) -> __m256i {
        _mm256_cmpeq_epi8(v, _mm256_max_epu8(v, _mm256_set1_epi8(lower as i8)))
    }

    // Each lead byte requires 1, 2 or 3 following continuation bytes. Carry that
    // bitmask across blocks and constrain the second byte of E0, ED, F0 and F4.
    #[inline]
    #[target_feature(enable = "avx2")]
    fn valid_block(v: __m256i, previous: __m256i, pending: &mut u32) -> bool {
        let lead = _mm256_movemask_epi8(at_least(v, 0xc0)) as u32;
        let lead3 = _mm256_movemask_epi8(at_least(v, 0xe0)) as u32;
        let lead4 = _mm256_movemask_epi8(at_least(v, 0xf0)) as u32;
        let required = u64::from(*pending)
            | (u64::from(lead) << 1)
            | (u64::from(lead3) << 2)
            | (u64::from(lead4) << 3);
        let continuation = (_mm256_movemask_epi8(v) as u32) ^ lead;
        *pending = (required >> 32) as u32;
        if required as u32 != continuation {
            return false;
        }
        let before = _mm256_alignr_epi8::<15>(v, _mm256_permute2x128_si256::<0x21>(previous, v));
        let follows = |byte: u8| _mm256_cmpeq_epi8(before, _mm256_set1_epi8(byte as i8));
        let ge_a0 = at_least(v, 0xa0);
        let ge_90 = at_least(v, 0x90);
        let overlong = _mm256_or_si256(
            _mm256_andnot_si256(ge_a0, follows(0xe0)),
            _mm256_andnot_si256(ge_90, follows(0xf0)),
        );
        let too_high = _mm256_or_si256(
            _mm256_and_si256(ge_a0, follows(0xed)),
            _mm256_and_si256(ge_90, follows(0xf4)),
        );
        // C0/C1 would encode an overlong scalar. F5..FF exceed Unicode's range.
        let bad_lead = _mm256_or_si256(
            _mm256_cmpeq_epi8(
                _mm256_or_si256(v, _mm256_set1_epi8(1)),
                _mm256_set1_epi8(0xc1u8 as i8),
            ),
            at_least(v, 0xf5),
        );
        _mm256_movemask_epi8(_mm256_or_si256(
            bad_lead,
            _mm256_or_si256(overlong, too_high),
        )) == 0
    }

    #[target_feature(enable = "avx2")]
    pub(super) unsafe fn validated_len(start: *const u8) -> usize {
        let lanes = _mm256_setr_epi8(
            0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23,
            24, 25, 26, 27, 28, 29, 30, 31,
        );
        let mut p = start.map_addr(|addr| addr & !31);
        let mut v = load_aligned(p);
        let prefix = _mm256_cmpgt_epi8(_mm256_set1_epi8((start.addr() & 31) as i8), lanes);
        v = _mm256_blendv_epi8(v, _mm256_set1_epi8(b' ' as i8), prefix);
        let mut previous = _mm256_setzero_si256();
        let mut pending = 0;
        loop {
            let nul = _mm256_movemask_epi8(_mm256_cmpeq_epi8(v, _mm256_setzero_si256())) as u32;
            if nul != 0 {
                let count = nul.trailing_zeros();
                let keep = _mm256_cmpgt_epi8(_mm256_set1_epi8(count as i8), lanes);
                v = _mm256_and_si256(v, keep);
            }
            if (_mm256_movemask_epi8(v) != 0 || pending != 0)
                && !valid_block(v, previous, &mut pending)
            {
                return 0;
            }
            if nul != 0 {
                return p.addr() + nul.trailing_zeros() as usize - start.addr();
            }
            previous = v;
            p = p.wrapping_add(32);
            v = load_aligned(p);
        }
    }
}

pub(crate) fn left_text(arg1: &str, arg2: i32) -> HostText {
    if arg2 <= 0 {
        return HostText::copy(b"");
    }
    let bytes = arg1.as_bytes();
    let n = (arg2 as usize).min(bytes.len());
    HostText::slice(arg1, 0..n)
}

pub(crate) fn right_text(arg1: &str, arg2: i32) -> HostText {
    if arg2 <= 0 {
        return HostText::copy(b"");
    }
    let bytes = arg1.as_bytes();
    let n = (arg2 as usize).min(bytes.len());
    HostText::slice(arg1, bytes.len() - n..bytes.len())
}

#[inline]
pub(crate) fn mid_bytes(bytes: &[u8], arg2: i32, arg3: i32) -> HostText {
    if arg2 <= 0 || arg3 <= 0 {
        return HostText::copy(b"");
    }
    let pos = (arg2 - 1) as usize;
    if pos >= bytes.len() {
        return HostText::copy(b"");
    }
    let end = pos.saturating_add(arg3 as usize).min(bytes.len());
    let part = &bytes[pos..end];
    if core::str::from_utf8(part).is_ok() {
        HostText::copy(part)
    } else {
        HostText::copy(String::from_utf8_lossy(part).as_bytes())
    }
}

pub(crate) fn fn_mid_impl(ret: *mut MDataInf, args: &[MDataInf]) {
    extern "C" {
        fn memchr(
            s: *const core::ffi::c_void,
            c: core::ffi::c_int,
            n: usize,
        ) -> *const core::ffi::c_void;
    }
    let arg2 = value::arg_i32(args, 1, 0);
    let arg3 = value::arg_i32(args, 2, 0);
    if arg2 <= 0 || arg3 <= 0 {
        HostText::copy(b"").write_to(ret);
        return;
    }
    let p = match value::arg_at(args, 0) {
        Some(slot) if slot.dt_data_type == SDT_TEXT => unsafe { slot.value.text_ptr },
        _ => ptr::null_mut(),
    };
    if p.is_null() {
        HostText::copy(b"").write_to(ret);
        return;
    }
    let pos = (arg2 - 1) as usize;
    let need = pos.saturating_add(arg3 as usize);
    let nul = unsafe { memchr(p.cast(), 0, need) };
    let avail = if nul.is_null() {
        need
    } else {
        nul as usize - p as usize
    };
    if pos >= avail {
        HostText::copy(b"").write_to(ret);
        return;
    }
    let part = unsafe { core::slice::from_raw_parts(p.cast::<u8>().add(pos), avail - pos) };
    if part.is_ascii() || core::str::from_utf8(part).is_ok() {
        HostText::copy(part).write_to(ret);
    } else {
        HostText::copy(String::from_utf8_lossy(part).as_bytes()).write_to(ret);
    }
}

pub(crate) fn fn_chr_impl(ret: *mut MDataInf, args: &[MDataInf]) {
    let code = match value::arg_at(args, 0) {
        Some(slot) => unsafe { slot.value.byte_val },
        None => 0,
    };
    if code == 0 {
        // 字符(0) 返回空指针文本（m_pText = NULL），既表示空文本，
        // 也兼容 Win32 结构体（如 OPENFILENAMEA.lpstrCustomFilter = 字符(0)）对 NULL 指针的要求。
        unsafe {
            if !ret.is_null() {
                let mut val = MDataValue::zeroed();
                val.text_ptr = ptr::null_mut();
                ptr::write_unaligned(
                    ret,
                    MDataInf {
                        value: val,
                        dt_data_type: SDT_TEXT,
                    },
                );
            }
        }
        return;
    }
    let p = edk::host::alloc(2) as *mut u8;
    if p.is_null() {
        value::write_null(ret);
        return;
    }
    unsafe {
        *p = code;
        *p.add(1) = 0;
        if !ret.is_null() {
            let mut val = MDataValue::zeroed();
            val.text_ptr = p as *mut c_char;
            ptr::write_unaligned(
                ret,
                MDataInf {
                    value: val,
                    dt_data_type: SDT_TEXT,
                },
            );
        }
    }
}

#[inline]
pub(super) fn asc_bytes(bytes: &[u8], pos: Option<i32>) -> i32 {
    let idx = match pos {
        None => 0usize,
        Some(p) if p >= 1 => (p - 1) as usize,
        Some(_) => return 0,
    };
    if idx >= bytes.len() {
        return 0;
    }
    (bytes[idx] as i8) as i32
}

pub(crate) fn fn_asc_impl(ret: *mut MDataInf, args: &[MDataInf]) {
    let bytes: &[u8] = match value::arg_at(args, 0) {
        Some(slot) if slot.dt_data_type == SDT_TEXT => unsafe {
            let p = slot.value.text_ptr;
            if p.is_null() {
                &[]
            } else {
                CStr::from_ptr(p).to_bytes()
            }
        },
        _ => &[],
    };
    let pos = if value::is_empty_arg(args, 1) {
        None
    } else {
        Some(value::arg_i32(args, 1, 1))
    };
    value::write_int(ret, asc_bytes(bytes, pos));
}
