use core::ptr;
use core::ffi::c_char;
use crate::runtime::{pinyin, value};
use crate::runtime::command_buffer::HostText;
use edk::abi::*;
use super::OS_WL;

#[edk::edk_cmd(
    name = "近似等于", eg = "like", category = 3, state = OS_WL, reserved = 33769, symbol = "krnln_fnTextLikeEqu", const_name = FN_TEXT_LIKE_EQU,
    explain = "当比较文本在被比较文本的首部被包容时返回真，否则返回假，运算符号为“?=”或“≈”"
)]
pub fn fn_text_like_equ(
    #[arg(name = "被比较文本")] arg1: &str,
    #[arg(name = "比较文本")] arg2: &str,
) -> bool {
    arg1.starts_with(arg2)
}

#[edk::edk_cmd(
    name = "取所有发音", eg = "GetAllPY", category = 8, state = OS_WL, symbol = "krnln_fnGetAllPY", const_name = FN_GET_ALL_PY,
    explain = "返回包含指定汉字所有拼音编码的文本数组（支持多音字），目前仅支持国标汉字。返回的数组结果可以用“复制数组”命令保存到同类型数组变量"
)]
pub fn fn_get_all_py(
    #[arg(name = "欲取其拼音的汉字", explain = "只取用文本首部的第一个汉字，如果该文本首部不为国标汉字，命令将返回一个成员数目为 0 的空文本数组")] arg1: &str,
) -> Vec<String> {
    crate::runtime::pinyin::get_all_py(arg1)
}

#[edk::edk_cmd(
    name = "取发音数目", eg = "GetPYCount", category = 8, state = OS_WL, symbol = "krnln_fnGetPYCount", const_name = FN_GET_PY_COUNT,
    explain = "返回指定汉字的发音数目"
)]
pub fn fn_get_py_count(
    #[arg(name = "欲取其发音数目的汉字", explain = "只取用文本首部的第一个汉字，如果该文本首部不为国标汉字，命令将返回 0")] arg1: &str,
) -> i32 {
    crate::runtime::pinyin::get_py_count(arg1)
}

edk::edk_raw_cmd! {
    const_name: FN_GET_PY, entry_name: fn_get_py, name: "取拼音", eg: "GetPY",
    explain: "返回包含指定汉字的指定拼音编码的文本。如果该指定拼音编码不存在，将返回空文本。目前仅支持国标汉字。多音字的第一个发音为常用音",
    category: 8, state: OS_WL, ret: SDT_TEXT, symbol: "krnln_fnGetPY",
    args: [
        edk::edk_arg!("欲取其拼音编码的汉字", SDT_TEXT, ArgState::NONE, "只取用文本首部的第一个汉字，如果该文本首部不为国标汉字，命令将返回一个空文本"),
        edk::edk_arg!("欲取拼音编码的索引", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "应该在 1 到该汉字的发音数目之间。汉字的发音数目可以使用“取发音数目”命令取得", 1),
    ],
    fn: fn_get_py_impl,
}

fn fn_get_py_impl(ret: *mut MDataInf, args: &[MDataInf]) {
    let text = value::arg_text(args, 0);
    let idx = value::arg_i32(args, 1, 1);
    let py = pinyin::get_py(text, idx);
    value::write_text(ret, &py);
}

edk::edk_raw_cmd! {
    const_name: FN_GET_SM, entry_name: fn_get_sm, name: "取声母", eg: "GetSM",
    explain: "返回包含指定汉字指定拼音编码的声母部分文本。如果指定拼音编码不存在或该汉字此发音无声母，将返回空文本。目前仅支持国标汉字",
    category: 8, state: OS_WL, ret: SDT_TEXT, symbol: "krnln_fnGetSM",
    args: [
        edk::edk_arg!("欲取其拼音编码的汉字", SDT_TEXT, ArgState::NONE, "只取用文本首部的第一个汉字，如果该文本首部不为国标汉字，命令将返回一个空文本"),
        edk::edk_arg!("欲取拼音编码的索引", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "应该在 1 到该汉字的发音数目之间。汉字的发音数目可以使用“取发音数目”命令取得", 1),
    ],
    fn: fn_get_sm_impl,
}

fn fn_get_sm_impl(ret: *mut MDataInf, args: &[MDataInf]) {
    let text = value::arg_text(args, 0);
    let idx = value::arg_i32(args, 1, 1);
    let sm = pinyin::get_sm(text, idx);
    value::write_text(ret, &sm);
}

edk::edk_raw_cmd! {
    const_name: FN_GET_YM, entry_name: fn_get_ym, name: "取韵母", eg: "GetYM",
    explain: "返回包含指定汉字指定拼音编码的韵母部分文本。如果指定拼音编码不存在，将返回空文本。目前仅支持国标汉字",
    category: 8, state: OS_WL, ret: SDT_TEXT, symbol: "krnln_fnGetYM",
    args: [
        edk::edk_arg!("欲取其拼音编码的汉字", SDT_TEXT, ArgState::NONE, "只取用文本首部的第一个汉字，如果该文本首部不为国标汉字，命令将返回一个空文本"),
        edk::edk_arg!("欲取拼音编码的索引", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "应该在 1 到该汉字的发音数目之间。汉字的发音数目可以使用“取发音数目”命令取得", 1),
    ],
    fn: fn_get_ym_impl,
}

fn fn_get_ym_impl(ret: *mut MDataInf, args: &[MDataInf]) {
    let text = value::arg_text(args, 0);
    let idx = value::arg_i32(args, 1, 1);
    let ym = pinyin::get_ym(text, idx);
    value::write_text(ret, &ym);
}

