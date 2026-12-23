//! 数据类型 34「数据报」 (UDP2) — Pure-Win32 Winsock2 `WSAAsyncSelect` (`type_id = 34 / 0x00010023`).
//! Also hosts `pub(crate)` Winsock2 FFI & shared helpers (`net_w32`, `WsaSession`, `PortOnlyProps`,
//! `extract_sys_arg_bytes`, TCP/UDP socket helpers, and `UdpSharedState`) used by
//! `udp2.rs`, `udp.rs`, `client.rs`, `server.rs`, `serial_port.rs`, `fn_udp_send.rs`, and `fn_udp_recv.rs`.

use core::ffi::c_void;
use core::mem::transmute;
use core::ptr;
use std::net::Ipv4Addr;
use std::time::{Duration, Instant};

use edk::abi::*;

use crate::runtime::value;

#[cfg(windows)]
use crate::runtime::ui_common::{fire_unit_event_full, w32, PropReader, PropWriter};
#[cfg(windows)]
use crate::runtime::ui_host;
#[cfg(windows)]
use crate::types::timer::{create_non_visual_hwnd, handle_non_visual_design_msg};

static PROPERTIES: [UnitProperty; 9] = edk::edk_host_public_props![
    edk::edk_unit_prop!("端口", "port", PropertyKind::INT, PropertyState::OS_WINDOWS, "指定监听数据到达的端口号，可以是大于 0 小于 32767 的任何自定数值"),
];

static EVENTS: [EventInfo2; 1] = [
    edk::edk_event2!("数据到达", "当有数据到达后，会产生本事件。在本事件的处理子程序中调用“取回数据”方法即可取回本次所收到的数据"),
];

/// Unique `kind_tag` for `[34] UDP2` (`0x4B00_0000 | 34`).
#[cfg(windows)]
pub(crate) const UDP2_KIND_TAG: u32 = 0x4B00_0022;
/// Unique `kind_tag` for `[35] UDP` (`0x4B00_0000 | 35`).
#[cfg(windows)]
pub(crate) const UDP_KIND_TAG: u32 = 0x4B00_0023;

#[cfg(windows)]
pub(crate) const K_MSG_SOCKET_DATA: u32 = w32::WM_APP + 120;
#[cfg(windows)]
pub(crate) const K_MSG_SOCKET_ACCEPT: u32 = w32::WM_APP + 121;

/// Exact match to `krnln` `GetSysTypeArgData`: extracts raw wire bytes for any system basic data type.
pub(crate) fn extract_sys_arg_bytes(arg: &MDataInf) -> Option<Vec<u8>> {
    let slot = value::copy_slot(arg);
    let dt = slot.dt_data_type;
    if (dt & DATA_TYPE_SYSTEM_MASK) == 0 || dt == SDT_NULL {
        return None;
    }
    let v = slot.value;
    unsafe {
        match dt {
            SDT_TEXT => {
                let s = value::read_text(&slot);
                Some(s.as_bytes().to_vec())
            }
            SDT_BIN => Some(value::read_bytes(&slot).to_vec()),
            SDT_BYTE => Some(vec![v.byte_val]),
            SDT_SHORT => Some(v.short_val.to_ne_bytes().to_vec()),
            SDT_UINT16 => Some(v.uint16_val.to_ne_bytes().to_vec()),
            SDT_INT => Some(v.int_val.to_ne_bytes().to_vec()),
            SDT_UINT32 => Some(v.uint_val.to_ne_bytes().to_vec()),
            SDT_INT64 => Some(v.int64_val.to_ne_bytes().to_vec()),
            SDT_UINT64 => Some(v.uint64_val.to_ne_bytes().to_vec()),
            SDT_FLOAT => Some(v.float_val.to_ne_bytes().to_vec()),
            SDT_DOUBLE => Some(v.double_val.to_ne_bytes().to_vec()),
            SDT_BOOL => {
                let normalized: i32 = if v.bool_val != 0 { 1 } else { 0 };
                Some(normalized.to_ne_bytes().to_vec())
            }
            SDT_DATE_TIME => Some(v.date_val.to_ne_bytes().to_vec()),
            SDT_INT_PTR => Some(v.intptr_val.to_ne_bytes().to_vec()),
            SDT_PTR => Some(v.uintptr_val.to_ne_bytes().to_vec()),
            _ => None,
        }
    }
}

/// Exact `CPIUDPSock` / `CPIServerSock` v1 wire layout (default port `19730`).
#[cfg(windows)]
#[derive(Copy, Clone, Debug, PartialEq, Eq)]
pub(crate) struct PortOnlyProps {
    pub port: i32,
}

#[cfg(windows)]
impl Default for PortOnlyProps {
    fn default() -> Self {
        Self { port: 19730 }
    }
}

#[cfg(windows)]
impl PortOnlyProps {
    pub unsafe fn load(&mut self, data: *const u8, size: i32) -> bool {
        *self = Self::default();
        if data.is_null() || size <= 0 {
            return true;
        }
        let mut rd = PropReader::from_raw(data, size);
        let Some(ver) = rd.read_u32() else {
            return false;
        };
        if ver > 1 {
            return false;
        }
        let Some(p) = rd.read_i32() else {
            return false;
        };
        if !rd.is_ok() {
            return false;
        }
        self.port = p;
        true
    }

    pub fn save(&self, wr: &mut PropWriter) {
        wr.write_u32(1);
        wr.write_i32(self.port);
    }
}

// Pure-Win32 Winsock2 FFI (`ws2_32.dll` — already in our 9-DLL core set!)

#[cfg(windows)]
#[allow(dead_code, non_camel_case_types, non_snake_case, clashing_extern_declarations)]
pub(crate) mod net_w32 {
    use core::ffi::c_void;
    use super::w32;

    pub type SOCKET = usize;
    pub const INVALID_SOCKET: SOCKET = !0usize;
    pub const SOCKET_ERROR: i32 = -1;

    pub const AF_INET: i32 = 2;
    pub const SOCK_STREAM: i32 = 1;
    pub const SOCK_DGRAM: i32 = 2;
    pub const IPPROTO_TCP: i32 = 6;
    pub const IPPROTO_UDP: i32 = 17;

    pub const SOL_SOCKET: i32 = 0xFFFF;
    pub const SO_BROADCAST: i32 = 0x0020;
    pub const SO_REUSEADDR: i32 = 0x0004;
    pub const SOMAXCONN: i32 = 0x7FFF_FFFF;

