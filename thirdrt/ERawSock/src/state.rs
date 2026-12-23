//! `原始套接字` 与 `ARP协议` 全局状态管理（保持原版无隐藏成员语义）。

use core::ptr;
use std::sync::{Mutex, OnceLock};

use edk::abi::MDataInf;

use crate::packet::{
    build_arp_frame, build_icmp_packet, build_ip_tcp_packet, parse_arp_header,
    parse_arp_ip_header, parse_eth_header, parse_icmp_header, parse_ip_header, parse_ipv4,
    parse_mac, parse_tcp_header, ArpHeaderWire, EthHeaderWire, IcmpHeaderWire, IpHeaderWire,
    ParsedIpHeader, TcpHeaderWire,
};
use crate::platform::{local_ipv4, local_mac, ArpAdapterHandle, RawSocketHandle};
use crate::runtime::{
    arg_bin_slice, arg_compound_ptr, arg_i32, arg_opt_i32, arg_send_payload, arg_text_lossy,
    read_cstr_opt, replace_struct_text, ArpHeaderAbi, EthHeaderAbi, IcmpHeaderAbi, IpHeaderAbi,
    TcpHeaderAbi,
};

struct RawSockState {
    protocol: i32,
    handle: Option<RawSocketHandle>,
    ip_hdr: IpHeaderWire,
    tcp_hdr: TcpHeaderWire,
    icmp_hdr: IcmpHeaderWire,
}

impl Default for RawSockState {
    fn default() -> Self {
        Self {
            protocol: 0,
            handle: None,
            ip_hdr: IpHeaderWire::default(),
            tcp_hdr: TcpHeaderWire::default(),
            icmp_hdr: IcmpHeaderWire::default(),
        }
    }
}

struct ArpState {
    adapter_idx: i32,
    adapter: Option<ArpAdapterHandle>,
    eth_hdr: EthHeaderWire,
    arp_hdr: ArpHeaderWire,
}

impl Default for ArpState {
    fn default() -> Self {
        Self {
            adapter_idx: 1,
            adapter: None,
            eth_hdr: EthHeaderWire::default(),
            arp_hdr: ArpHeaderWire::default(),
        }
    }
}

static RAW_STATE: OnceLock<Mutex<RawSockState>> = OnceLock::new();
static ARP_STATE: OnceLock<Mutex<ArpState>> = OnceLock::new();

fn raw_state() -> &'static Mutex<RawSockState> {
    RAW_STATE.get_or_init(|| Mutex::new(RawSockState::default()))
}

fn arp_state() -> &'static Mutex<ArpState> {
    ARP_STATE.get_or_init(|| Mutex::new(ArpState::default()))
}

// ============================================================================
// 原始套接字 (RawSocket) 命令实现 (0..9)
// ============================================================================

pub fn raw_create(args: &[MDataInf]) -> bool {
    let protocol = arg_i32(args, 1, 0);
    let Ok(mut st) = raw_state().lock() else {
        return false;
    };
    // 关闭先前已打开的原始套接字
    if let Some(old) = st.handle.take() {
        old.close();
    }
    st.protocol = protocol;
    if let Some(h) = RawSocketHandle::open(protocol) {
        st.handle = Some(h);
        true
    } else {
        false
    }
}

pub fn raw_close() -> bool {
    let Ok(mut st) = raw_state().lock() else {
        return false;
    };
    match st.handle.take() {
        Some(h) => h.close(),
        None => false,
    }
}

pub fn raw_fill_ip_header(args: &[MDataInf]) {
    let p = arg_compound_ptr::<IpHeaderAbi>(args, 1);
    if p.is_null() {
        return;
    }
    let abi = unsafe { ptr::read_unaligned(p) };
    let h_lenver = {
        let v = (abi.h_lenver & 0xFF) as u8;
        if v == 0 {
            0x46
        } else {
            v
        }
    };
    let src_text = unsafe { read_cstr_opt(abi.source_ip) };
    let dst_text = unsafe { read_cstr_opt(abi.dest_ip) };
    let src_ip = src_text
        .as_deref()
        .and_then(parse_ipv4)
        .or_else(local_ipv4)
        .unwrap_or([0; 4]);
    let dst_ip = dst_text.as_deref().and_then(parse_ipv4).unwrap_or([0; 4]);
    let total_len_host = (abi.total_len & 0xFFFF) as u16;
    let total_len_be = if total_len_host == 0 {
        48u16.to_be()
    } else {
        total_len_host.to_be()
    };

    if let Ok(mut st) = raw_state().lock() {
        st.ip_hdr = IpHeaderWire {
            h_lenver,
            tos: (abi.tos & 0xFF) as u8,
            total_len_be,
            ident: (abi.ident & 0xFFFF) as u16,
            frag_and_flags: (abi.frag_and_flags & 0xFFFF) as u16,
            ttl: (abi.ttl & 0xFF) as u8,
            proto: (abi.proto & 0xFF) as u8,
            checksum: (abi.checksum & 0xFFFF) as u16,
            src_ip: if dst_text.is_some() { src_ip } else { [0; 4] },
            dst_ip,
            options: abi.options as u32,
        };
    }
}