edk::edk_raw_cmd! {
    const_name: FN_COMP_PY, entry_name: fn_comp_py, name: "发音比较", eg: "CompPY",
    explain: "比较两段文本的发音，如果发音相同返回真，否则返回假。对于文本中的非国标汉字部分，将仅进行简单的值比较",
    category: 8, state: OS_WL, ret: SDT_BOOL, symbol: "krnln_fnCompPY",
    args: [
        edk::edk_arg!("待比较文本一", SDT_TEXT),
        edk::edk_arg!("待比较文本二", SDT_TEXT),
        edk::edk_arg!("是否支持南方音", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE, "为真则支持南方音。如果支持南方音，比较时将认为所有相近的发音都相同。如： n 和 l、 z 和 zh、 ie 和 ue 等等", 1),
        edk::edk_arg!("是否为模糊比较", SDT_BOOL, ArgState::OPTIONAL, "本参数为真时，当待比较文本一的发音在待比较文本二的首部被包容时即认为比较通过。如果被省略，默认值为假"),
    ],
    fn: fn_comp_py_impl,
}

fn fn_comp_py_impl(ret: *mut MDataInf, args: &[MDataInf]) {
    let text1 = value::arg_text(args, 0);
    let text2 = value::arg_text(args, 1);
    let fuzzy = value::arg_bool(args, 2, true);
    let prefix = value::arg_bool(args, 3, false);
    value::write_bool(ret, pinyin::comp_py(text1, text2, fuzzy, prefix));
}

edk::edk_raw_cmd! {
    const_name: FN_COMP_QUICK_CODE, entry_name: fn_comp_quick_code, name: "输入字比较", eg: "CompPYCode",
    explain: "将一个拼音输入字文本与另外一个普通文本比较，如果两者相符，返回真，否则返回假",
    category: 8, state: OS_WL, ret: SDT_BOOL, symbol: "krnln_fnCompQuickCode",
    args: [
        edk::edk_arg!("待比较拼音输入字", SDT_TEXT, ArgState::NONE, "拼音输入字有以下三类：\r\n  一、首拼及全拼类： 如：“jsj”匹配“计算机”，同时“jisuanji”也匹配“计算机”。系统自动判别该输入字具体是首拼方式还是全拼方式；\r\n  二、双拼类： 如：“jisrji”匹配“计算机”，双拼编码的方案与 Windows 系统下的双拼输入法一致；\r\n  三、自动判别类： 使用此类别需在拼音输入字的首部加一个半角字符用作判别：分号 (“;”) 代表首拼及全拼类，冒号 (“:”) 代表双拼类，如既不为分号也不为冒号，则默认为首拼及全拼类。如“jsj”、“;jsj”、“;jisuanji”、“:jisrji”都匹配“计算机”。\r\n  另：书写拼音输入字时的一些规则：\r\n  一、为了匹配目标文本中的大小写英文字母，请在相应位置处使用对应的大写英文字母。如：“jsjA”匹配“计算机a”、“计算机A”；\r\n  二、为了匹配目标文本中的半角数字，请在相应位置处使用该数字。如：“jsj1”匹配“计算机1”；\r\n  三、为了匹配目标文本中的汉字符号或不知道发音的汉字，请在相应位置处使用该汉字。如：“j算j1”匹配“计算机1”；\r\n  四、拼音输入字内不能包含除了“_”以外的所有其他半角符号"),
        edk::edk_arg!("待比较普通文本", SDT_TEXT),
        edk::edk_arg!("是否支持南方音", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE, "为真则支持南方音。如果支持南方音，比较时将认为所有相近的发音都相同。如： n 和 l、 z 和 zh、 ie 和 ue 等等", 1),
        edk::edk_arg!("拼音输入字类别", SDT_INT, ArgState::OPTIONAL, "参数值可以为以下常量之一： 1、#首拼及全拼； 2、#双拼； 3、#自动判别。 如果省略本参数，默认为“#自动判别”"),
    ],
    fn: fn_comp_quick_code_impl,
}

fn fn_comp_quick_code_impl(ret: *mut MDataInf, args: &[MDataInf]) {
    let quick = value::arg_text(args, 0);
    let target = value::arg_text(args, 1);
    let fuzzy = value::arg_bool(args, 2, true);
    let mode = if value::is_empty_arg(args, 3) {
        None
    } else {
        Some(value::arg_i32(args, 3, 3))
    };
    value::write_bool(ret, pinyin::comp_quick_code(quick, target, fuzzy, mode));
}

mod fn_len_m {
    use super::*;
    use crate::runtime::value;
    use std::ffi::CStr;
    edk::edk_raw_cmd! {
        name: "取文本长度",
        eg: "len",
        explain: "取文本型数据的长度，不包含结束0",
        category: 9,
        state: OS_WL,
        ret: SDT_INT,
        symbol: "krnln_fnLen",
        args: [edk::edk_arg!("文本数据", SDT_TEXT, ArgState::NONE, "参数值指定欲检查其长度的文本数据")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let len = value::arg_at(args, 0).map_or(0, |slot| unsafe {
            let p = slot.value.text_ptr;
            if p.is_null() {
                return 0;
            }
            #[cfg(any(target_arch = "x86", target_arch = "x86_64"))]
            if std::is_x86_feature_detected!("avx2") {
                return avx2::validated_len(p.cast()) as i32;
            }
            CStr::from_ptr(p).to_str().map_or(0, |s| s.len() as i32)
        });
        value::write_int(ret, len);
    }

    #[cfg(any(target_arch = "x86", target_arch = "x86_64"))]
    mod avx2 {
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

    #[cfg(test)]
    mod tests_fn_len {
        use super::*;

        #[test]
        fn length_matches_utf8_at_every_vector_boundary() {
            let mut bytes = [b'x'; 192];
            for sample in [
                "中😀é".as_bytes(),
                b"\xc2\x80",
                b"\xdf\xbf",
                b"\xe0\xa0\x80",
                b"\xed\x9f\xbf",
                b"\xf0\x90\x80\x80",
                b"\xf4\x8f\xbf\xbf",
                b"\xc0\x80",
                b"\xe0\x9f\xbf",
                b"\xed\xa0\x80",
                b"\xf0\x8f\xbf\xbf",
                b"\xf4\x90\x80\x80",
                b"\x80",
                b"\xf5\x80\x80\x80",
                b"\xe0",
                b"\xf0\x90\x80",
                b"\xc2\0\xff",
                b"ok\0\xff",
            ] {
                for start in 0..32 {
                    for offset in 0..64 {
                        bytes.fill(0xff);
                        bytes[start..start + offset].fill(b'x');
                        let pos = start + offset;
                        bytes[pos..pos + sample.len()].copy_from_slice(sample);
                        bytes[pos + sample.len()] = 0;
                        let p = bytes[start..].as_mut_ptr().cast();
                        let expected = unsafe { CStr::from_ptr(p) }.to_str().map_or(0, str::len);
                        let mut arg = MDataInf::zeroed();
                        arg.dt_data_type = SDT_TEXT;
                        arg.value.text_ptr = p;
                        let mut ret = MDataInf::zeroed();
                        unsafe { (CMD.func)(&mut ret, 1, &mut arg) };
                        assert_eq!(unsafe { ret.value.int_val }, expected as i32);
                    }
                }
            }
        }
    }
}
pub use fn_len_m::CMD as FN_LEN;

#[edk::edk_cmd(
    name = "取文本左边", eg = "left", category = 9, state = OS_WL, symbol = "krnln_fnLeft", const_name = FN_LEFT,
    explain = "返回一个文本，其中包含指定文本中从左边算起指定数量的字符"
)]
pub fn fn_left(
    #[arg(name = "欲取其部分的文本")] arg1: &str,
    #[arg(name = "欲取出字符的数目")] arg2: i32,
) -> HostText {
    if arg2 <= 0 {
        return HostText::copy(b"");
    }
    let bytes = arg1.as_bytes();
    let n = (arg2 as usize).min(bytes.len());
    HostText::slice(arg1, 0..n)
}