    pub const FD_READ: i32 = 0x01;
    pub const FD_WRITE: i32 = 0x02;
    pub const FD_ACCEPT: i32 = 0x08;
    pub const FD_CLOSE: i32 = 0x20;

    pub const FIONREAD: i32 = 0x4004_667F;
    pub const WSAEWOULDBLOCK: i32 = 10035;

    pub const INADDR_ANY: u32 = 0x0000_0000;
    pub const INADDR_BROADCAST: u32 = 0xFFFF_FFFF;

    #[repr(C, align(8))]
    pub struct WSADATA_BUF {
        pub raw: [u8; 512],
    }

    #[repr(C)]
    #[derive(Copy, Clone, Default)]
    pub struct SOCKADDR_IN {
        pub sin_family: u16,
        pub sin_port: u16,
        pub sin_addr: u32,
        pub sin_zero: [u8; 8],
    }

    #[repr(C)]
    #[derive(Copy, Clone)]
    pub struct SOCKADDR {
        pub sa_family: u16,
        pub sa_data: [u8; 14],
    }

    #[repr(C)]
    pub struct ADDRINFOA {
        pub ai_flags: i32,
        pub ai_family: i32,
        pub ai_socktype: i32,
        pub ai_protocol: i32,
        pub ai_addrlen: usize,
        pub ai_canonname: *mut u8,
        pub ai_addr: *mut SOCKADDR,
        pub ai_next: *mut ADDRINFOA,
    }

    impl Default for ADDRINFOA {
        fn default() -> Self {
            Self {
                ai_flags: 0,
                ai_family: 0,
                ai_socktype: 0,
                ai_protocol: 0,
                ai_addrlen: 0,
                ai_canonname: core::ptr::null_mut(),
                ai_addr: core::ptr::null_mut(),
                ai_next: core::ptr::null_mut(),
            }
        }
    }

    #[repr(C)]
    pub struct FD_SET {
        pub fd_count: u32,
        pub fd_array: [SOCKET; 64],
    }

    impl Default for FD_SET {
        fn default() -> Self {
            Self {
                fd_count: 0,
                fd_array: [0; 64],
            }
        }
    }

    #[repr(C)]
    #[derive(Copy, Clone, Default)]
    pub struct TIMEVAL {
        pub tv_sec: i32,
        pub tv_usec: i32,
    }

    #[link(name = "ws2_32")]
    extern "system" {
        pub fn WSAStartup(w_version_requested: u16, lp_wsa_data: *mut WSADATA_BUF) -> i32;
        pub fn WSACleanup() -> i32;
        pub fn WSAGetLastError() -> i32;
        pub fn WSAAsyncSelect(s: SOCKET, hwnd: w32::HWND, w_msg: w32::UINT, l_event: i32) -> i32;
        pub fn socket(af: i32, ty: i32, protocol: i32) -> SOCKET;
        pub fn closesocket(s: SOCKET) -> i32;
        pub fn bind(s: SOCKET, name: *const SOCKADDR, namelen: i32) -> i32;
        pub fn listen(s: SOCKET, backlog: i32) -> i32;
        pub fn accept(s: SOCKET, addr: *mut SOCKADDR, addrlen: *mut i32) -> SOCKET;
        pub fn connect(s: SOCKET, name: *const SOCKADDR, namelen: i32) -> i32;
        pub fn send(s: SOCKET, buf: *const u8, len: i32, flags: i32) -> i32;
        pub fn recv(s: SOCKET, buf: *mut u8, len: i32, flags: i32) -> i32;
        pub fn sendto(
            s: SOCKET,
            buf: *const u8,
            len: i32,
            flags: i32,
            to: *const SOCKADDR,
            tolen: i32,
        ) -> i32;
        pub fn recvfrom(
            s: SOCKET,
            buf: *mut u8,
            len: i32,
            flags: i32,
            from: *mut SOCKADDR,
            fromlen: *mut i32,
        ) -> i32;
        pub fn setsockopt(
            s: SOCKET,
            level: i32,
            optname: i32,
            optval: *const c_void,
            optlen: i32,
        ) -> i32;
        pub fn ioctlsocket(s: SOCKET, cmd: i32, argp: *mut u32) -> i32;
        pub fn select(
            nfds: i32,
            readfds: *mut FD_SET,
            writefds: *mut FD_SET,
            exceptfds: *mut FD_SET,
            timeout: *const TIMEVAL,
        ) -> i32;
        pub fn getpeername(s: SOCKET, name: *mut SOCKADDR, namelen: *mut i32) -> i32;
        pub fn getsockname(s: SOCKET, name: *mut SOCKADDR, namelen: *mut i32) -> i32;
        pub fn getaddrinfo(
            nodename: *const u8,
            servname: *const u8,
            hints: *const ADDRINFOA,
            res: *mut *mut ADDRINFOA,
        ) -> i32;
        pub fn freeaddrinfo(ai: *mut ADDRINFOA);
    }

    #[inline]
    pub const fn htons(v: u16) -> u16 {
        v.to_be()
    }

    #[inline]
    pub const fn htonl(v: u32) -> u32 {
        v.to_be()
    }

    #[inline]
    pub const fn wsa_get_select_event(lparam: isize) -> u16 {
        (lparam as usize & 0xFFFF) as u16
    }
}

#[cfg(windows)]
pub(crate) struct WsaSession {
    started: bool,
}

#[cfg(windows)]
impl WsaSession {
    pub fn new() -> Self {
        let mut buf = net_w32::WSADATA_BUF { raw: [0u8; 512] };
        let ok = unsafe { net_w32::WSAStartup(0x0202, &mut buf) == 0 };
        Self { started: ok }
    }

    #[inline]
    pub fn ok(&self) -> bool {
        self.started
    }
}

#[cfg(windows)]
impl Drop for WsaSession {
    fn drop(&mut self) {
        if self.started {
            unsafe {
                net_w32::WSACleanup();
            }
            self.started = false;
        }
    }
}

#[cfg(windows)]
pub(crate) unsafe fn close_async_socket(s: &mut net_w32::SOCKET, hwnd: Handle) {
    if *s != net_w32::INVALID_SOCKET {
        if !hwnd.is_null() && w32::IsWindow(hwnd) != 0 {
            net_w32::WSAAsyncSelect(*s, hwnd, 0, 0);
        }
        net_w32::closesocket(*s);
        *s = net_w32::INVALID_SOCKET;
    }
}

