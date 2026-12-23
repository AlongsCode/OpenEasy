//! 网络通讯支持库二（ERawSock）入口与元数据注册（动态 .fne 与静态 _static.lib / .a 同源编译）。
//!
//! 基于纯 Rust 跨平台实现原始套接字（Win32/Win64 Winsock2 + Linux POSIX `SOCK_RAW`）与
//! 二层 ARP 帧收发（Windows 动态加载 Npcap/WinPcap `Packet.dll` + Linux 原生 `AF_PACKET`），
//! 完整兼容原版 20 条命令、9 个数据类型与 Win32/Win64/Linux x64 记录体布局。

pub mod commands;
pub mod constants;
pub mod packet;
pub mod platform;
pub mod runtime;
pub mod state;
pub mod types;

fn erawsock_on_notify(
    msg: edk::abi::NotifyLib,
    _p1: edk::abi::NotifyParam,
    _p2: edk::abi::NotifyParam,
) -> edk::abi::NotifyRet {
    if msg == edk::abi::NotifyLib::FREE_LIB_DATA {
        state::shutdown_all();
        return 0;
    }
    edk::abi::notify_result::ERR
}

edk::edk_scaffold_library! {
    notify_name: "erawsock_ProcessNotifyLib",
    guid: "0166C2B421554aae940E6F74D9EEAE99",
    name: "网络通讯支持库二",
    version: (2, 0, 4),
    rq_sys_ver: (3, 0),
    rq_krnl_ver: (3, 7),
    explain: "本支持库实现了对原始套接字和ARP协议的支持。通过原始套接字，我们可以更加自如地控制多种协议，而且能够对网络底层的传输机制进行控制；ARP（地址解析协议），就是将网络层（IP层，也就是相当于ISO OSI 的第三层）地址解析为数据连接层（MAC层，也就是相当于ISO OSI的第二层）的MAC地址。",
    state: edk::abi::LibState(edk::abi::LibState::OS_WIN.raw() | edk::abi::LibState::OS_LINUX.raw()),
    author: "大有吴涛易语言软件公司",
    zip_code: "116001",
    address: "辽宁省大连市中山区人民路55号亚太国际金融中心",
    photo: "+86(0411)39895831",
    fax: "+86(0411)39895834",
    email: "service@dywt.com.cn",
    home_page: "http://www.eyuyan.com",
    other: "祝您一帆风顺，心想事成！",
    depend_libs: ["user32.lib", "gdi32.lib", "comctl32.lib", "ws2_32.lib", "userenv.lib", "bcrypt.lib", "ntdll.lib", "synchronization.lib", "advapi32.lib", "IPHlpApi.lib"],
    commands: commands::COMMANDS,
    data_types: types::TYPES,
    on_notify: erawsock_on_notify,
}

#[cfg(test)]
mod abi_tests {
    use core::ffi::{c_char, c_void, CStr};
    use core::mem;
    use core::ptr;
    use std::alloc::{alloc_zeroed, dealloc, Layout};
    use std::collections::HashMap;
    use std::sync::{Mutex, OnceLock};

    use edk::abi::*;

    use crate::packet::{ETH_TYPE_ARP, ETH_TYPE_IP};
    use crate::runtime::{ArpHeaderAbi, EthHeaderAbi, IcmpHeaderAbi, IpHeaderAbi, TcpHeaderAbi};

    static MOCK_HEAP: OnceLock<Mutex<HashMap<usize, Layout>>> = OnceLock::new();

    unsafe extern "system" fn mock_notify_sys(
        msg: NotifySys,
        p1: NotifyParam,
        _p2: NotifyParam,
    ) -> NotifyRet {
        let heap = MOCK_HEAP.get_or_init(|| Mutex::new(HashMap::new()));
        if msg == NotifySys::NRS_MALLOC {
            let sz = p1.max(1);
            let layout = Layout::from_size_align(sz, 8).unwrap();
            let ptr = alloc_zeroed(layout);
            if !ptr.is_null() {
                heap.lock().unwrap().insert(ptr as usize, layout);
            }
            return ptr as NotifyRet;
        }
        if msg == NotifySys::NRS_MFREE {
            if let Some(layout) = heap.lock().unwrap().remove(&p1) {
                dealloc(p1 as *mut u8, layout);
            }
            return 1;
        }
        0
    }

    fn make_compound_arg<T>(p: *mut T, dt: DataType) -> MDataInf {
        let mut a = MDataInf::zeroed();
        a.dt_data_type = dt;
        a.value.compound_data = p as *mut c_void;
        a
    }

    fn make_bin_arg(ptr_bin: *mut u8) -> MDataInf {
        let mut a = MDataInf::zeroed();
        a.dt_data_type = SDT_BIN;
        a.value.bin_ptr = ptr_bin;
        a
    }

