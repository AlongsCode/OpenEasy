//! EDK ABI 参数读写助手与 32/64 位精确对齐的复合结构体布局。
//!
//! 对齐易语言（E5.95 及 OpenEasy `easycl` `<{ ... }>`）：
//! 复合记录体按 1 字节紧缩排列，其中 `SDT_BYTE` / `SDT_SHORT` / `SDT_INT` 均占 4 字节槽位，
//! `SDT_TEXT` 占平台指针宽度（Win32 为 4 字节，Win64 / Linux x64 为 8 字节）。

use core::ffi::{c_char, c_void, CStr};
use core::ptr;
use core::slice;

use edk::abi::*;

// ============================================================================
// 精确对齐原版与 easycl 的 5 个报头复合结构体
// ============================================================================

/// 数据类型 2「IP报头」 (IPHeader)
#[repr(C, packed)]
#[derive(Clone, Copy)]
pub struct IpHeaderAbi {
    pub h_lenver: i32,       // SDT_BYTE (4B slot)
    pub tos: i32,            // SDT_BYTE (4B slot)
    pub total_len: i32,      // SDT_SHORT (4B slot)
    pub ident: i32,          // SDT_SHORT (4B slot)
    pub frag_and_flags: i32, // SDT_SHORT (4B slot)
    pub ttl: i32,            // SDT_BYTE (4B slot)
    pub proto: i32,          // SDT_BYTE (4B slot)
    pub checksum: i32,       // SDT_SHORT (4B slot)
    pub source_ip: *mut c_char,
    pub dest_ip: *mut c_char,
    pub options: i32,        // SDT_INT
}

/// 数据类型 3「TCP报头」 (TCPHeader)
#[repr(C, packed)]
#[derive(Clone, Copy)]
pub struct TcpHeaderAbi {
    pub th_sport: i32,   // SDT_SHORT
    pub th_dport: i32,   // SDT_SHORT
    pub th_seq: i32,     // SDT_INT
    pub th_ack: i32,     // SDT_INT
    pub th_lenres: i32,  // SDT_BYTE
    pub th_flag: i32,    // SDT_BYTE
    pub th_win: i32,     // SDT_SHORT
    pub th_sum: i32,     // SDT_SHORT
    pub th_urp: i32,     // SDT_SHORT
    pub th_options: i32, // SDT_INT
}

/// 数据类型 4「ICMP报头」 (ICMPHeader)
#[repr(C, packed)]
#[derive(Clone, Copy)]
pub struct IcmpHeaderAbi {
    pub icmp_type: i32, // SDT_BYTE
    pub code: i32,      // SDT_BYTE
    pub checksum: i32,  // SDT_SHORT
    pub seq: i32,       // SDT_SHORT
    pub id: i32,        // SDT_SHORT
}

/// 数据类型 5「以太网头」 (ETHHeader)
#[repr(C, packed)]
#[derive(Clone, Copy)]
pub struct EthHeaderAbi {
    pub eh_dst: *mut c_char,
    pub eh_src: *mut c_char,
    pub eh_type: i32, // SDT_SHORT
}

/// 数据类型 6「ARP头」 (ARPHeader)
#[repr(C, packed)]
#[derive(Clone, Copy)]
pub struct ArpHeaderAbi {
    pub hw_type: i32,        // SDT_SHORT
    pub prot_type: i32,      // SDT_SHORT
    pub hw_addr_size: i32,   // SDT_BYTE
    pub prot_addr_size: i32, // SDT_BYTE
    pub opt: i32,            // SDT_SHORT
    pub src_hw_addr: *mut c_char,
    pub src_ip_addr: *mut c_char,
    pub des_hw_addr: *mut c_char,
    pub des_ip_addr: *mut c_char,
}

// ============================================================================
// 基础参数读取与返回值写回助手
// ============================================================================

#[inline]
pub fn copy_slot(arg: &MDataInf) -> MDataInf {
    unsafe { ptr::read_unaligned(arg as *const MDataInf) }
}

#[inline]
pub fn write_null(ret: *mut MDataInf) {
    if !ret.is_null() {
        unsafe {
            *ret = MDataInf::zeroed();
        }
    }
}

#[inline]
pub fn write_bool(ret: *mut MDataInf, v: bool) {
    if !ret.is_null() {
        let mut out = MDataInf::zeroed();
        out.dt_data_type = SDT_BOOL;
        out.value.bool_val = if v { 1 } else { 0 };
        unsafe {
            *ret = out;
        }
    }
}

