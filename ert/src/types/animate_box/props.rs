//! `CPIAnimate` v1 属性序列化与反序列化。

use crate::runtime::ui_common::{PropReader, PropWriter};

#[derive(Clone, Debug, PartialEq, Eq)]
pub(super) struct AnimateProps {
    pub(super) file: String,
    pub(super) center: i32,
    pub(super) transparent: i32,
    pub(super) play: i32,
    pub(super) play_count: i32,
}

impl Default for AnimateProps {
    fn default() -> Self {
        Self {
            file: String::new(),
            center: 1,
            transparent: 1,
            play: 1,
            play_count: -1,
        }
    }
}

impl AnimateProps {
    fn reset(&mut self) {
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
        if ver > 1 {
            self.reset();
            return false;
        }
        if let Some(v) = rd.read_i32() {
            self.center = v;
        }
        if let Some(v) = rd.read_i32() {
            self.transparent = v;
        }
        if let Some(v) = rd.read_i32() {
            self.play = v;
        }
        if let Some(v) = rd.read_i32() {
            self.play_count = v;
        }
        if let Some(s) = rd.read_string(false) {
            self.file = s;
        }
        if !rd.is_ok() {
            self.reset();
            return false;
        }
        true
    }

    pub(super) fn save(&self, wr: &mut PropWriter) {
        wr.write_u32(1);
        wr.write_i32(self.center);
        wr.write_i32(self.transparent);
        wr.write_i32(self.play);
        wr.write_i32(self.play_count);
        wr.write_string(&self.file);
    }
}
