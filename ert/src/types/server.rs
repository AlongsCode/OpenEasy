//! 数据类型 37「服务器」 (Server) — Pure-Win32 Winsock2 TCP Server (`type_id = 37 / 0x00010026`).

use core::ffi::c_void;
use core::mem::transmute;
use core::ptr;

use edk::abi::*;

#[cfg(windows)]
use crate::runtime::ui_common::{fire_unit_event_full, w32, PropWriter};
#[cfg(windows)]
use crate::runtime::ui_host;
#[cfg(windows)]
use crate::types::timer::{create_non_visual_hwnd, handle_non_visual_design_msg};
#[cfg(windows)]
use crate::types::udp2::{
    close_async_socket, drain_tcp_socket, format_peer_id, net_w32, send_all_tcp, PortOnlyProps,
    WsaSession, K_MSG_SOCKET_ACCEPT, K_MSG_SOCKET_DATA,
};

static PROPERTIES: [UnitProperty; 9] = edk::edk_host_public_props![
    edk::edk_unit_prop!("端口", "port", PropertyKind::INT, PropertyState::OS_WINDOWS, "指定监听数据到达的端口号，可以是大于 0 小于 32767 的任何自定数值"),
];

static EVENTS: [EventInfo2; 3] = [
    edk::edk_event2!("数据到达", "当有数据到达后，会产生本事件。在本事件的处理子程序中调用“取回数据”方法即可取回本次所收到的数据"),
    edk::edk_event2!("客户进入", "当有新客户连接入本服务器组件后，会产生本事件。在本事件的处理子程序中调用“取回客户”方法即可取回此新客户的地址（IP地址 + 端口）"),
    edk::edk_event2!("客户离开", "当有已连接客户断开与本服务器组件的连接后，会产生本事件。在本事件的处理子程序中调用“取回客户”方法即可取回此客户的地址（IP地址 + 端口）"),
];

/// Unique `kind_tag` for `[37] 服务器` (`0x4B00_0000 | 37`).
#[cfg(windows)]
pub(crate) const SERVER_KIND_TAG: u32 = 0x4B00_0025;

#[cfg(windows)]
pub(crate) struct ServerClientEntry {
    pub sock: net_w32::SOCKET,
    pub name: String,
}

#[cfg(windows)]
pub(crate) struct ServerState {
    pub hwnd: Handle,
    pub form_id: u32,
    pub unit_id: u32,
    pub in_design_mode: bool,
    pub props: PortOnlyProps,
    wsa: WsaSession,
    pub listen_sock: net_w32::SOCKET,
    pub clients: Vec<ServerClientEntry>,
    pub recv_buf: Vec<u8>,
    pub cur_client: String,
}

#[cfg(windows)]
impl Drop for ServerState {
    fn drop(&mut self) {
        unsafe {
            self.close_all_sockets();
        }
    }
}

#[cfg(windows)]
impl ServerState {
    pub unsafe fn close_all_sockets(&mut self) {
        for c in &mut self.clients {
            close_async_socket(&mut c.sock, self.hwnd);
        }
        self.clients.clear();
        close_async_socket(&mut self.listen_sock, self.hwnd);
    }

    pub unsafe fn bind_and_listen(&mut self, new_port: i32) -> bool {
        let clamped = new_port.clamp(1, 65535);
        self.props.port = clamped;
        if self.in_design_mode
            || !self.wsa.ok()
            || self.hwnd.is_null()
            || w32::IsWindow(self.hwnd) == 0
        {
            return false;
        }
        close_async_socket(&mut self.listen_sock, self.hwnd);
        self.listen_sock =
            net_w32::socket(net_w32::AF_INET, net_w32::SOCK_STREAM, net_w32::IPPROTO_TCP);
        if self.listen_sock == net_w32::INVALID_SOCKET {
            return false;
        }

        let addr = net_w32::SOCKADDR_IN {
            sin_family: net_w32::AF_INET as u16,
            sin_port: net_w32::htons(self.props.port as u16),
            sin_addr: net_w32::htonl(net_w32::INADDR_ANY),
            sin_zero: [0; 8],
        };
        if net_w32::bind(
            self.listen_sock,
            (&addr as *const net_w32::SOCKADDR_IN) as *const net_w32::SOCKADDR,
            core::mem::size_of::<net_w32::SOCKADDR_IN>() as i32,
        ) == net_w32::SOCKET_ERROR
            || net_w32::listen(self.listen_sock, net_w32::SOMAXCONN) == net_w32::SOCKET_ERROR
            || net_w32::WSAAsyncSelect(
                self.listen_sock,
                self.hwnd,
                K_MSG_SOCKET_ACCEPT,
                net_w32::FD_ACCEPT,
            ) == net_w32::SOCKET_ERROR
        {
            close_async_socket(&mut self.listen_sock, self.hwnd);
            return false;
        }
        true
    }