    #[test]
    fn metadata_and_struct_sizes_match_easycl_abi() {
        assert_eq!(crate::commands::COMMANDS.len(), 20);
        assert_eq!(crate::types::TYPES.len(), 9);
        assert_eq!(crate::types::TYPES[0].cmd_count, 10);
        assert_eq!(crate::types::TYPES[0].element_count, 0);
        assert_eq!(crate::types::TYPES[1].cmd_count, 10);
        assert_eq!(crate::types::TYPES[1].element_count, 0);

        let ptr_sz = mem::size_of::<usize>();
        assert_eq!(mem::size_of::<IpHeaderAbi>(), 9 * 4 + 2 * ptr_sz);
        assert_eq!(mem::size_of::<TcpHeaderAbi>(), 10 * 4);
        assert_eq!(mem::size_of::<IcmpHeaderAbi>(), 5 * 4);
        assert_eq!(mem::size_of::<EthHeaderAbi>(), 2 * ptr_sz + 4);
        assert_eq!(mem::size_of::<ArpHeaderAbi>(), 5 * 4 + 4 * ptr_sz);
    }

    #[test]
    fn edk_abi_raw_headers_fill_and_parse_roundtrip() {
        edk::host::set_notify_sys(Some(mock_notify_sys));
        let dummy_self = MDataInf::zeroed();
        let mut ret = MDataInf::zeroed();

        let src_ip = b"192.168.88.10\0";
        let dst_ip = b"192.168.88.20\0";
        let mut ip_in = IpHeaderAbi {
            h_lenver: 0, // 自动默认 0x46
            tos: 0,
            total_len: 0,
            ident: 123,
            frag_and_flags: 0,
            ttl: 64,
            proto: 6,
            checksum: 0,
            source_ip: src_ip.as_ptr() as *mut c_char,
            dest_ip: dst_ip.as_ptr() as *mut c_char,
            options: 0x0102_0304,
        };
        let mut tcp_in = TcpHeaderAbi {
            th_sport: 8080,
            th_dport: 443,
            th_seq: 0x2233_4455,
            th_ack: 99,
            th_lenres: 0, // 自动默认 0x60
            th_flag: 0,   // 自动默认 SYN(2)
            th_win: 0,    // 自动默认 512
            th_sum: 0,
            th_urp: 0,
            th_options: 0,
        };

        unsafe {
            // FillIPHeader (cmd 2) + FillTCPHeader (cmd 3)
            let mut a_ip = [dummy_self, make_compound_arg(&mut ip_in, 0x0001_0003)];
            (crate::commands::COMMANDS[2].func)(&mut ret, 2, a_ip.as_mut_ptr());

            let mut a_tcp = [dummy_self, make_compound_arg(&mut tcp_in, 0x0001_0004)];
            (crate::commands::COMMANDS[3].func)(&mut ret, 2, a_tcp.as_mut_ptr());

            let pkt = crate::state::debug_current_ip_tcp_packet(b"HELLO");
            let bin = edk::host::clone_bin(&pkt);

            // GetIPHeader (cmd 7) + GetTCPHeader (cmd 8)
            let mut ip_out: IpHeaderAbi = mem::zeroed();
            let mut g_ip = [
                dummy_self,
                make_bin_arg(bin),
                make_compound_arg(&mut ip_out, 0x0001_0003),
            ];
            (crate::commands::COMMANDS[7].func)(&mut ret, 3, g_ip.as_mut_ptr());
            assert_eq!({ ip_out.h_lenver }, 0x46);
            assert_eq!({ ip_out.ttl }, 64);
            assert_eq!({ ip_out.proto }, 6);
            assert_eq!({ ip_out.total_len }, pkt.len() as i32);
            assert_eq!(CStr::from_ptr(ip_out.source_ip).to_bytes(), b"192.168.88.10");
            assert_eq!(CStr::from_ptr(ip_out.dest_ip).to_bytes(), b"192.168.88.20");
            edk::host::free(ip_out.source_ip as *mut c_void);
            edk::host::free(ip_out.dest_ip as *mut c_void);

            let mut tcp_out: TcpHeaderAbi = mem::zeroed();
            let mut g_tcp = [
                dummy_self,
                make_bin_arg(bin),
                make_compound_arg(&mut tcp_out, 0x0001_0004),
            ];
            (crate::commands::COMMANDS[8].func)(&mut ret, 3, g_tcp.as_mut_ptr());
            assert_eq!({ tcp_out.th_sport }, 8080);
            assert_eq!({ tcp_out.th_dport }, 443);
            assert_eq!({ tcp_out.th_seq }, 0x2233_4455);
            assert_eq!({ tcp_out.th_flag }, 2);
            assert_eq!({ tcp_out.th_win }, 512);
            edk::host::free(bin as *mut c_void);

            // FillICMPHeader (cmd 4) + GetICMPHeader (cmd 9)
            let mut icmp_in = IcmpHeaderAbi {
                icmp_type: 8,
                code: 0,
                checksum: 0,
                seq: 11,
                id: 77,
            };
            let mut a_icmp = [dummy_self, make_compound_arg(&mut icmp_in, 0x0001_0005)];
            (crate::commands::COMMANDS[4].func)(&mut ret, 2, a_icmp.as_mut_ptr());

            let icmp_wire = crate::state::debug_current_icmp_packet(b"abcd");
            let mut ip_icmp = vec![0u8; 20];
            ip_icmp[0] = 0x45;
            ip_icmp[9] = 1;
            ip_icmp.extend_from_slice(&icmp_wire);
            let bin_icmp = edk::host::clone_bin(&ip_icmp);

            let mut icmp_out: IcmpHeaderAbi = mem::zeroed();
            let mut g_icmp = [
                dummy_self,
                make_bin_arg(bin_icmp),
                make_compound_arg(&mut icmp_out, 0x0001_0005),
            ];
            (crate::commands::COMMANDS[9].func)(&mut ret, 3, g_icmp.as_mut_ptr());
            assert_eq!({ icmp_out.icmp_type }, 8);
            assert_eq!({ icmp_out.seq }, 11);
            assert_eq!({ icmp_out.id }, 77);
            edk::host::free(bin_icmp as *mut c_void);
        }
    }

