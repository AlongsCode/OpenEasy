use core::cmp::Ordering;
use core::slice;
use crate::runtime::command_buffer::HostText;
use crate::runtime::{datetime, value};
use edk::abi::*;

pub(crate) fn u_case(arg1: &str) -> HostText {
    HostText::build(arg1.len(), |out| {
        out.push(arg1.as_bytes()).make_ascii_uppercase();
    })
}

pub(crate) fn l_case(arg1: &str) -> HostText {
    HostText::build(arg1.len(), |out| {
        out.push(arg1.as_bytes()).make_ascii_lowercase();
    })
}

pub(crate) fn l_trim(arg1: &str) -> String {
    arg1.trim_start_matches(|c| c == ' ' || c == '\u{3000}')
        .to_string()
}

pub(crate) fn r_trim(arg1: &str) -> String {
    arg1.trim_end_matches(|c| c == ' ' || c == '\u{3000}')
        .to_string()
}

pub(crate) fn trim(arg1: &str) -> String {
    arg1.trim_matches(|c| c == ' ' || c == '\u{3000}')
        .to_string()
}

pub(crate) fn trim_all(arg1: &str) -> HostText {
    HostText::build(arg1.len(), |out| {
        for part in arg1.split([' ', '　']) {
            out.push(part.as_bytes());
        }
    })
}

fn cstr_from_bytes_trunc(bytes: &[u8]) -> String {
    let len = bytes.iter().position(|&b| b == 0).unwrap_or(bytes.len());
    String::from_utf8_lossy(&bytes[..len]).into_owned()
}

#[inline]
fn format_u64_stack(mut v: u64, buf: &mut [u8; 24]) -> &[u8] {
    let mut idx = buf.len();
    if v == 0 {
        idx -= 1;
        buf[idx] = b'0';
        return &buf[idx..];
    }
    while v >= 100 {
        let rem = (v % 100) as usize;
        v /= 100;
        idx -= 2;
        buf[idx] = b'0' + (rem / 10) as u8;
        buf[idx + 1] = b'0' + (rem % 10) as u8;
    }
    if v >= 10 {
        idx -= 2;
        buf[idx] = b'0' + (v / 10) as u8;
        buf[idx + 1] = b'0' + (v % 10) as u8;
    } else {
        idx -= 1;
        buf[idx] = b'0' + v as u8;
    }
    &buf[idx..]
}

#[inline]
fn format_i64_stack(v: i64, buf: &mut [u8; 24]) -> &[u8] {
    if v >= 0 {
        return format_u64_stack(v as u64, buf);
    }
    let abs = v.unsigned_abs();
    let slice_len = format_u64_stack(abs, buf).len();
    let idx = buf.len() - slice_len - 1;
    buf[idx] = b'-';
    &buf[idx..]
}

pub(crate) fn fn_str_impl(ret: *mut MDataInf, args: &[MDataInf]) {
    let Some(arg) = args.first() else {
        HostText::copy(b"").write_to(ret);
        return;
    };
    let slot = value::copy_slot(arg);
    let is_ary = value::is_array_dt(slot.dt_data_type);
    let base = value::base_data_type(slot.dt_data_type);

    if is_ary && value::is_numeric_type(base) {
        let ary_ptr = value::read_array_data_ptr(&slot);
        let text = unsafe {
            if let Some(hdr) = value::parse_array_header(ary_ptr) {
                let elem_sz = value::sys_primitive_byte_size(base);
                let total_bytes = hdr.total_elems.saturating_mul(elem_sz);
                let raw = slice::from_raw_parts(hdr.data_ptr, total_bytes);
                cstr_from_bytes_trunc(raw)
            } else {
                String::new()
            }
        };
        HostText::copy(text.as_bytes()).write_to(ret);
        return;
    }

    if !is_ary && base == SDT_BIN {
        let bytes = unsafe { value::read_bytes(&slot) };
        let text = cstr_from_bytes_trunc(bytes);
        HostText::copy(text.as_bytes()).write_to(ret);
        return;
    }

    if is_ary {
        HostText::copy(b"").write_to(ret);
        return;
    }

    let val = slot.value;
    let mut buf = [0u8; 24];
    unsafe {
        match base {
            SDT_INT => {
                HostText::copy(format_i64_stack(val.int_val as i64, &mut buf)).write_to(ret);
                return;
            }
            SDT_BYTE => {
                HostText::copy(format_u64_stack(val.byte_val as u64, &mut buf)).write_to(ret);
                return;
            }
            SDT_SHORT => {
                HostText::copy(format_i64_stack(val.short_val as i64, &mut buf)).write_to(ret);
                return;
            }
            SDT_UINT16 => {
                HostText::copy(format_u64_stack(val.uint16_val as u64, &mut buf)).write_to(ret);
                return;
            }
            SDT_UINT32 => {
                HostText::copy(format_u64_stack(val.uint_val as u64, &mut buf)).write_to(ret);
                return;
            }
            SDT_INT64 => {
                HostText::copy(format_i64_stack(val.int64_val, &mut buf)).write_to(ret);
                return;
            }
            SDT_UINT64 => {
                HostText::copy(format_u64_stack(val.uint64_val, &mut buf)).write_to(ret);
                return;
            }
            SDT_INT_PTR => {
                HostText::copy(format_i64_stack(val.intptr_val as i64, &mut buf)).write_to(ret);
                return;
            }
            SDT_PTR => {
                HostText::copy(format_u64_stack(val.uintptr_val as u64, &mut buf)).write_to(ret);
                return;
            }
            SDT_SUB_PTR => {
                HostText::copy(format_u64_stack(val.sub_code_adr as u64, &mut buf)).write_to(ret);
                return;
            }
            SDT_BOOL => {
                let s = if val.bool_val != 0 { "真".as_bytes() } else { "假".as_bytes() };
                HostText::copy(s).write_to(ret);
                return;
            }
            _ => {}
        }
    }
    let text = unsafe {
        match base {
            SDT_TEXT => value::read_text_lossy(&slot),
            SDT_DATE_TIME => datetime::format_datetime_utf8(val.date_val, 1),
            SDT_FLOAT => value::float_to_text(val.float_val),
            SDT_DOUBLE => value::double_to_text(val.double_val),
            JSON_DATA_TYPE | 52 => crate::runtime::json::format_compound_json(val.compound_data),
            _ => String::new(),
        }
    };
    HostText::copy(text.as_bytes()).write_to(ret);
}

