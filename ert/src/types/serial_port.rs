//! 数据类型 38「端口」 (SerialPort) — Pure-Win32 Overlapped COM Port (`type_id = 38 / 0x00010027`).

use core::ffi::{c_char, c_void};
use core::mem::transmute;
use core::ptr;
#[cfg(windows)]
use std::sync::Mutex;

use edk::abi::*;

#[cfg(windows)]
use crate::runtime::ui_common::{
    cstr_to_string, fire_unit_event_full, w32, write_cstring_cache, PropReader, PropWriter,
};
#[cfg(windows)]
use crate::runtime::ui_host;
#[cfg(windows)]
use crate::types::timer::{create_non_visual_hwnd, handle_non_visual_design_msg};

static PROPERTIES: [UnitProperty; 20] = edk::edk_host_public_props![
    edk::edk_unit_prop!("端口号", "port", PropertyKind::INT, PropertyState::OS_WINDOWS, "端口号从 1 开始"),
    edk::edk_unit_prop!("波特率", "band", PropertyKind::INT, PropertyState::OS_WINDOWS, "指定通信端口所使用的波特率，比较常用的波特率有：110, 300, 600, 1200, 2400, 4800, 9600, 14400, 19200, 38400, 56000, 57600, 115200, 128000, 256000"),
    edk::edk_unit_prop!("数据位数", "databits", PropertyKind::INT, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("停止位数", "stopbits", PropertyKind::INT, PropertyState::OS_WINDOWS, "可以为以下值之一：1: 1位;  2: 1.5位;  3: 2位"),
    edk::edk_unit_prop!("奇偶校验", "parity", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "指定通信时对数据是否进行奇偶校验"),
    edk::edk_unit_prop!("事件字符", "EventChar", PropertyKind::TEXT, PropertyState::OS_WINDOWS, "指定用作触发事件的字符。只使用文本的首字符，为空表示不支持事件字符"),
    edk::edk_unit_prop!("等待时间", "WaitTimeout", PropertyKind::INT, PropertyState::OS_WINDOWS, "指定在进行端口读写操作时最长等待时间。单位毫秒"),
    edk::edk_unit_prop!("自动启动", "AutoStart", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "在对端口进行操作之前必须首先启动，本属性指定当组件被载入时是否自动启动"),
    edk::edk_unit_prop!("奇偶校验方案", "ParityScheme", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "指定通信时所使用的具体奇偶校验位方案", "无\0奇校验\0偶校验\0标志校验\0空白校验\0"),
    edk::edk_unit_prop!("流控制方案", "FlowCtrl", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "指定通信时所使用的流控制方案", "无\0CtsRts\0CtsDtr\0DsrRts\0DsrDtr\0XonXoff\0"),
    edk::edk_unit_prop!("Rts流控制", "RtsFlowCtrl", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "指定通信时是否启用Rts流控制", "默认\0禁止\0启用\0"),
    edk::edk_unit_prop!("Dtr流控制", "DtrFlowCtrl", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "指定通信时是否启用Dtr流控制", "默认\0禁止\0启用\0"),
];

static EVENTS: [EventInfo2; 2] = [
    edk::edk_event2!("收到信号", "当通信端口的信号状态发生改变时，会产生本事件", EventState(EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()), [
        edk::edk_event_arg2!("信号类型", "指示具体检测到信号状态的类型，为以下值之一： 1：BREAK 信号； 2：CTS 上升沿信号； 3：DSR 上升沿信号； 4：ERR 信号； 5：RING 信号； 6：RLSD 上升沿信号； 7：事件字符到达； 8：CTS 下降沿信号； 9：DSR 下降沿信号； 10：RLSD 下降沿信号", EventArgState::NONE, SDT_INT),
    ], SDT_NULL),
    edk::edk_event2!("数据到达", "每当通信端口接收到一个数据字节，就会产生本事件", EventState(EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()), [
        edk::edk_event_arg2!("数据字节值", "指示所接收到的数据字节值", EventArgState::NONE, SDT_INT),
    ], SDT_NULL),
];

/// Unique `kind_tag` for `[38] 端口` (`0x4B00_0000 | 38`).
#[cfg(windows)]
pub(crate) const SERIAL_PORT_KIND_TAG: u32 = 0x4B00_0026;

#[cfg(windows)]
const K_MSG_SERIAL_EVENT: u32 = w32::WM_APP + 122;

#[cfg(windows)]
#[allow(dead_code, non_camel_case_types, non_snake_case, clashing_extern_declarations)]
pub(crate) mod ser_w32 {
    use core::ffi::c_void;
    use edk::abi::Handle;

    pub const INVALID_HANDLE_VALUE: Handle = (-1isize) as Handle;
    pub const GENERIC_READ: u32 = 0x8000_0000;
    pub const GENERIC_WRITE: u32 = 0x4000_0000;
    pub const OPEN_EXISTING: u32 = 3;
    pub const FILE_FLAG_OVERLAPPED: u32 = 0x4000_0000;
    pub const ERROR_IO_PENDING: u32 = 997;
    pub const INFINITE: u32 = 0xFFFF_FFFF;
    pub const WAIT_OBJECT_0: u32 = 0;

    pub const EV_RXCHAR: u32 = 0x0001;
    pub const EV_RXFLAG: u32 = 0x0002;
    pub const EV_CTS: u32 = 0x0008;
    pub const EV_DSR: u32 = 0x0010;
    pub const EV_RLSD: u32 = 0x0020;
    pub const EV_BREAK: u32 = 0x0040;
    pub const EV_ERR: u32 = 0x0080;
    pub const EV_RING: u32 = 0x0100;

    pub const CE_OVERRUN: u32 = 0x0002;
    pub const CE_RXPARITY: u32 = 0x0004;
    pub const CE_FRAME: u32 = 0x0008;

    pub const MS_CTS_ON: u32 = 0x0010;
    pub const MS_DSR_ON: u32 = 0x0020;
    pub const MS_RLSD_ON: u32 = 0x0080;

    pub const PURGE_TXABORT: u32 = 0x0001;
    pub const PURGE_RXABORT: u32 = 0x0002;
    pub const PURGE_TXCLEAR: u32 = 0x0004;
    pub const PURGE_RXCLEAR: u32 = 0x0008;

    pub const ONESTOPBIT: u8 = 0;
    pub const ONE5STOPBITS: u8 = 1;
    pub const TWOSTOPBITS: u8 = 2;
    pub const NOPARITY: u8 = 0;

    pub const DTR_CONTROL_DISABLE: u32 = 0;
    pub const DTR_CONTROL_ENABLE: u32 = 1;
    pub const DTR_CONTROL_HANDSHAKE: u32 = 2;

    pub const RTS_CONTROL_DISABLE: u32 = 0;
    pub const RTS_CONTROL_ENABLE: u32 = 1;
    pub const RTS_CONTROL_HANDSHAKE: u32 = 2;

    pub const SETRTS: u32 = 3;
    pub const CLRRTS: u32 = 4;
    pub const SETDTR: u32 = 5;
    pub const CLRDTR: u32 = 6;
    pub const SETBREAK: u32 = 8;
    pub const CLRBREAK: u32 = 9;

    #[repr(C)]
    #[derive(Copy, Clone, Default)]
    pub struct COMMTIMEOUTS {
        pub ReadIntervalTimeout: u32,
        pub ReadTotalTimeoutMultiplier: u32,
        pub ReadTotalTimeoutConstant: u32,
        pub WriteTotalTimeoutMultiplier: u32,
        pub WriteTotalTimeoutConstant: u32,
    }

    #[repr(C)]
    #[derive(Copy, Clone, Default)]
    pub struct DCB {
        pub DCBlength: u32,
        pub BaudRate: u32,
        pub flags: u32,
        pub wReserved: u16,
        pub XonLim: u16,
        pub XoffLim: u16,
        pub ByteSize: u8,
        pub Parity: u8,
        pub StopBits: u8,
        pub XonChar: i8,
        pub XoffChar: i8,
        pub ErrorChar: i8,
        pub EofChar: i8,
        pub EvtChar: i8,
        pub wReserved1: u16,
    }

    #[repr(C)]
    #[derive(Copy, Clone, Default)]
    pub struct COMSTAT {
        pub flags: u32,
        pub cbInQue: u32,
        pub cbOutQue: u32,
    }

    #[repr(C)]
    pub struct OVERLAPPED {
        pub Internal: usize,
        pub InternalHigh: usize,
        pub Offset: u32,
        pub OffsetHigh: u32,
        pub hEvent: Handle,
    }

    impl Default for OVERLAPPED {
        fn default() -> Self {
            Self {
                Internal: 0,
                InternalHigh: 0,
                Offset: 0,
                OffsetHigh: 0,
                hEvent: core::ptr::null_mut(),
            }
        }
    }

    pub type ThreadProc = unsafe extern "system" fn(*mut c_void) -> u32;

    #[link(name = "kernel32")]
    extern "system" {
        pub fn CreateFileW(
            lp_file_name: *const u16,
            dw_desired_access: u32,
            dw_share_mode: u32,
            lp_security_attributes: *mut c_void,
            dw_creation_disposition: u32,
            dw_flags_and_attributes: u32,
            h_template_file: Handle,
        ) -> Handle;
        pub fn CloseHandle(h_object: Handle) -> i32;
        pub fn ReadFile(
            h_file: Handle,
            lp_buffer: *mut c_void,
            n_number_of_bytes_to_read: u32,
            lp_number_of_bytes_read: *mut u32,
            lp_overlapped: *mut OVERLAPPED,
        ) -> i32;
        pub fn WriteFile(
            h_file: Handle,
            lp_buffer: *const c_void,
            n_number_of_bytes_to_write: u32,
            lp_number_of_bytes_written: *mut u32,
            lp_overlapped: *mut OVERLAPPED,
        ) -> i32;
        pub fn GetOverlappedResult(
            h_file: Handle,
            lp_overlapped: *const OVERLAPPED,
            lp_number_of_bytes_transferred: *mut u32,
            b_wait: i32,
        ) -> i32;
        pub fn CancelIoEx(h_file: Handle, lp_overlapped: *mut OVERLAPPED) -> i32;
        pub fn SetCommTimeouts(h_file: Handle, lp_comm_timeouts: *const COMMTIMEOUTS) -> i32;
        pub fn SetCommMask(h_file: Handle, dw_evt_mask: u32) -> i32;
        pub fn GetCommState(h_file: Handle, lp_dcb: *mut DCB) -> i32;
        pub fn SetCommState(h_file: Handle, lp_dcb: *const DCB) -> i32;
        pub fn PurgeComm(h_file: Handle, dw_flags: u32) -> i32;
        pub fn ClearCommError(
            h_file: Handle,
            lp_errors: *mut u32,
            lp_stat: *mut COMSTAT,
        ) -> i32;
        pub fn WaitCommEvent(
            h_file: Handle,
            lp_evt_mask: *mut u32,
            lp_overlapped: *mut OVERLAPPED,
        ) -> i32;
        pub fn GetCommModemStatus(h_file: Handle, lp_modem_stat: *mut u32) -> i32;
        pub fn EscapeCommFunction(h_file: Handle, dw_func: u32) -> i32;
        pub fn CreateEventW(
            lp_event_attributes: *mut c_void,
            b_manual_reset: i32,
            b_initial_state: i32,
            lp_name: *const u16,
        ) -> Handle;
        pub fn SetEvent(h_event: Handle) -> i32;
        pub fn ResetEvent(h_event: Handle) -> i32;
        pub fn CreateThread(
            lp_thread_attributes: *mut c_void,
            dw_stack_size: usize,
            lp_start_address: ThreadProc,
            lp_parameter: *mut c_void,
            dw_creation_flags: u32,
            lp_thread_id: *mut u32,
        ) -> Handle;
        pub fn WaitForSingleObject(h_handle: Handle, dw_milliseconds: u32) -> u32;
        pub fn WaitForMultipleObjects(
            n_count: u32,
            lp_handles: *const Handle,
            b_wait_all: i32,
            dw_milliseconds: u32,
        ) -> u32;
    }
}

/// Exact `CPISerialPort` v1..v4 wire layout.
#[cfg(windows)]
#[derive(Clone, Debug, PartialEq, Eq)]
struct SerialPortProps {
    port: i32,
    baud: i32,
    databits: i32,
    stopbits: i32,
    parity: i32,
    event_char: String,
    wait_timeout: i32,
    auto_start: i32,
    parity_scheme: i32,
    flow_ctrl: i32,
    rts_flow_ctrl: i32,
    dtr_flow_ctrl: i32,
}

#[cfg(windows)]
impl Default for SerialPortProps {
    fn default() -> Self {
        Self {
            port: 1,
            baud: 19200,
            databits: 8,
            stopbits: 1,
            parity: 0,
            event_char: String::new(),
            wait_timeout: 1000,
            auto_start: 0,
            parity_scheme: 0,
            flow_ctrl: 0,
            rts_flow_ctrl: 0,
            dtr_flow_ctrl: 0,
        }
    }
}

#[cfg(windows)]
impl SerialPortProps {
    unsafe fn load(&mut self, data: *const u8, size: i32) -> bool {
        *self = Self::default();
        if data.is_null() || size <= 0 {
            return true;
        }
        let mut rd = PropReader::from_raw(data, size);
        let Some(ver) = rd.read_u32() else {
            return false;
        };
        if ver > 4 {
            return false;
        }
        let (
            Some(port),
            Some(baud),
            Some(databits),
            Some(stopbits),
            Some(parity),
            Some(wait_timeout),
            Some(auto_start),
            Some(event_char),
        ) = (
            rd.read_i32(),
            rd.read_i32(),
            rd.read_i32(),
            rd.read_i32(),
            rd.read_i32(),
            rd.read_i32(),
            rd.read_i32(),
            rd.read_string(false),
        )
        else {
            *self = Self::default();
            return false;
        };
        self.port = port;
        self.baud = baud;
        self.databits = databits;
        self.stopbits = stopbits;
        self.parity = parity;
        self.wait_timeout = wait_timeout;
        self.auto_start = auto_start;
        self.event_char = event_char;

        if ver >= 2 {
            let Some(v) = rd.read_i32() else {
                *self = Self::default();
                return false;
            };
            self.parity_scheme = v;
        }
        if ver >= 3 {
            let Some(v) = rd.read_i32() else {
                *self = Self::default();
                return false;
            };
            self.flow_ctrl = v;
        }
        if ver >= 4 {
            let (Some(rts), Some(dtr)) = (rd.read_i32(), rd.read_i32()) else {
                *self = Self::default();
                return false;
            };
            self.rts_flow_ctrl = rts;
            self.dtr_flow_ctrl = dtr;
        }
        if !rd.is_ok() {
            *self = Self::default();
            return false;
        }
        true
    }

    fn save(&self, wr: &mut PropWriter) {
        wr.write_u32(4);
        wr.write_i32(self.port);
        wr.write_i32(self.baud);
        wr.write_i32(self.databits);
        wr.write_i32(self.stopbits);
        wr.write_i32(self.parity);
        wr.write_i32(self.wait_timeout);
        wr.write_i32(self.auto_start);
        wr.write_string(&self.event_char);
        wr.write_i32(self.parity_scheme);
        wr.write_i32(self.flow_ctrl);
        wr.write_i32(self.rts_flow_ctrl);
        wr.write_i32(self.dtr_flow_ctrl);
    }
}

#[cfg(windows)]
#[derive(Copy, Clone)]
struct SerialQueuedItem {
    is_byte: bool,
    value: i32,
}

#[cfg(windows)]
struct WriteSlot {
    buf: Vec<u8>,
    ok: bool,
}

#[cfg(windows)]
pub(crate) struct SerialPortState {
    pub hwnd: Handle,
    pub form_id: u32,
    pub unit_id: u32,
    pub in_design_mode: bool,
    props: SerialPortProps,
    cstr_cache: Vec<u8>,
    pub port_handle: Handle,
    worker_thread: Handle,
    stop_event: Handle,
    write_event: Handle,
    write_done: Handle,
    io_event: Handle,
    write_slot: Mutex<WriteSlot>,
    pending_events: Mutex<Vec<SerialQueuedItem>>,
}

#[cfg(windows)]
impl Drop for SerialPortState {
    fn drop(&mut self) {
        unsafe {
            self.close_port();
            if !self.stop_event.is_null() {
                ser_w32::CloseHandle(self.stop_event);
            }
            if !self.write_event.is_null() {
                ser_w32::CloseHandle(self.write_event);
            }
            if !self.write_done.is_null() {
                ser_w32::CloseHandle(self.write_done);
            }
            if !self.io_event.is_null() {
                ser_w32::CloseHandle(self.io_event);
            }
        }
    }
}

#[cfg(windows)]
impl SerialPortState {
    pub unsafe fn close_port(&mut self) {
        if !self.worker_thread.is_null() {
            if !self.stop_event.is_null() {
                ser_w32::SetEvent(self.stop_event);
            }
            if self.port_handle != ser_w32::INVALID_HANDLE_VALUE {
                ser_w32::CancelIoEx(self.port_handle, ptr::null_mut());
            }
            ser_w32::WaitForSingleObject(self.worker_thread, 3000);
            ser_w32::CloseHandle(self.worker_thread);
            self.worker_thread = ptr::null_mut();
        }
        if self.port_handle != ser_w32::INVALID_HANDLE_VALUE {
            ser_w32::CloseHandle(self.port_handle);
            self.port_handle = ser_w32::INVALID_HANDLE_VALUE;
        }
        if let Ok(mut g) = self.pending_events.lock() {
            g.clear();
        }
    }

    pub unsafe fn start_port(&mut self) -> bool {
        self.close_port();
        if self.in_design_mode || self.props.port < 1 {
            return false;
        }
        if self.stop_event.is_null()
            || self.write_event.is_null()
            || self.write_done.is_null()
            || self.io_event.is_null()
        {
            return false;
        }

        let dev_name = edk::ui::to_wide_nul(&format!("\\\\.\\COM{}", self.props.port));
        self.port_handle = ser_w32::CreateFileW(
            dev_name.as_ptr(),
            ser_w32::GENERIC_READ | ser_w32::GENERIC_WRITE,
            0,
            ptr::null_mut(),
            ser_w32::OPEN_EXISTING,
            ser_w32::FILE_FLAG_OVERLAPPED,
            ptr::null_mut(),
        );
        if self.port_handle == ser_w32::INVALID_HANDLE_VALUE {
            return false;
        }

        let to = self.props.wait_timeout.max(0) as u32;
        let timeouts = ser_w32::COMMTIMEOUTS {
            ReadIntervalTimeout: to,
            ReadTotalTimeoutMultiplier: to,
            ReadTotalTimeoutConstant: to,
            WriteTotalTimeoutMultiplier: to,
            WriteTotalTimeoutConstant: to,
        };

        let ev_ch = self.props.event_char.as_bytes().first().copied().unwrap_or(0);
        let mask = ser_w32::EV_RXCHAR
            | ser_w32::EV_CTS
            | ser_w32::EV_DSR
            | ser_w32::EV_RLSD
            | ser_w32::EV_BREAK
            | ser_w32::EV_ERR
            | ser_w32::EV_RING
            | if ev_ch != 0 { ser_w32::EV_RXFLAG } else { 0 };

        let mut dcb = ser_w32::DCB {
            DCBlength: core::mem::size_of::<ser_w32::DCB>() as u32,
            ..Default::default()
        };

        if ser_w32::SetCommTimeouts(self.port_handle, &timeouts) != 0
            && ser_w32::SetCommMask(self.port_handle, mask) != 0
            && ser_w32::GetCommState(self.port_handle, &mut dcb) != 0
        {
            dcb.BaudRate = self.props.baud.max(0) as u32;
            dcb.ByteSize = self.props.databits.clamp(5, 8) as u8;
            dcb.StopBits = match self.props.stopbits {
                2 => ser_w32::ONE5STOPBITS,
                3 => ser_w32::TWOSTOPBITS,
                _ => ser_w32::ONESTOPBIT,
            };
            dcb.Parity = if (1..=4).contains(&self.props.parity_scheme) {
                self.props.parity_scheme as u8
            } else {
                ser_w32::NOPARITY
            };
            if ev_ch != 0 {
                dcb.EvtChar = ev_ch as i8;
            }

            let mut fl = dcb.flags;
            // fBinary = 1 (bit 0)
            fl |= 1 << 0;
            // fParity (bit 1)
            if self.props.parity != 0 {
                fl |= 1 << 1;
            } else {
                fl &= !(1 << 1);
            }
            // fOutxCtsFlow (bit 2)
            if self.props.flow_ctrl == 1 || self.props.flow_ctrl == 2 {
                fl |= 1 << 2;
            } else {
                fl &= !(1 << 2);
            }
            // fOutxDsrFlow (bit 3)
            if self.props.flow_ctrl == 3 || self.props.flow_ctrl == 4 {
                fl |= 1 << 3;
            } else {
                fl &= !(1 << 3);
            }
            // fDsrSensitivity = 0 (bit 6)
            fl &= !(1 << 6);
            // fOutX (bit 8) & fInX (bit 9)
            if self.props.flow_ctrl == 5 {
                fl |= (1 << 8) | (1 << 9);
            } else {
                fl &= !((1 << 8) | (1 << 9));
            }
            // fRtsControl (bits 12..13)
            let mut rts = if self.props.rts_flow_ctrl == 1 {
                ser_w32::RTS_CONTROL_DISABLE
            } else {
                ser_w32::RTS_CONTROL_ENABLE
            };
            // fDtrControl (bits 4..5)
            let mut dtr = (fl >> 4) & 3;
            if self.props.dtr_flow_ctrl == 1 {
                dtr = ser_w32::DTR_CONTROL_DISABLE;
            } else if self.props.dtr_flow_ctrl == 2 {
                dtr = ser_w32::DTR_CONTROL_ENABLE;
            }
            match self.props.flow_ctrl {
                1 | 3 => rts = ser_w32::RTS_CONTROL_HANDSHAKE,
                2 | 4 => dtr = ser_w32::DTR_CONTROL_HANDSHAKE,
                5 => {
                    dcb.XonChar = 17;
                    dcb.XoffChar = 19;
                    dcb.XonLim = 100;
                    dcb.XoffLim = 100;
                }
                _ => {}
            }
            fl = (fl & !(3 << 4)) | ((dtr & 3) << 4);
            fl = (fl & !(3 << 12)) | ((rts & 3) << 12);
            dcb.flags = fl;

            if ser_w32::SetCommState(self.port_handle, &dcb) != 0 {
                ser_w32::PurgeComm(
                    self.port_handle,
                    ser_w32::PURGE_TXABORT
                        | ser_w32::PURGE_RXABORT
                        | ser_w32::PURGE_TXCLEAR
                        | ser_w32::PURGE_RXCLEAR,
                );
                ser_w32::ResetEvent(self.stop_event);
                ser_w32::ResetEvent(self.write_event);
                ser_w32::ResetEvent(self.write_done);
                ser_w32::ResetEvent(self.io_event);
                self.worker_thread = ser_w32::CreateThread(
                    ptr::null_mut(),
                    0,
                    comm_thread_proc,
                    (self as *mut SerialPortState) as *mut c_void,
                    0,
                    ptr::null_mut(),
                );
                if !self.worker_thread.is_null() {
                    return true;
                }
            }
        }

        ser_w32::CloseHandle(self.port_handle);
        self.port_handle = ser_w32::INVALID_HANDLE_VALUE;
        false
    }

    pub unsafe fn write_bytes(&self, bytes: &[u8]) -> bool {
        if self.worker_thread.is_null() || self.port_handle == ser_w32::INVALID_HANDLE_VALUE {
            return false;
        }
        if bytes.is_empty() {
            return true;
        }
        {
            let mut g = self.write_slot.lock().unwrap_or_else(|e| e.into_inner());
            g.buf.clear();
            g.buf.extend_from_slice(bytes);
            g.ok = false;
        }
        ser_w32::ResetEvent(self.write_done);
        ser_w32::SetEvent(self.write_event);
        ser_w32::WaitForSingleObject(self.write_done, ser_w32::INFINITE);
        let mut g = self.write_slot.lock().unwrap_or_else(|e| e.into_inner());
        g.buf.clear();
        g.ok
    }

    unsafe fn enqueue_event(&self, is_byte: bool, value: i32) {
        {
            let mut g = self.pending_events.lock().unwrap_or_else(|e| e.into_inner());
            g.push(SerialQueuedItem { is_byte, value });
        }
        if !self.hwnd.is_null() && w32::IsWindow(self.hwnd) != 0 {
            w32::PostMessageW(self.hwnd, K_MSG_SERIAL_EVENT, 0, 0);
        }
    }

    unsafe fn receive_available_bytes(&self, ov: &mut ser_w32::OVERLAPPED) {
        loop {
            let mut errors: u32 = 0;
            let mut st = ser_w32::COMSTAT::default();
            ser_w32::ClearCommError(self.port_handle, &mut errors, &mut st);
            if (errors & (ser_w32::CE_OVERRUN | ser_w32::CE_RXPARITY | ser_w32::CE_FRAME)) != 0 {
                self.enqueue_event(false, 4); // ERR
            }
            if st.cbInQue == 0 {
                return;
            }
            let mut transferred: u32 = 0;
            let mut byte: u8 = 0;
            ser_w32::ResetEvent(ov.hEvent);
            if ser_w32::ReadFile(
                self.port_handle,
                (&mut byte as *mut u8) as *mut c_void,
                1,
                &mut transferred,
                ov,
            ) != 0
            {
                if transferred > 0 {
                    self.enqueue_event(true, byte as i32);
                }
            } else if w32::GetLastError() == ser_w32::ERROR_IO_PENDING {
                if ser_w32::GetOverlappedResult(self.port_handle, ov, &mut transferred, 1) != 0
                    && transferred > 0
                {
                    self.enqueue_event(true, byte as i32);
                } else {
                    return;
                }
            } else {
                return;
            }
        }
    }

    unsafe fn flush_pending_write(&self, ov: &mut ser_w32::OVERLAPPED) {
        let local = {
            let g = self.write_slot.lock().unwrap_or_else(|e| e.into_inner());
            g.buf.clone()
        };
        ser_w32::PurgeComm(
            self.port_handle,
            ser_w32::PURGE_TXABORT
                | ser_w32::PURGE_RXABORT
                | ser_w32::PURGE_TXCLEAR
                | ser_w32::PURGE_RXCLEAR,
        );
        let mut ok = true;
        if !local.is_empty() {
            let mut transferred: u32 = 0;
            ov.Offset = 0;
            ov.OffsetHigh = 0;
            ser_w32::ResetEvent(ov.hEvent);
            if ser_w32::WriteFile(
                self.port_handle,
                local.as_ptr() as *const c_void,
                local.len() as u32,
                &mut transferred,
                ov,
            ) == 0
            {
                if w32::GetLastError() == ser_w32::ERROR_IO_PENDING {
                    if ser_w32::GetOverlappedResult(self.port_handle, ov, &mut transferred, 1) == 0 {
                        ok = false;
                    }
                } else {
                    ok = false;
                }
            }
        }
        {
            let mut g = self.write_slot.lock().unwrap_or_else(|e| e.into_inner());
            g.ok = ok;
        }
        ser_w32::SetEvent(self.write_done);
    }
}

#[cfg(windows)]
unsafe extern "system" fn comm_thread_proc(ctx: *mut c_void) -> u32 {
    let this = &*(ctx as *const SerialPortState);
    let mut ov = ser_w32::OVERLAPPED {
        hEvent: this.io_event,
        ..Default::default()
    };
    let handles = [this.stop_event, this.io_event, this.write_event];

    ser_w32::PurgeComm(
        this.port_handle,
        ser_w32::PURGE_TXABORT
            | ser_w32::PURGE_RXABORT
            | ser_w32::PURGE_TXCLEAR
            | ser_w32::PURGE_RXCLEAR,
    );

    loop {
        let mut mask: u32 = 0;
        let mut pending = false;
        ser_w32::ResetEvent(ov.hEvent);
        if ser_w32::WaitCommEvent(this.port_handle, &mut mask, &mut ov) != 0 {
            let mut errors: u32 = 0;
            let mut st = ser_w32::COMSTAT::default();
            ser_w32::ClearCommError(this.port_handle, &mut errors, &mut st);
            if st.cbInQue == 0 && mask == 0 {
                if ser_w32::WaitForSingleObject(this.stop_event, 0) == ser_w32::WAIT_OBJECT_0 {
                    break;
                }
                continue;
            }
        } else if w32::GetLastError() == ser_w32::ERROR_IO_PENDING {
            pending = true;
        }

        let wr = ser_w32::WaitForMultipleObjects(3, handles.as_ptr(), 0, ser_w32::INFINITE);
        if wr == ser_w32::WAIT_OBJECT_0 {
            break;
        }
        if wr == ser_w32::WAIT_OBJECT_0 + 1 {
            if pending {
                let mut transferred: u32 = 0;
                ser_w32::GetOverlappedResult(this.port_handle, &ov, &mut transferred, 1);
            }
            if (mask & ser_w32::EV_BREAK) != 0 {
                this.enqueue_event(false, 1);
            }
            if (mask & ser_w32::EV_ERR) != 0 {
                this.enqueue_event(false, 4);
            }
            if (mask & ser_w32::EV_RXFLAG) != 0 {
                this.enqueue_event(false, 7);
            }
            if (mask & ser_w32::EV_RING) != 0 {
                this.enqueue_event(false, 5);
            }
            if (mask & (ser_w32::EV_CTS | ser_w32::EV_DSR | ser_w32::EV_RLSD)) != 0 {
                let mut modem: u32 = 0;
                ser_w32::GetCommModemStatus(this.port_handle, &mut modem);
                if (mask & ser_w32::EV_CTS) != 0 {
                    this.enqueue_event(false, if (modem & ser_w32::MS_CTS_ON) != 0 { 2 } else { 8 });
                }
                if (mask & ser_w32::EV_DSR) != 0 {
                    this.enqueue_event(false, if (modem & ser_w32::MS_DSR_ON) != 0 { 3 } else { 9 });
                }
                if (mask & ser_w32::EV_RLSD) != 0 {
                    this.enqueue_event(
                        false,
                        if (modem & ser_w32::MS_RLSD_ON) != 0 { 6 } else { 10 },
                    );
                }
            }
            this.receive_available_bytes(&mut ov);
        } else if wr == ser_w32::WAIT_OBJECT_0 + 2 {
            this.flush_pending_write(&mut ov);
        } else {
            break;
        }
    }
    0
}

#[cfg(windows)]
unsafe fn serial_msg_handler(
    state_raw: *mut c_void,
    hwnd: Handle,
    msg: u32,
    wparam: usize,
    _lparam: isize,
) -> Option<isize> {
    let st = &mut *(state_raw as *mut SerialPortState);
    if !st.in_design_mode && msg == K_MSG_SERIAL_EVENT {
        let batch = {
            let mut g = st.pending_events.lock().unwrap_or_else(|e| e.into_inner());
            core::mem::take(&mut *g)
        };
        for item in batch {
            if w32::IsWindow(hwnd) == 0 {
                break;
            }
            if item.is_byte {
                let _ = fire_unit_event_full(st.form_id, st.unit_id, 1, &[item.value & 0xFF]);
            } else {
                let _ = fire_unit_event_full(st.form_id, st.unit_id, 0, &[item.value]);
            }
        }
        return Some(0);
    }
    if msg == w32::WM_DESTROY {
        st.close_port();
    }
    handle_non_visual_design_msg(st.in_design_mode, 1083, hwnd, msg, wparam)
}

#[cfg(windows)]
unsafe fn serial_on_nc_destroy(state_raw: *mut c_void, _hwnd: Handle) {
    let st = &mut *(state_raw as *mut SerialPortState);
    st.close_port();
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
    let mut props = SerialPortProps::default();
    if !props.load(all_data, all_data_size) {
        return 0;
    }
    let design = in_design_mode != 0;
    let (hwnd, reflect_parent) =
        create_non_visual_hwnd("_EL_SerialPort", style, x, y, cx, cy, parent_wnd, id, design);
    if hwnd.is_null() {
        return 0;
    }

    let mut state = Box::new(SerialPortState {
        hwnd,
        form_id: win_form_id,
        unit_id,
        in_design_mode: design,
        props,
        cstr_cache: Vec::new(),
        port_handle: ser_w32::INVALID_HANDLE_VALUE,
        worker_thread: ptr::null_mut(),
        stop_event: ser_w32::CreateEventW(ptr::null_mut(), 1, 0, ptr::null()),
        write_event: ser_w32::CreateEventW(ptr::null_mut(), 0, 0, ptr::null()),
        write_done: ser_w32::CreateEventW(ptr::null_mut(), 0, 0, ptr::null()),
        io_event: ser_w32::CreateEventW(ptr::null_mut(), 1, 0, ptr::null()),
        write_slot: Mutex::new(WriteSlot {
            buf: Vec::new(),
            ok: false,
        }),
        pending_events: Mutex::new(Vec::new()),
    });
    if !design && state.props.auto_start != 0 {
        let _ = state.start_port();
    }

    let hunit = ui_host::register_native_unit(
        hwnd,
        reflect_parent,
        win_form_id,
        unit_id,
        design,
        SERIAL_PORT_KIND_TAG,
        state,
        Some(serial_msg_handler),
        None,
        Some(serial_on_nc_destroy),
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
    tip_text: *mut *mut c_char,
) -> Bool {
    if !tip_text.is_null() {
        *tip_text = ptr::null_mut();
    }
    if property_value.is_null() {
        return 0;
    }
    let val = &*property_value;
    let _ = ui_host::with_unit_state::<SerialPortState, ()>(h_unit, SERIAL_PORT_KIND_TAG, |st| {
        let p = &mut st.props;
        match property_index {
            0 => p.port = val.int_val.max(1),
            1 => p.baud = val.int_val.max(0),
            2 => p.databits = val.int_val,
            3 => p.stopbits = val.int_val.clamp(1, 3),
            4 => p.parity = if val.bool_val != 0 { 1 } else { 0 },
            5 => p.event_char = cstr_to_string(val.text),
            6 => p.wait_timeout = val.int_val.max(0),
            7 => p.auto_start = if val.bool_val != 0 { 1 } else { 0 },
            8 => p.parity_scheme = val.int_val.clamp(0, 4),
            9 => p.flow_ctrl = val.int_val.clamp(0, 5),
            10 => p.rts_flow_ctrl = val.int_val.clamp(0, 2),
            11 => p.dtr_flow_ctrl = val.int_val.clamp(0, 2),
            _ => {}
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
    if property_value.is_null() {
        return 0;
    }
    let out = &mut *property_value;
    ui_host::with_unit_state::<SerialPortState, Bool>(h_unit, SERIAL_PORT_KIND_TAG, |st| {
        match property_index {
            0 => out.int_val = st.props.port,
            1 => out.int_val = st.props.baud,
            2 => out.int_val = st.props.databits,
            3 => out.int_val = st.props.stopbits,
            4 => out.bool_val = st.props.parity,
            5 => out.text = write_cstring_cache(&mut st.cstr_cache, &st.props.event_char),
            6 => out.int_val = st.props.wait_timeout,
            7 => out.bool_val = st.props.auto_start,
            8 => out.int_val = st.props.parity_scheme,
            9 => out.int_val = st.props.flow_ctrl,
            10 => out.int_val = st.props.rts_flow_ctrl,
            11 => out.int_val = st.props.dtr_flow_ctrl,
            _ => return 0,
        }
        1
    })
    .unwrap_or(0)
}

#[cfg(windows)]
unsafe extern "system" fn get_all_property_data(h_unit: HUnit) -> Handle {
    ui_host::with_unit_state::<SerialPortState, Handle>(h_unit, SERIAL_PORT_KIND_TAG, |st| {
        let mut wr = PropWriter::with_capacity(64 + st.props.event_char.len());
        st.props.save(&mut wr);
        wr.to_hglobal(None)
    })
    .unwrap_or(ptr::null_mut())
}

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = SerialPort,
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
            let _ = (id, transmute::<usize, usize>, ptr::null::<c_void>(), ptr::null::<c_char>());
            None
        }
    }
}

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(38);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("端口"),
    eg_name: edk::cstr!("SerialPort"),
    explain: edk::cstr!("端口组件提供对端口的直接读写操作"),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::FUNCTION_PROVIDER.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 1083,
    event_count: 2,
    event_begin: EVENTS.as_ptr(),
    property_count: 20,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};

#[cfg(all(test, windows))]
mod tests {
    use super::*;

    #[test]
    fn serial_port_dcb_abi_and_wire_v1_to_v4_roundtrip() {
        assert_eq!(core::mem::size_of::<ser_w32::DCB>(), 28);
        assert_eq!(core::mem::size_of::<ser_w32::COMMTIMEOUTS>(), 20);
        assert_eq!(core::mem::size_of::<ser_w32::COMSTAT>(), 12);

        // v1 payload: ver + port, baud, databits, stopbits, parity, wait_timeout, auto_start, event_char
        let mut wr1 = PropWriter::new();
        wr1.write_u32(1);
        wr1.write_i32(3);      // COM3
        wr1.write_i32(115200); // baud
        wr1.write_i32(8);      // databits
        wr1.write_i32(1);      // stopbits
        wr1.write_i32(2);      // parity
        wr1.write_i32(500);    // wait_timeout
        wr1.write_i32(1);      // auto_start
        wr1.write_string("A");
        let mut p1 = SerialPortProps::default();
        unsafe {
            assert!(p1.load(wr1.bytes().as_ptr(), wr1.bytes().len() as i32));
        }
        assert_eq!(p1.port, 3);
        assert_eq!(p1.baud, 115200);
        assert_eq!(p1.databits, 8);
        assert_eq!(p1.stopbits, 1);
        assert_eq!(p1.parity, 2);
        assert_eq!(p1.wait_timeout, 500);
        assert_eq!(p1.auto_start, 1);
        assert_eq!(p1.event_char, "A");
        assert_eq!(p1.parity_scheme, 0);

        // v2 payload (adds parity_scheme)
        let mut wr2 = PropWriter::new();
        wr2.write_u32(2);
        wr2.write_i32(2);
        wr2.write_i32(38400);
        wr2.write_i32(7);
        wr2.write_i32(2);
        wr2.write_i32(1);
        wr2.write_i32(250);
        wr2.write_i32(0);
        wr2.write_string("B");
        wr2.write_i32(1); // parity_scheme
        let mut p2 = SerialPortProps::default();
        unsafe {
            assert!(p2.load(wr2.bytes().as_ptr(), wr2.bytes().len() as i32));
        }
        assert_eq!(p2.port, 2);
        assert_eq!(p2.baud, 38400);
        assert_eq!(p2.parity_scheme, 1);
        assert_eq!(p2.flow_ctrl, 0);

        // v3 payload (adds flow_ctrl)
        let mut wr3 = PropWriter::new();
        wr3.write_u32(3);
        wr3.write_i32(4);
        wr3.write_i32(57600);
        wr3.write_i32(8);
        wr3.write_i32(1);
        wr3.write_i32(0);
        wr3.write_i32(100);
        wr3.write_i32(0);
        wr3.write_string("");
        wr3.write_i32(0);
        wr3.write_i32(2); // flow_ctrl
        let mut p3 = SerialPortProps::default();
        unsafe {
            assert!(p3.load(wr3.bytes().as_ptr(), wr3.bytes().len() as i32));
        }
        assert_eq!(p3.flow_ctrl, 2);
        assert_eq!(p3.rts_flow_ctrl, 0);
        assert_eq!(p3.dtr_flow_ctrl, 0);

        // v4 full roundtrip via save()
        let p4 = SerialPortProps {
            port: 5,
            baud: 115200,
            databits: 7,
            stopbits: 2,
            parity: 3,
            event_char: "\r".to_owned(),
            wait_timeout: 250,
            auto_start: 1,
            parity_scheme: 1,
            flow_ctrl: 2,
            rts_flow_ctrl: 2,
            dtr_flow_ctrl: 1,
        };
        let mut wr4 = PropWriter::new();
        p4.save(&mut wr4);
        let mut p4_rt = SerialPortProps::default();
        unsafe {
            assert!(p4_rt.load(wr4.bytes().as_ptr(), wr4.bytes().len() as i32));
        }
        assert_eq!(p4, p4_rt);
    }

}
