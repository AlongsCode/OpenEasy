use core::{ptr, slice};
use core::ffi::{CStr, c_char};
use crate::runtime::value;
use crate::runtime::command_buffer::{HostBinary, find_bytes};
use edk::abi::*;
use super::OS_WL;

#[edk::edk_cmd(
    name = "取字节集长度", eg = "BinLen", category = 10, state = OS_WL, symbol = "krnln_fnBinLen", const_name = FN_BIN_LEN,
    explain = "取字节集型数据的长度"
)]
pub fn fn_bin_len(
    #[arg(name = "字节集数据", explain = "参数值指定欲检查其长度的字节集数据")] arg1: &[u8],
) -> i32 {
    arg1.len() as i32
}

mod fn_cnv_to_bin_m {
    use super::*;
    use core::slice;
    use crate::runtime::value;
    edk::edk_raw_cmd! {
        name: "到字节集",
        eg: "ToBin",
        explain: "将指定数据转换为字节集后返回转换结果",
        category: 10,
        state: OS_WL,
        ret: SDT_BIN,
        symbol: "krnln_fnCnvToBin",
        args: [
            edk::edk_arg!("欲转换为字节集的数据", SDT_ALL, ArgState::RECEIVE_ALL_TYPE, "参数值只能为基本数据类型数据或数值型数组"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(arg) = args.first() else {
            value::write_bytes(ret, &[]);
            return;
        };
        let slot = value::copy_slot(arg);
        let is_ary = value::is_array_dt(slot.dt_data_type);
        let base = value::base_data_type(slot.dt_data_type);

        if is_ary {
            if value::is_numeric_type(base) {
                let ary_ptr = value::read_array_data_ptr(&slot);
                unsafe {
                    if let Some(hdr) = value::parse_array_header(ary_ptr) {
                        let elem_sz = value::sys_primitive_byte_size(base);
                        let total_bytes = hdr.total_elems.saturating_mul(elem_sz);
                        let raw = slice::from_raw_parts(hdr.data_ptr, total_bytes);
                        value::write_bytes(ret, raw);
                        return;
                    }
                }
            }
            value::write_bytes(ret, &[]);
            return;
        }

        unsafe {
            match base {
                SDT_BYTE => value::write_bytes(ret, &[slot.value.byte_val]),
                SDT_SHORT => value::write_bytes(ret, &slot.value.short_val.to_ne_bytes()),
                SDT_UINT16 => value::write_bytes(ret, &slot.value.uint16_val.to_ne_bytes()),
                SDT_INT => value::write_bytes(ret, &slot.value.int_val.to_ne_bytes()),
                SDT_UINT32 => value::write_bytes(ret, &slot.value.uint_val.to_ne_bytes()),
                SDT_INT64 => value::write_bytes(ret, &slot.value.int64_val.to_ne_bytes()),
                SDT_UINT64 => value::write_bytes(ret, &slot.value.uint64_val.to_ne_bytes()),
                SDT_INT_PTR => value::write_bytes(ret, &slot.value.intptr_val.to_ne_bytes()),
                SDT_PTR => value::write_bytes(ret, &slot.value.uintptr_val.to_ne_bytes()),
                SDT_FLOAT => value::write_bytes(ret, &slot.value.float_val.to_ne_bytes()),
                SDT_DOUBLE | SDT_DATE_TIME => {
                    value::write_bytes(ret, &slot.value.double_val.to_ne_bytes())
                }
                SDT_BOOL => {
                    let normalized: i32 = if slot.value.bool_val != 0 { 1 } else { 0 };
                    value::write_bytes(ret, &normalized.to_ne_bytes());
                }
                SDT_SUB_PTR => value::write_bytes(ret, &slot.value.sub_code_adr.to_ne_bytes()),
                SDT_TEXT => value::write_bytes(ret, value::read_text(&slot).as_bytes()),
                SDT_BIN => value::write_bytes(ret, value::read_bytes(&slot)),
                _ => value::write_bytes(ret, &[]),
            }
        }
    }

    #[cfg(test)]
    mod tests_fn_cnv_to_bin {
        use super::*;
        use core::ffi::c_void;
        use std::alloc::{alloc_zeroed, dealloc, Layout};
        use std::collections::HashMap;
        use std::sync::{Mutex, OnceLock};

        fn map() -> &'static Mutex<HashMap<usize, Layout>> {
            static M: OnceLock<Mutex<HashMap<usize, Layout>>> = OnceLock::new();
            M.get_or_init(|| Mutex::new(HashMap::new()))
        }

        unsafe extern "system" fn mock_notify(
            msg: NotifySys,
            p1: NotifyParam,
            _p2: NotifyParam,
        ) -> NotifyRet {
            match msg {
                NotifySys::NRS_MALLOC => {
                    let layout = Layout::from_size_align(p1.max(1), 8).unwrap();
                    let p = alloc_zeroed(layout);
                    map().lock().unwrap().insert(p as usize, layout);
                    p as usize
                }
                NotifySys::NRS_MFREE => {
                    if let Some(layout) = map().lock().unwrap().remove(&p1) {
                        dealloc(p1 as *mut u8, layout);
                    }
                    0
                }
                _ => 0,
            }
        }

        #[test]
        fn bool_to_bin_normalizes_nonzero_truth_values() {
            let _lock = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
            let prev = edk::host::get_notify_sys();
            edk::host::set_notify_sys(Some(mock_notify));

            for (raw_bool, expected) in [(-1i32, [1u8, 0, 0, 0]), (1, [1, 0, 0, 0]), (0, [0, 0, 0, 0])] {
                let mut arg = MDataInf::zeroed();
                arg.dt_data_type = SDT_BOOL;
                arg.value.bool_val = raw_bool;
                let mut ret = MDataInf::zeroed();
                implement(&mut ret, &[arg]);
                let got = unsafe { edk::marshal::bin_to_slice(ret.value.bin_ptr) };
                assert_eq!(got, expected);
                edk::host::free(unsafe { ret.value.bin_ptr } as *mut c_void);
            }

            edk::host::set_notify_sys(prev);
        }
    }
}
pub use fn_cnv_to_bin_m::CMD as FN_CNV_TO_BIN;

mod fn_get_bin_data_m {
    use super::*;
    use core::ptr;
    use crate::runtime::value;
    edk::edk_raw_cmd! {
        name: "取字节集数据",
        eg: "GetBinElement",
        explain: "取出字节集中指定位置指定数据类型的数据",
        category: 10,
        state: OS_WL,
        ret: SDT_ALL,
        symbol: "krnln_fnGetBinData",
        args: [
            edk::edk_arg!("欲取出其中数据的字节集", SDT_BIN),
            edk::edk_arg!("欲取出数据的类型", SDT_INT, ArgState::NONE, "参数值可以为以下常量： 1、#字节型； 2、#短整数型； 3、#整数型； 4、#长整数型； 5、#小数型； 6、#双精度小数型； 7、#逻辑型； 8、#日期时间型； 9、#子程序指针型； 10、#文本型。转换后的数据将自动进行有效性校验及转换处理"),
            edk::edk_arg!("起始索引位置", SDT_INT, ArgState(ArgState::OPTIONAL.raw() | ArgState::RECEIVE_VAR_OR_OTHER.raw()), "指定从字节集的什么地方开始取数据，索引值从1开始。如果被省略，默认为数值1。如果为本参数提供一个整数型变量，则命令执行后将自动修改该变量内容，将其索引值移动到下一个读入位置。如果移动后到达字节集的末尾，将修改该变量的内容为-1"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        if ret.is_null() || args.len() < 2 {
            return;
        }
        let span = value::arg_bytes(args, 0);
        let ntype = value::arg_i32(args, 1, 0);

        let dt = match ntype {
            1 => SDT_BYTE,
            2 => SDT_SHORT,
            3 => SDT_INT,
            4 => SDT_INT64,
            5 => SDT_FLOAT,
            6 => SDT_DOUBLE,
            7 => SDT_BOOL,
            8 => SDT_DATE_TIME,
            9 => SDT_SUB_PTR,
            10 => SDT_TEXT,
            _ => {
                value::write_null(ret);
                edk::host::report_error("“欲取出数据的类型”参数值无效");
                return;
            }
        };

        let mut offset: i32 = 0;
        let mut byref_ptr: *mut i32 = ptr::null_mut();
        if let Some(pos_slot) = value::arg_at(args, 2) {
            if pos_slot.dt_data_type != SDT_NULL {
                let is_byref = (pos_slot.dt_data_type & DT_IS_VAR) != 0;
                let pos = unsafe {
                    if is_byref && !pos_slot.value.p_int.is_null() {
                        byref_ptr = pos_slot.value.p_int;
                        *pos_slot.value.p_int
                    } else {
                        pos_slot.value.int_val
                    }
                };
                offset = pos.saturating_sub(1);
            }
        }

        let total = span.len().min(i32::MAX as usize) as i32;
        let slice_rem: &[u8] = if offset >= 0 && offset < total {
            &span[offset as usize..]
        } else {
            &[]
        };

        let consumed: i32;
        if dt == SDT_TEXT {
            if !slice_rem.is_empty() {
                let (len, has_nul) = match slice_rem.iter().position(|&b| b == 0) {
                    Some(idx) => (idx, true),
                    None => (slice_rem.len(), false),
                };
                let s = String::from_utf8_lossy(&slice_rem[..len]);
                value::write_text(ret, &s);
                consumed = (len + usize::from(has_nul)) as i32;
            } else {
                value::write_text(ret, "");
                consumed = 0;
            }
        } else {
            let need = value::sys_primitive_byte_size(dt);
            let mut buf = [0u8; 8];
            if !slice_rem.is_empty() && need > 0 {
                let copy_len = slice_rem.len().min(need);
                buf[..copy_len].copy_from_slice(&slice_rem[..copy_len]);
            }
            match dt {
                SDT_BYTE => value::write_byte(ret, buf[0]),
                SDT_SHORT => value::write_short(ret, i16::from_ne_bytes([buf[0], buf[1]])),
                SDT_INT => {
                    value::write_int(ret, i32::from_ne_bytes([buf[0], buf[1], buf[2], buf[3]]))
                }
                SDT_INT64 => value::write_int64(ret, i64::from_ne_bytes(buf)),
                SDT_FLOAT => {
                    value::write_float(ret, f32::from_ne_bytes([buf[0], buf[1], buf[2], buf[3]]))
                }
                SDT_DOUBLE => value::write_double(ret, f64::from_ne_bytes(buf)),
                SDT_BOOL => {
                    let b = i32::from_ne_bytes([buf[0], buf[1], buf[2], buf[3]]) != 0;
                    value::write_bool(ret, b);
                }
                SDT_DATE_TIME => value::write_date(ret, f64::from_ne_bytes(buf)),
                SDT_SUB_PTR => {
                    let mut val = MDataValue::zeroed();
                    val.sub_code_adr = u32::from_ne_bytes([buf[0], buf[1], buf[2], buf[3]]) as usize;
                    unsafe {
                        ptr::write_unaligned(
                            ret,
                            MDataInf {
                                value: val,
                                dt_data_type: SDT_SUB_PTR,
                            },
                        );
                    }
                }
                _ => value::write_null(ret),
            }
            consumed = need as i32;
        }

        if !byref_ptr.is_null() {
            let next = offset.saturating_add(consumed);
            unsafe {
                *byref_ptr = if next >= 0 && next < total {
                    next + 1
                } else {
                    -1
                };
            }
        }
    }
}
pub use fn_get_bin_data_m::CMD as FN_GET_BIN_DATA;

#[edk::edk_cmd(
    name = "取字节集左边", eg = "BinLeft", category = 10, state = OS_WL, symbol = "krnln_fnBinLeft", const_name = FN_BIN_LEFT,
    explain = "返回一个字节集，其中包含指定字节集中从左边算起指定数量的字节"
)]
pub fn fn_bin_left(
    #[arg(name = "欲取其部分的字节集")] arg1: &[u8],
    #[arg(name = "欲取出字节的数目")] arg2: i32,
) -> HostBinary {
    if arg2 <= 0 {
        return HostBinary::copy(&[]);
    }
    let n = (arg2 as usize).min(arg1.len());
    HostBinary::copy(&arg1[..n])
}

#[edk::edk_cmd(
    name = "取字节集右边", eg = "BinRight", category = 10, state = OS_WL, symbol = "krnln_fnBinRight", const_name = FN_BIN_RIGHT,
    explain = "返回一个字节集，其中包含指定字节集中从右边算起指定数量的字节"
)]
pub fn fn_bin_right(
    #[arg(name = "欲取其部分的字节集")] arg1: &[u8],
    #[arg(name = "欲取出字节的数目")] arg2: i32,
) -> HostBinary {
    if arg2 <= 0 {
        return HostBinary::copy(&[]);
    }
    let n = (arg2 as usize).min(arg1.len());
    HostBinary::copy(&arg1[arg1.len() - n..])
}

