//! 支持库自定义数据类型表（按原库 0..N-1 顺序注册）。

pub mod raw_socket;
pub mod arp;
pub mod ip_header;
pub mod tcp_header;
pub mod icmp_header;
pub mod eth_header;
pub mod arp_header;
pub mod protocol;
pub mod arp_const;

#[allow(dead_code)]
pub static TYPES: [edk::abi::LibDataTypeInfo; 9] = [
    raw_socket::TYPE_INFO,
    arp::TYPE_INFO,
    ip_header::TYPE_INFO,
    tcp_header::TYPE_INFO,
    icmp_header::TYPE_INFO,
    eth_header::TYPE_INFO,
    arp_header::TYPE_INFO,
    protocol::TYPE_INFO,
    arp_const::TYPE_INFO,
];