#[cfg(windows)]
pub(crate) fn resolve_ipv4(host: &str, port: i32) -> Option<net_w32::SOCKADDR_IN> {
    if host.is_empty() || !(0..=65535).contains(&port) {
        return None;
    }
    let mut out = net_w32::SOCKADDR_IN {
        sin_family: net_w32::AF_INET as u16,
        sin_port: net_w32::htons(port as u16),
        sin_addr: 0,
        sin_zero: [0; 8],
    };
    if let Ok(ip) = host.parse::<Ipv4Addr>() {
        out.sin_addr = u32::from_ne_bytes(ip.octets());
        return Some(out);
    }

    let mut host_z = Vec::with_capacity(host.len() + 1);
    host_z.extend_from_slice(host.as_bytes());
    host_z.push(0);

    let hints = net_w32::ADDRINFOA {
        ai_family: net_w32::AF_INET,
        ..Default::default()
    };
    let mut res: *mut net_w32::ADDRINFOA = ptr::null_mut();
    if unsafe { net_w32::getaddrinfo(host_z.as_ptr(), ptr::null(), &hints, &mut res) } != 0
        || res.is_null()
    {
        return None;
    }

    let mut found = false;
    let mut cur = res;
    while !cur.is_null() {
        let info = unsafe { &*cur };
        if info.ai_family == net_w32::AF_INET
            && !info.ai_addr.is_null()
            && info.ai_addrlen >= core::mem::size_of::<net_w32::SOCKADDR_IN>()
        {
            let sa = unsafe { *(info.ai_addr as *const net_w32::SOCKADDR_IN) };
            out.sin_addr = sa.sin_addr;
            found = true;
            break;
        }
        cur = info.ai_next;
    }
    unsafe {
        net_w32::freeaddrinfo(res);
    }
    if found {
        Some(out)
    } else {
        None
    }
}

/// Exact match to original `krnln sockwnd.cpp:360`: `"%s:%d"` with raw `sin_port`.
#[cfg(windows)]
pub(crate) fn format_peer_id(addr: &net_w32::SOCKADDR_IN) -> String {
    let [a, b, c, d] = addr.sin_addr.to_ne_bytes();
    format!("{a}.{b}.{c}.{d}:{}", addr.sin_port as i32)
}

#[cfg(windows)]
pub(crate) unsafe fn wait_socket_writable(s: net_w32::SOCKET, timeout_sec: i32) -> bool {
    if s == net_w32::INVALID_SOCKET {
        return false;
    }
    let mut wfds = net_w32::FD_SET::default();
    wfds.fd_count = 1;
    wfds.fd_array[0] = s;
    if timeout_sec < 0 {
        net_w32::select(0, ptr::null_mut(), &mut wfds, ptr::null_mut(), ptr::null()) == 1
    } else {
        let tv = net_w32::TIMEVAL {
            tv_sec: timeout_sec,
            tv_usec: 0,
        };
        net_w32::select(0, ptr::null_mut(), &mut wfds, ptr::null_mut(), &tv) == 1
    }
}

#[cfg(windows)]
pub(crate) unsafe fn send_all_tcp(s: net_w32::SOCKET, data: &[u8], timeout_sec: i32) -> bool {
    if s == net_w32::INVALID_SOCKET {
        return false;
    }
    if data.is_empty() {
        return true;
    }
    if timeout_sec >= 0 && !wait_socket_writable(s, timeout_sec) {
        return false;
    }
    let deadline = if timeout_sec >= 0 {
        Some(Instant::now() + Duration::from_secs(timeout_sec as u64))
    } else {
        None
    };

    let mut sent = 0usize;
    while sent < data.len() {
        let chunk = (data.len() - sent).min(1 << 20);
        let n = net_w32::send(s, data.as_ptr().add(sent), chunk as i32, 0);
        if n > 0 {
            sent += n as usize;
            continue;
        }
        let err = net_w32::WSAGetLastError();
        if n == net_w32::SOCKET_ERROR && err == net_w32::WSAEWOULDBLOCK {
            let rem_sec = match deadline {
                Some(dl) => {
                    let now = Instant::now();
                    if now >= dl {
                        return false;
                    }
                    let secs = dl.saturating_duration_since(now).as_secs();
                    (secs as i32).max(1)
                }
                None => -1,
            };
            if !wait_socket_writable(s, rem_sec) {
                return false;
            }
            continue;
        }
        return false;
    }
    true
}

#[cfg(windows)]
pub(crate) unsafe fn drain_tcp_socket(s: net_w32::SOCKET) -> Vec<u8> {
    let mut out = Vec::new();
    if s == net_w32::INVALID_SOCKET {
        return out;
    }
    let mut avail: u32 = 0;
    if net_w32::ioctlsocket(s, net_w32::FIONREAD, &mut avail) == net_w32::SOCKET_ERROR {
        return out;
    }
    let req = if avail > 0 {
        (avail as usize).min(65536)
    } else {
        1024
    };
    let mut tmp = vec![0u8; req];
    loop {
        let n = net_w32::recv(s, tmp.as_mut_ptr(), tmp.len() as i32, 0);
        if n > 0 {
            out.extend_from_slice(&tmp[..n as usize]);
            let mut more: u32 = 0;
            if net_w32::ioctlsocket(s, net_w32::FIONREAD, &mut more) == net_w32::SOCKET_ERROR
                || more == 0
            {
                break;
            }
            if tmp.len() < 4096 {
                tmp.resize(4096, 0);
            }
        } else {
            break;
        }
    }
    out
}

// Shared UDP Runtime (`UDP2 [34]` and `UDP [35]`)

#[cfg(windows)]
pub(crate) struct UdpSharedState {
    pub hwnd: Handle,
    pub form_id: u32,
    pub unit_id: u32,
    pub in_design_mode: bool,
    pub props: PortOnlyProps,
    pub wsa: WsaSession,
    pub sock: net_w32::SOCKET,
    pub recv_buf: Vec<u8>,
}

#[cfg(windows)]
impl Drop for UdpSharedState {
    fn drop(&mut self) {
        unsafe {
            close_async_socket(&mut self.sock, self.hwnd);
        }
    }
}

