//! Win32 Winsock2 FFI 绑定（`ws2_32.dll`）。

use core::ffi::c_void;

use crate::runtime::ui_common::w32;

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
