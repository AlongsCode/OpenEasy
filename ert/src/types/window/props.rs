use crate::runtime::ui_common::{PropReader, PropWriter, CLR_DEFAULT};

// Binary Property Struct (Exact CPIWinForm v1..v6 Wire Layout)

#[derive(Clone, Debug, PartialEq, Eq)]
pub(super) struct WinFormProps {
    pub(super) title: String,
    pub(super) border: i32,
    pub(super) back_color: u32,
    pub(super) back_pic: Vec<u8>,
    pub(super) back_pic_mode: i32,
    pub(super) max_btn: i32,
    pub(super) min_btn: i32,
    pub(super) ctrl_btn: i32,
    pub(super) start_pos: i32,
    pub(super) movable: i32,
    pub(super) icon: Vec<u8>,
    pub(super) bg_music: Vec<u8>,
    pub(super) play_times: i32,
    pub(super) enter_move_focus: i32,
    pub(super) esc_close: i32,
    pub(super) f1_help: i32,
    pub(super) help_file_name: String,
    pub(super) help_flags: i32,
    pub(super) show_in_taskbar: i32,
    pub(super) free_move: i32,
    pub(super) shape: i32,
    pub(super) topmost: i32,
    pub(super) keep_title_bar_active: i32,
    pub(super) window_class: String,
}

impl Default for WinFormProps {
    fn default() -> Self {
        Self {
            title: String::new(),
            border: 2, // 普通固定边框
            back_color: CLR_DEFAULT,
            back_pic: Vec::new(),
            back_pic_mode: 1, // 图片平铺
            max_btn: 0,
            min_btn: 1,
            ctrl_btn: 1,
            start_pos: 1, // 居中
            movable: 1,
            icon: Vec::new(),
            bg_music: Vec::new(),
            play_times: 0, // 循环播放
            enter_move_focus: 0,
            esc_close: 1,
            f1_help: 0,
            help_file_name: String::new(),
            help_flags: 0,
            show_in_taskbar: 1,
            free_move: 0,
            shape: 0, // 矩形
            topmost: 0,
            keep_title_bar_active: 0,
            window_class: String::new(),
        }
    }
}

impl WinFormProps {
    pub(super) fn reset(&mut self) {
        *self = Self::default();
    }

    pub(super) fn load(&mut self, data: *const u8, size: i32) -> bool {
        self.reset();
        if data.is_null() || size <= 0 {
            return true;
        }
        let mut rd = unsafe { PropReader::from_raw(data, size) };
        let Some(version) = rd.read_u32() else {
            self.reset();
            return false;
        };
        if version > 6 {
            self.reset();
            return false;
        }
        if let Some(v) = rd.read_i32() {
            self.border = v;
        }
        if let Some(v) = rd.read_i32() {
            self.back_pic_mode = v;
        }
        if let Some(v) = rd.read_u32() {
            self.back_color = v;
        }
        if let Some(v) = rd.read_i32() {
            self.max_btn = v;
        }
        if let Some(v) = rd.read_i32() {
            self.min_btn = v;
        }
        if let Some(v) = rd.read_i32() {
            self.ctrl_btn = v;
        }
        if let Some(v) = rd.read_i32() {
            self.start_pos = v;
        }
        if let Some(v) = rd.read_i32() {
            self.movable = v;
        }
        if let Some(v) = rd.read_i32() {
            self.play_times = v;
        }
        if let Some(v) = rd.read_i32() {
            self.enter_move_focus = v;
        }
        if let Some(v) = rd.read_i32() {
            self.esc_close = v;
        }
        if let Some(v) = rd.read_i32() {
            self.f1_help = v;
        }
        if let Some(v) = rd.read_i32() {
            self.help_flags = v;
        }
        if version >= 2 {
            if let Some(v) = rd.read_i32() {
                self.show_in_taskbar = v;
            }
        }
        if version >= 3 {
            if let Some(v) = rd.read_i32() {
                self.free_move = v;
            }
            if let Some(v) = rd.read_i32() {
                self.shape = v;
            }
        }
        if version >= 4 {
            if let Some(v) = rd.read_i32() {
                self.topmost = v;
            }
        }
        if version >= 5 {
            if let Some(v) = rd.read_i32() {
                self.keep_title_bar_active = v;
            }
        }
        if version == 6 {
            if let Some(s) = rd.read_string(true) {
                self.window_class = s;
            }
        }
        if let Some(b) = rd.read_blob() {
            self.back_pic = b;
        }
        if let Some(b) = rd.read_blob() {
            self.icon = b;
        }
        if let Some(b) = rd.read_blob() {
            self.bg_music = b;
        }
        if let Some(s) = rd.read_string(true) {
            self.title = s;
        }
        if let Some(s) = rd.read_string(true) {
            self.help_file_name = s;
        }
        if !rd.is_ok() {
            self.reset();
            return false;
        }
        true
    }

    pub(super) fn save(&self, wr: &mut PropWriter) {
        wr.write_u32(6);
        wr.write_i32(self.border);
        wr.write_i32(self.back_pic_mode);
        wr.write_u32(self.back_color);
        wr.write_i32(self.max_btn);
        wr.write_i32(self.min_btn);
        wr.write_i32(self.ctrl_btn);
        wr.write_i32(self.start_pos);
        wr.write_i32(self.movable);
        wr.write_i32(self.play_times);
        wr.write_i32(self.enter_move_focus);
        wr.write_i32(self.esc_close);
        wr.write_i32(self.f1_help);
        wr.write_i32(self.help_flags);
        wr.write_i32(self.show_in_taskbar);
        wr.write_i32(self.free_move);
        wr.write_i32(self.shape);
        wr.write_i32(self.topmost);
        wr.write_i32(self.keep_title_bar_active);
        wr.write_string(&self.window_class);
        wr.write_blob(&self.back_pic);
        wr.write_blob(&self.icon);
        wr.write_blob(&self.bg_music);
        wr.write_string(&self.title);
        wr.write_string(&self.help_file_name);
    }
}
