//! 数据类型 24「驱动器框」 (DriverBox)
//! `kind_tag = 0x4B00_0018`):

use core::ffi::{c_char, c_void};
use core::mem::transmute;
use core::ptr;

use edk::abi::*;

#[cfg(windows)]
use crate::runtime::ui_common::{
    apply_lang_cnv_font, apply_control_font, create_window_utf8, cstr_to_string,
    fire_unit_event_full, is_reflected_msg, mark_reflected_handled, reflect_msg,
    resolve_back_color, set_blob_from_prop, unreflect_msg, w32, PropReader, PropWriter,
    ScopedHBrush, ScopedHFont,
};
#[cfg(windows)]
use crate::runtime::ui_host;

static PROPERTIES: [UnitProperty; 13] = edk::edk_host_public_props![
    edk::edk_unit_prop!("驱动器", "drive", PropertyKind::TEXT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "指定当前驱动器符，如果不指定，默认为当前驱动器。驱动器符为大写字母 A - Z"),
    edk::edk_unit_prop!("类型", "type", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "指定可用的驱动器类型", "全部驱动器\0可抽取式驱动器\0固定驱动器\0光盘驱动器\0网络驱动器\0内存虚拟驱动器\0"),
    edk::edk_unit_prop!("文本颜色", "TextColor", PropertyKind::COLOR, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("背景颜色", "BackColor", PropertyKind::COLOR_BACK, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("字体", "font", PropertyKind::FONT, PropertyState::OS_WINDOWS, ""),
];

static EVENTS: [EventInfo2; 1] = [
    edk::edk_event2!("驱动器被改变", ""),
];

#[cfg(windows)]
const DRIVER_BOX_KIND_TAG: u32 = 0x4B00_0018;

// 1. Private Win32 ComboBox & Drive Enumeration FFI

#[cfg(windows)]
#[allow(dead_code, non_camel_case_types, non_snake_case)]
mod drv_w32 {
    use super::w32;

    pub const CBS_DROPDOWNLIST: u32 = 0x0003;
    pub const CBS_AUTOHSCROLL: u32 = 0x0040;

    pub const CB_ADDSTRING: u32 = 0x0143;
    pub const CB_GETCOUNT: u32 = 0x0146;
    pub const CB_GETCURSEL: u32 = 0x0147;
    pub const CB_RESETCONTENT: u32 = 0x014B;
    pub const CB_SETCURSEL: u32 = 0x014E;
    pub const CB_GETITEMDATA: u32 = 0x0150;
    pub const CB_SETITEMDATA: u32 = 0x0151;
    pub const CB_ERR: isize = -1;

    pub const CBN_SETFOCUS: u16 = 3;
    pub const CBN_KILLFOCUS: u16 = 4;
    pub const CBN_SELENDOK: u16 = 9;

    pub const DRIVE_REMOVABLE: u32 = 2;
    pub const DRIVE_FIXED: u32 = 3;
    pub const DRIVE_REMOTE: u32 = 4;
    pub const DRIVE_CDROM: u32 = 5;
    pub const DRIVE_RAMDISK: u32 = 6;

    #[link(name = "kernel32")]
    extern "system" {
        pub fn GetCurrentDirectoryW(n_buffer_length: w32::DWORD, lp_buffer: *mut u16)
            -> w32::DWORD;
        pub fn GetLogicalDriveStringsW(
            n_buffer_length: w32::DWORD,
            lp_buffer: *mut u16,
        ) -> w32::DWORD;
        pub fn GetDriveTypeW(lp_root_path_name: *const u16) -> w32::UINT;
        pub fn GetVolumeInformationW(
            lp_root_path_name: *const u16,
            lp_volume_name_buffer: *mut u16,
            n_volume_name_size: w32::DWORD,
            lp_volume_serial_number: *mut w32::DWORD,
            lp_maximum_component_length: *mut w32::DWORD,
            lp_file_system_flags: *mut w32::DWORD,
            lp_file_system_name_buffer: *mut u16,
            n_file_system_name_size: w32::DWORD,
        ) -> w32::BOOL;
    }
}

#[cfg(windows)]
fn current_drive_letter() -> u8 {
    let mut buf = [0u16; 260];
    let n = unsafe { drv_w32::GetCurrentDirectoryW(buf.len() as u32, buf.as_mut_ptr()) };
    if n >= 2 && buf[1] == (b':' as u16) {
        let ch = buf[0];
        if (b'a' as u16..=b'z' as u16).contains(&ch) {
            return (ch - (b'a' as u16) + (b'A' as u16)) as u8;
        }
        if (b'A' as u16..=b'Z' as u16).contains(&ch) {
            return ch as u8;
        }
    }
    b'C'
}

// 2. Exact `CPIDrvBox` v1 Wire Layout

#[cfg(windows)]
#[derive(Clone, Debug, PartialEq, Eq)]
struct DriverBoxProps {
    drive: u8,
    filter: i32,
    foreground: u32,
    background: u32,
    font: Vec<u8>,
}

#[cfg(windows)]
impl Default for DriverBoxProps {
    fn default() -> Self {
        Self {
            drive: 0,
            filter: 0,
            foreground: 0,
            background: 0x00FF_FFFF,
            font: Vec::new(),
        }
    }
}

#[cfg(windows)]
impl DriverBoxProps {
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
        if let Some(v) = rd.read_u8() {
            self.drive = v;
        }
        if let Some(v) = rd.read_i32() {
            self.filter = v;
        }
        if let Some(v) = rd.read_u32() {
            self.foreground = v;
        }
        if let Some(v) = rd.read_u32() {
            self.background = v;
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
        wr.write_u8(self.drive);
        wr.write_i32(self.filter);
        wr.write_u32(self.foreground);
        wr.write_u32(self.background);
        wr.write_blob(&self.font);
    }
}

// 3. `DriverBoxState` & Native Drive Enumeration

#[cfg(windows)]
struct DriverBoxState {
    hwnd: Handle,
    form_id: u32,
    unit_id: u32,
    in_design_mode: bool,
    props: DriverBoxProps,
    font_handle: ScopedHFont,
    back_brush: ScopedHBrush,
    queried_drive: [c_char; 2],
}

#[cfg(windows)]
impl DriverBoxState {
    fn new(props: DriverBoxProps, form_id: u32, unit_id: u32, in_design_mode: bool) -> Self {
        Self {
            hwnd: ptr::null_mut(),
            form_id,
            unit_id,
            in_design_mode,
            props,
            font_handle: ScopedHFont::default(),
            back_brush: ScopedHBrush::default(),
            queried_drive: [0, 0],
        }
    }

    fn rebuild_back_brush(&mut self) {
        let color = resolve_back_color(self.props.background);
        self.back_brush.reset(unsafe { w32::CreateSolidBrush(color) });
    }

    unsafe fn apply_font(&mut self) {
        apply_control_font(self.hwnd, &mut self.font_handle, &self.props.font);
    }

    unsafe fn populate_drives(&mut self) {
        if self.hwnd.is_null() || w32::IsWindow(self.hwnd) == 0 {
            return;
        }
        w32::SendMessageW(self.hwnd, drv_w32::CB_RESETCONTENT, 0, 0);

        let mut roots = [0u16; 512];
        let len =
            drv_w32::GetLogicalDriveStringsW((roots.len() - 1) as u32, roots.as_mut_ptr()) as usize;
        let target = if self.props.drive != 0 {
            self.props.drive
        } else {
            current_drive_letter()
        };
        let mut selected: isize = drv_w32::CB_ERR;

        if len > 0 && len < roots.len() {
            const FILTERS: [u32; 6] = [
                0,
                drv_w32::DRIVE_REMOVABLE,
                drv_w32::DRIVE_FIXED,
                drv_w32::DRIVE_CDROM,
                drv_w32::DRIVE_REMOTE,
                drv_w32::DRIVE_RAMDISK,
            ];
            let mut pos = 0usize;
            while pos < len && roots[pos] != 0 {
                let start = pos;
                while pos < len && roots[pos] != 0 {
                    pos += 1;
                }
                let root_slice = &roots[start..=pos]; // includes trailing NUL
                pos += 1;

                let mut wc = root_slice[0];
                if (b'a' as u16..=b'z' as u16).contains(&wc) {
                    wc = wc - (b'a' as u16) + (b'A' as u16);
                }
                let letter = (wc & 0x7F) as u8;
                let path = [wc, b':' as u16, b'\\' as u16, 0u16];
                let kind = drv_w32::GetDriveTypeW(path.as_ptr());
                if self.props.filter != 0 {
                    if self.props.filter < 0
                        || self.props.filter >= 6
                        || kind != FILTERS[self.props.filter as usize]
                    {
                        continue;
                    }
                }

                let mut label = String::with_capacity(32);
                label.push(letter as char);
                label.push(':');
                match kind {
                    drv_w32::DRIVE_FIXED => {
                        label.push_str(" （硬盘）");
                        let mut volume = [0u16; 256];
                        if drv_w32::GetVolumeInformationW(
                            root_slice.as_ptr(),
                            volume.as_mut_ptr(),
                            volume.len() as u32,
                            ptr::null_mut(),
                            ptr::null_mut(),
                            ptr::null_mut(),
                            ptr::null_mut(),
                            0,
                        ) != 0
                            && volume[0] != 0
                        {
                            label.push(' ');
                            label.push_str(&edk::ui::from_wide(&volume));
                        }
                    }
                    drv_w32::DRIVE_REMOTE => label.push_str(" （网络驱动器）"),
                    drv_w32::DRIVE_CDROM => label.push_str(" （光驱）"),
                    drv_w32::DRIVE_RAMDISK => label.push_str(" （内存虚拟驱动器）"),
                    _ => {}
                }

                let wlabel = edk::ui::to_wide_nul(&label);
                let item = w32::SendMessageW(
                    self.hwnd,
                    drv_w32::CB_ADDSTRING,
                    0,
                    wlabel.as_ptr() as isize,
                );
                if item < 0 {
                    continue;
                }
                w32::SendMessageW(
                    self.hwnd,
                    drv_w32::CB_SETITEMDATA,
                    item as usize,
                    letter as isize,
                );
                if letter == target {
                    selected = item;
                }
            }
        }

        w32::SendMessageW(self.hwnd, drv_w32::CB_SETCURSEL, selected as usize, 0);
        if !self.in_design_mode {
            self.props.drive = if selected == drv_w32::CB_ERR {
                0
            } else {
                target
            };
        }
    }
}

// 4. Subclass Message Handler (Reflected `WM_CTLCOLOR*` + `WM_COMMAND`)

#[cfg(windows)]
unsafe fn driver_box_msg_handler(
    state_raw: *mut c_void,
    hwnd: Handle,
    msg: u32,
    wparam: usize,
    lparam: isize,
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
            let st = &*(state_raw as *const DriverBoxState);
            if !st.back_brush.is_valid() {
                return None;
            }
            w32::SetTextColor(hdc, st.props.foreground & 0x00FF_FFFF);
            w32::SetBkColor(hdc, resolve_back_color(st.props.background));
            return Some(st.back_brush.get() as isize);
        }
        if msg == reflect_msg(w32::WM_COMMAND) {
            let notify_code = ((wparam >> 16) & 0xFFFF) as u16;
            let (in_design, form_id, unit_id) = {
                let st = &*(state_raw as *const DriverBoxState);
                (st.in_design_mode, st.form_id, st.unit_id)
            };
            if in_design {
                return None;
            }
            match notify_code {
                drv_w32::CBN_SELENDOK => {
                    mark_reflected_handled(hwnd, msg);
                    let item = w32::SendMessageW(hwnd, drv_w32::CB_GETCURSEL, 0, 0);
                    let new_drive = if item == drv_w32::CB_ERR {
                        0u8
                    } else {
                        w32::SendMessageW(hwnd, drv_w32::CB_GETITEMDATA, item as usize, 0) as u8
                    };
                    (*(state_raw as *mut DriverBoxState)).props.drive = new_drive;
                    let _ = fire_unit_event_full(form_id, unit_id, 0, &[]);
                    return Some(0);
                }
                drv_w32::CBN_KILLFOCUS => {
                    mark_reflected_handled(hwnd, msg);
                    let _ = fire_unit_event_full(form_id, unit_id, -8, &[]);
                    return Some(0);
                }
                drv_w32::CBN_SETFOCUS => {
                    mark_reflected_handled(hwnd, msg);
                    let _ = fire_unit_event_full(form_id, unit_id, -7, &[]);
                    return Some(0);
                }
                _ => return None,
            }
        }
        return None;
    }

    match msg {
        w32::WM_SETFOCUS | w32::WM_KILLFOCUS => {
            Some(w32::DefSubclassProc(hwnd, msg, wparam, lparam))
        }
        0x806F | 0x8076 => Some(0),
        _ => None,
    }
}