pub fn raw_fill_tcp_header(args: &[MDataInf]) {
    let p = arg_compound_ptr::<TcpHeaderAbi>(args, 1);
    if p.is_null() {
        return;
    }
    let abi = unsafe { ptr::read_unaligned(p) };
    let sport_host = (abi.th_sport & 0xFFFF) as u16;
    let sport_be = if sport_host == 0 {
        0x1C36u16.to_be()
    } else {
        sport_host.to_be()
    };
    let dport_be = ((abi.th_dport & 0xFFFF) as u16).to_be();
    let seq_host = abi.th_seq as u32;
    let seq_be = if seq_host == 0 {
        0x1234_5678u32.to_be()
    } else {
        seq_host.to_be()
    };
    let lenres = {
        let v = (abi.th_lenres & 0xFF) as u8;
        if v == 0 {
            0x60
        } else {
            v
        }
    };
    let flag = {
        let v = (abi.th_flag & 0xFF) as u8;
        if v == 0 {
            2
        } else {
            v
        }
    };
    let win_host = (abi.th_win & 0xFFFF) as u16;
    let win_be = if win_host == 0 {
        512u16.to_be()
    } else {
        win_host.to_be()
    };

    if let Ok(mut st) = raw_state().lock() {
        st.tcp_hdr = TcpHeaderWire {
            sport_be,
            dport_be,
            seq_be,
            ack: abi.th_ack as u32,
            lenres,
            flag,
            win_be,
            sum: (abi.th_sum & 0xFFFF) as u16,
            urp: (abi.th_urp & 0xFFFF) as u16,
            options: abi.th_options as u32,
        };
    }
}

pub fn raw_fill_icmp_header(args: &[MDataInf]) {
    let p = arg_compound_ptr::<IcmpHeaderAbi>(args, 1);
    if p.is_null() {
        return;
    }
    let abi = unsafe { ptr::read_unaligned(p) };
    if let Ok(mut st) = raw_state().lock() {
        st.icmp_hdr = IcmpHeaderWire {
            icmp_type: (abi.icmp_type & 0xFF) as u8,
            code: (abi.code & 0xFF) as u8,
            checksum: 0,
            seq: (abi.seq & 0xFFFF) as u16,
            id: (abi.id & 0xFFFF) as u16,
        };
    }
}

pub fn raw_recvfrom(args: &[MDataInf]) -> Vec<u8> {
    let timeout_ms = arg_opt_i32(args, 1).unwrap_or(1000);
    let Ok(st) = raw_state().lock() else {
        return Vec::new();
    };
    let Some(h) = st.handle.as_ref() else {
        return Vec::new();
    };
    h.recv_from(timeout_ms).unwrap_or_default()
}

pub fn raw_sendto(args: &[MDataInf]) -> bool {
    let host = arg_text_lossy(args, 1);
    if host.is_empty() {
        return false;
    }
    let port = (arg_opt_i32(args, 2).unwrap_or(0) & 0xFFFF) as u16;
    let timeout_ms = arg_opt_i32(args, 3);
    let user_payload = arg_send_payload(args, 4);

    let Ok(mut st) = raw_state().lock() else {
        return false;
    };
    if st.handle.is_none() {
        return false;
    }

    let wire_buf = if st.protocol == 6 || st.ip_hdr.proto == 6 {
        let mut ip = st.ip_hdr;
        let mut tcp = st.tcp_hdr;
        let pkt = build_ip_tcp_packet(&mut ip, &mut tcp, &user_payload);
        st.ip_hdr = ip;
        st.tcp_hdr = tcp;
        pkt
    } else if st.protocol == 1 {
        let mut icmp = st.icmp_hdr;
        let pkt = build_icmp_packet(&mut icmp, &user_payload);
        st.icmp_hdr = icmp;
        pkt
    } else {
        user_payload
    };

    st.handle
        .as_ref()
        .map(|h| h.send_to(&host, port, timeout_ms, &wire_buf))
        .unwrap_or(false)
}