#[edk::edk_cmd(
    name = "取文本右边", eg = "right", category = 9, state = OS_WL, symbol = "krnln_fnRight", const_name = FN_RIGHT,
    explain = "返回一个文本，其中包含指定文本中从右边算起指定数量的字符"
)]
pub fn fn_right(
    #[arg(name = "欲取其部分的文本")] arg1: &str,
    #[arg(name = "欲取出字符的数目")] arg2: i32,
) -> HostText {
    if arg2 <= 0 {
        return HostText::copy(b"");
    }
    let bytes = arg1.as_bytes();
    let n = (arg2 as usize).min(bytes.len());
    HostText::slice(arg1, bytes.len() - n..bytes.len())
}

mod fn_mid_m {
    use super::*;
    use crate::runtime::value;
    edk::edk_raw_cmd! {
        name: "取文本中间",
        eg: "mid",
        explain: "返回一个文本，其中包含指定文本中从指定位置算起指定数量的字符",
        category: 9,
        state: OS_WL,
        ret: SDT_TEXT,
        symbol: "krnln_fnMid",
        args: [
            edk::edk_arg!("欲取其部分的文本", SDT_TEXT),
            edk::edk_arg!("起始取出位置", SDT_INT, ArgState::NONE, "1为首位置，2为第2个位置，如此类推"),
            edk::edk_arg!("欲取出字符的数目", SDT_INT),
        ],
        fn: implement,
    }