    pub unsafe fn send_to_client(
        &self,
        client_name: &str,
        data: &[u8],
        timeout_sec: i32,
    ) -> bool {
        if client_name.is_empty() {
            return false;
        }
        for c in &self.clients {
            if c.name == client_name {
                return send_all_tcp(c.sock, data, timeout_sec);
            }
        }
        false
    }

    pub unsafe fn close_spec_client(&mut self, client_name: &str) {
        if client_name.is_empty() {
            return;
        }
        if let Some(pos) = self.clients.iter().position(|c| c.name == client_name) {
            let mut entry = self.clients.remove(pos);
            close_async_socket(&mut entry.sock, self.hwnd);
            self.cur_client = entry.name;
            let _ = fire_unit_event_full(self.form_id, self.unit_id, 2, &[]);
            self.cur_client.clear();
        }
    }
}

#[cfg(windows)]
unsafe fn server_msg_handler(
    state_raw: *mut c_void,
    hwnd: Handle,
    msg: u32,
    wparam: usize,
    lparam: isize,
) -> Option<isize> {
    let st = &mut *(state_raw as *mut ServerState);
    if !st.in_design_mode && msg == K_MSG_SOCKET_ACCEPT {
        if st.listen_sock != net_w32::INVALID_SOCKET && wparam == st.listen_sock {
            let mut c = net_w32::accept(st.listen_sock, ptr::null_mut(), ptr::null_mut());
            if c != net_w32::INVALID_SOCKET {
                let mut peer = net_w32::SOCKADDR_IN::default();
                let mut peer_len = core::mem::size_of::<net_w32::SOCKADDR_IN>() as i32;
                if net_w32::WSAAsyncSelect(
                    c,
                    hwnd,
                    K_MSG_SOCKET_DATA,
                    net_w32::FD_READ | net_w32::FD_CLOSE,
                ) == net_w32::SOCKET_ERROR
                    || net_w32::getpeername(
                        c,
                        (&mut peer as *mut net_w32::SOCKADDR_IN) as *mut net_w32::SOCKADDR,
                        &mut peer_len,
                    ) == net_w32::SOCKET_ERROR
                {
                    close_async_socket(&mut c, hwnd);
                } else {
                    let name = format_peer_id(&peer);
                    if name.is_empty() {
                        close_async_socket(&mut c, hwnd);
                    } else {
                        st.clients.push(ServerClientEntry {
                            sock: c,
                            name: name.clone(),
                        });
                        st.cur_client = name;
                        let _ = fire_unit_event_full(st.form_id, st.unit_id, 1, &[]);
                        st.cur_client.clear();
                    }
                }
            }
        }
        return Some(0);
    }

    if !st.in_design_mode && msg == K_MSG_SOCKET_DATA {
        let s = wparam as net_w32::SOCKET;
        let ev = net_w32::wsa_get_select_event(lparam) as i32;
        if ev == net_w32::FD_CLOSE {
            if let Some(name) = st.clients.iter().find(|c| c.sock == s).map(|c| c.name.clone()) {
                let tail = drain_tcp_socket(s);
                if !tail.is_empty() {
                    st.cur_client = name.clone();
                    st.recv_buf = tail;
                    let _ = fire_unit_event_full(st.form_id, st.unit_id, 0, &[]);
                    st.recv_buf.clear();
                    st.cur_client.clear();
                }
                if w32::IsWindow(hwnd) == 0 {
                    return Some(0);
                }
                if let Some(pos) = st.clients.iter().position(|c| c.sock == s) {
                    st.clients.remove(pos);
                }
                let mut cs = s;
                close_async_socket(&mut cs, hwnd);
                st.cur_client = name;
                let _ = fire_unit_event_full(st.form_id, st.unit_id, 2, &[]);
                st.cur_client.clear();
            } else {
                let mut cs = s;
                close_async_socket(&mut cs, hwnd);
            }
        } else if ev == net_w32::FD_READ {
            let data = drain_tcp_socket(s);
            if !data.is_empty() {
                if let Some(name) = st.clients.iter().find(|c| c.sock == s).map(|c| c.name.clone())
                {
                    st.cur_client = name;
                    st.recv_buf = data;
                    let _ = fire_unit_event_full(st.form_id, st.unit_id, 0, &[]);
                    st.recv_buf.clear();
                    st.cur_client.clear();
                }
            }
        }
        return Some(0);
    }

    if msg == w32::WM_DESTROY {
        st.close_all_sockets();
    }
    handle_non_visual_design_msg(st.in_design_mode, 1082, hwnd, msg, wparam)
}

