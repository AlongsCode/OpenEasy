//! 跨平台原始套接字（RawSocket）与二层以太网/ARP 适配器抽象。
//!
//! - Windows (Win32 / Win64)：Winsock2 原始套接字 + `IPHlpApi` 网卡枚举 + 动态加载 `Npcap\Packet.dll` / `Packet.dll`
//! - Linux x64 (glibc <= 2.28)：POSIX `AF_INET`/`SOCK_RAW` + 原生 `AF_PACKET`/`SOCK_RAW` 二层收发（无需外部 libpcap 驱动）

pub const MAX_RECV_LEN: usize = 20480;

#[cfg(windows)]
mod imp {
    use core::ffi::{c_char, c_int, c_uint, c_ulong, c_ushort, c_void, CStr};
    use core::mem;
    use core::ptr;
    use std::ffi::CString;
    use std::net::{Ipv4Addr, ToSocketAddrs};
    use std::sync::OnceLock;

    use super::MAX_RECV_LEN;

    type Socket = usize;
    const INVALID_SOCKET: Socket = usize::MAX;
    const AF_INET: c_int = 2;
    const SOCK_RAW: c_int = 3;
    const IPPROTO_IP: c_int = 0;
    const IP_HDRINCL: c_int = 2;
    const SOL_SOCKET: c_int = 0xFFFF;
    const SO_SNDTIMEO: c_int = 0x1005;
    const SO_RCVTIMEO: c_int = 0x1006;
    const SIO_RCVALL: c_ulong = 0x9800_0001;
    const NDIS_PACKET_TYPE_DIRECTED: c_ulong = 0x0001;
    const NDIS_PACKET_TYPE_PROMISCUOUS: c_ulong = 0x0020;

    #[repr(C)]
    struct WsaData {
        w_version: u16,
        w_high_version: u16,
        #[cfg(target_pointer_width = "64")]
        i_max_sockets: u16,
        #[cfg(target_pointer_width = "64")]
        i_max_udp_dg: u16,
        #[cfg(target_pointer_width = "64")]
        lp_vendor_info: *mut c_char,
        sz_description: [u8; 257],
        sz_system_status: [u8; 129],
        #[cfg(target_pointer_width = "32")]
        i_max_sockets: u16,
        #[cfg(target_pointer_width = "32")]
        i_max_udp_dg: u16,
        #[cfg(target_pointer_width = "32")]
        lp_vendor_info: *mut c_char,
    }

    #[repr(C)]
    struct SockAddrIn {
        sin_family: u16,
        sin_port: u16,
        sin_addr: [u8; 4],
        sin_zero: [u8; 8],
    }

    #[repr(C)]
    struct IpAddrString {
        next: *mut IpAddrString,
        ip_address: [u8; 16],
        ip_mask: [u8; 16],
        context: u32,
    }

    #[repr(C)]
    struct IpAdapterInfoHead {
        next: *mut IpAdapterInfoHead,
        combo_index: u32,
        adapter_name: [u8; 260],
        description: [u8; 132],
        address_length: u32,
        address: [u8; 8],
        index: u32,
        adapter_type: u32,
        dhcp_enabled: u32,
        current_ip_address: *mut IpAddrString,
        ip_address_list: IpAddrString,
    }

    #[repr(C)]
    struct Overlapped {
        internal: usize,
        internal_high: usize,
        offset: u32,
        offset_high: u32,
        h_event: *mut c_void,
    }

    #[repr(C)]
    struct WinPcapPacket {
        h_event: *mut c_void,
        overlapped: Overlapped,
        buffer: *mut c_void,
        length: c_uint,
        ul_bytes_received: c_ulong,
        b_io_complete: u8,
    }

    #[link(name = "ws2_32")]
    extern "system" {
        fn WSAStartup(wVersionRequired: u16, lpWSAData: *mut WsaData) -> c_int;
        fn socket(af: c_int, sock_type: c_int, protocol: c_int) -> Socket;
        fn closesocket(s: Socket) -> c_int;
        fn setsockopt(
            s: Socket,
            level: c_int,
            optname: c_int,
            optval: *const c_char,
            optlen: c_int,
        ) -> c_int;
        fn bind(s: Socket, name: *const SockAddrIn, namelen: c_int) -> c_int;
        fn ioctlsocket(s: Socket, cmd: c_ulong, argp: *mut c_ulong) -> c_int;
        fn sendto(
            s: Socket,
            buf: *const c_char,
            len: c_int,
            flags: c_int,
            to: *const SockAddrIn,
            tolen: c_int,
        ) -> c_int;
        fn recvfrom(
            s: Socket,
            buf: *mut c_char,
            len: c_int,
            flags: c_int,
            from: *mut SockAddrIn,
            fromlen: *mut c_int,
        ) -> c_int;
    }