    #[inline]
    pub fn mid_bytes(bytes: &[u8], arg2: i32, arg3: i32) -> HostText {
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

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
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
}
pub use fn_mid_m::CMD as FN_MID;

pub fn fn_mid(arg1: &str, arg2: i32, arg3: i32) -> HostText {
    fn_mid_m::mid_bytes(arg1.as_bytes(), arg2, arg3)
}

edk::edk_raw_cmd! {
    const_name: FN_CHR, entry_name: fn_chr, name: "字符", eg: "chr",
    explain: "返回一个文本，其中包含有与指定字符代码相关的字符",
    category: 9, state: OS_WL, ret: SDT_TEXT, symbol: "krnln_fnChr",
    args: [edk::edk_arg!("欲取其字符的字符代码", SDT_BYTE)],
    fn: fn_chr_impl,
}

fn fn_chr_impl(ret: *mut MDataInf, args: &[MDataInf]) {
    let code = match value::arg_at(args, 0) {
        Some(slot) => unsafe { slot.value.byte_val },
        None => 0,
    };
    if code == 0 {
        // 与经典 krnln_fnChr 对齐：字符 (0) 返回空指针文本（m_pText = NULL），
        // 既等价于空文本，又兼容 Win32 结构体（如 OPENFILENAMEA.lpstrCustomFilter = 字符 (0)）对 NULL 指针的要求。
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

#[cfg(test)]
mod tests_fn_chr {
    use super::*;

    #[test]
    fn chr_zero_returns_null_text_ptr_and_reads_as_empty() {
        let mut arg_val = MDataValue::zeroed();
        arg_val.byte_val = 0;
        let args = [MDataInf {
            value: arg_val,
            dt_data_type: SDT_BYTE,
        }];
        let mut ret = MDataInf::zeroed();
        fn_chr_impl(&mut ret, &args);
        let dt = ret.dt_data_type;
        assert_eq!(dt, SDT_TEXT);
        unsafe {
            assert!(ret.value.text_ptr.is_null());
            assert_eq!(value::read_text(&ret), "");
        }

        let mut arg_val_a = MDataValue::zeroed();
        arg_val_a.byte_val = b'A';
        let args_a = [MDataInf {
            value: arg_val_a,
            dt_data_type: SDT_BYTE,
        }];
        let mut ret_a = MDataInf::zeroed();
        fn_chr_impl(&mut ret_a, &args_a);
        let dt_a = ret_a.dt_data_type;
        assert_eq!(dt_a, SDT_TEXT);
        unsafe {
            assert!(!ret_a.value.text_ptr.is_null());
            assert_eq!(value::read_text(&ret_a), "A");
            edk::host::free(ret_a.value.text_ptr as *mut core::ffi::c_void);
        }
    }
}

mod fn_asc_m {
    use super::*;
    use core::ffi::CStr;
    use crate::runtime::value;
    edk::edk_raw_cmd! {
        name: "取代码",
        eg: "asc",
        explain: "返回文本中指定位置处字符的代码。如果指定位置超出文本长度，返回0",
        category: 9,
        state: OS_WL,
        ret: SDT_INT,
        symbol: "krnln_fnAsc",
        args: [
            edk::edk_arg!("欲取字符代码的文本", SDT_TEXT),
            edk::edk_arg!("欲取其代码的字符位置", SDT_INT, ArgState::OPTIONAL, "1为首位置，2为第2个位置，如此类推。如果本参数被省略，默认为首位置"),
        ],
        fn: implement,
    }

    #[inline]
    pub fn asc_bytes(bytes: &[u8], pos: Option<i32>) -> i32 {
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

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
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

    #[cfg(test)]
    mod tests_fn_asc {
        use super::*;

        #[test]
        fn asc_handles_omitted_bounds_and_raw_high_bytes() {
            assert_eq!(asc_bytes(b"A", None), 65);
            assert_eq!(asc_bytes("中文AB".as_bytes(), Some(1)), -28);
            assert_eq!(asc_bytes("中文AB".as_bytes(), Some(7)), 65);
            assert_eq!(asc_bytes(b"abc", Some(9)), 0);
            assert_eq!(asc_bytes(b"abc", Some(0)), 0);
            assert_eq!(asc_bytes(b"abc", Some(-3)), 0);
            assert_eq!(asc_bytes(&[200u8], Some(1)), -56);
        }
    }
}
pub use fn_asc_m::CMD as FN_ASC;

pub(crate) mod fn_in_str_m {
    use super::*;
    use crate::runtime::value;
    edk::edk_raw_cmd! {
        name: "寻找文本",
        eg: "InStr",
        explain: "返回一个整数值，指定一文本在另一文本中最先出现的位置，位置值从 1 开始。如果未找到，返回-1",
        category: 9,
        state: OS_WL,
        ret: SDT_INT,
        symbol: "krnln_fnInStr",
        args: [
            edk::edk_arg!("被搜寻的文本", SDT_TEXT),
            edk::edk_arg!("欲寻找的文本", SDT_TEXT),
            edk::edk_arg!("起始搜寻位置", SDT_INT, ArgState::OPTIONAL, "位置值从 1 开始。如果本参数被省略，默认为 1 "),
            edk::edk_arg!("是否不区分大小写", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE, "为真不区分大小写，为假区分"),
        ],
        fn: implement,
    }

    #[inline]
    pub(crate) fn ascii_eq_ignore_case(a: &[u8], b: &[u8]) -> bool {
        a.len() == b.len()
            && a.iter()
                .zip(b.iter())
                .all(|(&x, &y)| x.to_ascii_lowercase() == y.to_ascii_lowercase())
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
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

    #[cfg(test)]
    mod tests_fn_in_str {
        use super::*;
        use super::super::FN_IN_STR_REV;
        use std::ffi::CString;

        #[test]
        fn text_search_preserves_byte_positions_and_last_candidate() {
            for (text, needle, start, ignore_case, forward, reverse) in [
                ("zAA", "AA", None, false, 2, 2),
                ("AAAA", "AA", Some(2), false, 2, 2),
                ("中A中", "中", Some(2), false, 5, 1),
                ("中A中", "中", Some(5), false, 5, 5),
                ("aAa", "AA", None, false, -1, -1),
                ("aAa", "AA", None, true, 1, 2),
                ("abc", "", None, false, -1, -1),
                ("abc", "a", Some(0), false, 1, -1),
                ("abc", "c", Some(i32::MAX), false, -1, 3),
            ] {
                let text = CString::new(text).unwrap();
                let needle = CString::new(needle).unwrap();
                let mut args = [MDataInf::zeroed(); 4];
                args[0].dt_data_type = SDT_TEXT;
                args[0].value.text_ptr = text.as_ptr().cast_mut();
                args[1].dt_data_type = SDT_TEXT;
                args[1].value.text_ptr = needle.as_ptr().cast_mut();
                if let Some(pos) = start {
                    args[2].dt_data_type = SDT_INT;
                    args[2].value.int_val = pos;
                }
                args[3].dt_data_type = SDT_BOOL;
                args[3].value.bool_val = i32::from(ignore_case);
                for (cmd, expected) in [(&CMD, forward), (&FN_IN_STR_REV, reverse)] {
                    let mut ret = MDataInf::zeroed();
                    unsafe { (cmd.func)(&mut ret, 4, args.as_mut_ptr()) };
                    assert_eq!(unsafe { ret.value.int_val }, expected);
                }
            }
        }
    }
}
pub use fn_in_str_m::CMD as FN_IN_STR;

mod fn_in_str_rev_m {
    use super::*;
    use crate::runtime::value;
    edk::edk_raw_cmd! {
        name: "倒找文本",
        eg: "InStrRev",
        explain: "返回一个整数值，指定一文本在另一文本中最后出现的位置，位置值从 1 开始。如果未找到，返回-1",
        category: 9,
        state: OS_WL,
        ret: SDT_INT,
        symbol: "krnln_fnInStrRev",
        args: [
            edk::edk_arg!("被搜寻的文本", SDT_TEXT),
            edk::edk_arg!("欲寻找的文本", SDT_TEXT),
            edk::edk_arg!("起始搜寻位置", SDT_INT, ArgState::OPTIONAL, "位置值从 1 开始。如果本参数被省略，默认为从被搜寻文本的尾部开始"),
            edk::edk_arg!("是否不区分大小写", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE, "为真不区分大小写，为假区分"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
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
            if crate::commands::ert_text::fn_in_str_m::ascii_eq_ignore_case(&text[i..i + sub.len()], sub) {
                value::write_int(ret, (i + 1) as i32);
                return;
            }
        }
        value::write_int(ret, -1);
    }
}
pub use fn_in_str_rev_m::CMD as FN_IN_STR_REV;

#[edk::edk_cmd(
    name = "到大写", eg = "UCase", category = 9, state = OS_WL, symbol = "krnln_fnUCase", const_name = FN_U_CASE,
    explain = "将文本中的小写英文字母变换为大写，返回变换后的结果文本"
)]
pub fn fn_u_case(
    #[arg(name = "欲变换的文本")] arg1: &str,
) -> HostText {
    HostText::build(arg1.len(), |out| {
        out.push(arg1.as_bytes()).make_ascii_uppercase();
    })
}

#[edk::edk_cmd(
    name = "到小写", eg = "LCase", category = 9, state = OS_WL, symbol = "krnln_fnLCase", const_name = FN_L_CASE,
    explain = "将文本中的大写英文字母变换为小写，返回变换后的结果文本"
)]
pub fn fn_l_case(
    #[arg(name = "欲变换的文本")] arg1: &str,
) -> HostText {
    HostText::build(arg1.len(), |out| {
        out.push(arg1.as_bytes()).make_ascii_lowercase();
    })
}

#[edk::edk_cmd(
    name = "到全角", eg = "QJCase", category = 9, state = OS_WL, symbol = "krnln_fnQJCase", const_name = FN_QJ_CASE,
    explain = "将文本中的半角字母、空格或数字变换为全角，返回变换后的结果文本"
)]
pub fn fn_qj_case(
    #[arg(name = "欲变换的文本")] arg1: &str,
) -> String {
    crate::runtime::value::to_fullwidth(arg1)
}

