//! 网络与串口组件共用的系统基础类型字节提取、端口属性序列化及 Winsock2 辅助函数。

#[cfg(windows)]
use core::ptr;
#[cfg(windows)]
use std::net::Ipv4Addr;
#[cfg(windows)]
use std::time::{Duration, Instant};

use edk::abi::*;

#[cfg(windows)]
use crate::runtime::ui_common::{w32, PropReader, PropWriter};
use crate::runtime::value;

#[cfg(windows)]
use super::net_w32;

#[cfg(windows)]
pub(crate) const K_MSG_SOCKET_DATA: u32 = w32::WM_APP + 120;
#[cfg(windows)]
pub(crate) const K_MSG_SOCKET_ACCEPT: u32 = w32::WM_APP + 121;

/// 提取系统基本类型参数的原始字节内容（对应原库 `GetSysTypeArgData`）。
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

/// `CPIUDPSock` / `CPIServerSock` v1 属性序列化结构（默认端口 `19730`）。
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

/// 按原库 `sockwnd.cpp` 格式构造对端标识：以原始 `sin_port` 拼接 `"%s:%d"`。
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