#[edk::edk_cmd(
    name = "取字节集中间", eg = "BinMid", category = 10, state = OS_WL, symbol = "krnln_fnBinMid", const_name = FN_BIN_MID,
    explain = "返回一个字节集，其中包含指定字节集中从指定位置算起指定数量的字节"
)]
pub fn fn_bin_mid(
    #[arg(name = "欲取其部分的字节集")] arg1: &[u8],
    #[arg(name = "起始取出位置", explain = "1为首位置，2为第2个位置，如此类推")] arg2: i32,
    #[arg(name = "欲取出字节的数目")] arg3: i32,
) -> HostBinary {
    if arg3 <= 0 {
        return HostBinary::copy(&[]);
    }
    let pos = if arg2 > 1 { (arg2 - 1) as usize } else { 0 };
    if pos >= arg1.len() {
        return HostBinary::copy(&[]);
    }
    let end = pos.saturating_add(arg3 as usize).min(arg1.len());
    HostBinary::copy(&arg1[pos..end])
}

mod fn_in_bin_m {
    use super::*;
    #[edk::edk_cmd(
        name = "寻找字节集",
        eg = "InBin",
        category = 10,
        explain = "返回一字节集在另一字节集中最先出现的位置，位置值从 1 开始。如果未找到，返回 -1",
        state = OS_WL,
        symbol = "krnln_fnInBin",
        const_name = CMD
    )]
    pub fn implement(
        #[arg(name = "被搜寻的字节集")] arg1: &[u8],
        #[arg(name = "欲寻找的字节集")] arg2: &[u8],
        #[arg(name = "起始搜寻位置", explain = "1为首位置，2为第2个位置，如此类推，如果被省略，则“寻找字节集”命令默认从首部开始，“倒找字节集”命令默认从尾部开始")] arg3: Option<i32>,
    ) -> i32 {
        if arg2.is_empty() || arg1.len() < arg2.len() {
            return -1;
        }
        let s = match arg3 {
            Some(v) if v > 1 => (v - 1) as usize,
            _ => 0,
        };
        if s > arg1.len() - arg2.len() {
            return -1;
        }
        match memx::memmem(&arg1[s..], arg2) {
            Some(rel) => (s + rel + 1) as i32,
            None => -1,
        }
    }
}
pub use fn_in_bin_m::CMD as FN_IN_BIN;
pub use fn_in_bin_m::implement as fn_in_bin;