#[edk::edk_cmd(
    name = "到半角", eg = "BJCase", category = 9, state = OS_WL, symbol = "krnln_fnBJCase", const_name = FN_BJ_CASE,
    explain = "将文本中的全角字母、空格或数字变换为半角，返回变换后的结果文本"
)]
pub fn fn_bj_case(
    #[arg(name = "欲变换的文本")] arg1: &str,
) -> String {
    crate::runtime::value::to_halfwidth(arg1)
}

mod fn_str_m {
    use super::*;
    use core::slice;
    use crate::runtime::{datetime, value};
    edk::edk_raw_cmd! {
        name: "到文本",
        eg: "str",
        explain: "返回一个文本，代表指定数值、逻辑值或日期时间被转换后的结果。如果为文本数据，将被直接返回",
        category: 9,
        state: OS_WL,
        ret: SDT_TEXT,
        symbol: "krnln_fnStr",
        args: [
            edk::edk_arg!("待转换的数据", SDT_ALL, ArgState::RECEIVE_ALL_TYPE, "参数值只能为数值、逻辑值、字节集、日期时间或数值型数组"),
        ],
        fn: implement,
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

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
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
}
pub use fn_str_m::CMD as FN_STR;

#[edk::edk_cmd(
    name = "删首空", eg = "LTrim", category = 9, state = OS_WL, symbol = "krnln_fnLTrim", const_name = FN_L_TRIM,
    explain = "返回一个文本，其中包含被删除了首部全角或半角空格的指定文本"
)]
pub fn fn_l_trim(
    #[arg(name = "欲删除空格的文本")] arg1: &str,
) -> String {
    arg1.trim_start_matches(|c| c == ' ' || c == '\u{3000}')
        .to_string()
}

#[edk::edk_cmd(
    name = "删尾空", eg = "RTrim", category = 9, state = OS_WL, symbol = "krnln_fnRTrim", const_name = FN_R_TRIM,
    explain = "返回一个文本，其中包含被删除了尾部全角或半角空格的指定文本"
)]
pub fn fn_r_trim(
    #[arg(name = "欲删除空格的文本")] arg1: &str,
) -> String {
    arg1.trim_end_matches(|c| c == ' ' || c == '\u{3000}')
        .to_string()
}

#[edk::edk_cmd(
    name = "删首尾空", eg = "trim", category = 9, state = OS_WL, symbol = "krnln_fnTrim", const_name = FN_TRIM,
    explain = "返回一个文本，其中包含被删除了首部及尾部全角或半角空格的指定文本"
)]
pub fn fn_trim(
    #[arg(name = "欲删除空格的文本")] arg1: &str,
) -> String {
    arg1.trim_matches(|c| c == ' ' || c == '\u{3000}')
        .to_string()
}

#[edk::edk_cmd(
    name = "删全部空", eg = "TrimAll", category = 9, state = OS_WL, symbol = "krnln_fnTrimAll", const_name = FN_TRIM_ALL,
    explain = "返回一个文本，其中包含被删除了所有全角或半角空格的指定文本"
)]
pub fn fn_trim_all(
    #[arg(name = "欲删除空格的文本")] arg1: &str,
) -> HostText {
    HostText::build(arg1.len(), |out| {
        for part in arg1.split([' ', '　']) {
            out.push(part.as_bytes());
        }
    })
}

