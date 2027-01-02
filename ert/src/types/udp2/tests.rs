use core::ffi::{c_char, c_void};
use core::ptr;
use std::ffi::{CStr, CString};
use std::net::{TcpListener, UdpSocket};
use std::sync::Mutex;
use std::time::{Duration, Instant};

use edk::abi::*;

use crate::runtime::ui_common::{w32, PropWriter};
use crate::runtime::ui_host;

use super::{create_unit, PortOnlyProps};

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
            let mut args = [mk_unit_arg(crate::types::DTP_UDP, target.0, target.1)];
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
            mk_unit_arg(crate::types::DTP_UDP2, 0x7500, 0x3501),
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
            let mut u_args = [mk_unit_arg(crate::types::DTP_SERVER, 0x7600, 0x3701)];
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
            let mut u_args = [mk_unit_arg(crate::types::DTP_CLIENT, 0x7600, 0x3601)];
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
            mk_unit_arg(crate::types::DTP_CLIENT, 0x7600, 0x3601),
            mk_text_arg(&host),
            mk_int_arg(port),
        ];
        let mut ret = MDataInf::zeroed();
        (crate::commands::win32_net::CLASS_CLIENT_FN_CONNECT.func)(
            &mut ret,
            3,
            conn_args.as_mut_ptr(),
        );
        let ok_conn = ret.value.bool_val;
        assert_eq!(ok_conn, 1);

        let deadline = Instant::now() + Duration::from_secs(2);
        while Instant::now() < deadline {
            pump_messages_for(15);
            if TCP_CAP
                .lock()
                .unwrap_or_else(|e| e.into_inner())
                .as_ref()
                .unwrap()
                .srv_enters
                > 0
            {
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
        assert!(
            peer_id.starts_with("127.0.0.1:"),
            "unexpected peer_id: {peer_id}"
        );

        // Client -> Server send
        let ping = CString::new("ping-from-client").unwrap();
        let mut csend_args = [
            mk_unit_arg(crate::types::DTP_CLIENT, 0x7600, 0x3601),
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
            TCP_CAP
                .lock()
                .unwrap_or_else(|e| e.into_inner())
                .as_ref()
                .unwrap()
                .srv_received,
            b"ping-from-client"
        );

        // Server -> Client send
        let peer_c = CString::new(peer_id.as_str()).unwrap();
        let pong = CString::new("pong-from-server").unwrap();
        let mut ssend_args = [
            mk_unit_arg(crate::types::DTP_SERVER, 0x7600, 0x3701),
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
            TCP_CAP
                .lock()
                .unwrap_or_else(|e| e.into_inner())
                .as_ref()
                .unwrap()
                .cli_received,
            b"pong-from-server"
        );

        // Server kicks client -> verify client receives Event[1] (连接断开), then client closes cleanly
        let mut kick_args = [
            mk_unit_arg(crate::types::DTP_SERVER, 0x7600, 0x3701),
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

        let mut close_args = [mk_unit_arg(crate::types::DTP_CLIENT, 0x7600, 0x3601)];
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