#[cfg(windows)]
impl UdpSharedState {
    pub unsafe fn bind_port(&mut self, new_port: i32) -> bool {
        let clamped = new_port.clamp(1, 65535);
        self.props.port = clamped;
        if self.in_design_mode
            || !self.wsa.ok()
            || self.hwnd.is_null()
            || w32::IsWindow(self.hwnd) == 0
        {
            return false;
        }
        close_async_socket(&mut self.sock, self.hwnd);
        self.sock = net_w32::socket(net_w32::AF_INET, net_w32::SOCK_DGRAM, net_w32::IPPROTO_UDP);
        if self.sock == net_w32::INVALID_SOCKET {
            return false;
        }

        let addr = net_w32::SOCKADDR_IN {
            sin_family: net_w32::AF_INET as u16,
            sin_port: net_w32::htons(self.props.port as u16),
            sin_addr: net_w32::htonl(net_w32::INADDR_ANY),
            sin_zero: [0; 8],
        };
        if net_w32::bind(
            self.sock,
            (&addr as *const net_w32::SOCKADDR_IN) as *const net_w32::SOCKADDR,
            core::mem::size_of::<net_w32::SOCKADDR_IN>() as i32,
        ) == net_w32::SOCKET_ERROR
            || net_w32::WSAAsyncSelect(self.sock, self.hwnd, K_MSG_SOCKET_DATA, net_w32::FD_READ)
                == net_w32::SOCKET_ERROR
        {
            close_async_socket(&mut self.sock, self.hwnd);
            return false;
        }
        true
    }

    pub unsafe fn send_datagram(&self, host: Option<&str>, port: i32, data: &[u8]) -> bool {
        if self.sock == net_w32::INVALID_SOCKET {
            return false;
        }
        if data.is_empty() {
            return true;
        }
        if data.len() > (i32::MAX as usize) {
            return false;
        }
        let port = port.clamp(1, 65535);
        let broadcast = host.map(|s| s.is_empty()).unwrap_or(true);
        let addr = if broadcast {
            let enable: i32 = 1;
            if net_w32::setsockopt(
                self.sock,
                net_w32::SOL_SOCKET,
                net_w32::SO_BROADCAST,
                (&enable as *const i32) as *const c_void,
                core::mem::size_of::<i32>() as i32,
            ) == net_w32::SOCKET_ERROR
            {
                return false;
            }
            net_w32::SOCKADDR_IN {
                sin_family: net_w32::AF_INET as u16,
                sin_port: net_w32::htons(port as u16),
                sin_addr: net_w32::htonl(net_w32::INADDR_BROADCAST),
                sin_zero: [0; 8],
            }
        } else {
            let Some(a) = resolve_ipv4(host.unwrap_or(""), port) else {
                return false;
            };
            a
        };

        let sent = net_w32::sendto(
            self.sock,
            data.as_ptr(),
            data.len() as i32,
            0,
            (&addr as *const net_w32::SOCKADDR_IN) as *const net_w32::SOCKADDR,
            core::mem::size_of::<net_w32::SOCKADDR_IN>() as i32,
        );

        if broadcast {
            let disable: i32 = 0;
            net_w32::setsockopt(
                self.sock,
                net_w32::SOL_SOCKET,
                net_w32::SO_BROADCAST,
                (&disable as *const i32) as *const c_void,
                core::mem::size_of::<i32>() as i32,
            );
        }
        sent == (data.len() as i32)
    }
}

#[cfg(windows)]
unsafe fn udp_msg_handler(
    state_raw: *mut c_void,
    hwnd: Handle,
    msg: u32,
    wparam: usize,
    _lparam: isize,
) -> Option<isize> {
    let st = &mut *(state_raw as *mut UdpSharedState);
    if !st.in_design_mode && msg == K_MSG_SOCKET_DATA {
        if st.sock != net_w32::INVALID_SOCKET && wparam == st.sock {
            let mut avail: u32 = 0;
            if net_w32::ioctlsocket(st.sock, net_w32::FIONREAD, &mut avail) != net_w32::SOCKET_ERROR
                && avail <= 0x0100_0000
            {
                let want = if avail > 0 { avail as usize } else { 65535 };
                let mut pkt = vec![0u8; want];
                let n = net_w32::recvfrom(
                    st.sock,
                    pkt.as_mut_ptr(),
                    pkt.len() as i32,
                    0,
                    ptr::null_mut(),
                    ptr::null_mut(),
                );
                if n > 0 {
                    pkt.truncate(n as usize);
                    st.recv_buf = pkt;
                    let _ = fire_unit_event_full(st.form_id, st.unit_id, 0, &[]);
                    st.recv_buf.clear();
                }
            }
        }
        return Some(0);
    }
    if msg == w32::WM_DESTROY {
        close_async_socket(&mut st.sock, hwnd);
    }
    handle_non_visual_design_msg(st.in_design_mode, 1080, hwnd, msg, wparam)
}

#[cfg(windows)]
unsafe fn udp_on_nc_destroy(state_raw: *mut c_void, hwnd: Handle) {
    let st = &mut *(state_raw as *mut UdpSharedState);
    close_async_socket(&mut st.sock, hwnd);
    st.hwnd = ptr::null_mut();
}

#[cfg(windows)]
pub(crate) unsafe fn with_udp_state<R>(
    h_unit: HUnit,
    f: impl FnOnce(&mut UdpSharedState) -> R,
) -> Option<R> {
    let p = ui_host::find_unit_state_ptr(h_unit, UDP_KIND_TAG);
    let p = if p.is_null() {
        ui_host::find_unit_state_ptr(h_unit, UDP2_KIND_TAG)
    } else {
        p
    };
    if p.is_null() {
        None
    } else {
        Some(f(&mut *(p as *mut UdpSharedState)))
    }
}

#[cfg(windows)]
pub(crate) unsafe fn with_udp_state_by_arg<R>(
    args: &[MDataInf],
    f: impl FnOnce(&mut UdpSharedState) -> R,
) -> Option<R> {
    let slot = value::arg_at(args, 0)?;
    let unit = slot.value.unit;
    let hunit = ui_host::resolve_unit_handle(unit.form_id, unit.unit_id, true);
    with_udp_state(hunit, f)
}