mod fn_in_bin_rev_m {
    use super::*;
    #[edk::edk_cmd(
        name = "倒找字节集",
        eg = "InBinRev",
        category = 10,
        explain = "返回一字节集在另一字节集中最后出现的位置，位置值从 1 开始。如果未找到，返回 -1",
        state = OS_WL,
        symbol = "krnln_fnInBinRev",
        const_name = CMD
    )]
    pub fn implement(
        #[arg(name = "被搜寻的字节集")] arg1: &[u8],
        #[arg(name = "欲寻找的字节集")] arg2: &[u8],
        #[arg(name = "起始搜寻位置", explain = "1为首位置，2为第2个位置，如此类推，如果被省略，则“寻找字节集”命令默认从首部开始，“倒找字节集”命令默认从尾部开始")] arg3: Option<i32>,
    ) -> i32 {
        if arg2.is_empty() || arg1.len() < arg2.len() {
            return -1;
        }
        let max_s = arg1.len() - arg2.len();
        let s = match arg3 {
            Some(v) if v <= 0 => return -1,
            Some(v) => ((v - 1) as usize).min(max_s),
            None => max_s,
        };
        let search = &arg1[..s + arg2.len()];
        // memx 0.1.32 can skip the last legal start on its reverse SIMD path.
        if search.ends_with(arg2) {
            return (s + 1) as i32;
        }
        memx::memrmem(search, arg2).map_or(-1, |i| (i + 1) as i32)
    }

    #[cfg(test)]
    mod tests_fn_in_bin_rev {
        use super::implement;

        #[test]
        fn reverse_search_includes_the_requested_start() {
            assert_eq!(implement(b"zAA", b"AA", None), 2);
            assert_eq!(implement(b"AAAA", b"AA", Some(2)), 2);
            assert_eq!(implement(b"AAz", b"AA", None), 1);
            assert_eq!(implement(b"zAA", b"AA", Some(1)), -1);
        }
    }
}
pub use fn_in_bin_rev_m::CMD as FN_IN_BIN_REV;
pub use fn_in_bin_rev_m::implement as fn_in_bin_rev;