#[edk::edk_cmd(
    name = "文本替换", eg = "ReplaceText", category = 9, state = OS_WL, symbol = "krnln_fnReplaceText", const_name = FN_REPLACE_TEXT,
    explain = "将指定文本的某一部分用其它的文本替换"
)]
pub fn fn_replace_text(
    #[arg(name = "欲被替换的文本")] arg1: &str,
    #[arg(name = "起始替换位置", explain = "替换的起始位置，1为首位置，2为第2个位置，如此类推")] arg2: i32,
    #[arg(name = "替换长度")] arg3: i32,
    #[arg(name = "用作替换的文本", explain = "如果本参数被省略，则删除文本中的指定部分")] arg4: Option<&str>,
) -> String {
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

mod fn_rp_sub_text_m {
    use super::*;
    use crate::runtime::value;
    use crate::runtime::command_buffer::HostText;
    edk::edk_raw_cmd! {
        name: "子文本替换",
        eg: "RpSubText",
        explain: "返回一个文本，该文本中指定的子文本已被替换成另一子文本，并且替换发生的次数也是被指定的",
        category: 9,
        state: OS_WL,
        ret: SDT_TEXT,
        symbol: "krnln_fnRpSubText",
        args: [
            edk::edk_arg!("欲被替换的文本", SDT_TEXT),
            edk::edk_arg!("欲被替换的子文本", SDT_TEXT),
            edk::edk_arg!("用作替换的子文本", SDT_TEXT, ArgState::OPTIONAL, "如果本参数被省略，默认为空文本"),
            edk::edk_arg!("进行替换的起始位置", SDT_INT, ArgState::OPTIONAL, "参数值指定被替换子文本的起始搜索位置。如果省略，默认从 1 开始"),
            edk::edk_arg!("替换进行的次数", SDT_INT, ArgState::OPTIONAL, "参数值指定对子文本进行替换的次数。如果省略，默认进行所有可能的替换"),
            edk::edk_arg!("是否区分大小写", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE, "为真区分大小写，为假不区分", 1),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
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
            let matched = crate::commands::ert_text::fn_in_str_m::ascii_eq_ignore_case(&src[pos..pos + find.len()], find);
            if matched {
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
}
pub use fn_rp_sub_text_m::CMD as FN_RP_SUB_TEXT;

#[edk::edk_cmd(
    name = "取空白文本", eg = "space", category = 9, state = OS_WL, symbol = "krnln_fnSpace", const_name = FN_SPACE,
    explain = "返回具有指定数目半角空格的文本"
)]
pub fn fn_space(
    #[arg(name = "重复次数")] arg1: i32,
) -> HostText {
    let len = arg1.max(0) as usize;
    HostText::filled(len, b' ')
}

#[edk::edk_cmd(
    name = "取重复文本", eg = "string", category = 9, state = OS_WL, symbol = "krnln_fnString", const_name = FN_STRING,
    explain = "返回一个文本，其中包含指定次数的文本重复结果"
)]
pub fn fn_string(
    #[arg(name = "重复次数")] arg1: i32,
    #[arg(name = "待重复文本", explain = "该文本将用于建立返回的文本。如果为空，将返回一个空文本")] arg2: &str,
) -> HostText {
    HostText::repeat(arg2.as_bytes(), arg1)
}