    #[link(name = "iphlpapi")]
    extern "system" {
        fn GetAdaptersInfo(adapter_info: *mut IpAdapterInfoHead, size_pointer: *mut c_ulong)
            -> c_ulong;
    }

    #[link(name = "kernel32")]
    extern "system" {
        fn LoadLibraryW(lpLibFileName: *const u16) -> *mut c_void;
        fn GetProcAddress(hModule: *mut c_void, lpProcName: *const c_char) -> *mut c_void;
        fn FreeLibrary(hLibModule: *mut c_void) -> c_int;
        fn GetSystemDirectoryW(lpBuffer: *mut u16, uSize: c_uint) -> c_uint;
    }

    static WSA_INIT: OnceLock<bool> = OnceLock::new();

    fn ensure_wsa() -> bool {
        *WSA_INIT.get_or_init(|| unsafe {
            let mut data: WsaData = mem::zeroed();
            WSAStartup(0x0202, &mut data) == 0
        })
    }

    struct AdapterMeta {
        name: String,
        mac: [u8; 6],
        ip: Option<[u8; 4]>,
    }

    fn enumerate_adapters() -> Vec<AdapterMeta> {
        let mut out = Vec::new();
        let mut size: c_ulong = 0;
        let rc = unsafe { GetAdaptersInfo(ptr::null_mut(), &mut size) };
        if size == 0 || (rc != 0 && rc != 111 /* ERROR_BUFFER_OVERFLOW */) {
            return out;
        }
        let mut buf = vec![0u8; size as usize];
        let rc2 = unsafe { GetAdaptersInfo(buf.as_mut_ptr() as *mut IpAdapterInfoHead, &mut size) };
        if rc2 != 0 {
            return out;
        }
        let mut cur = buf.as_ptr() as *const IpAdapterInfoHead;
        while !cur.is_null() {
            unsafe {
                let info = &*cur;
                let name_len = info
                    .adapter_name
                    .iter()
                    .position(|&b| b == 0)
                    .unwrap_or(info.adapter_name.len());
                let name = String::from_utf8_lossy(&info.adapter_name[..name_len]).into_owned();
                let mut mac = [0u8; 6];
                if info.address_length >= 6 {
                    mac.copy_from_slice(&info.address[..6]);
                }
                let ip_len = info
                    .ip_address_list
                    .ip_address
                    .iter()
                    .position(|&b| b == 0)
                    .unwrap_or(info.ip_address_list.ip_address.len());
                let ip_str =
                    String::from_utf8_lossy(&info.ip_address_list.ip_address[..ip_len]);
                let ip = ip_str
                    .trim()
                    .parse::<Ipv4Addr>()
                    .ok()
                    .filter(|a| !a.is_unspecified())
                    .map(|a| a.octets());
                out.push(AdapterMeta { name, mac, ip });
                cur = info.next;
            }
        }
        out
    }

    pub fn local_ipv4() -> Option<[u8; 4]> {
        for a in enumerate_adapters() {
            if let Some(ip) = a.ip {
                return Some(ip);
            }
        }
        Some([127, 0, 0, 1])
    }

    pub fn local_mac(adapter_idx: i32) -> Option<[u8; 6]> {
        let list = enumerate_adapters();
        if list.is_empty() {
            return None;
        }
        let idx = if adapter_idx >= 1 {
            (adapter_idx - 1) as usize
        } else {
            0
        };
        list.get(idx).or_else(|| list.first()).map(|a| a.mac)
    }

    pub struct RawSocketHandle {
        sock: Socket,
    }

    unsafe impl Send for RawSocketHandle {}