unsafe fn write_ip_header_abi(dst: *mut IpHeaderAbi, parsed: Option<&ParsedIpHeader>) {
    let mut cur = ptr::read_unaligned(dst);
    if let Some(ip) = parsed {
        cur.h_lenver = ip.h_lenver as i32;
        cur.tos = ip.tos as i32;
        cur.total_len = ip.total_len as i32;
        cur.ident = ip.ident as i32;
        cur.frag_and_flags = ip.frag_and_flags as i32;
        cur.ttl = ip.ttl as i32;
        cur.proto = ip.proto as i32;
        cur.checksum = ip.checksum as i32;
        cur.options = ip.options;
        ptr::write_unaligned(dst, cur);
        replace_struct_text(ptr::addr_of_mut!((*dst).source_ip), Some(&ip.src_ip));
        replace_struct_text(ptr::addr_of_mut!((*dst).dest_ip), Some(&ip.dst_ip));
    } else {
        cur.h_lenver = 0;
        cur.tos = 0;
        cur.total_len = 0;
        cur.ident = 0;
        cur.frag_and_flags = 0;
        cur.ttl = 0;
        cur.proto = 0;
        cur.checksum = 0;
        cur.options = 0;
        ptr::write_unaligned(dst, cur);
        replace_struct_text(ptr::addr_of_mut!((*dst).source_ip), None);
        replace_struct_text(ptr::addr_of_mut!((*dst).dest_ip), None);
    }
}

pub fn raw_get_ip_header(args: &[MDataInf]) {
    let dst = arg_compound_ptr::<IpHeaderAbi>(args, 2);
    if dst.is_null() {
        return;
    }
    let parsed = arg_bin_slice(args, 1).and_then(parse_ip_header);
    unsafe {
        write_ip_header_abi(dst, parsed.as_ref());
    }
}

pub fn raw_get_tcp_header(args: &[MDataInf]) {
    let dst = arg_compound_ptr::<TcpHeaderAbi>(args, 2);
    if dst.is_null() {
        return;
    }
    let parsed = arg_bin_slice(args, 1).and_then(parse_tcp_header);
    let out = match parsed {
        Some(t) => TcpHeaderAbi {
            th_sport: t.sport as i32,
            th_dport: t.dport as i32,
            th_seq: t.seq as i32,
            th_ack: t.ack as i32,
            th_lenres: t.lenres as i32,
            th_flag: t.flag as i32,
            th_win: t.win as i32,
            th_sum: t.sum as i32,
            th_urp: t.urp as i32,
            th_options: t.options,
        },
        None => TcpHeaderAbi {
            th_sport: 0,
            th_dport: 0,
            th_seq: 0,
            th_ack: 0,
            th_lenres: 0,
            th_flag: 0,
            th_win: 0,
            th_sum: 0,
            th_urp: 0,
            th_options: 0,
        },
    };
    unsafe {
        ptr::write_unaligned(dst, out);
    }
}

pub fn raw_get_icmp_header(args: &[MDataInf]) {
    let dst = arg_compound_ptr::<IcmpHeaderAbi>(args, 2);
    if dst.is_null() {
        return;
    }
    let parsed = arg_bin_slice(args, 1).and_then(parse_icmp_header);
    let out = match parsed {
        Some(c) => IcmpHeaderAbi {
            icmp_type: c.icmp_type as i32,
            code: c.code as i32,
            checksum: c.checksum as i32,
            seq: c.seq as i32,
            id: c.id as i32,
        },
        None => IcmpHeaderAbi {
            icmp_type: 0,
            code: 0,
            checksum: 0,
            seq: 0,
            id: 0,
        },
    };
    unsafe {
        ptr::write_unaligned(dst, out);
    }
}

// ============================================================================
// ARP 协议 (ARP) 命令实现 (10..19)
// ============================================================================

pub fn arp_open_adapter(args: &[MDataInf]) -> bool {
    let idx = arg_opt_i32(args, 1).unwrap_or(1);
    let Ok(mut st) = arp_state().lock() else {
        return false;
    };
    st.adapter_idx = idx;
    if st.adapter.is_some() {
        return true;
    }
    if let Some(h) = ArpAdapterHandle::open(idx) {
        st.adapter = Some(h);
        true
    } else {
        false
    }
}

