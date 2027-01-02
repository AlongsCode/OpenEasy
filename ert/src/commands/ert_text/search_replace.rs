use core::ffi::c_char;
use core::ptr;
use crate::runtime::command_buffer::HostText;
use crate::runtime::{core_app, value};
use edk::abi::*;
use smallvec::SmallVec;

pub(super) type Parts<'a> = SmallVec<[&'a str; 128]>;

#[inline]
pub(crate) fn ascii_eq_ignore_case(a: &[u8], b: &[u8]) -> bool {
    a.len() == b.len()
        && a.iter()
            .zip(b.iter())
            .all(|(&x, &y)| x.to_ascii_lowercase() == y.to_ascii_lowercase())
}

pub(crate) fn fn_in_str_impl(ret: *mut MDataInf, args: &[MDataInf]) {
    let start_opt = if value::is_empty_arg(args, 2) {
        None
    } else {
        Some(value::arg_i32(args, 2, 1))
    };
    let ignore_case = value::arg_bool(args, 3, false);

    if !ignore_case {
        extern "C" {
            fn strstr(haystack: *const c_char, needle: *const c_char) -> *const c_char;
            fn memchr(
                s: *const core::ffi::c_void,
                c: core::ffi::c_int,
                n: usize,
            ) -> *const core::ffi::c_void;
        }
        let p = match value::arg_at(args, 0) {
            Some(slot) if slot.dt_data_type == SDT_TEXT => unsafe { slot.value.text_ptr },
            _ => ptr::null_mut(),
        };
        let q = match value::arg_at(args, 1) {
            Some(slot) if slot.dt_data_type == SDT_TEXT => unsafe { slot.value.text_ptr },
            _ => ptr::null_mut(),
        };
        if p.is_null() || q.is_null() || unsafe { *q == 0 } {
            value::write_int(ret, -1);
            return;
        }
        let start_idx = match start_opt {
            Some(v) if v > 1 => (v - 1) as usize,
            _ => 0usize,
        };
        let hay = if start_idx == 0 {
            p as *const c_char
        } else {
            let nul = unsafe { memchr(p.cast(), 0, start_idx) };
            if !nul.is_null() {
                value::write_int(ret, -1);
                return;
            }
            unsafe { (p as *const c_char).add(start_idx) }
        };
        let found = unsafe { strstr(hay, q as *const c_char) };
        if found.is_null() {
            value::write_int(ret, -1);
        } else {
            value::write_int(ret, (found as usize - p as usize + 1) as i32);
        }
        return;
    }
    let text = value::arg_text_bytes(args, 0);
    let sub = value::arg_text_bytes(args, 1);
    if sub.is_empty() || text.len() < sub.len() {
        value::write_int(ret, -1);
        return;
    }
    let s = match start_opt {
        Some(v) if v > 1 => (v - 1) as usize,
        _ => 0,
    };
    for i in s..=(text.len() - sub.len()) {
        if ascii_eq_ignore_case(&text[i..i + sub.len()], sub) {
            value::write_int(ret, (i + 1) as i32);
            return;
        }
    }
    value::write_int(ret, -1);
}

pub(crate) fn fn_in_str_rev_impl(ret: *mut MDataInf, args: &[MDataInf]) {
    let text = value::arg_text_bytes(args, 0);
    let sub = value::arg_text_bytes(args, 1);
    let start_opt = if value::is_empty_arg(args, 2) {
        None
    } else {
        Some(value::arg_i32(args, 2, 0))
    };
    let ignore_case = value::arg_bool(args, 3, false);

    if !ignore_case {
        value::write_int(ret, crate::commands::ert_bin::fn_in_bin_rev(text, sub, start_opt));
        return;
    }
    if sub.is_empty() || text.len() < sub.len() {
        value::write_int(ret, -1);
        return;
    }
    let max_s = text.len() - sub.len();
    let s = match start_opt {
        Some(v) if v <= 0 => {
            value::write_int(ret, -1);
            return;
        }
        Some(v) => ((v - 1) as usize).min(max_s),
        None => max_s,
    };

    for i in (0..=s).rev() {
        if ascii_eq_ignore_case(&text[i..i + sub.len()], sub) {
            value::write_int(ret, (i + 1) as i32);
            return;
        }
    }
    value::write_int(ret, -1);
}

pub(crate) fn replace_text(arg1: &str, arg2: i32, arg3: i32, arg4: Option<&str>) -> String {
    let src = arg1.as_bytes();
    let pos = (if arg2 > 1 { (arg2 - 1) as usize } else { 0 }).min(src.len());
    let cnt = if arg3 > 0 {
        (arg3 as usize).min(src.len() - pos)
    } else {
        0
    };
    let rep = arg4.unwrap_or("").as_bytes();
    let mut out = Vec::with_capacity(src.len() - cnt + rep.len());
    out.extend_from_slice(&src[..pos]);
    out.extend_from_slice(rep);
    out.extend_from_slice(&src[pos + cnt..]);
    String::from_utf8_lossy(&out).into_owned()
}

