use core::ffi::{c_char, c_int, c_void, CStr};
use core::mem::{size_of, zeroed};
use core::ptr;
use std::ffi::CString;
use std::sync::{Mutex, Once};

use super::{get_proc_address, load_library_w, GetComputerNameExW};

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
    sz_description: [c_char; 257],
    sz_system_status: [c_char; 129],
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
    sin_addr: u32,
    sin_zero: [u8; 8],
}

#[repr(C)]
struct AddrInfoA {
    ai_flags: c_int,
    ai_family: c_int,
    ai_socktype: c_int,
    ai_protocol: c_int,
    ai_addrlen: usize,
    ai_canonname: *mut c_char,
    ai_addr: *mut c_void,
    ai_next: *mut AddrInfoA,
}

#[repr(C)]
struct IcmpEchoReply {
    address: u32,
    status: u32,
    round_trip_time: u32,
    data_size: u16,
    reserved: u16,
    data: *mut c_void,
    options_ttl: u8,
    options_tos: u8,
    options_flags: u8,
    options_size: u8,
    options_data: *mut u8,
}

#[link(name = "ws2_32")]
extern "system" {
    fn WSAStartup(ver: u16, data: *mut WsaData) -> c_int;
    fn gethostname(name: *mut c_char, len: c_int) -> c_int;
    fn getaddrinfo(
        node: *const c_char,
        service: *const c_char,
        hints: *const AddrInfoA,
        res: *mut *mut AddrInfoA,
    ) -> c_int;
    fn freeaddrinfo(res: *mut AddrInfoA);
    fn getnameinfo(
        sa: *const c_void,
        salen: c_int,
        host: *mut c_char,
        hostlen: u32,
        serv: *mut c_char,
        servlen: u32,
        flags: c_int,
    ) -> c_int;
    fn inet_pton(family: c_int, src: *const c_char, dst: *mut c_void) -> c_int;
    fn inet_ntop(
        family: c_int,
        src: *const c_void,
        dst: *mut c_char,
        size: usize,
    ) -> *const c_char;
}

// ---- Winsock2 & Dynamic `iphlpapi.dll` ICMP Echo ----

fn ensure_wsa() {
    static WSA_INIT: Once = Once::new();
    WSA_INIT.call_once(|| unsafe {
        let mut data: WsaData = zeroed();
        let _ = WSAStartup(0x0202, &mut data);
    });
}

pub fn net_get_host_name() -> String {
    // ComputerNameDnsHostname (1) returns the exact UTF-16 host name on Win7+ without CP_ACP loss.
    const COMPUTER_NAME_DNS_HOSTNAME: i32 = 1;
    let mut len: u32 = 0;
    let _ = unsafe { GetComputerNameExW(COMPUTER_NAME_DNS_HOSTNAME, ptr::null_mut(), &mut len) };
    if len > 0 {
        let mut wide = vec![0u16; len as usize];
        let mut cap = len;
        if unsafe { GetComputerNameExW(COMPUTER_NAME_DNS_HOSTNAME, wide.as_mut_ptr(), &mut cap) } != 0
        {
            return String::from_utf16_lossy(&wide[..(cap as usize).min(wide.len())]);
        }
    }
    ensure_wsa();
    let mut buf = [0u8; 256];
    let rc = unsafe { gethostname(buf.as_mut_ptr() as *mut c_char, (buf.len() - 1) as c_int) };
    if rc != 0 {
        return String::new();
    }
    let bytes = unsafe { CStr::from_ptr(buf.as_ptr() as *const c_char) }.to_bytes();
    if let Ok(s) = core::str::from_utf8(bytes) {
        return s.to_owned();
    }
    crate::runtime::legacy_text::decode_legacy_gbk(bytes)
        .unwrap_or_else(|| String::from_utf8_lossy(bytes).into_owned())
}

fn resolve_ipv4_u32(host: &str) -> Option<u32> {
    const AF_INET: c_int = 2;
    ensure_wsa();
    let c_host = CString::new(host).ok()?;
    let mut addr_net: u32 = 0;
    if unsafe { inet_pton(AF_INET, c_host.as_ptr(), &mut addr_net as *mut u32 as *mut c_void) }
        == 1
    {
        return Some(addr_net);
    }
    unsafe {
        let mut hints: AddrInfoA = zeroed();
        hints.ai_family = AF_INET;
        let mut res: *mut AddrInfoA = ptr::null_mut();
        if getaddrinfo(c_host.as_ptr(), ptr::null(), &hints, &mut res) != 0 || res.is_null() {
            return None;
        }
        let mut out = None;
        let mut cur = res;
        while !cur.is_null() {
            let ai = &*cur;
            if ai.ai_family == AF_INET && !ai.ai_addr.is_null() {
                let sin = &*(ai.ai_addr as *const SockAddrIn);
                out = Some(sin.sin_addr);
                break;
            }
            cur = ai.ai_next;
        }
        freeaddrinfo(res);
        out
    }
}