pub fn arp_set_adapter(args: &[MDataInf]) -> bool {
    let mode = arg_opt_i32(args, 1).unwrap_or(1);
    let buf_size = arg_opt_i32(args, 2).unwrap_or(1024);
    let timeout_ms = arg_opt_i32(args, 3).unwrap_or(100);
    let Ok(mut st) = arp_state().lock() else {
        return false;
    };
    let Some(adapter) = st.adapter.as_mut() else {
        return false;
    };
    adapter.configure(mode, buf_size, timeout_ms)
}

pub fn arp_close_adapter() {
    if let Ok(mut st) = arp_state().lock() {
        if let Some(adapter) = st.adapter.take() {
            adapter.close();
        }
    }
}

pub fn arp_fill_eth_header(args: &[MDataInf]) {
    let p = arg_compound_ptr::<EthHeaderAbi>(args, 1);
    if p.is_null() {
        return;
    }
    let abi = unsafe { ptr::read_unaligned(p) };
    let dst_text = unsafe { read_cstr_opt(abi.eh_dst) };
    let src_text = unsafe { read_cstr_opt(abi.eh_src) };
    let dst_mac = dst_text.as_deref().and_then(parse_mac).unwrap_or([0; 6]);
    let eth_type_be = ((abi.eh_type & 0xFFFF) as u16).to_be();

    if let Ok(mut st) = arp_state().lock() {
        let src_mac = src_text
            .as_deref()
            .and_then(parse_mac)
            .or_else(|| local_mac(st.adapter_idx))
            .unwrap_or([0; 6]);
        st.eth_hdr = EthHeaderWire {
            dst_mac,
            src_mac,
            eth_type_be,
        };
    }
}

pub fn arp_fill_arp_header(args: &[MDataInf]) {
    let p = arg_compound_ptr::<ArpHeaderAbi>(args, 1);
    if p.is_null() {
        return;
    }
    let abi = unsafe { ptr::read_unaligned(p) };
    let src_mac_text = unsafe { read_cstr_opt(abi.src_hw_addr) };
    let src_ip_text = unsafe { read_cstr_opt(abi.src_ip_addr) };
    let dst_mac_text = unsafe { read_cstr_opt(abi.des_hw_addr) };
    let dst_ip_text = unsafe { read_cstr_opt(abi.des_ip_addr) };

    if let Ok(mut st) = arp_state().lock() {
        let src_mac = src_mac_text
            .as_deref()
            .and_then(parse_mac)
            .or_else(|| local_mac(st.adapter_idx))
            .unwrap_or([0; 6]);
        let dst_mac = dst_mac_text
            .as_deref()
            .and_then(parse_mac)
            .unwrap_or([0; 6]);
        let src_ip = src_ip_text
            .as_deref()
            .and_then(parse_ipv4)
            .unwrap_or([0; 4]);
        let dst_ip = dst_ip_text
            .as_deref()
            .and_then(parse_ipv4)
            .unwrap_or([0; 4]);

        st.arp_hdr = ArpHeaderWire {
            hw_type_be: ((abi.hw_type & 0xFFFF) as u16).to_be(),
            prot_type_be: ((abi.prot_type & 0xFFFF) as u16).to_be(),
            hw_addr_size: (abi.hw_addr_size & 0xFF) as u8,
            prot_addr_size: (abi.prot_addr_size & 0xFF) as u8,
            opt_be: ((abi.opt & 0xFFFF) as u16).to_be(),
            src_mac,
            src_ip,
            dst_mac,
            dst_ip,
        };
    }
}

pub fn arp_send_packet(args: &[MDataInf]) -> bool {
    let count = arg_opt_i32(args, 1).unwrap_or(1).max(1);
    let Ok(mut st) = arp_state().lock() else {
        return false;
    };
    let frame = build_arp_frame(&st.eth_hdr, &st.arp_hdr);
    let Some(adapter) = st.adapter.as_mut() else {
        return false;
    };
    adapter.send_frame(&frame, count)
}

pub fn arp_recv_packet() -> Vec<u8> {
    let Ok(mut st) = arp_state().lock() else {
        return Vec::new();
    };
    let Some(adapter) = st.adapter.as_mut() else {
        return Vec::new();
    };
    adapter.recv_frame().unwrap_or_default()
}

pub fn arp_get_ip_header(args: &[MDataInf]) {
    let dst = arg_compound_ptr::<IpHeaderAbi>(args, 2);
    if dst.is_null() {
        return;
    }
    let parsed = arg_bin_slice(args, 1).and_then(parse_arp_ip_header);
    unsafe {
        write_ip_header_abi(dst, parsed.as_ref());
    }
}

