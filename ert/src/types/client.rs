//! 数据类型 36「客户」 (Client) — Pure-Win32 Winsock2 TCP Client (`type_id = 36 / 0x00010025`).

use core::ffi::c_void;
use core::mem::transmute;
use core::ptr;

use edk::abi::*;

#[cfg(windows)]
use crate::runtime::ui_common::{fire_unit_event_full, w32, PropReader, PropWriter};
#[cfg(windows)]
use crate::runtime::ui_host;
#[cfg(windows)]
use crate::types::timer::{create_non_visual_hwnd, handle_non_visual_design_msg};
#[cfg(windows)]
use crate::types::udp2::{
    close_async_socket, drain_tcp_socket, net_w32, resolve_ipv4, send_all_tcp, WsaSession,
    K_MSG_SOCKET_DATA,
};

static PROPERTIES: [UnitProperty; 8] = edk::edk_host_public_props![];

static EVENTS: [EventInfo2; 2] = [
    edk::edk_event2!("数据到达", "当服务器端将数据发送过来后，会产生本事件。在本事件的处理子程序中调用“取回数据”方法即可取回本次所收到的数据"),
    edk::edk_event2!("连接断开", "当连接被服务器端断开后，会产生本事件"),
];

/// Unique `kind_tag` for `[36] 客户` (`0x4B00_0000 | 36`).
#[cfg(windows)]
pub(crate) const CLIENT_KIND_TAG: u32 = 0x4B00_0024;

#[cfg(windows)]
#[derive(Copy, Clone, Debug, Default)]
struct ClientProps;

#[cfg(windows)]
impl ClientProps {
    unsafe fn load(&mut self, data: *const u8, size: i32) -> bool {
        if data.is_null() || size <= 0 {
            return true;
        }
        let mut rd = PropReader::from_raw(data, size);
        matches!(rd.read_u32(), Some(v) if v <= 1)
    }

    fn save(&self, wr: &mut PropWriter) {
        wr.write_u32(1);
    }
}

#[cfg(windows)]
pub(crate) struct ClientState {
    pub hwnd: Handle,
    pub form_id: u32,
    pub unit_id: u32,
    pub in_design_mode: bool,
    props: ClientProps,
    wsa: WsaSession,
    pub sock: net_w32::SOCKET,
    pub connected: bool,
    pub recv_buf: Vec<u8>,
}

#[cfg(windows)]
impl Drop for ClientState {
    fn drop(&mut self) {
        unsafe {
            self.close_connect();
        }
    }
}

#[cfg(windows)]
impl ClientState {
    pub unsafe fn close_connect(&mut self) {
        close_async_socket(&mut self.sock, self.hwnd);
        self.connected = false;
    }

    pub unsafe fn connect_server(&mut self, host: &str, port: i32) -> bool {
        if self.in_design_mode
            || !self.wsa.ok()
            || self.hwnd.is_null()
            || w32::IsWindow(self.hwnd) == 0
        {
            return false;
        }
        if host.is_empty() {
            return false;
        }
        let port = port.clamp(1, 65535);
        self.close_connect();
        let Some(addr) = resolve_ipv4(host, port) else {
            return false;
        };

        self.sock = net_w32::socket(net_w32::AF_INET, net_w32::SOCK_STREAM, net_w32::IPPROTO_TCP);
        if self.sock == net_w32::INVALID_SOCKET {
            return false;
        }

        if net_w32::connect(
            self.sock,
            (&addr as *const net_w32::SOCKADDR_IN) as *const net_w32::SOCKADDR,
            core::mem::size_of::<net_w32::SOCKADDR_IN>() as i32,
        ) == net_w32::SOCKET_ERROR
            || net_w32::WSAAsyncSelect(
                self.sock,
                self.hwnd,
                K_MSG_SOCKET_DATA,
                net_w32::FD_READ | net_w32::FD_CLOSE,
            ) == net_w32::SOCKET_ERROR
        {
            self.close_connect();
            return false;
        }
        self.connected = true;
        true
    }

    pub unsafe fn send_data(&self, data: &[u8], timeout_sec: i32) -> bool {
        if self.sock == net_w32::INVALID_SOCKET || !self.connected {
            return false;
        }
        send_all_tcp(self.sock, data, timeout_sec)
    }
}

