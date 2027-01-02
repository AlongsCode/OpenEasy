//! Exact `CPIDBProvider` v2 binary property layout.

use crate::runtime::ui_common::{PropReader, PropWriter};

#[derive(Clone, Debug, PartialEq, Eq, Default)]
pub(super) struct DBProviderProps {
    pub(super) bin_mode: i32, // 0=跳过, 1=视为图片数据, 2=视为字节集数据
    pub(super) db_file: String,
    pub(super) password: String,
}

impl DBProviderProps {
    pub(super) fn reset(&mut self) {
        *self = Self::default();
    }

    pub(super) fn load(&mut self, data: *const u8, size: i32) -> bool {
        self.reset();
        if data.is_null() || size <= 0 {
            return true;
        }
        let mut rd = unsafe { PropReader::from_raw(data, size) };
        let Some(ver) = rd.read_u32() else {
            self.reset();
            return false;
        };
        if ver > 2 {
            self.reset();
            return false;
        }
        let Some(bm) = rd.read_i32() else {
            self.reset();
            return false;
        };
        let Some(df) = rd.read_string(false) else {
            self.reset();
            return false;
        };
        let pwd = if ver >= 2 {
            match rd.read_string(false) {
                Some(p) => p,
                None => {
                    self.reset();
                    return false;
                }
            }
        } else {
            String::new()
        };
        if !rd.is_ok() {
            self.reset();
            return false;
        }
        self.bin_mode = bm.clamp(0, 2);
        self.db_file = df;
        self.password = pwd;
        true
    }

    pub(super) fn save(&self, wr: &mut PropWriter) {
        wr.write_u32(2);
        wr.write_i32(self.bin_mode);
        wr.write_string(&self.db_file);
        wr.write_string(&self.password);
    }
}
