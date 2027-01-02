//! `CPISerialPort` v1..v4 属性序列化与反序列化。

use crate::runtime::ui_common::{PropReader, PropWriter};

/// Exact `CPISerialPort` v1..v4 wire layout.
#[derive(Clone, Debug, PartialEq, Eq)]
pub(super) struct SerialPortProps {
    pub(super) port: i32,
    pub(super) baud: i32,
    pub(super) databits: i32,
    pub(super) stopbits: i32,
    pub(super) parity: i32,
    pub(super) event_char: String,
    pub(super) wait_timeout: i32,
    pub(super) auto_start: i32,
    pub(super) parity_scheme: i32,
    pub(super) flow_ctrl: i32,
    pub(super) rts_flow_ctrl: i32,
    pub(super) dtr_flow_ctrl: i32,
}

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

impl SerialPortProps {
    pub(super) unsafe fn load(&mut self, data: *const u8, size: i32) -> bool {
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

    pub(super) fn save(&self, wr: &mut PropWriter) {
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
