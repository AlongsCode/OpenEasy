//! 数据类型 26「文件框」 (FileBox)
//! `kind_tag = 0x4B00_001A`):

use core::ffi::{c_char, c_void};
use core::mem::{transmute, zeroed};
use core::ptr;

use edk::abi::*;

#[cfg(windows)]
use crate::runtime::datetime;
#[cfg(windows)]
use crate::runtime::ui_common::{
    apply_control_border, apply_lang_cnv_font, apply_lang_cnv_string, apply_control_font,
    create_window_utf8, cstr_to_string, fire_unit_event_full, is_reflected_msg,
    mark_reflected_handled, reflect_msg, resolve_back_color, set_blob_from_prop, unreflect_msg,
    write_cstring_cache, w32, PropReader, PropWriter, ScopedHBrush, ScopedHFont,
};
#[cfg(windows)]
use crate::runtime::ui_host;

static PROPERTIES: [UnitProperty; 23] = edk::edk_host_public_props![
    edk::edk_unit_prop!("目录", "path", PropertyKind::TEXT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), ""),
    edk::edk_unit_prop!("被选择文件", "SelectedFile", PropertyKind::TEXT, PropertyState(PropertyState::READ_ONLY.raw() | PropertyState::OS_WINDOWS.raw()), "记录所有现行被选择的文件，注意不包含路径。如果有多个文件被选择，各文件名之间用分号“;”隔开"),
    edk::edk_unit_prop!("允许选择多项", "AllowSelMutil", PropertyKind::BOOL, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("通配符", "pattern", PropertyKind::TEXT, PropertyState::OS_WINDOWS, "指定允许进入文件框的文件类型。可以同时指定多个通配符，各通配符之间用分号“;”隔开"),
    edk::edk_unit_prop!("通常", "normal", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "指定是否允许没有设置存档、只读、系统、隐藏文件属性的文件进入"),
    edk::edk_unit_prop!("存档", "arc", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "指定是否允许设置了存档文件属性的文件进入"),
    edk::edk_unit_prop!("只读", "ReadOnly", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "指定是否允许设置了只读文件属性的文件进入"),
    edk::edk_unit_prop!("系统", "sys", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "指定是否允许设置了系统文件属性的文件进入"),
    edk::edk_unit_prop!("隐藏", "hide", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "指定是否允许设置了隐藏文件属性的文件进入"),
    edk::edk_unit_prop!("最小日期", "MinDate", PropertyKind::DATE_TIME, PropertyState::OS_WINDOWS, "指定允许进入的文件的最小日期"),
    edk::edk_unit_prop!("最大日期", "MaxDate", PropertyKind::DATE_TIME, PropertyState::OS_WINDOWS, "指定允许进入的文件的最大日期"),
    edk::edk_unit_prop!("边框", "border", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "", "无边框\0凹入式\0凸出式\0浅凹入式\0镜框式\0单线边框式\0"),
    edk::edk_unit_prop!("文本颜色", "TextColor", PropertyKind::COLOR, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("背景颜色", "BackColor", PropertyKind::COLOR_BACK, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("字体", "font", PropertyKind::FONT, PropertyState::OS_WINDOWS, ""),
];

static EVENTS: [EventInfo2; 2] = [
    edk::edk_event2!("选择文件被改变", ""),
    edk::edk_event2!("双击选择", "当使用鼠标左键在某列表项目上双击时产生此事件"),
];

#[cfg(windows)]
const FILE_BOX_KIND_TAG: u32 = 0x4B00_001A;

// 1. Private Win32 ListBox, File Enumeration, & FILETIME -> OLE DATE FFI

#[cfg(windows)]
#[allow(dead_code, non_camel_case_types, non_snake_case)]
mod fb_w32 {
    use super::w32;
    use core::ffi::c_void;

    pub type HANDLE = *mut c_void;
    pub const INVALID_HANDLE_VALUE: HANDLE = (-1isize) as HANDLE;

    pub const LBS_NOTIFY: u32 = 0x0001;
    pub const LBS_SORT: u32 = 0x0002;
    pub const LBS_NOINTEGRALHEIGHT: u32 = 0x0100;
    pub const LBS_EXTENDEDSEL: u32 = 0x0800;

    pub const LB_ADDSTRING: u32 = 0x0180;
    pub const LB_RESETCONTENT: u32 = 0x0184;
    pub const LB_SETSEL: u32 = 0x0185;
    pub const LB_SETCURSEL: u32 = 0x0186;
    pub const LB_GETSEL: u32 = 0x0187;
    pub const LB_GETCURSEL: u32 = 0x0188;
    pub const LB_GETTEXT: u32 = 0x0189;
    pub const LB_GETTEXTLEN: u32 = 0x018A;
    pub const LB_GETCOUNT: u32 = 0x018B;
    pub const LB_SETITEMHEIGHT: u32 = 0x01A0;
    pub const LB_GETITEMHEIGHT: u32 = 0x01A1;
    pub const LB_ERR: isize = -1;

    pub const LBN_SELCHANGE: u16 = 1;
    pub const LBN_DBLCLK: u16 = 2;

    pub const FILE_ATTRIBUTE_READONLY: u32 = 0x0000_0001;
    pub const FILE_ATTRIBUTE_HIDDEN: u32 = 0x0000_0002;
    pub const FILE_ATTRIBUTE_SYSTEM: u32 = 0x0000_0004;
    pub const FILE_ATTRIBUTE_DIRECTORY: u32 = 0x0000_0010;
    pub const FILE_ATTRIBUTE_ARCHIVE: u32 = 0x0000_0020;
    pub const FILE_ATTRIBUTE_NORMAL: u32 = 0x0000_0080;

    #[repr(C)]
    #[derive(Copy, Clone, Default)]
    pub struct FILETIME {
        pub dwLowDateTime: u32,
        pub dwHighDateTime: u32,
    }

    #[repr(C)]
    #[derive(Copy, Clone, Default)]
    pub struct SYSTEMTIME {
        pub wYear: u16,
        pub wMonth: u16,
        pub wDayOfWeek: u16,
        pub wDay: u16,
        pub wHour: u16,
        pub wMinute: u16,
        pub wSecond: u16,
        pub wMilliseconds: u16,
    }

    #[repr(C)]
    #[derive(Copy, Clone)]
    pub struct WIN32_FIND_DATAW {
        pub dwFileAttributes: u32,
        pub ftCreationTime: FILETIME,
        pub ftLastAccessTime: FILETIME,
        pub ftLastWriteTime: FILETIME,
        pub nFileSizeHigh: u32,
        pub nFileSizeLow: u32,
        pub dwReserved0: u32,
        pub dwReserved1: u32,
        pub cFileName: [u16; 260],
        pub cAlternateFileName: [u16; 14],
    }

    #[link(name = "kernel32")]
    extern "system" {
        pub fn GetCurrentDirectoryW(n_buffer_length: w32::DWORD, lp_buffer: *mut u16)
            -> w32::DWORD;
        pub fn FindFirstFileW(
            lp_file_name: *const u16,
            lp_find_file_data: *mut WIN32_FIND_DATAW,
        ) -> HANDLE;
        pub fn FindNextFileW(
            h_find_file: HANDLE,
            lp_find_file_data: *mut WIN32_FIND_DATAW,
        ) -> w32::BOOL;
        pub fn FindClose(h_find_file: HANDLE) -> w32::BOOL;
        pub fn FileTimeToLocalFileTime(
            lp_file_time: *const FILETIME,
            lp_local_file_time: *mut FILETIME,
        ) -> w32::BOOL;
        pub fn FileTimeToSystemTime(
            lp_file_time: *const FILETIME,
            lp_system_time: *mut SYSTEMTIME,
        ) -> w32::BOOL;
    }
}

#[cfg(windows)]
fn filetime_to_ole_date(ft: &fb_w32::FILETIME) -> Option<f64> {
    let mut local_ft = fb_w32::FILETIME::default();
    let mut st = fb_w32::SYSTEMTIME::default();
    unsafe {
        if fb_w32::FileTimeToLocalFileTime(ft, &mut local_ft) == 0 {
            return None;
        }
        if fb_w32::FileTimeToSystemTime(&local_ft, &mut st) == 0 {
            return None;
        }
    }
    if st.wYear < 100
        || st.wYear > 9999
        || st.wMonth < 1
        || st.wMonth > 12
        || st.wDay < 1
        || st.wDay > 31
    {
        return Some(0.0);
    }
    Some(datetime::ymd_hms_to_date(
        st.wYear as i32,
        st.wMonth as i32,
        st.wDay as i32,
        st.wHour as i32,
        st.wMinute as i32,
        st.wSecond as i32,
    ))
}

#[cfg(windows)]
unsafe fn read_lb_text_utf8(hwnd: Handle, idx: i32) -> String {
    if hwnd.is_null() || idx < 0 {
        return String::new();
    }
    let len = w32::SendMessageW(hwnd, fb_w32::LB_GETTEXTLEN, idx as usize, 0);
    if len == fb_w32::LB_ERR || len <= 0 {
        return String::new();
    }
    let mut buf = vec![0u16; (len as usize) + 1];
    let got = w32::SendMessageW(
        hwnd,
        fb_w32::LB_GETTEXT,
        idx as usize,
        buf.as_mut_ptr() as isize,
    );
    if got == fb_w32::LB_ERR || got <= 0 {
        return String::new();
    }
    edk::ui::from_wide(&buf[..got as usize])
}

#[cfg(windows)]
fn trim_right_spaces(s: &mut String) {
    while s.ends_with([' ', '\t', '\r', '\n']) {
        s.pop();
    }
}

// 2. Exact `CPIFileBox` v1 Wire Layout

#[cfg(windows)]
#[derive(Clone, Debug, PartialEq)]
struct FileBoxProps {
    path: String,           // runtime-only
    selected_files: String, // read-only runtime
    pattern: String,
    multiple: i32,
    include_normal: i32,
    include_archive: i32,
    include_readonly: i32,
    include_system: i32,
    include_hidden: i32,
    modified_from: f64,
    modified_until: f64,
    border: i32,
    foreground: u32,
    background: u32,
    font: Vec<u8>,
}

#[cfg(windows)]
impl Default for FileBoxProps {
    fn default() -> Self {
        Self {
            path: String::new(),
            selected_files: String::new(),
            pattern: String::new(),
            multiple: 0,
            include_normal: 1,
            include_archive: 1,
            include_readonly: 1,
            include_system: 0,
            include_hidden: 0,
            modified_from: 0.0,
            modified_until: 0.0,
            border: 1,
            foreground: 0,
            background: 0x00FF_FFFF,
            font: Vec::new(),
        }
    }
}

#[cfg(windows)]
impl FileBoxProps {
    fn reset(&mut self) {
        *self = Self::default();
    }

    fn load(&mut self, data: *const u8, size: i32) -> bool {
        self.reset();
        if data.is_null() || size <= 0 {
            return true;
        }
        let mut rd = unsafe { PropReader::from_raw(data, size) };
        let Some(version) = rd.read_u32() else {
            self.reset();
            return false;
        };
        if version > 1 {
            self.reset();
            return false;
        }
        if let Some(v) = rd.read_i32() {
            self.multiple = v;
        }
        if let Some(v) = rd.read_i32() {
            self.include_normal = v;
        }
        if let Some(v) = rd.read_i32() {
            self.include_archive = v;
        }
        if let Some(v) = rd.read_i32() {
            self.include_readonly = v;
        }
        if let Some(v) = rd.read_i32() {
            self.include_system = v;
        }
        if let Some(v) = rd.read_i32() {
            self.include_hidden = v;
        }
        if let Some(v) = rd.read_f64() {
            self.modified_from = v;
        }
        if let Some(v) = rd.read_f64() {
            self.modified_until = v;
        }
        if let Some(v) = rd.read_i32() {
            self.border = v;
        }
        if let Some(v) = rd.read_u32() {
            self.foreground = v;
        }
        if let Some(v) = rd.read_u32() {
            self.background = v;
        }
        if let Some(s) = rd.read_string(false) {
            self.pattern = s;
        }
        if let Some(b) = rd.read_blob() {
            self.font = b;
        }
        if !rd.is_ok() {
            self.reset();
            return false;
        }
        true
    }

    fn save(&self, wr: &mut PropWriter) {
        wr.write_u32(1);
        wr.write_i32(self.multiple);
        wr.write_i32(self.include_normal);
        wr.write_i32(self.include_archive);
        wr.write_i32(self.include_readonly);
        wr.write_i32(self.include_system);
        wr.write_i32(self.include_hidden);
        wr.write_f64(self.modified_from);
        wr.write_f64(self.modified_until);
        wr.write_i32(self.border);
        wr.write_u32(self.foreground);
        wr.write_u32(self.background);
        wr.write_string(&self.pattern);
        wr.write_blob(&self.font);
    }
}

// 3. `FileBoxState` & Native File Enumeration

#[cfg(windows)]
struct FileBoxState {
    hwnd: Handle,
    form_id: u32,
    unit_id: u32,
    in_design_mode: bool,
    props: FileBoxProps,
    path_cache: Vec<u8>,
    selected_cache: Vec<u8>,
    pattern_cache: Vec<u8>,
    font_handle: ScopedHFont,
    back_brush: ScopedHBrush,
}

#[cfg(windows)]
impl FileBoxState {
    fn new(props: FileBoxProps, form_id: u32, unit_id: u32, in_design_mode: bool) -> Self {
        Self {
            hwnd: ptr::null_mut(),
            form_id,
            unit_id,
            in_design_mode,
            props,
            path_cache: Vec::new(),
            selected_cache: Vec::new(),
            pattern_cache: Vec::new(),
            font_handle: ScopedHFont::default(),
            back_brush: ScopedHBrush::default(),
        }
    }

    fn rebuild_back_brush(&mut self) {
        let color = resolve_back_color(self.props.background);
        self.back_brush.reset(unsafe { w32::CreateSolidBrush(color) });
    }

    unsafe fn apply_font(&mut self) {
        apply_control_font(self.hwnd, &mut self.font_handle, &self.props.font);
    }

    unsafe fn populate_files(&mut self) {
        if self.hwnd.is_null() || w32::IsWindow(self.hwnd) == 0 {
            return;
        }
        w32::SendMessageW(self.hwnd, fb_w32::LB_RESETCONTENT, 0, 0);

        if self.props.path.is_empty() {
            let need = fb_w32::GetCurrentDirectoryW(0, ptr::null_mut());
            if need > 0 {
                let mut cwd = vec![0u16; need as usize];
                let got = fb_w32::GetCurrentDirectoryW(need, cwd.as_mut_ptr());
                if got > 0 && got < need {
                    self.props.path = edk::ui::from_wide(&cwd[..got as usize]);
                }
            }
            if self.props.path.is_empty() {
                return;
            }
        }

        let mut directory = self.props.path.clone();
        if !directory.is_empty() && !directory.ends_with('\\') && !directory.ends_with('/') {
            directory.push('\\');
        }

        // Preserve previously selected filenames (case-insensitive)
        let prev_selected: Vec<String> = self
            .props
            .selected_files
            .split(';')
            .filter(|t| !t.is_empty())
            .map(|t| t.to_lowercase())
            .collect();

        trim_right_spaces(&mut self.props.pattern);
        let patterns_owned = if self.props.pattern.is_empty() {
            "*.*".to_owned()
        } else {
            self.props.pattern.clone()
        };

        let mut seen_names: Vec<String> = Vec::new();
        for pat in patterns_owned.split(';') {
            if pat.is_empty() {
                break;
            }
            let search_pat = format!("{directory}{pat}");
            let wsearch = edk::ui::to_wide_nul(&search_pat);
            let mut fd: fb_w32::WIN32_FIND_DATAW = zeroed();
            let h_find = fb_w32::FindFirstFileW(wsearch.as_ptr(), &mut fd);
            if h_find != fb_w32::INVALID_HANDLE_VALUE {
                loop {
                    let attr = fd.dwFileAttributes;
                    let skip_attr = (attr & fb_w32::FILE_ATTRIBUTE_DIRECTORY) != 0
                        || (self.props.include_normal != 1
                            && (attr & fb_w32::FILE_ATTRIBUTE_NORMAL) != 0)
                        || (self.props.include_archive != 1
                            && (attr & fb_w32::FILE_ATTRIBUTE_ARCHIVE) != 0)
                        || (self.props.include_readonly != 1
                            && (attr & fb_w32::FILE_ATTRIBUTE_READONLY) != 0)
                        || (self.props.include_system != 1
                            && (attr & fb_w32::FILE_ATTRIBUTE_SYSTEM) != 0)
                        || (self.props.include_hidden != 1
                            && (attr & fb_w32::FILE_ATTRIBUTE_HIDDEN) != 0);

                    if !skip_attr {
                        let date_ok = if self.props.modified_from != 0.0
                            || self.props.modified_until != 0.0
                        {
                            match filetime_to_ole_date(&fd.ftLastWriteTime) {
                                Some(mod_ole) => {
                                    (self.props.modified_from == 0.0
                                        || mod_ole >= self.props.modified_from)
                                        && (self.props.modified_until == 0.0
                                            || mod_ole <= self.props.modified_until)
                                }
                                None => false,
                            }
                        } else {
                            true
                        };

                        if date_ok {
                            let fname = edk::ui::from_wide(&fd.cFileName);
                            if !seen_names.iter().any(|existing| existing == &fname) {
                                seen_names.push(fname.clone());
                                let wname = edk::ui::to_wide_nul(&fname);
                                w32::SendMessageW(
                                    self.hwnd,
                                    fb_w32::LB_ADDSTRING,
                                    0,
                                    wname.as_ptr() as isize,
                                );
                            }
                        }
                    }

                    if fb_w32::FindNextFileW(h_find, &mut fd) == 0 {
                        break;
                    }
                }
                fb_w32::FindClose(h_find);
            }
        }

        self.props.selected_files.clear();
        if prev_selected.is_empty() {
            return;
        }

        let cnt = w32::SendMessageW(self.hwnd, fb_w32::LB_GETCOUNT, 0, 0) as i32;
        if cnt <= 0 {
            return;
        }
        let mut matched_indices: Vec<i32> = Vec::new();
        for i in 0..cnt {
            let name = read_lb_text_utf8(self.hwnd, i);
            let lower = name.to_lowercase();
            if prev_selected.iter().any(|want| want == &lower) {
                matched_indices.push(i);
            }
        }
        if matched_indices.is_empty() {
            return;
        }

        if self.props.multiple == 1 {
            for item in matched_indices {
                w32::SendMessageW(self.hwnd, fb_w32::LB_SETSEL, 1, item as isize);
                let name = read_lb_text_utf8(self.hwnd, item);
                if !self.props.selected_files.is_empty() {
                    self.props.selected_files.push(';');
                }
                self.props.selected_files.push_str(&name);
            }
        } else {
            let first = matched_indices[0];
            w32::SendMessageW(self.hwnd, fb_w32::LB_SETCURSEL, first as usize, 0);
            self.props.selected_files = read_lb_text_utf8(self.hwnd, first);
        }
    }
}

// 4. Subclass Message Handler (Reflected `WM_CTLCOLOR*` + `WM_COMMAND`)

#[cfg(windows)]
unsafe fn file_box_msg_handler(
    state_raw: *mut c_void,
    hwnd: Handle,
    msg: u32,
    wparam: usize,
    _lparam: isize,
) -> Option<isize> {
    if state_raw.is_null() {
        return None;
    }

    if is_reflected_msg(msg) {
        let orig = unreflect_msg(msg);
        if (w32::WM_CTLCOLORMSGBOX..=w32::WM_CTLCOLORSTATIC).contains(&orig) {
            let hdc = wparam as Handle;
            if hdc.is_null() {
                return None;
            }
            let st = &*(state_raw as *const FileBoxState);
            if !st.back_brush.is_valid() {
                return None;
            }
            w32::SetTextColor(hdc, st.props.foreground & 0x00FF_FFFF);
            w32::SetBkColor(hdc, resolve_back_color(st.props.background));
            return Some(st.back_brush.get() as isize);
        }
        if msg == reflect_msg(w32::WM_COMMAND) {
            let notify_code = ((wparam >> 16) & 0xFFFF) as u16;
            let (in_design, form_id, unit_id, multiple) = {
                let st = &*(state_raw as *const FileBoxState);
                (st.in_design_mode, st.form_id, st.unit_id, st.props.multiple)
            };
            if in_design {
                return None;
            }
            match notify_code {
                fb_w32::LBN_SELCHANGE => {
                    mark_reflected_handled(hwnd, msg);
                    let mut selected = String::new();
                    let cnt = w32::SendMessageW(hwnd, fb_w32::LB_GETCOUNT, 0, 0) as i32;
                    if cnt > 0 {
                        if multiple == 1 {
                            for i in 0..cnt {
                                if w32::SendMessageW(hwnd, fb_w32::LB_GETSEL, i as usize, 0) <= 0 {
                                    continue;
                                }
                                let name = read_lb_text_utf8(hwnd, i);
                                if !selected.is_empty() {
                                    selected.push(';');
                                }
                                selected.push_str(&name);
                            }
                        } else {
                            let sel = w32::SendMessageW(hwnd, fb_w32::LB_GETCURSEL, 0, 0);
                            if sel != fb_w32::LB_ERR {
                                selected = read_lb_text_utf8(hwnd, sel as i32);
                            }
                        }
                    }
                    (*(state_raw as *mut FileBoxState)).props.selected_files = selected;
                    let _ = fire_unit_event_full(form_id, unit_id, 0, &[]);
                    return Some(0);
                }
                fb_w32::LBN_DBLCLK => {
                    mark_reflected_handled(hwnd, msg);
                    let _ = fire_unit_event_full(form_id, unit_id, 1, &[]);
                    return Some(0);
                }
                _ => return None,
            }
        }
        return None;
    }

    if msg == 0x806F || msg == 0x8076 {
        return Some(0);
    }
    None
}

#[cfg(windows)]
unsafe fn file_box_on_nc_destroy(state_raw: *mut c_void, _hwnd: Handle) {
    if !state_raw.is_null() {
        let st = &mut *(state_raw as *mut FileBoxState);
        st.hwnd = ptr::null_mut();
    }
}

// 5. `ITF_*` Component Callbacks

#[cfg(windows)]
#[allow(clippy::too_many_arguments)]
unsafe extern "system" fn create_file_box(
    all_data: *mut Byte,
    all_data_size: i32,
    dw_style: Dword,
    h_parent_raw: Handle,
    u_id: u32,
    _h_menu_raw: Handle,
    x: i32,
    y: i32,
    cx: i32,
    cy: i32,
    win_form_id: Dword,
    unit_id: Dword,
    _h_design_raw: Handle,
    bl_in_design_mode: Bool,
) -> HUnit {
    let mut props = FileBoxProps::default();
    if !props.load(all_data, all_data_size) {
        return 0;
    }

    let in_design = bl_in_design_mode != 0;
    let mut style = dw_style
        | w32::WS_CHILD
        | w32::WS_CLIPSIBLINGS
        | w32::WS_VSCROLL
        | fb_w32::LBS_NOINTEGRALHEIGHT
        | fb_w32::LBS_SORT
        | fb_w32::LBS_NOTIFY;
    if props.multiple == 1 {
        style |= fb_w32::LBS_EXTENDEDSEL;
    }

    let hwnd = create_window_utf8(
        0,
        "ListBox",
        "",
        style,
        x,
        y,
        cx,
        cy,
        h_parent_raw,
        (u_id as usize) as Handle,
    );
    if hwnd.is_null() {
        return 0;
    }

    let mut state = Box::new(FileBoxState::new(props, win_form_id, unit_id, in_design));
    state.hwnd = hwnd;
    state.rebuild_back_brush();
    state.apply_font();
    let base_h = w32::SendMessageW(hwnd, fb_w32::LB_GETITEMHEIGHT, 0, 0);
    if base_h != fb_w32::LB_ERR {
        w32::SendMessageW(hwnd, fb_w32::LB_SETITEMHEIGHT, 0, base_h + 2);
    }
    state.populate_files();
    apply_control_border(hwnd, state.props.border);

    let hunit = ui_host::register_native_unit(
        hwnd,
        h_parent_raw,
        win_form_id,
        unit_id,
        in_design,
        FILE_BOX_KIND_TAG,
        state,
        Some(file_box_msg_handler),
        None,
        Some(file_box_on_nc_destroy),
    );
    if hunit == 0 {
        w32::DestroyWindow(hwnd);
        return 0;
    }
    hunit
}

#[cfg(windows)]
unsafe extern "system" fn notify_property_changed_file_box(
    h_unit: HUnit,
    index: i32,
    value: *mut UnitPropertyValue,
    tip: *mut *mut c_char,
) -> Bool {
    if !tip.is_null() {
        *tip = ptr::null_mut();
    }
    if value.is_null() {
        return 0;
    }
    let val = &*value;
    ui_host::with_unit_state::<FileBoxState, Bool>(h_unit, FILE_BOX_KIND_TAG, |st| {
        match index {
            0 => st.props.path = cstr_to_string(val.text),
            2 => {
                let nv = if val.bool_val != 0 { 1 } else { 0 };
                if st.props.multiple == nv {
                    return 0;
                }
                st.props.multiple = nv;
                return 1;
            }
            3 => st.props.pattern = cstr_to_string(val.text),
            4 => st.props.include_normal = if val.bool_val != 0 { 1 } else { 0 },
            5 => st.props.include_archive = if val.bool_val != 0 { 1 } else { 0 },
            6 => st.props.include_readonly = if val.bool_val != 0 { 1 } else { 0 },
            7 => st.props.include_system = if val.bool_val != 0 { 1 } else { 0 },
            8 => st.props.include_hidden = if val.bool_val != 0 { 1 } else { 0 },
            9 => st.props.modified_from = val.date_time,
            10 => st.props.modified_until = val.date_time,
            11 => {
                st.props.border = val.int_val.clamp(0, 5);
                apply_control_border(st.hwnd, st.props.border);
                return 0;
            }
            12 => {
                st.props.foreground = val.color;
                w32::InvalidateRect(st.hwnd, ptr::null(), 1);
                return 0;
            }
            13 => {
                st.props.background = val.color;
                st.rebuild_back_brush();
                w32::InvalidateRect(st.hwnd, ptr::null(), 1);
                return 0;
            }
            14 => {
                if !set_blob_from_prop(&mut st.props.font, val) {
                    return 0;
                }
                st.apply_font();
                return 0;
            }
            _ => return 0,
        }
        st.populate_files();
        0
    })
    .unwrap_or(0)
}

#[cfg(windows)]
unsafe extern "system" fn get_property_data_file_box(
    h_unit: HUnit,
    index: i32,
    out: *mut UnitPropertyValue,
) -> Bool {
    if out.is_null() {
        return 0;
    }
    let out_ref = &mut *out;
    ui_host::with_unit_state::<FileBoxState, Bool>(h_unit, FILE_BOX_KIND_TAG, |st| {
        match index {
            0 => out_ref.text = write_cstring_cache(&mut st.path_cache, &st.props.path),
            1 => {
                out_ref.text =
                    write_cstring_cache(&mut st.selected_cache, &st.props.selected_files)
            }
            2 => out_ref.bool_val = if st.props.multiple != 0 { 1 } else { 0 },
            3 => out_ref.text = write_cstring_cache(&mut st.pattern_cache, &st.props.pattern),
            4 => out_ref.bool_val = if st.props.include_normal != 0 { 1 } else { 0 },
            5 => out_ref.bool_val = if st.props.include_archive != 0 { 1 } else { 0 },
            6 => out_ref.bool_val = if st.props.include_readonly != 0 { 1 } else { 0 },
            7 => out_ref.bool_val = if st.props.include_system != 0 { 1 } else { 0 },
            8 => out_ref.bool_val = if st.props.include_hidden != 0 { 1 } else { 0 },
            9 => out_ref.date_time = st.props.modified_from,
            10 => out_ref.date_time = st.props.modified_until,
            11 => out_ref.int_val = st.props.border,
            12 => out_ref.color = st.props.foreground,
            13 => out_ref.color = st.props.background,
            14 => {
                out_ref.data = UnitPropertyBinary {
                    data: if st.props.font.is_empty() {
                        ptr::null_mut()
                    } else {
                        st.props.font.as_mut_ptr()
                    },
                    data_size: st.props.font.len() as i32,
                };
            }
            _ => return 0,
        }
        1
    })
    .unwrap_or(0)
}

#[cfg(windows)]
unsafe extern "system" fn get_all_property_data_file_box(h_unit: HUnit) -> Handle {
    ui_host::with_unit_state::<FileBoxState, Handle>(h_unit, FILE_BOX_KIND_TAG, |st| {
        let mut wr = PropWriter::with_capacity(72 + st.props.pattern.len() + st.props.font.len());
        st.props.save(&mut wr);
        wr.to_hglobal(None)
    })
    .unwrap_or(ptr::null_mut())
}

#[cfg(windows)]
unsafe extern "system" fn lang_cnv_file_box(
    all_data: *mut Byte,
    all_data_size: *mut i32,
    fn_cnv: Option<PfnCnv>,
    param: isize,
) -> Handle {
    if all_data_size.is_null() || fn_cnv.is_none() {
        return ptr::null_mut();
    }
    let mut p = FileBoxProps::default();
    if !p.load(all_data, *all_data_size) {
        return ptr::null_mut();
    }
    apply_lang_cnv_string(&mut p.path, fn_cnv, param);
    apply_lang_cnv_string(&mut p.selected_files, fn_cnv, param);
    apply_lang_cnv_string(&mut p.pattern, fn_cnv, param);
    apply_lang_cnv_font(&mut p.font, fn_cnv, param);
    let mut wr = PropWriter::with_capacity(72 + p.pattern.len() + p.font.len());
    p.save(&mut wr);
    wr.to_hglobal(Some(&mut *all_data_size))
}

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = FileBox,
    |id| {
        #[cfg(windows)]
        {
            match id {
                InterfaceId::CREATE_UNIT => {
                    Some(transmute::<PfnCreateUnit, PfnInterface>(create_file_box))
                }
                InterfaceId::NOTIFY_PROPERTY_CHANGED => {
                    Some(transmute::<PfnNotifyPropertyChanged, PfnInterface>(
                        notify_property_changed_file_box,
                    ))
                }
                InterfaceId::GET_ALL_PROPERTY_DATA => {
                    Some(transmute::<PfnGetAllPropertyData, PfnInterface>(
                        get_all_property_data_file_box,
                    ))
                }
                InterfaceId::GET_PROPERTY_DATA => {
                    Some(transmute::<PfnGetPropertyData, PfnInterface>(
                        get_property_data_file_box,
                    ))
                }
                InterfaceId::LANG_CNV => {
                    Some(transmute::<PfnLangCnv, PfnInterface>(lang_cnv_file_box))
                }
                _ => None,
            }
        }
        #[cfg(not(windows))]
        {
            let _ = id;
            None
        }
    }
}

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(26);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("文件框"),
    eg_name: edk::cstr!("FileBox"),
    explain: core::ptr::null(),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 1130,
    event_count: 2,
    event_begin: EVENTS.as_ptr(),
    property_count: 23,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
