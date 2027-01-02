//! Win32 串口通信常量、结构体布局与 `kernel32` 导入声明。

#![allow(dead_code, non_camel_case_types, non_snake_case, clashing_extern_declarations)]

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