#[edk::edk_cmd(
    name = "字节集替换", eg = "RpBin", category = 10, state = OS_WL, symbol = "krnln_fnRpBin", const_name = FN_RP_BIN,
    explain = "将指定字节集的某一部分用其它的字节集替换，然后返回替换后的结果"
)]
pub fn fn_rp_bin(
    #[arg(name = "欲替换其部分的字节集")] arg1: &[u8],
    #[arg(name = "起始替换位置", explain = "替换的起始位置，1为首位置，2为第2个位置，如此类推")] arg2: i32,
    #[arg(name = "替换长度")] arg3: i32,
    #[arg(name = "用作替换的字节集", explain = "如果本参数被省略，则删除字节集中的指定部分")] arg4: Option<&[u8]>,
) -> HostBinary {
    let pos = (if arg2 > 1 { (arg2 - 1) as usize } else { 0 }).min(arg1.len());
    let cnt = if arg3 > 0 {
        (arg3 as usize).min(arg1.len() - pos)
    } else {
        0
    };
    let rep = arg4.unwrap_or(&[]);
    HostBinary::build(arg1.len() - cnt + rep.len(), |out| {
        out.push(&arg1[..pos]);
        out.push(rep);
        out.push(&arg1[pos + cnt..]);
    })
}

#[edk::edk_cmd(
    name = "子字节集替换", eg = "RpSubBin", category = 10, state = OS_WL, symbol = "krnln_fnRpSubBin", const_name = FN_RP_SUB_BIN,
    explain = "返回一个字节集，该字节集中指定的子字节集已被替换成另一子字节集，并且替换发生的次数也是被指定的"
)]
pub fn fn_rp_sub_bin(
    #[arg(name = "欲被替换的字节集")] arg1: &[u8],
    #[arg(name = "欲被替换的子字节集")] arg2: &[u8],
    #[arg(name = "用作替换的子字节集", explain = "如果省略本参数，则默认为空字节集")] arg3: Option<&[u8]>,
    #[arg(name = "进行替换的起始位置", explain = "被替换子字节集的起始搜索位置。如果省略，默认从1开始")] arg4: Option<i32>,
    #[arg(name = "替换进行的次数", explain = "对子字节集进行替换的次数。如果省略，默认进行所有可能的替换")] arg5: Option<i32>,
) -> HostBinary {
    let start = arg4.unwrap_or(1).saturating_sub(1).max(0) as usize;
    let limit = match arg5 {
        Some(n) if n >= 0 => n as usize,
        _ => usize::MAX,
    };
    HostBinary::replace(arg1, arg2, arg3.unwrap_or_default(), start, limit)
}