#[cfg(windows)]
unsafe fn driver_box_on_nc_destroy(state_raw: *mut c_void, _hwnd: Handle) {
    if !state_raw.is_null() {
        let st = &mut *(state_raw as *mut DriverBoxState);
        st.hwnd = ptr::null_mut();
    }
}

// 5. `ITF_*` Component Callbacks

#[cfg(windows)]
#[allow(clippy::too_many_arguments)]
unsafe extern "system" fn create_driver_box(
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
    let mut props = DriverBoxProps::default();
    if !props.load(all_data, all_data_size) {
        return 0;
    }

    let in_design = bl_in_design_mode != 0;
    let style = dw_style
        | w32::WS_CHILD
        | w32::WS_CLIPSIBLINGS
        | w32::WS_VSCROLL
        | drv_w32::CBS_AUTOHSCROLL
        | drv_w32::CBS_DROPDOWNLIST;

    let hwnd = create_window_utf8(
        0,
        "ComboBox",
        "",
        style,
        x,
        y,
        cx,
        cy.max(80),
        h_parent_raw,
        (u_id as usize) as Handle,
    );
    if hwnd.is_null() {
        return 0;
    }

    let mut state = Box::new(DriverBoxState::new(props, win_form_id, unit_id, in_design));
    state.hwnd = hwnd;
    state.rebuild_back_brush();
    state.apply_font();
    state.populate_drives();

    let hunit = ui_host::register_native_unit(
        hwnd,
        h_parent_raw,
        win_form_id,
        unit_id,
        in_design,
        DRIVER_BOX_KIND_TAG,
        state,
        Some(driver_box_msg_handler),
        None,
        Some(driver_box_on_nc_destroy),
    );
    if hunit == 0 {
        w32::DestroyWindow(hwnd);
        return 0;
    }
    hunit
}

