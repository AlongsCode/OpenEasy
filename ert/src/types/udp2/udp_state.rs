//! `UDP2 [34]` 与 `UDP [35]` 共用的非可视窗口生命周期与异步数据报收发状态。

use core::ffi::c_void;
use core::ptr;

use edk::abi::*;

use crate::runtime::ui_common::{fire_unit_event_full, w32, PropWriter};
use crate::runtime::ui_host;
use crate::runtime::value;
use crate::types::timer::{create_non_visual_hwnd, handle_non_visual_design_msg};

use super::net_w32;
use super::sock_helpers::{
    close_async_socket, resolve_ipv4, PortOnlyProps, WsaSession, K_MSG_SOCKET_DATA,
};

/// `[34] UDP2` 组件类型标记（`0x4B00_0000 | 34`）。
pub(crate) const UDP2_KIND_TAG: u32 = 0x4B00_0022;
/// `[35] UDP` 组件类型标记（`0x4B00_0000 | 35`）。
pub(crate) const UDP_KIND_TAG: u32 = 0x4B00_0023;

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

impl Drop for UdpSharedState {
    fn drop(&mut self) {
        unsafe {
            close_async_socket(&mut self.sock, self.hwnd);
        }
    }
}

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

unsafe fn udp_on_nc_destroy(state_raw: *mut c_void, hwnd: Handle) {
    let st = &mut *(state_raw as *mut UdpSharedState);
    close_async_socket(&mut st.sock, hwnd);
    st.hwnd = ptr::null_mut();
}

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

pub(crate) unsafe fn with_udp_state_by_arg<R>(
    args: &[MDataInf],
    f: impl FnOnce(&mut UdpSharedState) -> R,
) -> Option<R> {
    let slot = value::arg_at(args, 0)?;
    let unit = slot.value.unit;
    let hunit = ui_host::resolve_unit_handle(unit.form_id, unit.unit_id, true);
    with_udp_state(hunit, f)
}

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

pub(crate) unsafe fn get_udp_all_prop_data(h_unit: HUnit) -> Handle {
    with_udp_state(h_unit, |st| {
        let mut wr = PropWriter::with_capacity(8);
        st.props.save(&mut wr);
        wr.to_hglobal(None)
    })
    .unwrap_or(ptr::null_mut())
}