#[edk::edk_cmd(
    name = "取空白字节集", eg = "SpaceBin", category = 10, state = OS_WL, symbol = "krnln_fnSpaceBin", const_name = FN_SPACE_BIN,
    explain = "返回具有特定数目 0 字节的字节集"
)]
pub fn fn_space_bin(
    #[arg(name = "零字节数目")] arg1: i32,
) -> HostBinary {
    let len = arg1.max(0) as usize;
    HostBinary::filled(len, 0)
}

#[edk::edk_cmd(
    name = "取重复字节集", eg = "bin", category = 10, state = OS_WL, symbol = "krnln_fnBin", const_name = FN_BIN,
    explain = "返回一个字节集，其中包含指定次数的字节集重复结果"
)]
pub fn fn_bin(
    #[arg(name = "重复次数")] arg1: i32,
    #[arg(name = "待重复的字节集", explain = "该字节集将用于建立返回的字节集。如果为空，将返回一个空字节集")] arg2: &[u8],
) -> HostBinary {
    HostBinary::repeat(arg2, arg1)
}

edk::edk_raw_cmd! {
    const_name: FN_SPLIT_BIN, entry_name: fn_split_bin, name: "分割字节集", eg: "SplitBin",
    explain: "将指定字节集进行分割，返回分割后的一维字节集数组",
    category: 10, symbol: "krnln_fnSplitBin", state: CommandState(OS_WL.raw() | CommandState::RETURN_ARRAY.raw()),
    ret: SDT_BIN,
    args: [
        edk::edk_arg!("待分割字节集", SDT_BIN, ArgState::NONE, "如果参数值是一个长度为零的字节集，则返回一个空数组，即没有任何成员的数组"),
        edk::edk_arg!("用作分割的字节集", SDT_BIN, ArgState::DEFAULT_VALUE_EMPTY, "用于标识子字节集边界。本参数如果被省略，则默认使用字节 0 作为分隔符"),
        edk::edk_arg!("要返回的子字节集数目", SDT_INT, ArgState::DEFAULT_VALUE_EMPTY, "如果被省略，则默认返回所有的子字节集"),
    ],
    fn: fn_split_bin_impl,
}

fn fn_split_bin_impl(ret: *mut MDataInf, args: &[MDataInf]) {
    if ret.is_null() {
        return;
    }
    let input = value::arg_bytes(args, 0);
    let sep = if value::is_empty_arg(args, 1) {
        &[0][..]
    } else {
        value::arg_bytes(args, 1)
    };
    let limit = value::arg_i32(args, 2, i32::MAX).max(0) as usize;
    let mut parts = Vec::new();
    if !input.is_empty() && limit > 0 {
        if sep.is_empty() {
            parts.push(input);
        } else {
            let mut tail = input;
            while !tail.is_empty() && parts.len() < limit {
                if let Some(i) = find_bytes(tail, sep) {
                    parts.push(&tail[..i]);
                    tail = &tail[i + sep.len()..];
                } else {
                    parts.push(tail);
                    break;
                }
            }
        }
    }
    unsafe {
        (*ret).value.ary_data = edk::host::clone_bin_array(&parts);
    }
}

