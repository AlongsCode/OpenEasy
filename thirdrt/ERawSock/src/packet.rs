//! 原始套接字与 ARP 二层帧编解码、RFC 1071 校验和、MAC/IPv4 转换与 WinPcap `bpf_hdr` 兼容解包。

use std::net::Ipv4Addr;

pub const ETH_TYPE_IP: u16 = 0x0800;
pub const ETH_TYPE_ARP: u16 = 0x0806;

/// RFC 1071 16 位反码校验和（返回网络字节序 16 位值，与原版 `CheckSum` 完全一致）。
pub fn rfc1071_checksum(data: &[u8]) -> u16 {
    let mut sum: u32 = 0;
    let mut i = 0;
    while i + 1 < data.len() {
        let word = u16::from_ne_bytes([data[i], data[i + 1]]) as u32;
        sum = sum.wrapping_add(word);
        i += 2;
    }
    if i < data.len() {
        sum = sum.wrapping_add(data[i] as u32);
    }
    while (sum >> 16) != 0 {
        sum = (sum & 0xFFFF) + (sum >> 16);
    }
    !(sum as u16)
}

/// 解析 MAC 地址文本，兼容原版 `AA-BB-CC-DD-EE-FF`、冒号 `AA:BB:CC:DD:EE:FF` 与无分隔 `aabbccddeeff`。
pub fn parse_mac(s: &str) -> Option<[u8; 6]> {
    let trimmed = s.trim();
    if trimmed.is_empty() {
        return None;
    }
    let hex_only: Vec<u8> = trimmed
        .bytes()
        .filter(|&b| b != b'-' && b != b':' && b != b' ')
        .collect();
    if hex_only.len() != 12 {
        return None;
    }
    let mut out = [0u8; 6];
    for i in 0..6 {
        let hi = hex_nibble(hex_only[i * 2])?;
        let lo = hex_nibble(hex_only[i * 2 + 1])?;
        out[i] = (hi << 4) | lo;
    }
    Some(out)
}

#[inline]
fn hex_nibble(b: u8) -> Option<u8> {
    match b {
        b'0'..=b'9' => Some(b - b'0'),
        b'a'..=b'f' => Some(b - b'a' + 10),
        b'A'..=b'F' => Some(b - b'A' + 10),
        _ => None,
    }
}

/// 格式化 6 字节 MAC 为大写短横线格式 `AA-BB-CC-DD-EE-FF`（对齐原版 `MacToStr`）。
pub fn format_mac(mac: &[u8; 6]) -> String {
    format!(
        "{:02X}-{:02X}-{:02X}-{:02X}-{:02X}-{:02X}",
        mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]
    )
}

/// 解析 IPv4 字符串为 4 字节网络字节序数组。
pub fn parse_ipv4(s: &str) -> Option<[u8; 4]> {
    s.trim().parse::<Ipv4Addr>().ok().map(|ip| ip.octets())
}

/// 格式化 4 字节 IPv4 为点分十进制文本。
pub fn format_ipv4(ip: [u8; 4]) -> String {
    Ipv4Addr::from(ip).to_string()
}

/// 24 字节原版 IPv4 报头（标准 20 字节 + 4 字节选项填充，字段均为网络字节序存储）。
#[derive(Debug, Clone, Copy, Default, PartialEq, Eq)]
pub struct IpHeaderWire {
    pub h_lenver: u8,
    pub tos: u8,
    pub total_len_be: u16,
    pub ident: u16,
    pub frag_and_flags: u16,
    pub ttl: u8,
    pub proto: u8,
    pub checksum: u16,
    pub src_ip: [u8; 4],
    pub dst_ip: [u8; 4],
    pub options: u32,
}

impl IpHeaderWire {
    pub fn to_bytes(&self) -> [u8; 24] {
        let mut buf = [0u8; 24];
        buf[0] = self.h_lenver;
        buf[1] = self.tos;
        buf[2..4].copy_from_slice(&self.total_len_be.to_ne_bytes());
        buf[4..6].copy_from_slice(&self.ident.to_ne_bytes());
        buf[6..8].copy_from_slice(&self.frag_and_flags.to_ne_bytes());
        buf[8] = self.ttl;
        buf[9] = self.proto;
        buf[10..12].copy_from_slice(&self.checksum.to_ne_bytes());
        buf[12..16].copy_from_slice(&self.src_ip);
        buf[16..20].copy_from_slice(&self.dst_ip);
        buf[20..24].copy_from_slice(&self.options.to_ne_bytes());
        buf
    }
}