// Like the language's text operators, compare NUL-terminated unsigned bytes.
// In particular, 字符(255) is a nonempty string even though it isn't UTF-8.
fn text_ptr(args: &[MDataInf], index: usize) -> *const u8 {
    value::arg_at(args, index)
        .filter(|slot| slot.dt_data_type == SDT_TEXT)
        .map(|slot| unsafe { slot.value.text_ptr.cast::<u8>().cast_const() })
        .filter(|p| !p.is_null())
        .unwrap_or(b"\0".as_ptr())
}

pub(crate) fn fn_str_comp_impl(ret: *mut MDataInf, args: &[MDataInf]) {
    let a = text_ptr(args, 0);
    let b = text_ptr(args, 1);
    // The ABI guarantees that non-null text pointers are readable through NUL.
    let ord = if a == b {
        Ordering::Equal
    } else if value::arg_bool(args, 2, true) {
        unsafe { compare::<false>(a, b) }
    } else {
        unsafe { compare::<true>(a, b) }
    };
    value::write_int(ret, ord as i32);
}

#[inline]
fn byte<const FOLD: bool>(c: u8) -> u8 {
    if FOLD {
        c.to_ascii_lowercase()
    } else {
        c
    }
}

#[inline]
unsafe fn compare<const FOLD: bool>(a: *const u8, b: *const u8) -> Ordering {
    #[cfg(any(target_arch = "x86", target_arch = "x86_64"))]
    if std::is_x86_feature_detected!("avx2") {
        return avx2_comp::compare::<FOLD>(a, b);
    }
    scalar::<FOLD>(a, b)
}

pub(super) unsafe fn scalar<const FOLD: bool>(mut a: *const u8, mut b: *const u8) -> Ordering {
    loop {
        let (x, y) = (byte::<FOLD>(*a), byte::<FOLD>(*b));
        if x != y || x == 0 {
            return x.cmp(&y);
        }
        a = a.add(1);
        b = b.add(1);
    }
}

#[cfg(any(target_arch = "x86", target_arch = "x86_64"))]
mod avx2_comp {
    use super::{byte, Ordering};
    #[cfg(target_arch = "x86")]
    use core::arch::x86::*;
    #[cfg(target_arch = "x86_64")]
    use core::arch::x86_64::*;

    // The ABI has no allocation length. Keep native reads within a single mapped
    // page and never make a Rust slice extending beyond the NUL.
    #[inline]
    #[target_feature(enable = "avx2")]
    unsafe fn block<const FOLD: bool>(p: *const u8) -> __m256i {
        let v;
        core::arch::asm!("vmovdqu {v}, [{p}]", v = out(ymm_reg) v, p = in(reg) p,
            options(readonly, nostack, preserves_flags));
        if !FOLD {
            return v;
        }
        // ASCII 'A'..'Z' only. Signed comparisons exclude all high bytes.
        let upper = _mm256_and_si256(
            _mm256_cmpgt_epi8(v, _mm256_set1_epi8(b'@' as i8)),
            _mm256_cmpgt_epi8(_mm256_set1_epi8(b'[' as i8), v),
        );
        _mm256_or_si256(v, _mm256_and_si256(upper, _mm256_set1_epi8(32)))
    }

    #[target_feature(enable = "avx2")]
    pub(super) unsafe fn compare<const FOLD: bool>(mut a: *const u8, mut b: *const u8) -> Ordering {
        loop {
            let room = 4096 - (a.addr() & 4095).max(b.addr() & 4095);
            for _ in 0..room / 32 {
                let x = block::<FOLD>(a);
                let y = block::<FOLD>(b);
                // min(x, equal) is zero on a mismatch or a shared terminator.
                let equal = _mm256_cmpeq_epi8(x, y);
                let stop = _mm256_cmpeq_epi8(_mm256_min_epu8(x, equal), _mm256_setzero_si256());
                let mask = _mm256_movemask_epi8(stop);
                if mask != 0 {
                    let i = mask.trailing_zeros() as usize;
                    return byte::<FOLD>(*a.add(i)).cmp(&byte::<FOLD>(*b.add(i)));
                }
                a = a.add(32);
                b = b.add(32);
            }
            for _ in 0..room % 32 {
                let (x, y) = (byte::<FOLD>(*a), byte::<FOLD>(*b));
                if x != y || x == 0 {
                    return x.cmp(&y);
                }
                a = a.add(1);
                b = b.add(1);
            }
        }
    }
}