edk::edk_raw_cmd! {
    const_name: FNPSTR, entry_name: fnpstr, name: "指针到文本", eg: "pstr",
    explain: "返回指定内存指针所指向地址处的文本，注意调用本命令前一定要确保所提供的内存指针真实有效，且指向一个以零字符结束的文本串。本命令的最佳使用场合就是在易镜回调子程序和易镜DLL公开子程序用作获取外部数据",
    category: 9, state: OS_WL, ret: SDT_TEXT, level: CommandLevel::HIGH, symbol: "krnln_fnpstr",
    args: [
        edk::edk_arg!("内存文本指针", SDT_INT_PTR, ArgState::NONE, "本参数提供指向一个以零字符结束的文本串内存指针值"),
        edk::edk_arg!("文本编码", SDT_INT, ArgState::OPTIONAL, "0=UTF-8(默认)，1=UTF-16LE(宽字符)，2=GBK(CP936)，3=系统ANSI"),
    ],
    fn: fnpstr_impl,
}

#[inline]
pub(crate) fn read_ptr_arg(args: &[MDataInf], idx: usize) -> usize {
    let Some(slot) = value::arg_at(args, idx) else {
        return 0;
    };
    unsafe {
        match slot.dt_data_type {
            SDT_INT64 => slot.value.int64_val as usize,
            SDT_UINT64 => slot.value.uint64_val as usize,
            SDT_INT_PTR => slot.value.intptr_val as usize,
            SDT_PTR => slot.value.uintptr_val,
            SDT_UINT32 => slot.value.uint_val as usize,
            _ => slot.value.uintptr_val,
        }
    }
}

fn fnpstr_impl(ret: *mut MDataInf, args: &[MDataInf]) {
    let addr = read_ptr_arg(args, 0);
    if addr == 0 {
        value::write_text(ret, "");
        return;
    }
    let encoding = value::arg_i32(args, 1, 0);
    match encoding {
        1 => {
            let mut units = Vec::new();
            let mut p = addr as *const u16;
            unsafe {
                loop {
                    let u = u16::from_le(ptr::read_unaligned(p));
                    if u == 0 {
                        break;
                    }
                    units.push(u);
                    p = p.add(1);
                }
            }
            let text = String::from_utf16_lossy(&units);
            value::write_text(ret, &text);
        }
        2 => {
            let raw = unsafe { CStr::from_ptr(addr as *const c_char).to_bytes() };
            let text = crate::runtime::legacy_text::decode_gbk_lossy(raw);
            value::write_text(ret, &text);
        }
        3 => {
            let raw = unsafe { CStr::from_ptr(addr as *const c_char).to_bytes() };
            let text = crate::runtime::legacy_text::decode_ansi_lossy(raw);
            value::write_text(ret, &text);
        }
        _ => {
            let text = unsafe { CStr::from_ptr(addr as *const c_char).to_string_lossy() };
            value::write_text(ret, &text);
        }
    }
}

edk::edk_raw_cmd! {
    const_name: FN_COPY_TEXT_TO_PTR, entry_name: fn_copy_text_to_ptr, name: "文本拷贝到指针", eg: "CopyTextToPtr",
    explain: "将文本按指定编码拷贝到由“申请内存”分配的以空字符结尾的内存区域，并返回其首地址指针。使用完毕请调用“释放内存”释放。",
    category: 18, state: OS_WL, ret: SDT_INT_PTR, level: CommandLevel::HIGH, symbol: "krnln_fnCopyTextToPtr",
    args: [
        edk::edk_arg!("欲拷贝的文本", SDT_TEXT, ArgState::NONE, "提供欲拷贝到内存中的文本"),
        edk::edk_arg!("文本编码", SDT_INT, ArgState::OPTIONAL, "0=UTF-8(默认)，1=UTF-16LE(宽字符)，2=GBK(CP936)，3=系统ANSI。返回由「申请内存」分配的以空字符结尾的内存指针，使用完毕请调用「释放内存」释放。"),
    ],
    fn: fn_copy_text_to_ptr_impl,
}

fn fn_copy_text_to_ptr_impl(ret: *mut MDataInf, args: &[MDataInf]) {
    let text = value::arg_text(args, 0);
    let encoding = value::arg_i32(args, 1, 0);
    let encoded: Vec<u8> = match encoding {
        1 => {
            let mut out = Vec::with_capacity((text.len() + 1) * 2);
            for u in text.encode_utf16() {
                out.extend_from_slice(&u.to_le_bytes());
            }
            out.extend_from_slice(&[0u8, 0u8]);
            out
        }
        2 => {
            let mut out = crate::runtime::legacy_text::encode_gbk_lossy(text);
            out.push(0);
            out
        }
        3 => {
            let mut out = crate::runtime::legacy_text::encode_ansi_lossy(text);
            out.push(0);
            out
        }
        _ => {
            let mut out = Vec::with_capacity(text.len() + 1);
            out.extend_from_slice(text.as_bytes());
            out.push(0);
            out
        }
    };
    let addr = crate::commands::ert_sys_io::alloc_runtime_mem(encoded.len(), false);
    if addr != 0 {
        unsafe {
            ptr::copy_nonoverlapping(encoded.as_ptr(), addr as *mut u8, encoded.len());
        }
    }
    value::write_intptr(ret, addr as isize);
}