/// 24 字节原版 TCP 报头（标准 20 字节 + 4 字节选项填充）。
#[derive(Debug, Clone, Copy, Default, PartialEq, Eq)]
pub struct TcpHeaderWire {
    pub sport_be: u16,
    pub dport_be: u16,
    pub seq_be: u32,
    pub ack: u32,
    pub lenres: u8,
    pub flag: u8,
    pub win_be: u16,
    pub sum: u16,
    pub urp: u16,
    pub options: u32,
}

impl TcpHeaderWire {
    pub fn to_bytes(&self) -> [u8; 24] {
        let mut buf = [0u8; 24];
        buf[0..2].copy_from_slice(&self.sport_be.to_ne_bytes());
        buf[2..4].copy_from_slice(&self.dport_be.to_ne_bytes());
        buf[4..8].copy_from_slice(&self.seq_be.to_ne_bytes());
        buf[8..12].copy_from_slice(&self.ack.to_ne_bytes());
        buf[12] = self.lenres;
        buf[13] = self.flag;
        buf[14..16].copy_from_slice(&self.win_be.to_ne_bytes());
        buf[16..18].copy_from_slice(&self.sum.to_ne_bytes());
        buf[18..20].copy_from_slice(&self.urp.to_ne_bytes());
        buf[20..24].copy_from_slice(&self.options.to_ne_bytes());
        buf
    }
}

/// 8 字节 ICMP 报头（保持原版字段顺序：`type, code, checksum, seq, id`）。
#[derive(Debug, Clone, Copy, Default, PartialEq, Eq)]
pub struct IcmpHeaderWire {
    pub icmp_type: u8,
    pub code: u8,
    pub checksum: u16,
    pub seq: u16,
    pub id: u16,
}

impl IcmpHeaderWire {
    pub fn to_bytes(&self) -> [u8; 8] {
        let mut buf = [0u8; 8];
        buf[0] = self.icmp_type;
        buf[1] = self.code;
        buf[2..4].copy_from_slice(&self.checksum.to_ne_bytes());
        buf[4..6].copy_from_slice(&self.seq.to_ne_bytes());
        buf[6..8].copy_from_slice(&self.id.to_ne_bytes());
        buf
    }
}

/// 14 字节以太网帧头。
#[derive(Debug, Clone, Copy, Default, PartialEq, Eq)]
pub struct EthHeaderWire {
    pub dst_mac: [u8; 6],
    pub src_mac: [u8; 6],
    pub eth_type_be: u16,
}

impl EthHeaderWire {
    pub fn to_bytes(&self) -> [u8; 14] {
        let mut buf = [0u8; 14];
        buf[0..6].copy_from_slice(&self.dst_mac);
        buf[6..12].copy_from_slice(&self.src_mac);
        buf[12..14].copy_from_slice(&self.eth_type_be.to_ne_bytes());
        buf
    }
}

/// 28 字节标准以太网/IPv4 ARP 报文头。
#[derive(Debug, Clone, Copy, Default, PartialEq, Eq)]
pub struct ArpHeaderWire {
    pub hw_type_be: u16,
    pub prot_type_be: u16,
    pub hw_addr_size: u8,
    pub prot_addr_size: u8,
    pub opt_be: u16,
    pub src_mac: [u8; 6],
    pub src_ip: [u8; 4],
    pub dst_mac: [u8; 6],
    pub dst_ip: [u8; 4],
}

impl ArpHeaderWire {
    pub fn to_bytes(&self) -> [u8; 28] {
        let mut buf = [0u8; 28];
        buf[0..2].copy_from_slice(&self.hw_type_be.to_ne_bytes());
        buf[2..4].copy_from_slice(&self.prot_type_be.to_ne_bytes());
        buf[4] = self.hw_addr_size;
        buf[5] = self.prot_addr_size;
        buf[6..8].copy_from_slice(&self.opt_be.to_ne_bytes());
        buf[8..14].copy_from_slice(&self.src_mac);
        buf[14..18].copy_from_slice(&self.src_ip);
        buf[18..24].copy_from_slice(&self.dst_mac);
        buf[24..28].copy_from_slice(&self.dst_ip);
        buf
    }
}