#[cfg(windows)]
unsafe fn client_msg_handler(
    state_raw: *mut c_void,
    hwnd: Handle,
    msg: u32,
    wparam: usize,
    lparam: isize,
) -> Option<isize> {
    let st = &mut *(state_raw as *mut ClientState);
    if !st.in_design_mode && msg == K_MSG_SOCKET_DATA {
        let s = wparam as net_w32::SOCKET;
        if st.sock != net_w32::INVALID_SOCKET && s == st.sock {
            let ev = net_w32::wsa_get_select_event(lparam) as i32;
            if ev == net_w32::FD_CLOSE {
                let tail = drain_tcp_socket(s);
                if !tail.is_empty() {
                    st.recv_buf = tail;
                    let _ = fire_unit_event_full(st.form_id, st.unit_id, 0, &[]);
                    st.recv_buf.clear();
                }
                if w32::IsWindow(hwnd) != 0 {
                    st.close_connect();
                    let _ = fire_unit_event_full(st.form_id, st.unit_id, 1, &[]);
                }
            } else if ev == net_w32::FD_READ {
                let data = drain_tcp_socket(s);
                if !data.is_empty() {
                    st.recv_buf = data;
                    let _ = fire_unit_event_full(st.form_id, st.unit_id, 0, &[]);
                    st.recv_buf.clear();
                }
            }
        }
        return Some(0);
    }
    if msg == w32::WM_DESTROY {
        st.close_connect();
    }
    handle_non_visual_design_msg(st.in_design_mode, 1081, hwnd, msg, wparam)
}

#[cfg(windows)]
unsafe fn client_on_nc_destroy(state_raw: *mut c_void, _hwnd: Handle) {
    let st = &mut *(state_raw as *mut ClientState);
    st.close_connect();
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
    let mut props = ClientProps;
    if !props.load(all_data, all_data_size) {
        return 0;
    }
    let design = in_design_mode != 0;
    let (hwnd, reflect_parent) =
        create_non_visual_hwnd("_EL_ClientSock", style, x, y, cx, cy, parent_wnd, id, design);
    if hwnd.is_null() {
        return 0;
    }

    let state = Box::new(ClientState {
        hwnd,
        form_id: win_form_id,
        unit_id,
        in_design_mode: design,
        props,
        wsa: WsaSession::new(),
        sock: net_w32::INVALID_SOCKET,
        connected: false,
        recv_buf: Vec::new(),
    });

    let hunit = ui_host::register_native_unit(
        hwnd,
        reflect_parent,
        win_form_id,
        unit_id,
        design,
        CLIENT_KIND_TAG,
        state,
        Some(client_msg_handler),
        None,
        Some(client_on_nc_destroy),
    );
    if hunit == 0 {
        w32::DestroyWindow(hwnd);
    }
    hunit
}

#[cfg(windows)]
unsafe extern "system" fn notify_property_changed(
    _h_unit: HUnit,
    _property_index: i32,
    _property_value: *mut UnitPropertyValue,
    tip_text: *mut *mut core::ffi::c_char,
) -> Bool {
    if !tip_text.is_null() {
        *tip_text = ptr::null_mut();
    }
    0
}

#[cfg(windows)]
unsafe extern "system" fn get_property_data(
    _h_unit: HUnit,
    _property_index: i32,
    _property_value: *mut UnitPropertyValue,
) -> Bool {
    0
}

#[cfg(windows)]
unsafe extern "system" fn get_all_property_data(h_unit: HUnit) -> Handle {
    ui_host::with_unit_state::<ClientState, Handle>(h_unit, CLIENT_KIND_TAG, |st| {
        let mut wr = PropWriter::with_capacity(4);
        st.props.save(&mut wr);
        wr.to_hglobal(None)
    })
    .unwrap_or(ptr::null_mut())
}

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = Client,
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

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(36);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("客户"),
    eg_name: edk::cstr!("Client"),
    explain: edk::cstr!("客户是基于连接的网络数据交换的客户方组件，用作向另一方的服务器端组件发送数据。基于连接的数据交换是一种可靠的、允许大数据量的网络数据交互方式"),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::FUNCTION_PROVIDER.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 1081,
    event_count: 2,
    event_begin: EVENTS.as_ptr(),
    property_count: 8,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