    impl RawSocketHandle {
        pub fn open(protocol: i32) -> Option<Self> {
            if !ensure_wsa() {
                return None;
            }
            let s = unsafe { socket(AF_INET, SOCK_RAW, protocol) };
            if s == INVALID_SOCKET {
                return None;
            }
            if protocol == IPPROTO_IP {
                let on: c_int = 1;
                let rc = unsafe {
                    setsockopt(
                        s,
                        IPPROTO_IP,
                        IP_HDRINCL,
                        (&on as *const c_int) as *const c_char,
                        mem::size_of::<c_int>() as c_int,
                    )
                };
                if rc < 0 {
                    unsafe {
                        closesocket(s);
                    }
                    return None;
                }
            }
            if protocol == 0 || protocol == 6 {
                if let Some(ip) = local_ipv4() {
                    let addr = SockAddrIn {
                        sin_family: AF_INET as u16,
                        sin_port: 5747u16.to_be(),
                        sin_addr: ip,
                        sin_zero: [0; 8],
                    };
                    unsafe {
                        let _ = bind(s, &addr, mem::size_of::<SockAddrIn>() as c_int);
                        let mut argp: c_ulong = 1;
                        let _ = ioctlsocket(s, SIO_RCVALL, &mut argp);
                    }
                }
            }
            Some(Self { sock: s })
        }

        pub fn send_to(
            &self,
            host: &str,
            port: u16,
            timeout_ms: Option<i32>,
            payload: &[u8],
        ) -> bool {
            let Some(dst_ip) = resolve_ipv4(host) else {
                return false;
            };
            if let Some(ms) = timeout_ms {
                if ms > 0 {
                    let v: c_int = ms;
                    unsafe {
                        let _ = setsockopt(
                            self.sock,
                            SOL_SOCKET,
                            SO_SNDTIMEO,
                            (&v as *const c_int) as *const c_char,
                            mem::size_of::<c_int>() as c_int,
                        );
                    }
                }
            }
            let to = SockAddrIn {
                sin_family: AF_INET as u16,
                sin_port: port.to_be(),
                sin_addr: dst_ip,
                sin_zero: [0; 8],
            };
            let n = unsafe {
                sendto(
                    self.sock,
                    payload.as_ptr() as *const c_char,
                    payload.len() as c_int,
                    0,
                    &to,
                    mem::size_of::<SockAddrIn>() as c_int,
                )
            };
            n >= 0
        }

        pub fn recv_from(&self, timeout_ms: i32) -> Option<Vec<u8>> {
            let ms = if timeout_ms > 0 { timeout_ms } else { 1000 };
            unsafe {
                let _ = setsockopt(
                    self.sock,
                    SOL_SOCKET,
                    SO_RCVTIMEO,
                    (&ms as *const c_int) as *const c_char,
                    mem::size_of::<c_int>() as c_int,
                );
            }
            let mut buf = vec![0u8; MAX_RECV_LEN];
            let mut from: SockAddrIn = unsafe { mem::zeroed() };
            let mut from_len: c_int = mem::size_of::<SockAddrIn>() as c_int;
            let n = unsafe {
                recvfrom(
                    self.sock,
                    buf.as_mut_ptr() as *mut c_char,
                    buf.len() as c_int,
                    0,
                    &mut from,
                    &mut from_len,
                )
            };
            if n < 0 {
                None
            } else {
                buf.truncate(n as usize);
                Some(buf)
            }
        }

        pub fn close(mut self) -> bool {
            if self.sock == INVALID_SOCKET {
                return false;
            }
            let s = self.sock;
            self.sock = INVALID_SOCKET;
            unsafe { closesocket(s) == 0 }
        }
    }

    impl Drop for RawSocketHandle {
        fn drop(&mut self) {
            if self.sock != INVALID_SOCKET {
                unsafe {
                    closesocket(self.sock);
                }
                self.sock = INVALID_SOCKET;
            }
        }
    }

    fn resolve_ipv4(host: &str) -> Option<[u8; 4]> {
        let trimmed = host.trim();
        if trimmed.is_empty() {
            return None;
        }
        if let Ok(ip) = trimmed.parse::<Ipv4Addr>() {
            return Some(ip.octets());
        }
        (trimmed, 0u16)
            .to_socket_addrs()
            .ok()?
            .find_map(|sa| match sa {
                std::net::SocketAddr::V4(v4) => Some(v4.ip().octets()),
                std::net::SocketAddr::V6(_) => None,
            })
    }

    // ------------------------------------------------------------------------
    // Windows WinPcap / Npcap Packet.dll 动态绑定
    // ------------------------------------------------------------------------