/// 组装 `[IP头 24B][TCP头 24B][payload]` 并自动回填 TCP 伪首部校验和与 IP 校验和。
pub fn build_ip_tcp_packet(
    ip: &mut IpHeaderWire,
    tcp: &mut TcpHeaderWire,
    payload: &[u8],
) -> Vec<u8> {
    let tcp_len = 24 + payload.len();
    let total_len = 24 + tcp_len;
    ip.total_len_be = (total_len as u16).to_be();

    // 1. TCP 伪首部 (12B) + TCP 头 (24B) + 负载 计算 TCP 校验和
    tcp.sum = 0;
    let mut pseudo = Vec::with_capacity(12 + tcp_len);
    pseudo.extend_from_slice(&ip.src_ip);
    pseudo.extend_from_slice(&ip.dst_ip);
    pseudo.push(0);
    pseudo.push(6); // IPPROTO_TCP
    pseudo.extend_from_slice(&(tcp_len as u16).to_be_bytes());
    pseudo.extend_from_slice(&tcp.to_bytes());
    pseudo.extend_from_slice(payload);
    tcp.sum = rfc1071_checksum(&pseudo);

    // 2. 组装完整 IP + TCP + payload 并计算 IP 首部校验和
    ip.checksum = 0;
    let mut pkt = Vec::with_capacity(total_len);
    pkt.extend_from_slice(&ip.to_bytes());
    pkt.extend_from_slice(&tcp.to_bytes());
    pkt.extend_from_slice(payload);
    ip.checksum = rfc1071_checksum(&pkt[..24]);
    pkt[10..12].copy_from_slice(&ip.checksum.to_ne_bytes());
    pkt
}

/// 组装 `[ICMP头 8B][payload]` 并自动回填 ICMP 校验和。
pub fn build_icmp_packet(icmp: &mut IcmpHeaderWire, payload: &[u8]) -> Vec<u8> {
    icmp.checksum = 0;
    let mut pkt = Vec::with_capacity(8 + payload.len());
    pkt.extend_from_slice(&icmp.to_bytes());
    pkt.extend_from_slice(payload);
    icmp.checksum = rfc1071_checksum(&pkt);
    pkt[2..4].copy_from_slice(&icmp.checksum.to_ne_bytes());
    pkt
}

/// 组装 60 字节标准最小以太网 ARP 帧（14B 以太网头 + 28B ARP 头 + 18B 零填充）。
pub fn build_arp_frame(eth: &EthHeaderWire, arp: &ArpHeaderWire) -> [u8; 60] {
    let mut frame = [0u8; 60];
    frame[0..14].copy_from_slice(&eth.to_bytes());
    frame[14..42].copy_from_slice(&arp.to_bytes());
    frame
}

/// 解析后的 IPv4 报头字段（主机字节序，用于写回易语言 `IP报头` 结构）。
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ParsedIpHeader {
    pub h_lenver: u8,
    pub tos: u8,
    pub total_len: u16,
    pub ident: u16,
    pub frag_and_flags: u16,
    pub ttl: u8,
    pub proto: u8,
    pub checksum: u16,
    pub src_ip: String,
    pub dst_ip: String,
    pub options: i32,
}

pub fn parse_ip_header(pkt: &[u8]) -> Option<ParsedIpHeader> {
    if pkt.len() < 20 {
        return None;
    }
    let options = if pkt.len() >= 24 {
        i32::from_ne_bytes([pkt[20], pkt[21], pkt[22], pkt[23]])
    } else {
        0
    };
    Some(ParsedIpHeader {
        h_lenver: pkt[0],
        tos: pkt[1],
        total_len: u16::from_be_bytes([pkt[2], pkt[3]]),
        ident: u16::from_ne_bytes([pkt[4], pkt[5]]),
        frag_and_flags: u16::from_ne_bytes([pkt[6], pkt[7]]),
        ttl: pkt[8],
        proto: pkt[9],
        checksum: u16::from_ne_bytes([pkt[10], pkt[11]]),
        src_ip: format_ipv4([pkt[12], pkt[13], pkt[14], pkt[15]]),
        dst_ip: format_ipv4([pkt[16], pkt[17], pkt[18], pkt[19]]),
        options,
    })
}

