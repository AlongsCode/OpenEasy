//! 支持库命令表（按原库 0..N-1 顺序注册）。

pub mod class_raw_socket_fn_create_socket;
pub mod class_raw_socket_fn_close_socket;
pub mod class_raw_socket_fn_fill_ip_header;
pub mod class_raw_socket_fn_fill_tcp_header;
pub mod class_raw_socket_fn_fill_icmp_header;
pub mod class_raw_socket_fnrecvfrom;
pub mod class_raw_socket_fnsendto;
pub mod class_raw_socket_fn_get_ip_header;
pub mod class_raw_socket_fn_get_tcp_header;
pub mod class_raw_socket_fn_get_icmp_header;
pub mod class_arp_fn_open_adapter;
pub mod class_arp_fn_set_adapter;
pub mod class_arp_fn_close_adapter;
pub mod class_arp_fn_fill_eth_header;
pub mod class_arp_fn_fill_arp_header;
pub mod class_arp_fn_send_arp_packet;
pub mod class_arp_fn_recv_arp_packet;
pub mod class_arp_fn_get_arp_ip_header;
pub mod class_arp_fn_get_eth_header;
pub mod class_arp_fn_get_arp_header;

pub const COMMANDS: [edk::CmdEntry; 20] = [
    class_raw_socket_fn_create_socket::CMD,
    class_raw_socket_fn_close_socket::CMD,
    class_raw_socket_fn_fill_ip_header::CMD,
    class_raw_socket_fn_fill_tcp_header::CMD,
    class_raw_socket_fn_fill_icmp_header::CMD,
    class_raw_socket_fnrecvfrom::CMD,
    class_raw_socket_fnsendto::CMD,
    class_raw_socket_fn_get_ip_header::CMD,
    class_raw_socket_fn_get_tcp_header::CMD,
    class_raw_socket_fn_get_icmp_header::CMD,
    class_arp_fn_open_adapter::CMD,
    class_arp_fn_set_adapter::CMD,
    class_arp_fn_close_adapter::CMD,
    class_arp_fn_fill_eth_header::CMD,
    class_arp_fn_fill_arp_header::CMD,
    class_arp_fn_send_arp_packet::CMD,
    class_arp_fn_recv_arp_packet::CMD,
    class_arp_fn_get_arp_ip_header::CMD,
    class_arp_fn_get_eth_header::CMD,
    class_arp_fn_get_arp_header::CMD,
];