    type PfnOpenAdapter = unsafe extern "C" fn(*const c_char) -> *mut c_void;
    type PfnCloseAdapter = unsafe extern "C" fn(*mut c_void);
    type PfnAllocatePacket = unsafe extern "C" fn() -> *mut WinPcapPacket;
    type PfnInitPacket = unsafe extern "C" fn(*mut WinPcapPacket, *mut c_void, c_uint);
    type PfnFreePacket = unsafe extern "C" fn(*mut WinPcapPacket);
    type PfnSetNumWrites = unsafe extern "C" fn(*mut c_void, c_int) -> u8;
    type PfnSendPacket = unsafe extern "C" fn(*mut c_void, *mut WinPcapPacket, u8) -> u8;
    type PfnReceivePacket = unsafe extern "C" fn(*mut c_void, *mut WinPcapPacket, u8) -> u8;
    type PfnSetReadTimeout = unsafe extern "C" fn(*mut c_void, c_int) -> u8;
    type PfnSetHwFilter = unsafe extern "C" fn(*mut c_void, c_ulong) -> u8;
    type PfnSetBuff = unsafe extern "C" fn(*mut c_void, c_int) -> u8;

    struct PacketLib {
        #[allow(dead_code)]
        module: *mut c_void,
        open_adapter: PfnOpenAdapter,
        close_adapter: PfnCloseAdapter,
        allocate_packet: PfnAllocatePacket,
        init_packet: PfnInitPacket,
        free_packet: PfnFreePacket,
        set_num_writes: PfnSetNumWrites,
        send_packet: PfnSendPacket,
        receive_packet: PfnReceivePacket,
        set_read_timeout: PfnSetReadTimeout,
        set_hw_filter: PfnSetHwFilter,
        set_buff: PfnSetBuff,
    }

    unsafe impl Send for PacketLib {}
    unsafe impl Sync for PacketLib {}

    impl PacketLib {
        fn load() -> Option<Self> {
            unsafe {
                let mut hmod = ptr::null_mut();
                // 1. 优先尝试现代 Npcap 安装路径 (%SystemRoot%\System32\Npcap\Packet.dll)
                let mut sysdir = [0u16; 260];
                let n = GetSystemDirectoryW(sysdir.as_mut_ptr(), sysdir.len() as c_uint) as usize;
                if n > 0 && n < sysdir.len() {
                    let mut npcap_path: Vec<u16> = sysdir[..n].to_vec();
                    npcap_path.extend("\\Npcap\\Packet.dll\0".encode_utf16());
                    hmod = LoadLibraryW(npcap_path.as_ptr());
                }
                // 2. 回退到经典 WinPcap / Npcap 兼容模式路径 (Packet.dll)
                if hmod.is_null() {
                    let fallback: Vec<u16> = "Packet.dll\0".encode_utf16().collect();
                    hmod = LoadLibraryW(fallback.as_ptr());
                }
                if hmod.is_null() {
                    return None;
                }

                macro_rules! load_sym {
                    ($name:literal, $ty:ty) => {{
                        let p = GetProcAddress(hmod, concat!($name, "\0").as_ptr() as *const c_char);
                        if p.is_null() {
                            FreeLibrary(hmod);
                            return None;
                        }
                        mem::transmute::<*mut c_void, $ty>(p)
                    }};
                }

                Some(Self {
                    module: hmod,
                    open_adapter: load_sym!("PacketOpenAdapter", PfnOpenAdapter),
                    close_adapter: load_sym!("PacketCloseAdapter", PfnCloseAdapter),
                    allocate_packet: load_sym!("PacketAllocatePacket", PfnAllocatePacket),
                    init_packet: load_sym!("PacketInitPacket", PfnInitPacket),
                    free_packet: load_sym!("PacketFreePacket", PfnFreePacket),
                    set_num_writes: load_sym!("PacketSetNumWrites", PfnSetNumWrites),
                    send_packet: load_sym!("PacketSendPacket", PfnSendPacket),
                    receive_packet: load_sym!("PacketReceivePacket", PfnReceivePacket),
                    set_read_timeout: load_sym!("PacketSetReadTimeout", PfnSetReadTimeout),
                    set_hw_filter: load_sym!("PacketSetHwFilter", PfnSetHwFilter),
                    set_buff: load_sym!("PacketSetBuff", PfnSetBuff),
                })
            }
        }
    }

    static PACKET_LIB: OnceLock<Option<PacketLib>> = OnceLock::new();