/// 解析后的 TCP 报头字段（主机字节序，对齐原版 `fnGetTCPHeader`）。
#[derive(Debug, Clone, Copy, Default, PartialEq, Eq)]
pub struct ParsedTcpHeader {
    pub sport: u16,
    pub dport: u16,
    pub seq: u32,
    pub ack: u32,
    pub lenres: u8,
    pub flag: u8,
    pub win: u16,
    pub sum: u16,
    pub urp: u16,
    pub options: i32,
}

pub fn parse_tcp_header(ip_pkt: &[u8]) -> Option<ParsedTcpHeader> {
    if ip_pkt.len() < 20 || ip_pkt[9] != 6 {
        return None;
    }
    let ihl = ((ip_pkt[0] & 0x0F) as usize) * 4;
    if ihl < 20 || ip_pkt.len() < ihl + 20 {
        return None;
    }
    let t = &ip_pkt[ihl..];
    let options = if t.len() >= 24 {
        i32::from_ne_bytes([t[20], t[21], t[22], t[23]])
    } else {
        0
    };
    Some(ParsedTcpHeader {
        sport: u16::from_be_bytes([t[0], t[1]]),
        dport: u16::from_be_bytes([t[2], t[3]]),
        seq: u32::from_be_bytes([t[4], t[5], t[6], t[7]]),
        ack: u32::from_ne_bytes([t[8], t[9], t[10], t[11]]),
        lenres: t[12],
        flag: t[13],
        win: u16::from_be_bytes([t[14], t[15]]),
        sum: u16::from_ne_bytes([t[16], t[17]]),
        urp: u16::from_ne_bytes([t[18], t[19]]),
        options,
    })
}

/// 解析后的 ICMP 报头字段（对齐原版 `fnGetICMPHeader`）。
#[derive(Debug, Clone, Copy, Default, PartialEq, Eq)]
pub struct ParsedIcmpHeader {
    pub icmp_type: u8,
    pub code: u8,
    pub checksum: u16,
    pub seq: u16,
    pub id: u16,
}

pub fn parse_icmp_header(ip_pkt: &[u8]) -> Option<ParsedIcmpHeader> {
    if ip_pkt.len() < 20 || ip_pkt[9] != 1 {
        return None;
    }
    let ihl = ((ip_pkt[0] & 0x0F) as usize) * 4;
    if ihl < 20 || ip_pkt.len() < ihl + 8 {
        return None;
    }
    let c = &ip_pkt[ihl..];
    Some(ParsedIcmpHeader {
        icmp_type: c[0],
        code: c[1],
        checksum: u16::from_ne_bytes([c[2], c[3]]),
        seq: u16::from_ne_bytes([c[4], c[5]]),
        id: u16::from_ne_bytes([c[6], c[7]]),
    })
}