pub fn arp_get_eth_header(args: &[MDataInf]) {
    let dst = arg_compound_ptr::<EthHeaderAbi>(args, 2);
    if dst.is_null() {
        return;
    }
    let parsed = arg_bin_slice(args, 1).and_then(parse_eth_header);
    unsafe {
        if let Some(eth) = parsed {
            replace_struct_text(ptr::addr_of_mut!((*dst).eh_dst), Some(&eth.dst_mac));
            replace_struct_text(ptr::addr_of_mut!((*dst).eh_src), Some(&eth.src_mac));
            ptr::write_unaligned(ptr::addr_of_mut!((*dst).eh_type), eth.eth_type as i32);
        } else {
            replace_struct_text(ptr::addr_of_mut!((*dst).eh_dst), None);
            replace_struct_text(ptr::addr_of_mut!((*dst).eh_src), None);
            ptr::write_unaligned(ptr::addr_of_mut!((*dst).eh_type), 0);
        }
    }
}

pub fn arp_get_arp_header(args: &[MDataInf]) {
    let dst = arg_compound_ptr::<ArpHeaderAbi>(args, 2);
    if dst.is_null() {
        return;
    }
    let parsed = arg_bin_slice(args, 1).and_then(parse_arp_header);
    unsafe {
        if let Some(a) = parsed {
            ptr::write_unaligned(ptr::addr_of_mut!((*dst).hw_type), a.hw_type as i32);
            ptr::write_unaligned(ptr::addr_of_mut!((*dst).prot_type), a.prot_type as i32);
            ptr::write_unaligned(ptr::addr_of_mut!((*dst).hw_addr_size), a.hw_addr_size as i32);
            ptr::write_unaligned(
                ptr::addr_of_mut!((*dst).prot_addr_size),
                a.prot_addr_size as i32,
            );
            ptr::write_unaligned(ptr::addr_of_mut!((*dst).opt), a.opt as i32);
            replace_struct_text(ptr::addr_of_mut!((*dst).src_hw_addr), Some(&a.src_mac));
            replace_struct_text(ptr::addr_of_mut!((*dst).src_ip_addr), Some(&a.src_ip));
            replace_struct_text(ptr::addr_of_mut!((*dst).des_hw_addr), Some(&a.dst_mac));
            replace_struct_text(ptr::addr_of_mut!((*dst).des_ip_addr), Some(&a.dst_ip));
        } else {
            ptr::write_unaligned(ptr::addr_of_mut!((*dst).hw_type), 0);
            ptr::write_unaligned(ptr::addr_of_mut!((*dst).prot_type), 0);
            ptr::write_unaligned(ptr::addr_of_mut!((*dst).hw_addr_size), 0);
            ptr::write_unaligned(ptr::addr_of_mut!((*dst).prot_addr_size), 0);
            ptr::write_unaligned(ptr::addr_of_mut!((*dst).opt), 0);
            replace_struct_text(ptr::addr_of_mut!((*dst).src_hw_addr), None);
            replace_struct_text(ptr::addr_of_mut!((*dst).src_ip_addr), None);
            replace_struct_text(ptr::addr_of_mut!((*dst).des_hw_addr), None);
            replace_struct_text(ptr::addr_of_mut!((*dst).des_ip_addr), None);
        }
    }
}

/// 进程/支持库卸载时主动释放残留句柄（由 `NL_FREE_LIB_DATA` 触发）。
pub fn shutdown_all() {
    let _ = raw_close();
    arp_close_adapter();
}

/// 供单元测试读取当前构造完成的待发 ARP 帧或 IP/TCP 报文。
#[cfg(test)]
pub fn debug_current_arp_frame() -> [u8; 60] {
    let st = arp_state().lock().unwrap();
    build_arp_frame(&st.eth_hdr, &st.arp_hdr)
}

#[cfg(test)]
pub fn debug_current_ip_tcp_packet(payload: &[u8]) -> Vec<u8> {
    let st = raw_state().lock().unwrap();
    let mut ip = st.ip_hdr;
    let mut tcp = st.tcp_hdr;
    build_ip_tcp_packet(&mut ip, &mut tcp, payload)
}

#[cfg(test)]
pub fn debug_current_icmp_packet(payload: &[u8]) -> Vec<u8> {
    let st = raw_state().lock().unwrap();
    let mut icmp = st.icmp_hdr;
    build_icmp_packet(&mut icmp, payload)
}