pub fn net_host_to_ip(host: &str) -> String {
    const AF_INET: c_int = 2;
    let Some(addr_net) = resolve_ipv4_u32(host) else {
        return String::new();
    };
    let mut buf = [0u8; 64];
    let p = unsafe {
        inet_ntop(
            AF_INET,
            &addr_net as *const u32 as *const c_void,
            buf.as_mut_ptr() as *mut c_char,
            buf.len(),
        )
    };
    if p.is_null() {
        return String::new();
    }
    unsafe { CStr::from_ptr(p) }.to_string_lossy().into_owned()
}

pub fn net_ip_to_host(ip: &str) -> String {
    const AF_INET: c_int = 2;
    ensure_wsa();
    let Ok(c_ip) = CString::new(ip) else {
        return String::new();
    };
    let mut addr_net: u32 = 0;
    if unsafe { inet_pton(AF_INET, c_ip.as_ptr(), &mut addr_net as *mut u32 as *mut c_void) }
        != 1
    {
        return String::new();
    }
    let sin = SockAddrIn {
        sin_family: AF_INET as u16,
        sin_port: 0,
        sin_addr: addr_net,
        sin_zero: [0; 8],
    };
    let mut host = [0u8; 256];
    let rc = unsafe {
        getnameinfo(
            &sin as *const SockAddrIn as *const c_void,
            size_of::<SockAddrIn>() as c_int,
            host.as_mut_ptr() as *mut c_char,
            host.len() as u32,
            ptr::null_mut(),
            0,
            0,
        )
    };
    if rc != 0 {
        return String::new();
    }
    unsafe { CStr::from_ptr(host.as_ptr() as *const c_char) }
        .to_string_lossy()
        .into_owned()
}

pub fn net_ping(host: &str, timeout_ms: u32) -> i32 {
    type FnIcmpCreateFile = unsafe extern "system" fn() -> *mut c_void;
    type FnIcmpCloseHandle = unsafe extern "system" fn(*mut c_void) -> i32;
    type FnIcmpSendEcho = unsafe extern "system" fn(
        *mut c_void,
        u32,
        *mut c_void,
        u16,
        *mut c_void,
        *mut c_void,
        u32,
        u32,
    ) -> u32;

    static ICMP_LOCK: Mutex<()> = Mutex::new(());
    let _guard = ICMP_LOCK.lock().unwrap_or_else(|e| e.into_inner());

    let Some(addr_net) = resolve_ipv4_u32(host) else {
        return -1;
    };
    let hmod = load_library_w("iphlpapi.dll");
    if hmod.is_null() {
        return -1;
    }
    let p_create = get_proc_address(hmod, b"IcmpCreateFile\0");
    let p_close = get_proc_address(hmod, b"IcmpCloseHandle\0");
    let p_send = get_proc_address(hmod, b"IcmpSendEcho\0");
    if p_create.is_null() || p_close.is_null() || p_send.is_null() {
        return -1;
    }
    unsafe {
        let icmp_create: FnIcmpCreateFile = core::mem::transmute(p_create);
        let icmp_close: FnIcmpCloseHandle = core::mem::transmute(p_close);
        let icmp_send: FnIcmpSendEcho = core::mem::transmute(p_send);

        let h = icmp_create();
        if h.is_null() || h == (-1isize as *mut c_void) {
            return -1;
        }
        let mut payload = *b"openert_ping_echo_payload_32byte";
        let reply_len = size_of::<IcmpEchoReply>() + payload.len() + 64;
        let mut reply_buf = vec![0u8; reply_len];
        let count = icmp_send(
            h,
            addr_net,
            payload.as_mut_ptr() as *mut c_void,
            payload.len() as u16,
            ptr::null_mut(),
            reply_buf.as_mut_ptr() as *mut c_void,
            reply_buf.len() as u32,
            timeout_ms,
        );
        let _ = icmp_close(h);
        if count == 0 {
            return -1;
        }
        let reply = &*(reply_buf.as_ptr() as *const IcmpEchoReply);
        if reply.status == 0 {
            reply.round_trip_time as i32
        } else {
            -1
        }
    }
}