    fn packet_lib() -> Option<&'static PacketLib> {
        PACKET_LIB.get_or_init(PacketLib::load).as_ref()
    }

    pub struct ArpAdapterHandle {
        lp_adapter: *mut c_void,
    }

    unsafe impl Send for ArpAdapterHandle {}

    impl ArpAdapterHandle {
        pub fn open(adapter_idx: i32) -> Option<Self> {
            let lib = packet_lib()?;
            let adapters = enumerate_adapters();
            let idx = if adapter_idx >= 1 {
                (adapter_idx - 1) as usize
            } else {
                0
            };
            let meta = adapters.get(idx)?;
            let npf_name = CString::new(format!("\\Device\\NPF_{}", meta.name)).ok()?;
            let lp = unsafe { (lib.open_adapter)(npf_name.as_ptr()) };
            if lp.is_null() {
                return None;
            }
            // PacketOpenAdapter 失败时 hFile（偏移 0）为 INVALID_HANDLE_VALUE
            let hfile = unsafe { *(lp as *const usize) };
            if hfile == usize::MAX {
                unsafe {
                    (lib.close_adapter)(lp);
                }
                return None;
            }
            Some(Self { lp_adapter: lp })
        }

        pub fn configure(&mut self, mode: i32, buf_size: i32, timeout_ms: i32) -> bool {
            let Some(lib) = packet_lib() else {
                return false;
            };
            let filter = if mode == 2 {
                NDIS_PACKET_TYPE_PROMISCUOUS
            } else {
                NDIS_PACKET_TYPE_DIRECTED
            };
            let buf = buf_size.max(1024);
            let to = timeout_ms.max(0);
            unsafe {
                if (lib.set_read_timeout)(self.lp_adapter, to) == 0 {
                    return false;
                }
                if (lib.set_hw_filter)(self.lp_adapter, filter) == 0 {
                    return false;
                }
                (lib.set_buff)(self.lp_adapter, buf) != 0
            }
        }

        pub fn send_frame(&mut self, frame: &[u8], count: i32) -> bool {
            let Some(lib) = packet_lib() else {
                return false;
            };
            let repeats = count.max(1);
            let mut local_buf = frame.to_vec();
            unsafe {
                let pkt = (lib.allocate_packet)();
                if pkt.is_null() {
                    return false;
                }
                (lib.init_packet)(
                    pkt,
                    local_buf.as_mut_ptr() as *mut c_void,
                    local_buf.len() as c_uint,
                );
                let ok = if (lib.set_num_writes)(self.lp_adapter, repeats) != 0 {
                    (lib.send_packet)(self.lp_adapter, pkt, 1) != 0
                } else {
                    false
                };
                (lib.free_packet)(pkt);
                ok
            }
        }

        pub fn recv_frame(&mut self) -> Option<Vec<u8>> {
            let lib = packet_lib()?;
            let mut buf = vec![0u8; 8192];
            unsafe {
                let pkt = (lib.allocate_packet)();
                if pkt.is_null() {
                    return None;
                }
                (lib.init_packet)(pkt, buf.as_mut_ptr() as *mut c_void, buf.len() as c_uint);
                let ok = (lib.receive_packet)(self.lp_adapter, pkt, 1) != 0;
                let received = if ok {
                    let n = ((*pkt).ul_bytes_received as usize).min(buf.len());
                    if n > 0 {
                        Some(buf[..n].to_vec())
                    } else {
                        None
                    }
                } else {
                    None
                };
                (lib.free_packet)(pkt);
                received
            }
        }

        pub fn close(mut self) {
            if !self.lp_adapter.is_null() {
                if let Some(lib) = packet_lib() {
                    unsafe {
                        (lib.close_adapter)(self.lp_adapter);
                    }
                }
                self.lp_adapter = ptr::null_mut();
            }
        }
    }

    impl Drop for ArpAdapterHandle {
        fn drop(&mut self) {
            if !self.lp_adapter.is_null() {
                if let Some(lib) = packet_lib() {
                    unsafe {
                        (lib.close_adapter)(self.lp_adapter);
                    }
                }
                self.lp_adapter = ptr::null_mut();
            }
        }
    }

    #[allow(dead_code)]
    fn _unused_cstr_guard(_: &CStr, _: c_ushort) {}
}

#[cfg(unix)]
mod imp {
    use core::ffi::CStr;
    use core::mem;
    use core::ptr;
    use std::net::{Ipv4Addr, ToSocketAddrs};

    use super::MAX_RECV_LEN;

    const ETH_P_ALL: u16 = 0x0003;

    struct UnixIfMeta {
        name: String,
        ifindex: u32,
        mac: [u8; 6],
        ip: Option<[u8; 4]>,
        is_loopback: bool,
    }