#[inline]
pub fn write_bin(ret: *mut MDataInf, data: &[u8]) {
    if !ret.is_null() {
        let mut out = MDataInf::zeroed();
        out.dt_data_type = SDT_BIN;
        out.value.bin_ptr = if data.is_empty() {
            ptr::null_mut()
        } else {
            edk::host::clone_bin(data)
        };
        unsafe {
            *ret = out;
        }
    }
}

/// 复制 UTF-8/ASCII 文本到易语言托管堆（NUL 结尾）。
pub fn clone_host_text(s: &str) -> *mut c_char {
    let bytes = s.as_bytes();
    let len = bytes.iter().position(|&b| b == 0).unwrap_or(bytes.len());
    let p = edk::host::alloc(len + 1) as *mut u8;
    if p.is_null() {
        return ptr::null_mut();
    }
    unsafe {
        if len > 0 {
            ptr::copy_nonoverlapping(bytes.as_ptr(), p, len);
        }
        *p.add(len) = 0;
    }
    p as *mut c_char
}

/// 安全替换复合结构体内的易语言文本成员指针（先释放旧指针，再写入新分配文本或空指针）。
pub unsafe fn replace_struct_text(slot_ptr: *mut *mut c_char, value: Option<&str>) {
    let old = ptr::read_unaligned(slot_ptr);
    if !old.is_null() {
        edk::host::free(old as *mut c_void);
    }
    let next = match value {
        Some(s) if !s.is_empty() => clone_host_text(s),
        _ => ptr::null_mut(),
    };
    ptr::write_unaligned(slot_ptr, next);
}

/// 安全读取易语言文本指针（空指针返回 `None`）。
pub unsafe fn read_cstr_opt(p: *const c_char) -> Option<String> {
    if p.is_null() {
        return None;
    }
    let bytes = CStr::from_ptr(p).to_bytes();
    if bytes.is_empty() {
        None
    } else {
        Some(String::from_utf8_lossy(bytes).into_owned())
    }
}

/// 提取复合数据类型参数的基地址（兼容按值与 `DT_IS_VAR` 传址）。
pub fn arg_compound_ptr<T>(args: &[MDataInf], idx: usize) -> *mut T {
    let Some(a) = args.get(idx) else {
        return ptr::null_mut();
    };
    let slot = copy_slot(a);
    if slot.dt_data_type == SDT_NULL {
        return ptr::null_mut();
    }
    unsafe {
        let p = if (slot.dt_data_type & DT_IS_VAR) != 0 {
            if slot.value.pp_compound_data.is_null() {
                ptr::null_mut()
            } else {
                *slot.value.pp_compound_data
            }
        } else {
            slot.value.compound_data
        };
        p as *mut T
    }
}

pub fn arg_opt_i32(args: &[MDataInf], idx: usize) -> Option<i32> {
    let a = args.get(idx)?;
    let slot = copy_slot(a);
    if slot.dt_data_type == SDT_NULL {
        return None;
    }
    let is_var = (slot.dt_data_type & DT_IS_VAR) != 0;
    let base = slot.dt_data_type & !DT_IS_VAR;
    unsafe {
        match base {
            SDT_INT | SDT_BOOL => Some(if is_var {
                if slot.value.p_int.is_null() {
                    return None;
                }
                *slot.value.p_int
            } else {
                slot.value.int_val
            }),
            SDT_SHORT => Some(if is_var {
                if slot.value.p_short.is_null() {
                    return None;
                }
                *slot.value.p_short as i32
            } else {
                slot.value.short_val as i32
            }),
            SDT_BYTE => Some(if is_var {
                if slot.value.p_byte.is_null() {
                    return None;
                }
                *slot.value.p_byte as i32
            } else {
                slot.value.byte_val as i32
            }),
            SDT_INT64 => Some(if is_var {
                if slot.value.p_int64.is_null() {
                    return None;
                }
                *slot.value.p_int64 as i32
            } else {
                slot.value.int64_val as i32
            }),
            _ => None,
        }
    }
}

pub fn arg_i32(args: &[MDataInf], idx: usize, default_val: i32) -> i32 {
    arg_opt_i32(args, idx).unwrap_or(default_val)
}