    #[test]
    fn edk_abi_eth_arp_headers_fill_and_parse_roundtrip() {
        edk::host::set_notify_sys(Some(mock_notify_sys));
        let dummy_self = MDataInf::zeroed();
        let mut ret = MDataInf::zeroed();

        // 测试无分隔符 "ffffffffffff" 广播 MAC（对齐原版 ETHHeader 注释）
        let dst_mac = b"ffffffffffff\0";
        let src_mac = b"AA-BB-CC-DD-EE-FF\0";
        let mut eth_in = EthHeaderAbi {
            eh_dst: dst_mac.as_ptr() as *mut c_char,
            eh_src: src_mac.as_ptr() as *mut c_char,
            eh_type: ETH_TYPE_ARP as i32,
        };

        let arp_src_ip = b"192.168.1.5\0";
        let arp_dst_mac = b"00-00-00-00-00-00\0";
        let arp_dst_ip = b"192.168.1.1\0";
        let mut arp_in = ArpHeaderAbi {
            hw_type: 1,
            prot_type: ETH_TYPE_IP as i32,
            hw_addr_size: 6,
            prot_addr_size: 4,
            opt: 1,
            src_hw_addr: src_mac.as_ptr() as *mut c_char,
            src_ip_addr: arp_src_ip.as_ptr() as *mut c_char,
            des_hw_addr: arp_dst_mac.as_ptr() as *mut c_char,
            des_ip_addr: arp_dst_ip.as_ptr() as *mut c_char,
        };

        unsafe {
            // FillEthHeader (cmd 13) + FillArpHeader (cmd 14)
            let mut a_eth = [dummy_self, make_compound_arg(&mut eth_in, 0x0001_0006)];
            (crate::commands::COMMANDS[13].func)(&mut ret, 2, a_eth.as_mut_ptr());

            let mut a_arp = [dummy_self, make_compound_arg(&mut arp_in, 0x0001_0007)];
            (crate::commands::COMMANDS[14].func)(&mut ret, 2, a_arp.as_mut_ptr());

            let frame = crate::state::debug_current_arp_frame();
            // 同时测试 WinPcap bpf_hdr 包装帧与裸以太网帧
            let mut bpf = vec![0u8; 20];
            bpf[8..12].copy_from_slice(&(frame.len() as u32).to_ne_bytes());
            bpf[12..16].copy_from_slice(&(frame.len() as u32).to_ne_bytes());
            bpf[16..18].copy_from_slice(&20u16.to_ne_bytes());
            bpf.extend_from_slice(&frame);

            for buf in [frame.as_slice(), bpf.as_slice()] {
                let bin = edk::host::clone_bin(buf);

                let mut eth_out: EthHeaderAbi = mem::zeroed();
                let mut g_eth = [
                    dummy_self,
                    make_bin_arg(bin),
                    make_compound_arg(&mut eth_out, 0x0001_0006),
                ];
                (crate::commands::COMMANDS[18].func)(&mut ret, 3, g_eth.as_mut_ptr());
                assert_eq!(CStr::from_ptr(eth_out.eh_dst).to_bytes(), b"FF-FF-FF-FF-FF-FF");
                assert_eq!(CStr::from_ptr(eth_out.eh_src).to_bytes(), b"AA-BB-CC-DD-EE-FF");
                assert_eq!({ eth_out.eh_type }, ETH_TYPE_ARP as i32);
                edk::host::free(eth_out.eh_dst as *mut c_void);
                edk::host::free(eth_out.eh_src as *mut c_void);

                let mut arp_out: ArpHeaderAbi = mem::zeroed();
                let mut g_arp = [
                    dummy_self,
                    make_bin_arg(bin),
                    make_compound_arg(&mut arp_out, 0x0001_0007),
                ];
                (crate::commands::COMMANDS[19].func)(&mut ret, 3, g_arp.as_mut_ptr());
                assert_eq!({ arp_out.hw_type }, 1);
                assert_eq!({ arp_out.prot_type }, ETH_TYPE_IP as i32);
                assert_eq!({ arp_out.opt }, 1);
                assert_eq!(CStr::from_ptr(arp_out.src_hw_addr).to_bytes(), b"AA-BB-CC-DD-EE-FF");
                assert_eq!(CStr::from_ptr(arp_out.src_ip_addr).to_bytes(), b"192.168.1.5");
                assert_eq!(CStr::from_ptr(arp_out.des_hw_addr).to_bytes(), b"00-00-00-00-00-00");
                assert_eq!(CStr::from_ptr(arp_out.des_ip_addr).to_bytes(), b"192.168.1.1");
                edk::host::free(arp_out.src_hw_addr as *mut c_void);
                edk::host::free(arp_out.src_ip_addr as *mut c_void);
                edk::host::free(arp_out.des_hw_addr as *mut c_void);
                edk::host::free(arp_out.des_ip_addr as *mut c_void);

                edk::host::free(bin as *mut c_void);
            }

            // GetArpIPHeader (cmd 17) on Ethernet + IPv4 frame
            let mut eth_ip = vec![0u8; 14 + 20];
            eth_ip[12..14].copy_from_slice(&ETH_TYPE_IP.to_be_bytes());
            eth_ip[14] = 0x45;
            eth_ip[14 + 2..14 + 4].copy_from_slice(&40u16.to_be_bytes());
            eth_ip[14 + 8] = 64;
            eth_ip[14 + 9] = 17; // UDP
            eth_ip[14 + 12..14 + 16].copy_from_slice(&[10, 1, 2, 3]);
            eth_ip[14 + 16..14 + 20].copy_from_slice(&[10, 1, 2, 4]);
            let bin_eip = edk::host::clone_bin(&eth_ip);

            let mut ip_out: IpHeaderAbi = mem::zeroed();
            let mut g_eip = [
                dummy_self,
                make_bin_arg(bin_eip),
                make_compound_arg(&mut ip_out, 0x0001_0003),
            ];
            (crate::commands::COMMANDS[17].func)(&mut ret, 3, g_eip.as_mut_ptr());
            assert_eq!({ ip_out.h_lenver }, 0x45);
            assert_eq!({ ip_out.total_len }, 40);
            assert_eq!({ ip_out.proto }, 17);
            assert_eq!(CStr::from_ptr(ip_out.source_ip).to_bytes(), b"10.1.2.3");
            assert_eq!(CStr::from_ptr(ip_out.dest_ip).to_bytes(), b"10.1.2.4");
            edk::host::free(ip_out.source_ip as *mut c_void);
            edk::host::free(ip_out.dest_ip as *mut c_void);
            edk::host::free(bin_eip as *mut c_void);
        }

        // 未打开适配器时关闭/收发返回假或空。
        let mut r = MDataInf::zeroed();
        unsafe {
            (crate::commands::COMMANDS[15].func)(&mut r, 1, &mut MDataInf::zeroed());
            assert_eq!({ r.value.bool_val }, 0);
            (crate::commands::COMMANDS[16].func)(&mut r, 1, &mut MDataInf::zeroed());
            assert!(ptr::read_unaligned(ptr::addr_of!(r.value.bin_ptr)).is_null());
            (crate::commands::COMMANDS[12].func)(&mut r, 1, &mut MDataInf::zeroed());
        }
    }

    #[test]
    fn platform_local_net_info_is_safe() {
        let ip = crate::platform::local_ipv4();
        let mac0 = crate::platform::local_mac(0);
        let mac1 = crate::platform::local_mac(1);
        let mac_oob = crate::platform::local_mac(999);
        println!("local_ipv4={ip:?}, local_mac(0)={mac0:02X?}");
        assert!(ip.is_some());
        assert_eq!(mac0, mac1);
        assert_eq!(mac_oob, mac0);
    }
}