    fn enumerate_interfaces() -> Vec<UnixIfMeta> {
        let mut by_name: Vec<UnixIfMeta> = Vec::new();
        let mut ifap: *mut libc::ifaddrs = ptr::null_mut();
        if unsafe { libc::getifaddrs(&mut ifap) } != 0 || ifap.is_null() {
            return by_name;
        }
        let mut cur = ifap;
        while !cur.is_null() {
            unsafe {
                let ifa = &*cur;
                if !ifa.ifa_name.is_null() {
                    let name = CStr::from_ptr(ifa.ifa_name).to_string_lossy().into_owned();
                    let is_lo = (ifa.ifa_flags as i32 & libc::IFF_LOOPBACK) != 0;
                    let idx = if let Some(pos) = by_name.iter().position(|e| e.name == name) {
                        pos
                    } else {
                        let ifindex = libc::if_nametoindex(ifa.ifa_name);
                        by_name.push(UnixIfMeta {
                            name,
                            ifindex,
                            mac: [0; 6],
                            ip: None,
                            is_loopback: is_lo,
                        });
                        by_name.len() - 1
                    };
                    if !ifa.ifa_addr.is_null() {
                        let fam = (*ifa.ifa_addr).sa_family as i32;
                        if fam == libc::AF_PACKET {
                            let sll = &*(ifa.ifa_addr as *const libc::sockaddr_ll);
                            if sll.sll_halen >= 6 {
                                by_name[idx].mac.copy_from_slice(&sll.sll_addr[..6]);
                            }
                            if sll.sll_ifindex > 0 {
                                by_name[idx].ifindex = sll.sll_ifindex as u32;
                            }
                        } else if fam == libc::AF_INET {
                            let sin = &*(ifa.ifa_addr as *const libc::sockaddr_in);
                            let ip = Ipv4Addr::from(u32::from_be(sin.sin_addr.s_addr));
                            if !ip.is_unspecified() {
                                by_name[idx].ip = Some(ip.octets());
                            }
                        }
                    }
                }
                cur = ifa.ifa_next;
            }
        }
        unsafe {
            libc::freeifaddrs(ifap);
        }
        // 非回环网卡优先排在前面，对齐经典 eth0/ens* 索引顺序
        by_name.sort_by_key(|e| (e.is_loopback, e.ifindex));
        by_name
    }

    pub fn local_ipv4() -> Option<[u8; 4]> {
        for iface in enumerate_interfaces() {
            if !iface.is_loopback {
                if let Some(ip) = iface.ip {
                    return Some(ip);
                }
            }
        }
        Some([127, 0, 0, 1])
    }

    pub fn local_mac(adapter_idx: i32) -> Option<[u8; 6]> {
        let list = enumerate_interfaces();
        if list.is_empty() {
            return None;
        }
        let idx = if adapter_idx >= 1 {
            (adapter_idx - 1) as usize
        } else {
            0
        };
        list.get(idx).or_else(|| list.first()).map(|e| e.mac)
    }

    fn resolve_ipv4(host: &str) -> Option<[u8; 4]> {
        let trimmed = host.trim();
        if trimmed.is_empty() {
            return None;
        }
        if let Ok(ip) = trimmed.parse::<Ipv4Addr>() {
            return Some(ip.octets());
        }
        (trimmed, 0u16)
            .to_socket_addrs()
            .ok()?
            .find_map(|sa| match sa {
                std::net::SocketAddr::V4(v4) => Some(v4.ip().octets()),
                std::net::SocketAddr::V6(_) => None,
            })
    }

    fn ms_to_timeval(ms: i32) -> libc::timeval {
        let clamped = ms.max(0) as i64;
        libc::timeval {
            tv_sec: (clamped / 1000) as libc::time_t,
            tv_usec: ((clamped % 1000) * 1000) as libc::suseconds_t,
        }
    }

    pub struct RawSocketHandle {
        fd: libc::c_int,
    }