pub fn arg_text_lossy(args: &[MDataInf], idx: usize) -> String {
    let Some(a) = args.get(idx) else {
        return String::new();
    };
    let slot = copy_slot(a);
    let is_var = (slot.dt_data_type & DT_IS_VAR) != 0;
    let base = slot.dt_data_type & !DT_IS_VAR;
    if base != SDT_TEXT {
        return String::new();
    }
    unsafe {
        let p = if is_var {
            if slot.value.pp_text.is_null() {
                ptr::null()
            } else {
                *slot.value.pp_text as *const c_char
            }
        } else {
            slot.value.text_ptr as *const c_char
        };
        read_cstr_opt(p).unwrap_or_default()
    }
}

pub fn arg_bin_slice<'a>(args: &'a [MDataInf], idx: usize) -> Option<&'a [u8]> {
    let a = args.get(idx)?;
    let slot = copy_slot(a);
    let is_var = (slot.dt_data_type & DT_IS_VAR) != 0;
    let base = slot.dt_data_type & !DT_IS_VAR;
    if base != SDT_BIN {
        return None;
    }
    unsafe {
        let p = if is_var {
            if slot.value.pp_bin.is_null() {
                ptr::null()
            } else {
                *slot.value.pp_bin as *const u8
            }
        } else {
            slot.value.bin_ptr as *const u8
        };
        if p.is_null() {
            return None;
        }
        let len = i32::from_ne_bytes(ptr::read_unaligned(p.add(4) as *const [u8; 4]));
        if len <= 0 {
            return Some(&[]);
        }
        Some(slice::from_raw_parts(p.add(8), len as usize))
    }
}

/// 将 `SDT_ALL` 可选负载参数序列化为字节（省略或空值返回空 Vec，对齐原版 `fnsendto`）。
pub fn arg_send_payload(args: &[MDataInf], idx: usize) -> Vec<u8> {
    let Some(a) = args.get(idx) else {
        return Vec::new();
    };
    let slot = copy_slot(a);
    if slot.dt_data_type == SDT_NULL {
        return Vec::new();
    }
    let is_var = (slot.dt_data_type & DT_IS_VAR) != 0;
    let base = slot.dt_data_type & !DT_IS_VAR;
    unsafe {
        match base {
            SDT_BIN => arg_bin_slice(args, idx).map(|s| s.to_vec()).unwrap_or_default(),
            SDT_TEXT => {
                let p = if is_var {
                    if slot.value.pp_text.is_null() {
                        ptr::null()
                    } else {
                        *slot.value.pp_text as *const c_char
                    }
                } else {
                    slot.value.text_ptr as *const c_char
                };
                if p.is_null() {
                    Vec::new()
                } else {
                    CStr::from_ptr(p).to_bytes().to_vec()
                }
            }
            SDT_BYTE => {
                let v = if is_var {
                    if slot.value.p_byte.is_null() {
                        return Vec::new();
                    }
                    *slot.value.p_byte
                } else {
                    slot.value.byte_val
                };
                vec![v]
            }
            SDT_SHORT => {
                let v = if is_var {
                    if slot.value.p_short.is_null() {
                        return Vec::new();
                    }
                    *slot.value.p_short
                } else {
                    slot.value.short_val
                };
                v.to_le_bytes().to_vec()
            }
            SDT_INT | SDT_BOOL => {
                let v = if is_var {
                    if slot.value.p_int.is_null() {
                        return Vec::new();
                    }
                    *slot.value.p_int
                } else {
                    slot.value.int_val
                };
                v.to_le_bytes().to_vec()
            }
            SDT_FLOAT => {
                let v = if is_var {
                    if slot.value.p_float.is_null() {
                        return Vec::new();
                    }
                    *slot.value.p_float
                } else {
                    slot.value.float_val
                };
                v.to_bits().to_le_bytes().to_vec()
            }
            SDT_INT64 => {
                let v = if is_var {
                    if slot.value.p_int64.is_null() {
                        return Vec::new();
                    }
                    *slot.value.p_int64
                } else {
                    slot.value.int64_val
                };
                v.to_le_bytes().to_vec()
            }
            SDT_DOUBLE | SDT_DATE_TIME => {
                let v = if is_var {
                    if slot.value.p_double.is_null() {
                        return Vec::new();
                    }
                    *slot.value.p_double
                } else {
                    slot.value.double_val
                };
                v.to_bits().to_le_bytes().to_vec()
            }
            _ => Vec::new(),
        }
    }
}
