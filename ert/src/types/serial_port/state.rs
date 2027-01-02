//! 串口运行时状态、重叠 I/O 读写与后台监听线程。

use core::ffi::c_void;
use core::ptr;
use std::sync::Mutex;

use edk::abi::Handle;

use crate::runtime::ui_common::w32;

use super::props::SerialPortProps;
use super::ser_w32;

pub(super) const K_MSG_SERIAL_EVENT: u32 = w32::WM_APP + 122;

#[derive(Copy, Clone)]
pub(super) struct SerialQueuedItem {
    pub(super) is_byte: bool,
    pub(super) value: i32,
}

pub(super) struct WriteSlot {
    pub(super) buf: Vec<u8>,
    pub(super) ok: bool,
}

pub(crate) struct SerialPortState {
    pub hwnd: Handle,
    pub form_id: u32,
    pub unit_id: u32,
    pub in_design_mode: bool,
    pub(super) props: SerialPortProps,
    pub(super) cstr_cache: Vec<u8>,
    pub port_handle: Handle,
    pub(super) worker_thread: Handle,
    pub(super) stop_event: Handle,
    pub(super) write_event: Handle,
    pub(super) write_done: Handle,
    pub(super) io_event: Handle,
    pub(super) write_slot: Mutex<WriteSlot>,
    pub(super) pending_events: Mutex<Vec<SerialQueuedItem>>,
}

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

unsafe extern "system" fn comm_thread_proc(ctx: *mut c_void) -> u32 {
    crate::types::catch_ffi_panic(0, || {
        if ctx.is_null() {
            return 0;
        }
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
                        this.enqueue_event(
                            false,
                            if (modem & ser_w32::MS_CTS_ON) != 0 { 2 } else { 8 },
                        );
                    }
                    if (mask & ser_w32::EV_DSR) != 0 {
                        this.enqueue_event(
                            false,
                            if (modem & ser_w32::MS_DSR_ON) != 0 { 3 } else { 9 },
                        );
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
    })
}