edk::edk_raw_cmd! {
    const_name: FNPBIN, entry_name: fnpbin, name: "指针到字节集", eg: "pbin",
    explain: "返回指定内存指针所指向地址处的一段数据，注意调用本命令前一定要确保所提供的内存地址段真实有效。本命令的最佳使用场合就是在易镜回调子程序和易镜DLL公开子程序用作获取外部数据",
    category: 10, state: OS_WL, ret: SDT_BIN, level: CommandLevel::HIGH, symbol: "krnln_fnpbin",
    args: [
        edk::edk_arg!("内存数据指针", SDT_INT_PTR, ArgState::NONE, "本参数提供指向一个内存地址的指针值"),
        edk::edk_arg!("内存数据长度", SDT_INT, ArgState::NONE, "本参数提供该内存地址处所需获取的数据长度"),
    ],
    fn: fnpbin_impl,
}

fn fnpbin_impl(ret: *mut MDataInf, args: &[MDataInf]) {
    let addr = read_ptr_arg(args, 0);
    let len = value::arg_i32(args, 1, 0);
    if addr == 0 || len <= 0 {
        value::write_bytes(ret, &[]);
        return;
    }
    let bytes = unsafe { slice::from_raw_parts(addr as *const u8, len as usize) };
    value::write_bytes(ret, bytes);
}

edk::edk_raw_cmd! {
    const_name: FNP2INT, entry_name: fnp2int, name: "指针到整数", eg: "p2int",
    explain: "返回指定内存指针所指向地址处的一个整数(INT)，注意调用本命令前一定要确保所提供的内存地址段真实有效。",
    category: 10, state: OS_WL, ret: SDT_INT, level: CommandLevel::HIGH, symbol: "krnln_fnp2int",
    args: [edk::edk_arg!("内存数据指针", SDT_INT_PTR, ArgState::NONE, "本参数提供指向一个内存地址的指针值")],
    fn: fnp2int_impl,
}

fn fnp2int_impl(ret: *mut MDataInf, args: &[MDataInf]) {
    let addr = read_ptr_arg(args, 0);
    let val = if addr == 0 {
        0
    } else {
        unsafe { ptr::read_unaligned(addr as *const i32) }
    };
    value::write_int(ret, val);
}

edk::edk_raw_cmd! {
    const_name: FNP2FLOAT, entry_name: fnp2float, name: "指针到小数", eg: "p2float",
    explain: "返回指定内存指针所指向地址处的一个小数(FLOAT)，注意调用本命令前一定要确保所提供的内存地址段真实有效。",
    category: 10, state: OS_WL, ret: SDT_FLOAT, level: CommandLevel::HIGH, symbol: "krnln_fnp2float",
    args: [edk::edk_arg!("内存数据指针", SDT_INT_PTR, ArgState::NONE, "本参数提供指向一个内存地址的指针值")],
    fn: fnp2float_impl,
}

fn fnp2float_impl(ret: *mut MDataInf, args: &[MDataInf]) {
    let addr = read_ptr_arg(args, 0);
    let val = if addr == 0 {
        0.0f32
    } else {
        unsafe { ptr::read_unaligned(addr as *const f32) }
    };
    value::write_float(ret, val);
}

edk::edk_raw_cmd! {
    const_name: FNP2DOUBLE, entry_name: fnp2double, name: "指针到双精度小数", eg: "p2double",
    explain: "返回指定内存指针所指向地址处的一个双精度小数(DOUBLE)，注意调用本命令前一定要确保所提供的内存地址段真实有效。",
    category: 10, state: OS_WL, ret: SDT_DOUBLE, level: CommandLevel::HIGH, symbol: "krnln_fnp2double",
    args: [edk::edk_arg!("内存数据指针", SDT_INT_PTR, ArgState::NONE, "本参数提供指向一个内存地址的指针值")],
    fn: fnp2double_impl,
}

fn fnp2double_impl(ret: *mut MDataInf, args: &[MDataInf]) {
    let addr = read_ptr_arg(args, 0);
    let val = if addr == 0 {
        0.0f64
    } else {
        unsafe { ptr::read_unaligned(addr as *const f64) }
    };
    value::write_double(ret, val);
}