/// 自动识别并提取以太网帧：
/// - 兼容 Windows WinPcap / Npcap `PacketReceivePacket` 带 `bpf_hdr` 前缀（`bh_hdrlen` 在偏移 16..18）；
/// - 同时兼容 Linux `AF_PACKET` 及用户手工构造的裸以太网帧。
pub fn extract_eth_frame(raw: &[u8]) -> Option<&[u8]> {
    if raw.len() >= 20 {
        let caplen = u32::from_ne_bytes([raw[8], raw[9], raw[10], raw[11]]) as usize;
        let datalen = u32::from_ne_bytes([raw[12], raw[13], raw[14], raw[15]]) as usize;
        let hdrlen = u16::from_ne_bytes([raw[16], raw[17]]) as usize;
        if (18..=64).contains(&hdrlen)
            && caplen >= 14
            && caplen <= datalen
            && hdrlen.saturating_add(caplen) <= raw.len()
        {
            return Some(&raw[hdrlen..hdrlen + caplen]);
        }
    }
    if raw.len() >= 14 {
        Some(raw)
    } else {
        None
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ParsedEthHeader {
    pub dst_mac: String,
    pub src_mac: String,
    pub eth_type: u16,
}

pub fn parse_eth_header(raw: &[u8]) -> Option<ParsedEthHeader> {
    let eth = extract_eth_frame(raw)?;
    if eth.len() < 14 {
        return None;
    }
    let dst: [u8; 6] = eth[0..6].try_into().ok()?;
    let src: [u8; 6] = eth[6..12].try_into().ok()?;
    let eth_type = u16::from_be_bytes([eth[12], eth[13]]);
    Some(ParsedEthHeader {
        dst_mac: format_mac(&dst),
        src_mac: format_mac(&src),
        eth_type,
    })
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ParsedArpHeader {
    pub hw_type: u16,
    pub prot_type: u16,
    pub hw_addr_size: u8,
    pub prot_addr_size: u8,
    pub opt: u16,
    pub src_mac: String,
    pub src_ip: String,
    pub dst_mac: String,
    pub dst_ip: String,
}

pub fn parse_arp_header(raw: &[u8]) -> Option<ParsedArpHeader> {
    let eth = extract_eth_frame(raw)?;
    if eth.len() < 42 {
        return None;
    }
    let eth_type = u16::from_be_bytes([eth[12], eth[13]]);
    if eth_type != ETH_TYPE_ARP {
        return None;
    }
    let a = &eth[14..42];
    let src_mac: [u8; 6] = a[8..14].try_into().ok()?;
    let dst_mac: [u8; 6] = a[18..24].try_into().ok()?;
    Some(ParsedArpHeader {
        hw_type: u16::from_be_bytes([a[0], a[1]]),
        prot_type: u16::from_be_bytes([a[2], a[3]]),
        hw_addr_size: a[4],
        prot_addr_size: a[5],
        opt: u16::from_be_bytes([a[6], a[7]]),
        src_mac: format_mac(&src_mac),
        src_ip: format_ipv4([a[14], a[15], a[16], a[17]]),
        dst_mac: format_mac(&dst_mac),
        dst_ip: format_ipv4([a[24], a[25], a[26], a[27]]),
    })
}

pub fn parse_arp_ip_header(raw: &[u8]) -> Option<ParsedIpHeader> {
    let eth = extract_eth_frame(raw)?;
    if eth.len() < 34 {
        return None;
    }
    let eth_type = u16::from_be_bytes([eth[12], eth[13]]);
    if eth_type != ETH_TYPE_IP {
        return None;
    }
    parse_ip_header(&eth[14..])
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn mac_parse_and_format_variants() {
        assert_eq!(
            parse_mac("FF-FF-FF-FF-FF-FF"),
            Some([0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF])
        );
        assert_eq!(
            parse_mac("00:1a:2b:3c:4d:5e"),
            Some([0x00, 0x1A, 0x2B, 0x3C, 0x4D, 0x5E])
        );
        assert_eq!(
            parse_mac("ffffffffffff"),
            Some([0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF])
        );
        assert_eq!(
            format_mac(&[0x00, 0x1A, 0x2B, 0x3C, 0x4D, 0x5E]),
            "00-1A-2B-3C-4D-5E"
        );
    }

    #[test]
    fn rfc1071_checksum_known_ip_header() {
        // RFC 1071 classic IPv4 header (checksum bytes 10..12 = 0xB8, 0x61)
        let mut hdr: [u8; 20] = [
            0x45, 0x00, 0x00, 0x73, 0x00, 0x00, 0x40, 0x00, 0x40, 0x11, 0x00, 0x00, 0xC0, 0xA8,
            0x00, 0x01, 0xC0, 0xA8, 0x00, 0xC7,
        ];
        let csum = rfc1071_checksum(&hdr);
        hdr[10..12].copy_from_slice(&csum.to_ne_bytes());
        assert_eq!([hdr[10], hdr[11]], [0xB8, 0x61]);
        // Verifying complete header with checksum yields 0
        assert_eq!(rfc1071_checksum(&hdr), 0);
    }

    #[test]
    fn ip_tcp_and_icmp_build_parse_roundtrip() {
        let mut ip = IpHeaderWire {
            h_lenver: 0x46,
            tos: 0,
            total_len_be: 48u16.to_be(),
            ident: 1,
            frag_and_flags: 0,
            ttl: 128,
            proto: 6,
            checksum: 0,
            src_ip: [192, 168, 1, 10],
            dst_ip: [192, 168, 1, 20],
            options: 0,
        };
        let mut tcp = TcpHeaderWire {
            sport_be: 12345u16.to_be(),
            dport_be: 80u16.to_be(),
            seq_be: 0x1234_5678u32.to_be(),
            ack: 0,
            lenres: 0x60,
            flag: 2,
            win_be: 512u16.to_be(),
            sum: 0,
            urp: 0,
            options: 0,
        };
        let pkt = build_ip_tcp_packet(&mut ip, &mut tcp, b"SYN-DATA");
        assert_eq!(pkt.len(), 56);
        assert_eq!(rfc1071_checksum(&pkt[..24]), 0);

        let pip = parse_ip_header(&pkt).unwrap();
        assert_eq!(pip.src_ip, "192.168.1.10");
        assert_eq!(pip.dst_ip, "192.168.1.20");
        assert_eq!(pip.total_len, 56);
        assert_eq!(pip.proto, 6);

        let ptcp = parse_tcp_header(&pkt).unwrap();
        assert_eq!(ptcp.sport, 12345);
        assert_eq!(ptcp.dport, 80);
        assert_eq!(ptcp.seq, 0x1234_5678);
        assert_eq!(ptcp.flag, 2);
        assert_eq!(ptcp.win, 512);

        let mut icmp = IcmpHeaderWire {
            icmp_type: 8,
            code: 0,
            checksum: 0,
            seq: 7,
            id: 42,
        };
        let ipayload = build_icmp_packet(&mut icmp, b"ping");
        assert_eq!(rfc1071_checksum(&ipayload), 0);

        // Wrap ICMP inside a 20-byte IPv4 header
        let mut ip_icmp = vec![0u8; 20];
        ip_icmp[0] = 0x45;
        ip_icmp[9] = 1;
        ip_icmp.extend_from_slice(&ipayload);
        let picmp = parse_icmp_header(&ip_icmp).unwrap();
        assert_eq!(picmp.icmp_type, 8);
        assert_eq!(picmp.seq, 7);
        assert_eq!(picmp.id, 42);
    }

    #[test]
    fn arp_frame_parse_raw_and_winpcap_bpf_hdr() {
        let eth = EthHeaderWire {
            dst_mac: [0xFF; 6],
            src_mac: [0x11, 0x22, 0x33, 0x44, 0x55, 0x66],
            eth_type_be: ETH_TYPE_ARP.to_be(),
        };
        let arp = ArpHeaderWire {
            hw_type_be: 1u16.to_be(),
            prot_type_be: ETH_TYPE_IP.to_be(),
            hw_addr_size: 6,
            prot_addr_size: 4,
            opt_be: 1u16.to_be(),
            src_mac: [0x11, 0x22, 0x33, 0x44, 0x55, 0x66],
            src_ip: [10, 0, 0, 2],
            dst_mac: [0x00; 6],
            dst_ip: [10, 0, 0, 1],
        };
        let frame = build_arp_frame(&eth, &arp);
        assert_eq!(frame.len(), 60);

        // 1) Raw Ethernet frame (Linux AF_PACKET / manual buffer)
        let pe = parse_eth_header(&frame).unwrap();
        assert_eq!(pe.dst_mac, "FF-FF-FF-FF-FF-FF");
        assert_eq!(pe.src_mac, "11-22-33-44-55-66");
        assert_eq!(pe.eth_type, ETH_TYPE_ARP);

        let pa = parse_arp_header(&frame).unwrap();
        assert_eq!(pa.hw_type, 1);
        assert_eq!(pa.prot_type, ETH_TYPE_IP);
        assert_eq!(pa.opt, 1);
        assert_eq!(pa.src_ip, "10.0.0.2");
        assert_eq!(pa.dst_ip, "10.0.0.1");

        // 2) WinPcap bpf_hdr prefixed frame (hdrlen = 20, caplen = 60, datalen = 60)
        let mut bpf = vec![0u8; 20];
        bpf[8..12].copy_from_slice(&60u32.to_ne_bytes());
        bpf[12..16].copy_from_slice(&60u32.to_ne_bytes());
        bpf[16..18].copy_from_slice(&20u16.to_ne_bytes());
        bpf.extend_from_slice(&frame);

        let pe2 = parse_eth_header(&bpf).unwrap();
        assert_eq!(pe2, pe);
        let pa2 = parse_arp_header(&bpf).unwrap();
        assert_eq!(pa2, pa);
    }
}