#[cfg(windows)]
#[allow(clippy::too_many_arguments)]
pub(crate) unsafe fn create_udp_unit(
    tag: u32,
    all_data: *mut Byte,
    all_data_size: i32,
    style: Dword,
    parent_wnd: Handle,
    id: u32,
    x: i32,
    y: i32,
    cx: i32,
    cy: i32,
    win_form_id: Dword,
    unit_id: Dword,
    in_design_mode: Bool,
) -> HUnit {
    let mut props = PortOnlyProps::default();
    if !props.load(all_data, all_data_size) {
        return 0;
    }
    let design = in_design_mode != 0;
    let (hwnd, reflect_parent) =
        create_non_visual_hwnd("_EL_UDPSock", style, x, y, cx, cy, parent_wnd, id, design);
    if hwnd.is_null() {
        return 0;
    }

    let mut state = Box::new(UdpSharedState {
        hwnd,
        form_id: win_form_id,
        unit_id,
        in_design_mode: design,
        props,
        wsa: WsaSession::new(),
        sock: net_w32::INVALID_SOCKET,
        recv_buf: Vec::new(),
    });
    if !design {
        let port = state.props.port;
        let _ = state.bind_port(port);
    }

    let hunit = ui_host::register_native_unit(
        hwnd,
        reflect_parent,
        win_form_id,
        unit_id,
        design,
        tag,
        state,
        Some(udp_msg_handler),
        None,
        Some(udp_on_nc_destroy),
    );
    if hunit == 0 {
        w32::DestroyWindow(hwnd);
    }
    hunit
}

#[cfg(windows)]
pub(crate) unsafe fn notify_udp_prop_changed(
    h_unit: HUnit,
    property_index: i32,
    property_value: *mut UnitPropertyValue,
    tip_text: *mut *mut core::ffi::c_char,
) -> Bool {
    if !tip_text.is_null() {
        *tip_text = ptr::null_mut();
    }
    if property_value.is_null() || property_index != 0 {
        return 0;
    }
    let p = (*property_value).int_val.clamp(1, 65535);
    let _ = with_udp_state(h_unit, |st| {
        if st.props.port != p || (!st.in_design_mode && st.sock == net_w32::INVALID_SOCKET) {
            st.props.port = p;
            if !st.in_design_mode {
                let _ = st.bind_port(p);
            }
        }
    });
    0
}

#[cfg(windows)]
pub(crate) unsafe fn get_udp_prop_data(
    h_unit: HUnit,
    property_index: i32,
    property_value: *mut UnitPropertyValue,
) -> Bool {
    if property_value.is_null() || property_index != 0 {
        return 0;
    }
    with_udp_state(h_unit, |st| {
        (*property_value).int_val = st.props.port;
        1
    })
    .unwrap_or(0)
}

#[cfg(windows)]
pub(crate) unsafe fn get_udp_all_prop_data(h_unit: HUnit) -> Handle {
    with_udp_state(h_unit, |st| {
        let mut wr = PropWriter::with_capacity(8);
        st.props.save(&mut wr);
        wr.to_hglobal(None)
    })
    .unwrap_or(ptr::null_mut())
}

#[cfg(windows)]
#[allow(clippy::too_many_arguments)]
unsafe extern "system" fn create_unit(
    all_data: *mut Byte,
    all_data_size: i32,
    style: Dword,
    parent_wnd: Handle,
    id: u32,
    _menu: Handle,
    x: i32,
    y: i32,
    cx: i32,
    cy: i32,
    win_form_id: Dword,
    unit_id: Dword,
    _design_wnd: Handle,
    in_design_mode: Bool,
) -> HUnit {
    create_udp_unit(
        UDP2_KIND_TAG,
        all_data,
        all_data_size,
        style,
        parent_wnd,
        id,
        x,
        y,
        cx,
        cy,
        win_form_id,
        unit_id,
        in_design_mode,
    )
}

#[cfg(windows)]
unsafe extern "system" fn notify_property_changed(
    h_unit: HUnit,
    property_index: i32,
    property_value: *mut UnitPropertyValue,
    tip_text: *mut *mut core::ffi::c_char,
) -> Bool {
    notify_udp_prop_changed(h_unit, property_index, property_value, tip_text)
}

#[cfg(windows)]
unsafe extern "system" fn get_property_data(
    h_unit: HUnit,
    property_index: i32,
    property_value: *mut UnitPropertyValue,
) -> Bool {
    get_udp_prop_data(h_unit, property_index, property_value)
}

#[cfg(windows)]
unsafe extern "system" fn get_all_property_data(h_unit: HUnit) -> Handle {
    get_udp_all_prop_data(h_unit)
}

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = UDP2,
    |id| {
        #[cfg(windows)]
        {
            match id {
                InterfaceId::CREATE_UNIT => Some(transmute::<PfnCreateUnit, PfnInterface>(create_unit)),
                InterfaceId::NOTIFY_PROPERTY_CHANGED => Some(transmute::<PfnNotifyPropertyChanged, PfnInterface>(notify_property_changed)),
                InterfaceId::GET_PROPERTY_DATA => Some(transmute::<PfnGetPropertyData, PfnInterface>(get_property_data)),
                InterfaceId::GET_ALL_PROPERTY_DATA => Some(transmute::<PfnGetAllPropertyData, PfnInterface>(get_all_property_data)),
                _ => None,
            }
        }
        #[cfg(not(windows))]
        {
            let _ = (id, transmute::<usize, usize>, ptr::null::<c_void>(), Ipv4Addr::LOCALHOST, Duration::ZERO, Instant::now);
            None
        }
    }
}

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(34);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("数据报"),
    eg_name: edk::cstr!("UDP2"),
    explain: edk::cstr!("数据报是一种不可靠、小数据量的网络数据交互方式。如果传递的数据量过大，有可能会失败，最好不要超过 127 字节。如需要大数据量或者可靠数据传送方式，请使用基于连接的其它网络组件"),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::HIDDEN.raw() | DataTypeState::WINDOW_UNIT.raw() | DataTypeState::FUNCTION_PROVIDER.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 1080,
    event_count: 1,
    event_begin: EVENTS.as_ptr(),
    property_count: 9,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};

#[cfg(all(test, windows))]
mod tests {
    use super::*;
    use core::ffi::c_char;
    use std::ffi::{CStr, CString};
    use std::net::{TcpListener, UdpSocket};
    use std::sync::Mutex;

    #[allow(non_camel_case_types, non_snake_case, clashing_extern_declarations)]
    mod test_w32 {
        use super::w32;
        pub const PM_REMOVE: u32 = 0x0001;
        #[repr(C)]
        #[derive(Copy, Clone, Default)]
        pub struct MSG {
            pub hwnd: w32::HWND,
            pub message: w32::UINT,
            pub wParam: w32::WPARAM,
            pub lParam: w32::LPARAM,
            pub time: w32::DWORD,
            pub pt: w32::POINT,
        }
        #[link(name = "user32")]
        extern "system" {
            pub fn PeekMessageW(
                lp_msg: *mut MSG,
                hwnd: w32::HWND,
                min: u32,
                max: u32,
                remove: u32,
            ) -> w32::BOOL;
            pub fn TranslateMessage(lp_msg: *const MSG) -> w32::BOOL;
            pub fn DispatchMessageW(lp_msg: *const MSG) -> w32::LRESULT;
        }
    }