#[edk::edk_cmd(
    name = "十六进制", eg = "hex", category = 11, state = OS_WL, reserved = 47, symbol = "krnln_hex", const_name = HEX,
    explain = "计算返回所指定十六进制文本常量对应的整数值. 本命令在编译时被直接预处理为整数型参量值,不影响程序执行效率."
)]
pub fn hex(
    #[arg(name = "十六进制文本常量", explain = "本参数指定欲转换为整数的十六进制文本常量")] arg1: &str,
) -> i32 {
    crate::runtime::value::parse_hex_i32(arg1)
}

#[edk::edk_cmd(
    name = "取字节集内整数", eg = "GetIntInsideBin", category = 10, state = OS_WL, symbol = "krnln_fnGetIntInsideBin", const_name = FN_GET_INT_INSIDE_BIN,
    explain = "返回字节集中所指定位置处的整数"
)]
pub fn fn_get_int_inside_bin(
    #[arg(name = "待处理的字节集", explain = "提供待处理的字节集")] arg1: &[u8],
    #[arg(name = "欲获取整数所处偏移", explain = "提供所欲获取的整数值在字节集中的偏移位置")] arg2: i32,
    #[arg(name = "是否反转字节序", explain = "指定是否将所获取整数值的字节序进行反转,譬如十六进制整数0x12345678,反转后将为0x78563412. 本功能在与类似Java这样的语言进行数据交互时很有用处. 如果参数被省略，默认值为假.")] arg3: Option<bool>,
) -> i32 {
    if arg2 < 0 {
        return 0;
    }
    let off = arg2 as usize;
    if off.checked_add(4).map_or(true, |end| end > arg1.len()) {
        return 0;
    }
    let v = i32::from_ne_bytes([arg1[off], arg1[off + 1], arg1[off + 2], arg1[off + 3]]);
    if arg3.unwrap_or(false) {
        v.swap_bytes()
    } else {
        v
    }
}

edk::edk_raw_cmd! {
    const_name: FN_SET_INT_INSIDE_BIN, entry_name: fn_set_int_inside_bin, name: "置字节集内整数", eg: "SetIntInsideBin",
    explain: "设置字节集中所指定位置处的整数值",
    category: 10, state: OS_WL, symbol: "krnln_fnSetIntInsideBin",
    args: [
        edk::edk_arg!("待处理的字节集", SDT_BIN, ArgState::NONE, "提供待处理的字节集"),
        edk::edk_arg!("欲设置整数所处偏移", SDT_INT, ArgState::NONE, "提供所欲设置的整数值在字节集中的偏移位置"),
        edk::edk_arg!("欲设置的整数值", SDT_INT, ArgState::NONE, "提供所欲设置的具体整数值"),
        edk::edk_arg!("是否反转字节序", SDT_BOOL, ArgState::OPTIONAL, "指定是否将所设置整数的字节序进行反转,譬如十六进制整数0x12345678,反转后将为0x78563412. 本功能在与类似Java这样的语言进行数据交互时很有用处. 如果参数被省略，默认值为假."),
    ],
    fn: fn_set_int_inside_bin_impl,
}

fn fn_set_int_inside_bin_impl(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_null(ret);
    let Some(bin_slot) = value::arg_at(args, 0) else {
        return;
    };
    if value::base_data_type(bin_slot.dt_data_type) != SDT_BIN {
        return;
    }
    let raw = unsafe { bin_slot.value.bin_ptr };
    if raw.is_null() {
        return;
    }
    let offset = value::arg_i32(args, 1, -1);
    if offset < 0 {
        return;
    }
    let mut val = value::arg_i32(args, 2, 0);
    if value::arg_bool(args, 3, false) {
        val = val.swap_bytes();
    }
    unsafe {
        let mut len_bytes = [0u8; 4];
        ptr::copy_nonoverlapping(raw.add(4), len_bytes.as_mut_ptr(), 4);
        let len = i32::from_ne_bytes(len_bytes);
        if len <= 0 {
            return;
        }
        let off = offset as usize;
        if off.checked_add(4).map_or(true, |end| end > len as usize) {
            return;
        }
        let bytes = val.to_ne_bytes();
        ptr::copy_nonoverlapping(bytes.as_ptr(), raw.add(8 + off), 4);
    }
}

#[edk::edk_cmd(
    name = "反转整数字节序", eg = "ReverseIntBytes", category = 11, state = OS_WL, symbol = "krnln_fnReverseIntBytes", const_name = FN_REVERSE_INT_BYTES,
    explain = "将所指定整数的字节序反转,返回反转后的结果值. 譬如十六进制整数0x12345678,反转后将返回0x78563412. 本命令在与类似Java这样的语言进行数据交互时很有用处."
)]
pub fn fn_reverse_int_bytes(
    #[arg(name = "待反转的整数值", explain = "提供所欲反转其字节序的整数值")] arg1: i32,
) -> i32 {
    (arg1 as u32).swap_bytes() as i32
}