    impl RawSocketHandle {
        pub fn open(protocol: i32) -> Option<Self> {
            // Linux 不允许 socket(AF_INET, SOCK_RAW, 0)，当用户传 IPPROTO_IP(0) 时映射到 IPPROTO_RAW(255) + IP_HDRINCL
            let os_proto = if protocol == 0 {
                libc::IPPROTO_RAW
            } else {
                protocol
            };
            let fd = unsafe { libc::socket(libc::AF_INET, libc::SOCK_RAW, os_proto) };
            if fd < 0 {
                return None;
            }
            if protocol == 0 || protocol == libc::IPPROTO_RAW {
                let on: libc::c_int = 1;
                let rc = unsafe {
                    libc::setsockopt(
                        fd,
                        libc::IPPROTO_IP,
                        libc::IP_HDRINCL,
                        (&on as *const libc::c_int) as *const libc::c_void,
                        mem::size_of::<libc::c_int>() as libc::socklen_t,
                    )
                };
                if rc < 0 {
                    unsafe {
                        libc::close(fd);
                    }
                    return None;
                }
            }
            Some(Self { fd })
        }

        pub fn send_to(
            &self,
            host: &str,
            port: u16,
            timeout_ms: Option<i32>,
            payload: &[u8],
        ) -> bool {
            let Some(dst_ip) = resolve_ipv4(host) else {
                return false;
            };
            if let Some(ms) = timeout_ms {
                if ms > 0 {
                    let tv = ms_to_timeval(ms);
                    unsafe {
                        let _ = libc::setsockopt(
                            self.fd,
                            libc::SOL_SOCKET,
                            libc::SO_SNDTIMEO,
                            (&tv as *const libc::timeval) as *const libc::c_void,
                            mem::size_of::<libc::timeval>() as libc::socklen_t,
                        );
                    }
                }
            }
            let mut to: libc::sockaddr_in = unsafe { mem::zeroed() };
            to.sin_family = libc::AF_INET as libc::sa_family_t;
            to.sin_port = port.to_be();
            to.sin_addr = libc::in_addr {
                s_addr: u32::from_ne_bytes(dst_ip),
            };
            let n = unsafe {
                libc::sendto(
                    self.fd,
                    payload.as_ptr() as *const libc::c_void,
                    payload.len(),
                    0,
                    (&to as *const libc::sockaddr_in) as *const libc::sockaddr,
                    mem::size_of::<libc::sockaddr_in>() as libc::socklen_t,
                )
            };
            n >= 0
        }

        pub fn recv_from(&self, timeout_ms: i32) -> Option<Vec<u8>> {
            let tv = ms_to_timeval(if timeout_ms > 0 { timeout_ms } else { 1000 });
            unsafe {
                let _ = libc::setsockopt(
                    self.fd,
                    libc::SOL_SOCKET,
                    libc::SO_RCVTIMEO,
                    (&tv as *const libc::timeval) as *const libc::c_void,
                    mem::size_of::<libc::timeval>() as libc::socklen_t,
                );
            }
            let mut buf = vec![0u8; MAX_RECV_LEN];
            let mut from: libc::sockaddr_in = unsafe { mem::zeroed() };
            let mut from_len = mem::size_of::<libc::sockaddr_in>() as libc::socklen_t;
            let n = unsafe {
                libc::recvfrom(
                    self.fd,
                    buf.as_mut_ptr() as *mut libc::c_void,
                    buf.len(),
                    0,
                    (&mut from as *mut libc::sockaddr_in) as *mut libc::sockaddr,
                    &mut from_len,
                )
            };
            if n < 0 {
                None
            } else {
                buf.truncate(n as usize);
                Some(buf)
            }
        }

        pub fn close(mut self) -> bool {
            if self.fd < 0 {
                return false;
            }
            let fd = self.fd;
            self.fd = -1;
            unsafe { libc::close(fd) == 0 }
        }
    }

    impl Drop for RawSocketHandle {
        fn drop(&mut self) {
            if self.fd >= 0 {
                unsafe {
                    libc::close(self.fd);
                }
                self.fd = -1;
            }
        }
    }

    pub struct ArpAdapterHandle {
        fd: libc::c_int,
        ifindex: u32,
        promisc_on: bool,
    }