pub(crate) fn fn_rp_sub_text_impl(ret: *mut MDataInf, args: &[MDataInf]) {
    let src = value::arg_text_bytes(args, 0);
    let find = value::arg_text_bytes(args, 1);
    let rep = if value::is_empty_arg(args, 2) {
        b"".as_slice()
    } else {
        value::arg_text_bytes(args, 2)
    };
    let start_opt = if value::is_empty_arg(args, 3) {
        None
    } else {
        Some(value::arg_i32(args, 3, 1))
    };
    let max_opt = if value::is_empty_arg(args, 4) {
        None
    } else {
        Some(value::arg_i32(args, 4, -1))
    };
    let case_sensitive = value::arg_bool(args, 5, true);

    if find.is_empty() || src.len() < find.len() {
        HostText::copy(src).write_to(ret);
        return;
    }
    let s = match start_opt {
        Some(v) if v > 1 => (v - 1) as usize,
        _ => 0,
    };
    if s >= src.len() {
        HostText::copy(src).write_to(ret);
        return;
    }
    let limit = max_opt.unwrap_or(-1);
    if case_sensitive {
        let count = if limit < 0 { usize::MAX } else { limit as usize };
        HostText::replace(src, find, rep, s, count).write_to(ret);
        return;
    }

    let mut out = Vec::with_capacity(src.len());
    out.extend_from_slice(&src[..s]);

    let mut pos = s;
    let mut replaced: i32 = 0;
    while pos + find.len() <= src.len() && (limit < 0 || replaced < limit) {
        if ascii_eq_ignore_case(&src[pos..pos + find.len()], find) {
            out.extend_from_slice(rep);
            pos += find.len();
            replaced += 1;
        } else {
            out.push(src[pos]);
            pos += 1;
        }
    }
    if pos < src.len() {
        out.extend_from_slice(&src[pos..]);
    }
    HostText::copy(&out).write_to(ret);
}

pub(crate) fn fn_split_impl(ret: *mut MDataInf, args: &[MDataInf]) {
    if ret.is_null() {
        return;
    }
    let input = value::arg_text(args, 0);
    let sep = if value::is_empty_arg(args, 1) {
        ","
    } else {
        value::arg_text(args, 1)
    };
    let limit = value::arg_i32(args, 2, i32::MAX).max(0) as usize;
    let mut parts = Parts::new();
    if !input.is_empty() && limit > 0 {
        if sep.is_empty() {
            parts.push(input);
        } else if let [byte] = sep.as_bytes() {
            split_byte(input, *byte, limit, &mut parts);
        } else {
            parts.extend(input.split_terminator(sep).take(limit));
        }
    }
    unsafe {
        (*ret).value.ary_data = core_app::clone_split_text_array(&parts);
    }
}

pub(super) fn split_byte<'a>(input: &'a str, sep: u8, limit: usize, parts: &mut Parts<'a>) {
    let mut start = 0;
    let mut offset = 0;
    #[cfg(any(target_arch = "x86", target_arch = "x86_64"))]
    if input.len() >= 32 && std::is_x86_feature_detected!("avx2") {
        start = unsafe { split_full_blocks(input, sep, limit, parts) };
        if parts.len() == limit {
            return;
        }
        offset = input.len() & !31;
    }
    for pos in memx::iter::memchr_iter(&input.as_bytes()[offset..], sep) {
        let end = offset + pos;
        parts.push(&input[start..end]);
        if parts.len() == limit {
            return;
        }
        start = end + 1;
    }
    if start < input.len() {
        parts.push(&input[start..]);
    }
}

#[cfg(any(target_arch = "x86", target_arch = "x86_64"))]
#[target_feature(enable = "avx2")]
unsafe fn split_full_blocks<'a>(
    input: &'a str,
    sep: u8,
    limit: usize,
    parts: &mut Parts<'a>,
) -> usize {
    #[cfg(target_arch = "x86")]
    use core::arch::x86::*;
    #[cfg(target_arch = "x86_64")]
    use core::arch::x86_64::*;
    let needle = _mm256_set1_epi8(sep as i8);
    let mut start = 0;
    for (i, block) in input.as_bytes().chunks_exact(32).enumerate() {
        let v = _mm256_loadu_si256(block.as_ptr().cast());
        let mut mask = _mm256_movemask_epi8(_mm256_cmpeq_epi8(v, needle)) as u32;
        while mask != 0 {
            let end = i * 32 + mask.trailing_zeros() as usize;
            parts.push(&input[start..end]);
            start = end + 1;
            if parts.len() == limit {
                return start;
            }
            mask &= mask - 1;
        }
    }
    start
}