#[cfg(windows)]
unsafe extern "system" fn notify_property_changed_driver_box(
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
    ui_host::with_unit_state::<DriverBoxState, Bool>(h_unit, DRIVER_BOX_KIND_TAG, |st| {
        match index {
            0 => {
                let s = cstr_to_string(val.text);
                st.props.drive = s
                    .bytes()
                    .next()
                    .map(|b| b.to_ascii_uppercase())
                    .unwrap_or(0);
                let target = if st.props.drive != 0 {
                    st.props.drive
                } else {
                    current_drive_letter()
                };
                let cnt = w32::SendMessageW(st.hwnd, drv_w32::CB_GETCOUNT, 0, 0);
                let mut selected: isize = drv_w32::CB_ERR;
                for i in 0..cnt {
                    let data =
                        w32::SendMessageW(st.hwnd, drv_w32::CB_GETITEMDATA, i as usize, 0) as u8;
                    if data == target {
                        selected = i;
                        break;
                    }
                }
                w32::SendMessageW(st.hwnd, drv_w32::CB_SETCURSEL, selected as usize, 0);
                if !st.in_design_mode {
                    st.props.drive = if selected == drv_w32::CB_ERR {
                        0
                    } else {
                        target
                    };
                }
            }
            1 => {
                st.props.filter = val.int_val.clamp(0, 5);
                st.populate_drives();
            }
            2 => {
                st.props.foreground = val.color;
                w32::InvalidateRect(st.hwnd, ptr::null(), 1);
            }
            3 => {
                st.props.background = val.color;
                st.rebuild_back_brush();
                w32::InvalidateRect(st.hwnd, ptr::null(), 1);
            }
            4 => {
                if !set_blob_from_prop(&mut st.props.font, val) {
                    return 0;
                }
                st.apply_font();
            }
            _ => return 0,
        }
        0
    })
    .unwrap_or(0)
}