    impl ArpAdapterHandle {
        pub fn open(adapter_idx: i32) -> Option<Self> {
            let list = enumerate_interfaces();
            let idx = if adapter_idx >= 1 {
                (adapter_idx - 1) as usize
            } else {
                0
            };
            let iface = list.get(idx)?;
            if iface.ifindex == 0 {
                return None;
            }
            let fd = unsafe {
                libc::socket(
                    libc::AF_PACKET,
                    libc::SOCK_RAW,
                    (ETH_P_ALL.to_be()) as libc::c_int,
                )
            };
            if fd < 0 {
                return None;
            }
            let mut sll: libc::sockaddr_ll = unsafe { mem::zeroed() };
            sll.sll_family = libc::AF_PACKET as libc::sa_family_t;
            sll.sll_protocol = ETH_P_ALL.to_be();
            sll.sll_ifindex = iface.ifindex as libc::c_int;
            let rc = unsafe {
                libc::bind(
                    fd,
                    (&sll as *const libc::sockaddr_ll) as *const libc::sockaddr,
                    mem::size_of::<libc::sockaddr_ll>() as libc::socklen_t,
                )
            };
            if rc < 0 {
                unsafe {
                    libc::close(fd);
                }
                return None;
            }
            Some(Self {
                fd,
                ifindex: iface.ifindex,
                promisc_on: false,
            })
        }

        pub fn configure(&mut self, mode: i32, buf_size: i32, timeout_ms: i32) -> bool {
            let tv = ms_to_timeval(timeout_ms.max(1));
            unsafe {
                let _ = libc::setsockopt(
                    self.fd,
                    libc::SOL_SOCKET,
                    libc::SO_RCVTIMEO,
                    (&tv as *const libc::timeval) as *const libc::c_void,
                    mem::size_of::<libc::timeval>() as libc::socklen_t,
                );
            }
            if buf_size > 0 {
                let sz = buf_size.max(4096) as libc::c_int;
                unsafe {
                    let _ = libc::setsockopt(
                        self.fd,
                        libc::SOL_SOCKET,
                        libc::SO_RCVBUF,
                        (&sz as *const libc::c_int) as *const libc::c_void,
                        mem::size_of::<libc::c_int>() as libc::socklen_t,
                    );
                }
            }
            let want_promisc = mode == 2;
            if want_promisc != self.promisc_on {
                let mut mreq: libc::packet_mreq = unsafe { mem::zeroed() };
                mreq.mr_ifindex = self.ifindex as libc::c_int;
                mreq.mr_type = libc::PACKET_MR_PROMISC as u16;
                let opt = if want_promisc {
                    libc::PACKET_ADD_MEMBERSHIP
                } else {
                    libc::PACKET_DROP_MEMBERSHIP
                };
                let rc = unsafe {
                    libc::setsockopt(
                        self.fd,
                        libc::SOL_PACKET,
                        opt,
                        (&mreq as *const libc::packet_mreq) as *const libc::c_void,
                        mem::size_of::<libc::packet_mreq>() as libc::socklen_t,
                    )
                };
                if rc < 0 {
                    return false;
                }
                self.promisc_on = want_promisc;
            }
            true
        }

        pub fn send_frame(&mut self, frame: &[u8], count: i32) -> bool {
            let repeats = count.max(1);
            let mut sll: libc::sockaddr_ll = unsafe { mem::zeroed() };
            sll.sll_family = libc::AF_PACKET as libc::sa_family_t;
            sll.sll_ifindex = self.ifindex as libc::c_int;
            sll.sll_halen = 6;
            if frame.len() >= 6 {
                sll.sll_addr[..6].copy_from_slice(&frame[..6]);
            }
            for _ in 0..repeats {
                let n = unsafe {
                    libc::sendto(
                        self.fd,
                        frame.as_ptr() as *const libc::c_void,
                        frame.len(),
                        0,
                        (&sll as *const libc::sockaddr_ll) as *const libc::sockaddr,
                        mem::size_of::<libc::sockaddr_ll>() as libc::socklen_t,
                    )
                };
                if n < 0 {
                    return false;
                }
            }
            true
        }

        pub fn recv_frame(&mut self) -> Option<Vec<u8>> {
            let mut buf = vec![0u8; 8192];
            let n = unsafe {
                libc::recv(
                    self.fd,
                    buf.as_mut_ptr() as *mut libc::c_void,
                    buf.len(),
                    0,
                )
            };
            if n <= 0 {
                None
            } else {
                buf.truncate(n as usize);
                Some(buf)
            }
        }

        pub fn close(mut self) {
            if self.fd >= 0 {
                unsafe {
                    libc::close(self.fd);
                }
                self.fd = -1;
            }
        }
    }

    impl Drop for ArpAdapterHandle {
        fn drop(&mut self) {
            if self.fd >= 0 {
                unsafe {
                    libc::close(self.fd);
                }
                self.fd = -1;
            }
        }
    }
}

pub use imp::{local_ipv4, local_mac, ArpAdapterHandle, RawSocketHandle};