    #[link(name = "kernel32")]
    extern "system" {
        fn GetProcessHeap() -> Handle;
        fn HeapAlloc(h_heap: Handle, dw_flags: u32, dw_bytes: usize) -> *mut c_void;
        fn HeapReAlloc(
            h_heap: Handle,
            dw_flags: u32,
            lp_mem: *mut c_void,
            dw_bytes: usize,
        ) -> *mut c_void;
        fn HeapFree(h_heap: Handle, dw_flags: u32, lp_mem: *mut c_void) -> i32;
    }

    unsafe fn handle_heap_notify(msg: NotifySys, p1: NotifyParam, p2: NotifyParam) -> Option<NotifyRet> {
        const HEAP_ZERO_MEMORY: u32 = 0x0000_0008;
        match msg {
            NotifySys::NRS_MALLOC => {
                let ptr = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, p1.max(1));
                Some(ptr as usize as NotifyRet)
            }
            NotifySys::NRS_MREALLOC => {
                let ptr = if p1 == 0 {
                    HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, p2.max(1))
                } else {
                    HeapReAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, p1 as *mut c_void, p2.max(1))
                };
                Some(ptr as usize as NotifyRet)
            }
            NotifySys::NRS_MFREE => {
                if p1 != 0 {
                    HeapFree(GetProcessHeap(), 0, p1 as *mut c_void);
                }
                Some(1)
            }
            _ => None,
        }
    }

    struct RestoreNotify(Option<PfnNotifySys>);
    impl Drop for RestoreNotify {
        fn drop(&mut self) {
            edk::host::set_notify_sys(self.0);
        }
    }

    fn mk_unit_arg(dt: DataType, form_id: u32, unit_id: u32) -> MDataInf {
        let mut v = MDataValue::zeroed();
        v.unit = UnitRef { form_id, unit_id };
        MDataInf {
            value: v,
            dt_data_type: dt,
        }
    }

    fn mk_text_arg(s: &CString) -> MDataInf {
        let mut v = MDataValue::zeroed();
        v.text_ptr = s.as_ptr() as *mut c_char;
        MDataInf {
            value: v,
            dt_data_type: SDT_TEXT,
        }
    }

    fn mk_int_arg(n: i32) -> MDataInf {
        let mut v = MDataValue::zeroed();
        v.int_val = n;
        MDataInf {
            value: v,
            dt_data_type: SDT_INT,
        }
    }

    unsafe fn pump_messages_for(ms: u64) {
        let end = Instant::now() + Duration::from_millis(ms);
        let mut msg: test_w32::MSG = core::mem::zeroed();
        while Instant::now() < end {
            let mut processed = false;
            while test_w32::PeekMessageW(&mut msg, ptr::null_mut(), 0, 0, test_w32::PM_REMOVE) != 0 {
                test_w32::TranslateMessage(&msg);
                test_w32::DispatchMessageW(&msg);
                processed = true;
            }
            if !processed {
                std::thread::sleep(Duration::from_millis(5));
            }
        }
    }

    #[derive(Default)]
    struct UdpCapture {
        payload: Vec<u8>,
        events: usize,
    }

    static UDP_CAP: Mutex<Option<UdpCapture>> = Mutex::new(None);
    static UDP_RECV_TARGET: Mutex<(u32, u32)> = Mutex::new((0, 0));

    unsafe extern "system" fn mock_udp_notify(
        msg: NotifySys,
        p1: NotifyParam,
        p2: NotifyParam,
    ) -> NotifyRet {
        if let Some(r) = handle_heap_notify(msg, p1, p2) {
            return r;
        }
        if msg == NotifySys::NRS_EVENT_NOTIFY && p1 != 0 {
            let ev = &*(p1 as *const EventNotify);
            let target = *UDP_RECV_TARGET.lock().unwrap_or_else(|e| e.into_inner());
            if ev.form_id == target.0 && ev.unit_id == target.1 && ev.event_index == 0 {
                let mut args = [mk_unit_arg(0x0001_0024, target.0, target.1)];
                let mut ret = MDataInf::zeroed();
                (crate::commands::win32_net::FN_UDP_RECV.func)(&mut ret, 1, args.as_mut_ptr());
                let bytes = edk::marshal::bin_to_slice(ret.value.bin_ptr).to_vec();
                if !ret.value.bin_ptr.is_null() {
                    edk::host::free(ret.value.bin_ptr as *mut c_void);
                }
                if let Some(cap) = UDP_CAP.lock().unwrap_or_else(|e| e.into_inner()).as_mut() {
                    cap.payload = bytes;
                    cap.events += 1;
                }
            }
            return 1;
        }
        0
    }

    #[test]
    fn udp_live_loopback_send_and_recv() {
        let _lock = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
        let _restore = RestoreNotify(edk::host::get_notify_sys());
        edk::host::set_notify_sys(Some(mock_udp_notify));

        // Reserve two free ephemeral ports and release them immediately for our UDP units
        let s1 = UdpSocket::bind("127.0.0.1:0").unwrap();
        let s2 = UdpSocket::bind("127.0.0.1:0").unwrap();
        let port_sender = s1.local_addr().unwrap().port() as i32;
        let port_recver = s2.local_addr().unwrap().port() as i32;
        drop(s1);
        drop(s2);

        *UDP_CAP.lock().unwrap_or_else(|e| e.into_inner()) = Some(UdpCapture::default());
        *UDP_RECV_TARGET.lock().unwrap_or_else(|e| e.into_inner()) = (0x7500, 0x3502);

        unsafe {
            let mut wr_a = PropWriter::new();
            PortOnlyProps { port: port_sender }.save(&mut wr_a);
            let mut ba = wr_a.into_bytes();

            let mut wr_b = PropWriter::new();
            PortOnlyProps { port: port_recver }.save(&mut wr_b);
            let mut bb = wr_b.into_bytes();

            // Sender is [34] UDP2, receiver is [35] UDP -> exercises both types!
            let h_a = create_unit(
                ba.as_mut_ptr(),
                ba.len() as i32,
                0,
                ptr::null_mut(),
                0x3501,
                ptr::null_mut(),
                0,
                0,
                24,
                24,
                0x7500,
                0x3501,
                ptr::null_mut(),
                0,
            );
            let udp_create: PfnCreateUnit = core::mem::transmute(
                crate::types::udp::get_interface(InterfaceId::CREATE_UNIT).unwrap(),
            );
            let h_b = udp_create(
                bb.as_mut_ptr(),
                bb.len() as i32,
                0,
                ptr::null_mut(),
                0x3502,
                ptr::null_mut(),
                0,
                0,
                24,
                24,
                0x7500,
                0x3502,
                ptr::null_mut(),
                0,
            );
            assert_ne!(h_a, 0);
            assert_ne!(h_b, 0);

            let host = CString::new("127.0.0.1").unwrap();
            let body = CString::new("hello-udp-中文").unwrap();
            let mut args = [
                mk_unit_arg(0x0001_0023, 0x7500, 0x3501),
                mk_text_arg(&host),
                mk_int_arg(port_recver),
                mk_text_arg(&body),
            ];
            let mut ret = MDataInf::zeroed();
            (crate::commands::win32_net::FN_UDP_SEND.func)(&mut ret, 4, args.as_mut_ptr());
            let ok_send = ret.value.bool_val;
            assert_eq!(ok_send, 1);

            let deadline = Instant::now() + Duration::from_secs(2);
            while Instant::now() < deadline {
                pump_messages_for(20);
                let done = UDP_CAP
                    .lock()
                    .unwrap_or_else(|e| e.into_inner())
                    .as_ref()
                    .map(|c| c.events > 0)
                    .unwrap_or(false);
                if done {
                    break;
                }
            }

            let cap = UDP_CAP.lock().unwrap_or_else(|e| e.into_inner()).take().unwrap();
            assert_eq!(cap.events, 1);
            assert_eq!(cap.payload, "hello-udp-中文".as_bytes());

            w32::DestroyWindow(ui_host::get_hwnd_of_cwnd_object(h_a));
            w32::DestroyWindow(ui_host::get_hwnd_of_cwnd_object(h_b));
        }
    }

    #[derive(Default)]
    struct TcpCapture {
        peer_id: String,
        srv_received: Vec<u8>,
        cli_received: Vec<u8>,
        srv_enters: usize,
        srv_leaves: usize,
        cli_disconnects: usize,
    }

    static TCP_CAP: Mutex<Option<TcpCapture>> = Mutex::new(None);

    unsafe extern "system" fn mock_tcp_notify(
        msg: NotifySys,
        p1: NotifyParam,
        p2: NotifyParam,
    ) -> NotifyRet {
        if let Some(r) = handle_heap_notify(msg, p1, p2) {
            return r;
        }
        if msg == NotifySys::NRS_EVENT_NOTIFY && p1 != 0 {
            let ev = &*(p1 as *const EventNotify);
            if ev.form_id == 0x7600 && ev.unit_id == 0x3701 {
                // Server events: 0=data, 1=enter, 2=leave
                let mut u_args = [mk_unit_arg(0x0001_0026, 0x7600, 0x3701)];
                match ev.event_index {
                    1 => {
                        let mut r = MDataInf::zeroed();
                        (crate::commands::win32_net::CLASS_SERVER_FN_GET_CLIENT.func)(
                            &mut r,
                            1,
                            u_args.as_mut_ptr(),
                        );
                        let peer = if !r.value.text_ptr.is_null() {
                            let s = CStr::from_ptr(r.value.text_ptr).to_string_lossy().into_owned();
                            edk::host::free(r.value.text_ptr as *mut c_void);
                            s
                        } else {
                            String::new()
                        };
                        if let Some(cap) = TCP_CAP.lock().unwrap_or_else(|e| e.into_inner()).as_mut() {
                            cap.peer_id = peer;
                            cap.srv_enters += 1;
                        }
                    }
                    0 => {
                        let mut r = MDataInf::zeroed();
                        (crate::commands::win32_net::CLASS_SERVER_FN_SERVER_RECV.func)(
                            &mut r,
                            1,
                            u_args.as_mut_ptr(),
                        );
                        let bytes = edk::marshal::bin_to_slice(r.value.bin_ptr).to_vec();
                        if !r.value.bin_ptr.is_null() {
                            edk::host::free(r.value.bin_ptr as *mut c_void);
                        }
                        if let Some(cap) = TCP_CAP.lock().unwrap_or_else(|e| e.into_inner()).as_mut() {
                            cap.srv_received.extend_from_slice(&bytes);
                        }
                    }
                    2 => {
                        if let Some(cap) = TCP_CAP.lock().unwrap_or_else(|e| e.into_inner()).as_mut() {
                            cap.srv_leaves += 1;
                        }
                    }
                    _ => {}
                }
            } else if ev.form_id == 0x7600 && ev.unit_id == 0x3601 {
                // Client events: 0=data, 1=disconnect
                let mut u_args = [mk_unit_arg(0x0001_0025, 0x7600, 0x3601)];
                match ev.event_index {
                    0 => {
                        let mut r = MDataInf::zeroed();
                        (crate::commands::win32_net::CLASS_CLIENT_FN_CLIENT_RECV.func)(
                            &mut r,
                            1,
                            u_args.as_mut_ptr(),
                        );
                        let bytes = edk::marshal::bin_to_slice(r.value.bin_ptr).to_vec();
                        if !r.value.bin_ptr.is_null() {
                            edk::host::free(r.value.bin_ptr as *mut c_void);
                        }
                        if let Some(cap) = TCP_CAP.lock().unwrap_or_else(|e| e.into_inner()).as_mut() {
                            cap.cli_received.extend_from_slice(&bytes);
                        }
                    }
                    1 => {
                        if let Some(cap) = TCP_CAP.lock().unwrap_or_else(|e| e.into_inner()).as_mut() {
                            cap.cli_disconnects += 1;
                        }
                    }
                    _ => {}
                }
            }
            return 1;
        }
        0
    }

    #[test]
    fn tcp_client_server_live_loopback_and_methods() {
        let _lock = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
        let _restore = RestoreNotify(edk::host::get_notify_sys());
        edk::host::set_notify_sys(Some(mock_tcp_notify));

        let probe = TcpListener::bind("127.0.0.1:0").unwrap();
        let port = probe.local_addr().unwrap().port() as i32;
        drop(probe);

        *TCP_CAP.lock().unwrap_or_else(|e| e.into_inner()) = Some(TcpCapture::default());

        unsafe {
            let mut wr_s = PropWriter::new();
            PortOnlyProps { port }.save(&mut wr_s);
            let mut bs = wr_s.into_bytes();

            let srv_create: PfnCreateUnit = core::mem::transmute(
                crate::types::server::get_interface(InterfaceId::CREATE_UNIT).unwrap(),
            );
            let cli_create: PfnCreateUnit = core::mem::transmute(
                crate::types::client::get_interface(InterfaceId::CREATE_UNIT).unwrap(),
            );

            let h_srv = srv_create(
                bs.as_mut_ptr(),
                bs.len() as i32,
                0,
                ptr::null_mut(),
                0x3701,
                ptr::null_mut(),
                0,
                0,
                24,
                24,
                0x7600,
                0x3701,
                ptr::null_mut(),
                0,
            );
            let h_cli = cli_create(
                ptr::null_mut(),
                0,
                0,
                ptr::null_mut(),
                0x3601,
                ptr::null_mut(),
                0,
                0,
                24,
                24,
                0x7600,
                0x3601,
                ptr::null_mut(),
                0,
            );
            assert_ne!(h_srv, 0);
            assert_ne!(h_cli, 0);

            // Connect client -> server
            let host = CString::new("127.0.0.1").unwrap();
            let mut conn_args = [
                mk_unit_arg(0x0001_0025, 0x7600, 0x3601),
                mk_text_arg(&host),
                mk_int_arg(port),
            ];
            let mut ret = MDataInf::zeroed();
            (crate::commands::win32_net::CLASS_CLIENT_FN_CONNECT.func)(&mut ret, 3, conn_args.as_mut_ptr());
            let ok_conn = ret.value.bool_val;
            assert_eq!(ok_conn, 1);

            let deadline = Instant::now() + Duration::from_secs(2);
            while Instant::now() < deadline {
                pump_messages_for(15);
                if TCP_CAP.lock().unwrap_or_else(|e| e.into_inner()).as_ref().unwrap().srv_enters > 0 {
                    break;
                }
            }
            let peer_id = TCP_CAP
                .lock()
                .unwrap_or_else(|e| e.into_inner())
                .as_ref()
                .unwrap()
                .peer_id
                .clone();
            assert!(peer_id.starts_with("127.0.0.1:"), "unexpected peer_id: {peer_id}");

            // Client -> Server send
            let ping = CString::new("ping-from-client").unwrap();
            let mut csend_args = [
                mk_unit_arg(0x0001_0025, 0x7600, 0x3601),
                mk_text_arg(&ping),
            ];
            ret = MDataInf::zeroed();
            (crate::commands::win32_net::CLASS_CLIENT_FN_CLIENT_SEND.func)(
                &mut ret,
                2,
                csend_args.as_mut_ptr(),
            );
            let ok_csend = ret.value.bool_val;
            assert_eq!(ok_csend, 1);

            let deadline2 = Instant::now() + Duration::from_secs(2);
            while Instant::now() < deadline2 {
                pump_messages_for(15);
                if TCP_CAP
                    .lock()
                    .unwrap_or_else(|e| e.into_inner())
                    .as_ref()
                    .unwrap()
                    .srv_received
                    .len()
                    >= 16
                {
                    break;
                }
            }
            assert_eq!(
                TCP_CAP.lock().unwrap_or_else(|e| e.into_inner()).as_ref().unwrap().srv_received,
                b"ping-from-client"
            );

            // Server -> Client send
            let peer_c = CString::new(peer_id.as_str()).unwrap();
            let pong = CString::new("pong-from-server").unwrap();
            let mut ssend_args = [
                mk_unit_arg(0x0001_0026, 0x7600, 0x3701),
                mk_text_arg(&peer_c),
                mk_text_arg(&pong),
            ];
            ret = MDataInf::zeroed();
            (crate::commands::win32_net::CLASS_SERVER_FN_SERVER_SEND.func)(
                &mut ret,
                3,
                ssend_args.as_mut_ptr(),
            );
            let ok_ssend = ret.value.bool_val;
            assert_eq!(ok_ssend, 1);

            let deadline3 = Instant::now() + Duration::from_secs(2);
            while Instant::now() < deadline3 {
                pump_messages_for(15);
                if TCP_CAP
                    .lock()
                    .unwrap_or_else(|e| e.into_inner())
                    .as_ref()
                    .unwrap()
                    .cli_received
                    .len()
                    >= 16
                {
                    break;
                }
            }
            assert_eq!(
                TCP_CAP.lock().unwrap_or_else(|e| e.into_inner()).as_ref().unwrap().cli_received,
                b"pong-from-server"
            );

            // Server kicks client -> verify client receives Event[1] (连接断开), then client closes cleanly
            let mut kick_args = [
                mk_unit_arg(0x0001_0026, 0x7600, 0x3701),
                mk_text_arg(&peer_c),
            ];
            ret = MDataInf::zeroed();
            (crate::commands::win32_net::CLASS_SERVER_FN_SERVER_CLOSE_CLIENT.func)(
                &mut ret,
                2,
                kick_args.as_mut_ptr(),
            );

            let deadline4 = Instant::now() + Duration::from_secs(2);
            while Instant::now() < deadline4 {
                pump_messages_for(15);
                if TCP_CAP
                    .lock()
                    .unwrap_or_else(|e| e.into_inner())
                    .as_ref()
                    .unwrap()
                    .cli_disconnects
                    > 0
                {
                    break;
                }
            }
            assert!(
                TCP_CAP
                    .lock()
                    .unwrap_or_else(|e| e.into_inner())
                    .as_ref()
                    .unwrap()
                    .cli_disconnects
                    >= 1
            );

            let mut close_args = [mk_unit_arg(0x0001_0025, 0x7600, 0x3601)];
            ret = MDataInf::zeroed();
            (crate::commands::win32_net::CLASS_CLIENT_FN_CLOSE_CONNECT.func)(
                &mut ret,
                1,
                close_args.as_mut_ptr(),
            );

            let _ = TCP_CAP.lock().unwrap_or_else(|e| e.into_inner()).take();
            w32::DestroyWindow(ui_host::get_hwnd_of_cwnd_object(h_cli));
            w32::DestroyWindow(ui_host::get_hwnd_of_cwnd_object(h_srv));
        }
    }
}