mod fn_str_comp_m {
    use super::*;
    use core::cmp::Ordering;
    use crate::runtime::value;
    edk::edk_raw_cmd! {
        name: "文本比较",
        eg: "StrComp",
        explain: "按无符号字节顺序比较两个文本，遇到首个不同字节或文本结束符即停止。小于、等于、大于时分别返回 -1、0、1。不区分大小写时只忽略英文字母 A 到 Z 的大小写。",
        category: 9,
        state: OS_WL,
        ret: SDT_INT,
        symbol: "krnln_fnStrComp",
        args: [
            edk::edk_arg!("待比较文本一", SDT_TEXT),
            edk::edk_arg!("待比较文本二", SDT_TEXT),
            edk::edk_arg!("是否区分大小写", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE, "为真区分大小写，为假不区分", 1),
        ],
        fn: implement,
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

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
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
            return avx2::compare::<FOLD>(a, b);
        }
        scalar::<FOLD>(a, b)
    }

    unsafe fn scalar<const FOLD: bool>(mut a: *const u8, mut b: *const u8) -> Ordering {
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
    mod avx2 {
        use super::{byte, Ordering};
        #[cfg(target_arch = "x86")]
        use core::arch::x86::*;
        #[cfg(target_arch = "x86_64")]
        use core::arch::x86_64::*;

        // The ABI has no allocation length. As in fn_len, keep native reads within a
        // single mapped page and never make a Rust slice extending beyond the NUL.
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

    #[cfg(test)]
    mod tests_fn_str_comp {
        use super::*;
        use std::ffi::CStr;

        fn compare(a: &[u8], b: &[u8], sensitive: Option<bool>) -> i32 {
            let mut args = [MDataInf::zeroed(); 3];
            for (slot, s) in args.iter_mut().zip([a, b]) {
                slot.dt_data_type = SDT_TEXT;
                slot.value.text_ptr = s.as_ptr().cast_mut().cast();
            }
            if let Some(flag) = sensitive {
                args[2].dt_data_type = SDT_BOOL;
                args[2].value.bool_val = i32::from(flag);
            }
            let mut result = MDataInf::zeroed();
            implement(&mut result, &args);
            unsafe { result.value.int_val }
        }

        fn reference(s: &[u8], sensitive: bool) -> Vec<u8> {
            let text = CStr::from_bytes_until_nul(s).unwrap().to_bytes();
            if sensitive {
                text.to_vec()
            } else {
                text.to_ascii_lowercase()
            }
        }

        #[test]
        fn prefix_order_case_and_raw_bytes() {
            assert_eq!(compare(b"A\0", b"a\0", None), -1);
            assert_eq!(compare(b"A\0", b"a\0", Some(false)), 0);
            assert_eq!(compare(b"[\0", b"Z\0", Some(false)), -1);
            assert_eq!(compare(b"ab\0\xff", b"abc\0", None), -1);
            assert_eq!(compare(b"z\xff\0", b"a\0", None), 1);
            assert_eq!(compare(b"a\0", b"z\xff\0", None), -1);
            assert_eq!(compare(b"\xff\0", b"\0", None), 1);
            assert_eq!(compare(b"\x80\0", b"\x7f\0", Some(false)), 1);
            let mut args = [MDataInf::zeroed(); 2];
            args[0].dt_data_type = SDT_TEXT; // null text
            args[1].dt_data_type = SDT_INT;
            args[1].value.int_val = 7;
            let mut result = MDataInf::zeroed();
            implement(&mut result, &args);
            assert_eq!(unsafe { result.value.int_val }, 0);
        }

        #[test]
        fn matches_byte_reference_across_blocks_and_pages() {
            let mut a = vec![0xff; 12544];
            let mut b = vec![0xff; 12544];
            for i in 0..64 {
                let x = 4096 - (a.as_ptr().addr() & 4095) + 4096 - i;
                let y = 4096 - (b.as_ptr().addr() & 4095) + 4096 - (i * 23 % 64);
                for n in [0, 1, 15, 16, 31, 32, 33, 63, 64, 95, 128, 4097] {
                    a[x..x + n].fill(b'A');
                    b[y..y + n].fill(if i % 2 == 0 { b'A' } else { b'a' });
                    for (left, right) in [
                        (&b"Z\0"[..], &b"z\0"[..]),
                        (b"\0!", b"X\0"),
                        (b"X\0\x80", b"X\0Y"),
                        (b"z\xed\xa0\x80\0", b"a\0"),
                        (b"a\0", b"z\xc0\x80\0"),
                        (b"a\x80\0", b"z\xff\0"),
                        ("中😀A\0".as_bytes(), "中😀a\0".as_bytes()),
                        ("é\0".as_bytes(), "É\0".as_bytes()),
                    ] {
                        a[x + n..x + n + left.len()].copy_from_slice(left);
                        b[y + n..y + n + right.len()].copy_from_slice(right);
                        for sensitive in [true, false] {
                            let expected =
                                reference(&a[x..], sensitive).cmp(&reference(&b[y..], sensitive));
                            assert_eq!(compare(&a[x..], &b[y..], Some(sensitive)), expected as i32);
                            let portable = unsafe {
                                if sensitive {
                                    scalar::<false>(a[x..].as_ptr(), b[y..].as_ptr())
                                } else {
                                    scalar::<true>(a[x..].as_ptr(), b[y..].as_ptr())
                                }
                            };
                            assert_eq!(portable, expected);
                        }
                    }
                }
            }
        }
    }
}
pub use fn_str_comp_m::CMD as FN_STR_COMP;

mod fn_split_m {
    use super::*;
    use crate::runtime::{core_app, value};
    use smallvec::SmallVec;
    type Parts<'a> = SmallVec<[&'a str; 128]>;

    edk::edk_raw_cmd! {
        name: "分割文本",
        eg: "split",
        explain: "将指定文本进行分割，返回分割后的一维文本数组",
        category: 9,
        symbol: "krnln_fnSplit",
        state: CommandState(OS_WL.raw() | CommandState::RETURN_ARRAY.raw()),
        ret: SDT_TEXT,
        args: [
            edk::edk_arg!("待分割文本", SDT_TEXT, ArgState::NONE, "如果参数值是一个长度为零的文本，则返回一个空数组，即没有任何成员的数组"),
            edk::edk_arg!("用作分割的文本", SDT_TEXT, ArgState::DEFAULT_VALUE_EMPTY, "参数值用于标识子文本边界。如果被省略，则默认使用半角逗号字符作为分隔符。如果是一个长度为零的文本，则返回的数组仅包含一个成员，即完整的“待分割文本”"),
            edk::edk_arg!("要返回的子文本数目", SDT_INT, ArgState::DEFAULT_VALUE_EMPTY, "如果被省略，则默认返回所有的子文本"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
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

    fn split_byte<'a>(input: &'a str, sep: u8, limit: usize, parts: &mut Parts<'a>) {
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

    #[cfg(test)]
    mod tests_fn_split {
        use super::*;

        #[test]
        fn byte_split_matches_text_semantics_across_blocks_and_spills() {
            for sep in [',', '|', '\u{7f}'] {
                for offset in 0..32 {
                    let input = format!(
                        "{}{sep}{}",
                        "x".repeat(offset),
                        format!("中{sep}{sep}A😀{sep}").repeat(70)
                    );
                    for limit in [1, 2, 31, 32, 127, 128, 129, usize::MAX] {
                        let mut parts = Parts::new();
                        split_byte(&input, sep as u8, limit, &mut parts);
                        assert!(parts
                            .iter()
                            .copied()
                            .eq(input.split_terminator(sep).take(limit)));
                    }
                }
            }
        }
    }
}
pub use fn_split_m::CMD as FN_SPLIT;

#[edk::edk_cmd(
    name = "文本到UTF8", eg = "StrToUTF8", category = 9, state = OS_WL, symbol = "krnln_fnStrToUTF8", const_name = FN_STR_TO_UTF8,
    explain = "将所指定文本转换到UTF8格式后返回,注意所返回UTF8文本数据包括结束零字符."
)]
pub fn fn_str_to_utf8(
    #[arg(name = "待转换的文本", explain = "提供待转换到UTF8格式的文本")] arg1: &str,
) -> &[u8] {
    arg1.as_bytes()
}

#[edk::edk_cmd(
    name = "UTF8到文本", eg = "UTF8ToStr", category = 9, state = OS_WL, symbol = "krnln_fnUTF8ToStr", const_name = FN_UTF8_TO_STR,
    explain = "将所指定UTF8文本数据转换到通常文本后返回"
)]
pub fn fn_utf8_to_str(
    #[arg(name = "待转换的UTF8文本数据", explain = "提供待转换到通常文本的UTF8文本数据")] arg1: &[u8],
) -> HostText {
    let len = memx::memchr(arg1, 0).unwrap_or(arg1.len());
    HostText::copy(String::from_utf8_lossy(&arg1[..len]).as_bytes())
}

#[edk::edk_cmd(
    name = "文本到UTF16", eg = "StrToUTF16", category = 9, state = OS_WL, symbol = "krnln_fnStrToUTF16", const_name = FN_STR_TO_UTF16,
    explain = "将所指定文本转换到UTF16格式后返回,注意所返回UTF16文本数据包括结束零字符."
)]
pub fn fn_str_to_utf16(
    #[arg(name = "待转换的文本", explain = "提供待转换到UTF16格式的文本")] arg1: &str,
) -> edk::Bytes {
    let mut out = Vec::with_capacity((arg1.len() + 1) * 2);
    for unit in arg1.encode_utf16() {
        out.extend_from_slice(&unit.to_le_bytes());
    }
    out.extend_from_slice(&[0, 0]);
    edk::Bytes(out)
}