#[cfg(windows)]
unsafe fn server_on_nc_destroy(state_raw: *mut c_void, _hwnd: Handle) {
    let st = &mut *(state_raw as *mut ServerState);
    st.close_all_sockets();
    st.hwnd = ptr::null_mut();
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
    let mut props = PortOnlyProps::default();
    if !props.load(all_data, all_data_size) {
        return 0;
    }
    let design = in_design_mode != 0;
    let (hwnd, reflect_parent) =
        create_non_visual_hwnd("_EL_ServerSock", style, x, y, cx, cy, parent_wnd, id, design);
    if hwnd.is_null() {
        return 0;
    }

    let mut state = Box::new(ServerState {
        hwnd,
        form_id: win_form_id,
        unit_id,
        in_design_mode: design,
        props,
        wsa: WsaSession::new(),
        listen_sock: net_w32::INVALID_SOCKET,
        clients: Vec::new(),
        recv_buf: Vec::new(),
        cur_client: String::new(),
    });
    if !design {
        let port = state.props.port;
        let _ = state.bind_and_listen(port);
    }

    let hunit = ui_host::register_native_unit(
        hwnd,
        reflect_parent,
        win_form_id,
        unit_id,
        design,
        SERVER_KIND_TAG,
        state,
        Some(server_msg_handler),
        None,
        Some(server_on_nc_destroy),
    );
    if hunit == 0 {
        w32::DestroyWindow(hwnd);
    }
    hunit
}

#[cfg(windows)]
unsafe extern "system" fn notify_property_changed(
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
    let _ = ui_host::with_unit_state::<ServerState, ()>(h_unit, SERVER_KIND_TAG, |st| {
        if st.props.port != p || (!st.in_design_mode && st.listen_sock == net_w32::INVALID_SOCKET) {
            st.props.port = p;
            if !st.in_design_mode {
                let _ = st.bind_and_listen(p);
            }
        }
    });
    0
}

#[cfg(windows)]
unsafe extern "system" fn get_property_data(
    h_unit: HUnit,
    property_index: i32,
    property_value: *mut UnitPropertyValue,
) -> Bool {
    if property_value.is_null() || property_index != 0 {
        return 0;
    }
    ui_host::with_unit_state::<ServerState, Bool>(h_unit, SERVER_KIND_TAG, |st| {
        (*property_value).int_val = st.props.port;
        1
    })
    .unwrap_or(0)
}

#[cfg(windows)]
unsafe extern "system" fn get_all_property_data(h_unit: HUnit) -> Handle {
    ui_host::with_unit_state::<ServerState, Handle>(h_unit, SERVER_KIND_TAG, |st| {
        let mut wr = PropWriter::with_capacity(8);
        st.props.save(&mut wr);
        wr.to_hglobal(None)
    })
    .unwrap_or(ptr::null_mut())
}

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = Server,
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
            let _ = (id, transmute::<usize, usize>, ptr::null::<c_void>());
            None
        }
    }
}

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(37);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("服务器"),
    eg_name: edk::cstr!("Server"),
    explain: edk::cstr!("服务器是基于连接的网络数据交换的服务方组件，用作在指定端口监视来自客户方的数据"),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::FUNCTION_PROVIDER.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 1082,
    event_count: 3,
    event_begin: EVENTS.as_ptr(),
    property_count: 9,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