#[cfg(windows)]
unsafe extern "system" fn get_property_data_driver_box(
    h_unit: HUnit,
    index: i32,
    out: *mut UnitPropertyValue,
) -> Bool {
    if out.is_null() {
        return 0;
    }
    let out_ref = &mut *out;
    ui_host::with_unit_state::<DriverBoxState, Bool>(h_unit, DRIVER_BOX_KIND_TAG, |st| {
        match index {
            0 => {
                let letter = if st.props.drive != 0 {
                    st.props.drive
                } else {
                    current_drive_letter()
                };
                st.queried_drive[0] = letter as c_char;
                st.queried_drive[1] = 0;
                out_ref.text = st.queried_drive.as_mut_ptr();
            }
            1 => out_ref.int_val = st.props.filter,
            2 => out_ref.color = st.props.foreground,
            3 => out_ref.color = st.props.background,
            4 => {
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
unsafe extern "system" fn get_all_property_data_driver_box(h_unit: HUnit) -> Handle {
    ui_host::with_unit_state::<DriverBoxState, Handle>(h_unit, DRIVER_BOX_KIND_TAG, |st| {
        let mut wr = PropWriter::with_capacity(32 + st.props.font.len());
        st.props.save(&mut wr);
        wr.to_hglobal(None)
    })
    .unwrap_or(ptr::null_mut())
}

#[cfg(windows)]
unsafe extern "system" fn lang_cnv_driver_box(
    all_data: *mut Byte,
    all_data_size: *mut i32,
    fn_cnv: Option<PfnCnv>,
    param: isize,
) -> Handle {
    if all_data_size.is_null() || fn_cnv.is_none() {
        return ptr::null_mut();
    }
    let mut p = DriverBoxProps::default();
    if !p.load(all_data, *all_data_size) {
        return ptr::null_mut();
    }
    apply_lang_cnv_font(&mut p.font, fn_cnv, param);
    let mut wr = PropWriter::with_capacity(32 + p.font.len());
    p.save(&mut wr);
    wr.to_hglobal(Some(&mut *all_data_size))
}

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = DriverBox,
    |id| {
        #[cfg(windows)]
        {
            match id {
                InterfaceId::CREATE_UNIT => {
                    Some(transmute::<PfnCreateUnit, PfnInterface>(create_driver_box))
                }
                InterfaceId::NOTIFY_PROPERTY_CHANGED => {
                    Some(transmute::<PfnNotifyPropertyChanged, PfnInterface>(
                        notify_property_changed_driver_box,
                    ))
                }
                InterfaceId::GET_ALL_PROPERTY_DATA => {
                    Some(transmute::<PfnGetAllPropertyData, PfnInterface>(
                        get_all_property_data_driver_box,
                    ))
                }
                InterfaceId::GET_PROPERTY_DATA => {
                    Some(transmute::<PfnGetPropertyData, PfnInterface>(
                        get_property_data_driver_box,
                    ))
                }
                InterfaceId::LANG_CNV => {
                    Some(transmute::<PfnLangCnv, PfnInterface>(lang_cnv_driver_box))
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

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(24);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("驱动器框"),
    eg_name: edk::cstr!("DriverBox"),
    explain: core::ptr::null(),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 1005,
    event_count: 1,
    event_begin: EVENTS.as_ptr(),
    property_count: 13,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