#[edk::edk_cmd(
    name = "UTF16到文本", eg = "UTF16ToStr", category = 9, state = OS_WL, symbol = "krnln_fnUTF16ToStr", const_name = FN_UTF16_TO_STR,
    explain = "将所指定UTF16文本数据转换到通常文本后返回"
)]
pub fn fn_utf16_to_str(
    #[arg(name = "待转换的UTF16文本数据", explain = "提供待转换到通常文本的UTF16文本数据")] arg1: &[u8],
) -> String {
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

#[edk::edk_cmd(
    name = "取码点", eg = "codePointAt", category = 9, state = OS_WL, symbol = "krnln_fnCodePointAt", const_name = FN_CODE_POINT_AT,
    explain = "按 Unicode 字符位置返回文本中指定位置处字符的 Unicode 码点（正整数型，范围 0..0x10FFFF）。位置从 1 开始；超出字符数或小于 1 返回 0。"
)]
pub fn fn_code_point_at(
    #[arg(name = "欲取码点的文本")] arg1: &str,
    #[arg(name = "欲取其码点的字符位置", explain = "按 Unicode 字符计数，1 为首字符，2 为第 2 个字符，省略默认为 1")] arg2: Option<i32>,
) -> u32 {
    let pos = arg2.unwrap_or(1);
    if pos < 1 {
        return 0;
    }
    arg1.chars().nth((pos - 1) as usize).map(|ch| ch as u32).unwrap_or(0)
}

#[edk::edk_cmd(
    name = "码点字符", eg = "fromCodePoint", category = 9, state = OS_WL, symbol = "krnln_fnFromCodePoint", const_name = FN_FROM_CODE_POINT,
    explain = "将指定的 Unicode 码点（正整数型，0x1..0x10FFFF，不含 UTF-16 代理区）编码为对应的 UTF-8 文本返回；码点为 0 或非法时返回空文本。"
)]
pub fn fn_from_code_point(
    #[arg(name = "Unicode码点", explain = "欲转换的 Unicode 标量码点，如 0x4E2D 对应“中”，0x1F600 对应“😀”")] arg1: u32,
) -> HostText {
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

#[edk::edk_cmd(
    name = "取字符数", eg = "charLen", category = 9, state = OS_WL, symbol = "krnln_fnCharLen", const_name = FN_CHAR_LEN,
    explain = "返回文本中 Unicode 字符（码点）的数量，与按字节计数的“取文本长度”区分。例如“中A😀”返回 3。"
)]
pub fn fn_char_len(
    #[arg(name = "文本数据")] arg1: &str,
) -> i32 {
    arg1.chars().count().min(i32::MAX as usize) as i32
}

#[edk::edk_cmd(
    name = "取字符中间", eg = "charMid", category = 9, state = OS_WL, symbol = "krnln_fnCharMid", const_name = FN_CHAR_MID,
    explain = "按 Unicode 字符位置与数量从文本中间截取子文本，不会切碎多字节 UTF-8 字符。"
)]
pub fn fn_char_mid(
    #[arg(name = "欲取其部分的文本")] arg1: &str,
    #[arg(name = "起始字符位置", explain = "按 Unicode 字符计数，1 为首字符")] arg2: i32,
    #[arg(name = "欲取出字符的数目")] arg3: i32,
) -> HostText {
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

#[cfg(test)]
mod tests_unicode_codepoint {
    use super::*;

    #[test]
    fn codepoint_and_char_helpers_roundtrip_unicode() {
        let s = "中A😀!";
        assert_eq!(fn_char_len(s), 4);
        assert_eq!(fn_code_point_at(s, None), 0x4E2D);
        assert_eq!(fn_code_point_at(s, Some(1)), 0x4E2D);
        assert_eq!(fn_code_point_at(s, Some(2)), 0x41);
        assert_eq!(fn_code_point_at(s, Some(3)), 0x1F600);
        assert_eq!(fn_code_point_at(s, Some(4)), 0x21);
        assert_eq!(fn_code_point_at(s, Some(0)), 0);
        assert_eq!(fn_code_point_at(s, Some(5)), 0);

        unsafe extern "system" fn mock_notify(
            msg: edk::abi::NotifySys,
            param1: edk::abi::NotifyParam,
            _param2: edk::abi::NotifyParam,
        ) -> edk::abi::NotifyRet {
            match msg {
                edk::abi::NotifySys::NRS_MALLOC => {
                    let size = param1.max(1);
                    let layout = std::alloc::Layout::from_size_align(size + 16, 8).unwrap();
                    let raw = unsafe { std::alloc::alloc_zeroed(layout) };
                    if raw.is_null() {
                        return 0;
                    }
                    unsafe {
                        *(raw as *mut usize) = size;
                        raw.add(16) as usize
                    }
                }
                edk::abi::NotifySys::NRS_MFREE => {
                    if param1 != 0 {
                        let raw = unsafe { (param1 as *mut u8).sub(16) };
                        let size = unsafe { *(raw as *mut usize) };
                        let layout = std::alloc::Layout::from_size_align(size + 16, 8).unwrap();
                        unsafe { std::alloc::dealloc(raw, layout) };
                    }
                    0
                }
                _ => 0,
            }
        }
        let _guard = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
        let prev = edk::host::get_notify_sys();
        edk::host::set_notify_sys(Some(mock_notify));
        let read_host = |t: HostText| -> String {
            let mut ret = MDataInf::zeroed();
            ret.dt_data_type = SDT_TEXT;
            unsafe {
                edk::IntoRet::into_ret(t, &mut ret);
                let out = value::read_text(&ret).to_owned();
                if !ret.value.text_ptr.is_null() {
                    edk::host::free(ret.value.text_ptr as *mut core::ffi::c_void);
                }
                out
            }
        };
        assert_eq!(read_host(fn_from_code_point(0x4E2D)), "中");
        assert_eq!(read_host(fn_from_code_point(0x1F600)), "😀");
        assert_eq!(read_host(fn_from_code_point(0)), "");
        assert_eq!(read_host(fn_from_code_point(0xD800)), "");
        assert_eq!(read_host(fn_from_code_point(0x11_0000)), "");
        assert_eq!(read_host(fn_char_mid(s, 2, 2)), "A😀");
        assert_eq!(read_host(fn_char_mid(s, 3, 10)), "😀!");
        assert_eq!(read_host(fn_char_mid(s, 0, 2)), "");
        assert_eq!(read_host(fn_char_mid(s, 5, 1)), "");
        edk::host::set_notify_sys(prev);
    }
}
