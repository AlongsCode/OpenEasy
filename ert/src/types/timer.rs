//! 数据类型 31「时钟」 (Timer) — Pure-Win32 `SetTimer`/`KillTimer` (`type_id = 31 / 0x00010020`).
//! Also provides `pub(crate)` non-visual component design-time icon painter & window helpers
//! shared across Batch D non-visual units (`Timer`, `UDP2`, `UDP`, `Client`, `Server`, `SerialPort`).

use core::ffi::c_void;
use core::mem::transmute;
use core::ptr;

use edk::abi::*;

#[cfg(windows)]
use crate::runtime::ui_common::{
    create_window_utf8, current_hmodule, ensure_window_class_registered, fire_unit_event_full, w32,
    PropReader, PropWriter, ScopedHBitmap, ScopedHDC,
};
#[cfg(windows)]
use crate::runtime::ui_host;

static PROPERTIES: [UnitProperty; 9] = edk::edk_host_public_props![
    edk::edk_unit_prop!("时钟周期", "elapse", PropertyKind::INT, PropertyState::OS_WINDOWS, "指定时钟事件产生的周期，单位为毫秒。如果设定为0，则无时钟事件产生"),
];

static EVENTS: [EventInfo2; 1] = [
    edk::edk_event2!("周期事件", "每当经过了指定的时钟周期，将产生此事件"),
];

/// Unique `kind_tag` for `[31] 时钟` (`0x4B00_0000 | 31`).
#[cfg(windows)]
pub(crate) const TIMER_KIND_TAG: u32 = 0x4B00_001F;

#[cfg(windows)]
#[allow(dead_code, non_camel_case_types, non_snake_case, clashing_extern_declarations)]
pub(crate) mod nv_w32 {
    use core::ffi::c_void;
    use super::w32;

    pub const WM_TIMER: w32::UINT = 0x0113;
    pub const SRCAND: w32::DWORD = 0x0088_00C6;
    pub const SRCPAINT: w32::DWORD = 0x00EE_0086;
    pub const DSNA_ROP: w32::DWORD = 0x0022_0326; // D & ~S

    #[repr(C)]
    #[derive(Copy, Clone, Default)]
    pub struct BITMAP {
        pub bmType: i32,
        pub bmWidth: i32,
        pub bmHeight: i32,
        pub bmWidthBytes: i32,
        pub bmPlanes: u16,
        pub bmBitsPixel: u16,
        pub bmBits: *mut c_void,
    }

    #[link(name = "user32")]
    extern "system" {
        pub fn SetTimer(
            hwnd: w32::HWND,
            n_id_event: usize,
            u_elapse: w32::UINT,
            lp_timer_func: *const c_void,
        ) -> usize;
        pub fn KillTimer(hwnd: w32::HWND, u_id_event: usize) -> w32::BOOL;
        pub fn LoadImageW(
            hinst: w32::HINSTANCE,
            name: *const u16,
            img_type: w32::UINT,
            cx: i32,
            cy: i32,
            fu_load: w32::UINT,
        ) -> Handle;
    }

    #[link(name = "gdi32")]
    extern "system" {
        pub fn GetObjectW(h: w32::HGDIOBJ, c: i32, pv: *mut c_void) -> i32;
        pub fn GetPixel(hdc: w32::HDC, x: i32, y: i32) -> w32::COLORREF;
        pub fn CreateCompatibleBitmap(hdc: w32::HDC, cx: i32, cy: i32) -> w32::HBITMAP;
    }

    use edk::abi::Handle;
}

#[cfg(windows)]
pub(crate) unsafe fn paint_centered_bmp_resource_ex(
    hdc: w32::HDC,
    client: w32::RECT,
    res_id: u32,
    draw_edge: bool,
) {
    if hdc.is_null() {
        return;
    }
    w32::FillRect(hdc, &client, w32::GetSysColorBrush(w32::COLOR_BTNFACE));
    if draw_edge {
        let mut edge_rc = client;
        w32::DrawEdge(hdc, &mut edge_rc, w32::EDGE_RAISED, w32::BF_RECT);
    }
    if res_id == 0 {
        return;
    }
    let bmp = ScopedHBitmap::new(nv_w32::LoadImageW(
        current_hmodule(),
        (res_id as usize) as *const u16,
        w32::IMAGE_BITMAP,
        0,
        0,
        w32::LR_DEFAULTCOLOR,
    ));
    if !bmp.is_valid() {
        return;
    }
    let mut bm = nv_w32::BITMAP::default();
    if nv_w32::GetObjectW(
        bmp.get(),
        core::mem::size_of::<nv_w32::BITMAP>() as i32,
        (&mut bm as *mut nv_w32::BITMAP) as *mut c_void,
    ) != (core::mem::size_of::<nv_w32::BITMAP>() as i32)
        || bm.bmWidth <= 0
        || bm.bmHeight <= 0
    {
        return;
    }

    let src_dc = ScopedHDC::new(w32::CreateCompatibleDC(hdc));
    if !src_dc.is_valid() {
        return;
    }
    let old_src = w32::SelectObject(src_dc.get(), bmp.get());

    let w = bm.bmWidth;
    let h = bm.bmHeight;
    let dx = client.left + ((client.right - client.left) - w) / 2;
    let dy = client.top + ((client.bottom - client.top) - h) / 2;

    let key = nv_w32::GetPixel(src_dc.get(), 0, 0);
    let mask_bmp = ScopedHBitmap::new(w32::CreateBitmap(w, h, 1, 1, ptr::null()));
    let fg_bmp = ScopedHBitmap::new(nv_w32::CreateCompatibleBitmap(hdc, w, h));
    let mask_dc = ScopedHDC::new(w32::CreateCompatibleDC(hdc));
    let fg_dc = ScopedHDC::new(w32::CreateCompatibleDC(hdc));

    if mask_bmp.is_valid() && fg_bmp.is_valid() && mask_dc.is_valid() && fg_dc.is_valid() {
        let old_mask = w32::SelectObject(mask_dc.get(), mask_bmp.get());
        let old_fg = w32::SelectObject(fg_dc.get(), fg_bmp.get());

        w32::SetBkColor(src_dc.get(), key);
        w32::BitBlt(mask_dc.get(), 0, 0, w, h, src_dc.get(), 0, 0, w32::SRCCOPY);

        w32::BitBlt(fg_dc.get(), 0, 0, w, h, src_dc.get(), 0, 0, w32::SRCCOPY);
        w32::SetTextColor(fg_dc.get(), 0x0000_0000);
        w32::SetBkColor(fg_dc.get(), 0x00FF_FFFF);
        w32::BitBlt(fg_dc.get(), 0, 0, w, h, mask_dc.get(), 0, 0, nv_w32::DSNA_ROP);

        let saved = w32::SaveDC(hdc);
        w32::SetTextColor(hdc, 0x0000_0000);
        w32::SetBkColor(hdc, 0x00FF_FFFF);
        w32::BitBlt(hdc, dx, dy, w, h, mask_dc.get(), 0, 0, nv_w32::SRCAND);
        w32::BitBlt(hdc, dx, dy, w, h, fg_dc.get(), 0, 0, nv_w32::SRCPAINT);
        if saved != 0 {
            w32::RestoreDC(hdc, saved);
        }

        w32::SelectObject(fg_dc.get(), old_fg);
        w32::SelectObject(mask_dc.get(), old_mask);
    } else {
        w32::BitBlt(hdc, dx, dy, w, h, src_dc.get(), 0, 0, w32::SRCCOPY);
    }

    w32::SelectObject(src_dc.get(), old_src);
}

/// Creates a standard non-visual component Win32 HWND (bordered design icon window in design mode;
/// hidden child or `HWND_MESSAGE` message-only window in runtime mode).
#[cfg(windows)]
#[allow(clippy::too_many_arguments)]
pub(crate) unsafe fn create_non_visual_hwnd(
    class_name: &str,
    style: u32,
    x: i32,
    y: i32,
    cx: i32,
    cy: i32,
    parent: Handle,
    u_id: u32,
    in_design_mode: bool,
) -> (Handle, Handle) {
    let cls = if class_name.is_empty() {
        "_EL_NonVisualUnit"
    } else {
        class_name
    };
    ensure_window_class_registered(
        cls,
        w32::CS_DBLCLKS,
        w32::GetStockObject(w32::NULL_BRUSH),
    );
    if in_design_mode {
        let wnd_style = style | w32::WS_CHILD | w32::WS_CLIPSIBLINGS | w32::WS_BORDER;
        let w = if cx > 0 { cx } else { 28 };
        let h = if cy > 0 { cy } else { 28 };
        let hwnd = create_window_utf8(
            0,
            cls,
            "",
            wnd_style,
            x,
            y,
            w,
            h,
            parent,
            (u_id as usize) as Handle,
        );
        return (hwnd, parent);
    }
    if !parent.is_null() && w32::IsWindow(parent) != 0 {
        let wnd_style = (style & !w32::WS_VISIBLE) | w32::WS_CHILD | w32::WS_CLIPSIBLINGS;
        let hwnd = create_window_utf8(
            0,
            cls,
            "",
            wnd_style,
            0,
            0,
            0,
            0,
            parent,
            (u_id as usize) as Handle,
        );
        return (hwnd, parent);
    }
    let hwnd = create_window_utf8(
        0,
        cls,
        "",
        w32::WS_POPUP,
        0,
        0,
        0,
        0,
        w32::HWND_MESSAGE,
        ptr::null_mut(),
    );
    (hwnd, ptr::null_mut())
}

/// Handles design-mode `WM_ERASEBKGND`, `WM_PAINT`, and `WM_PRINTCLIENT` for non-visual units.
#[cfg(windows)]
pub(crate) unsafe fn handle_non_visual_design_msg(
    in_design_mode: bool,
    bmp_id: u32,
    hwnd: Handle,
    msg: u32,
    wparam: usize,
) -> Option<isize> {
    if !in_design_mode {
        return None;
    }
    match msg {
        w32::WM_ERASEBKGND => Some(1),
        w32::WM_PAINT => {
            let mut ps: w32::PAINTSTRUCT = core::mem::zeroed();
            let hdc = w32::BeginPaint(hwnd, &mut ps);
            if !hdc.is_null() {
                let mut rc = w32::RECT::default();
                w32::GetClientRect(hwnd, &mut rc);
                paint_centered_bmp_resource_ex(hdc, rc, bmp_id, true);
            }
            w32::EndPaint(hwnd, &ps);
            Some(0)
        }
        w32::WM_PRINTCLIENT => {
            if wparam != 0 {
                let mut rc = w32::RECT::default();
                w32::GetClientRect(hwnd, &mut rc);
                paint_centered_bmp_resource_ex(wparam as w32::HDC, rc, bmp_id, true);
            }
            Some(0)
        }
        _ => None,
    }
}

// `CPITimer` v1 Wire Layout & Runtime State

#[cfg(windows)]
#[derive(Copy, Clone, Debug, Default, PartialEq, Eq)]
struct TimerProps {
    interval: i32,
}

#[cfg(windows)]
impl TimerProps {
    unsafe fn load(&mut self, data: *const u8, size: i32) -> bool {
        self.interval = 0;
        if data.is_null() || size <= 0 {
            return true;
        }
        let mut rd = PropReader::from_raw(data, size);
        let Some(ver) = rd.read_u32() else {
            return false;
        };
        if ver > 1 {
            return false;
        }
        let Some(iv) = rd.read_i32() else {
            return false;
        };
        if !rd.is_ok() {
            return false;
        }
        self.interval = iv;
        true
    }

    fn save(&self, wr: &mut PropWriter) {
        wr.write_u32(1);
        wr.write_i32(self.interval);
    }
}

#[cfg(windows)]
const K_TIMER_ID: usize = 1000;

#[cfg(windows)]
struct TimerState {
    hwnd: Handle,
    form_id: u32,
    unit_id: u32,
    in_design_mode: bool,
    props: TimerProps,
    running: bool,
}

#[cfg(windows)]
impl TimerState {
    unsafe fn stop_timer(&mut self) {
        if !self.running {
            return;
        }
        if !self.hwnd.is_null() && w32::IsWindow(self.hwnd) != 0 {
            nv_w32::KillTimer(self.hwnd, K_TIMER_ID);
        }
        self.running = false;
    }

    unsafe fn start_timer(&mut self) {
        if self.in_design_mode || self.props.interval <= 0 {
            return;
        }
        if self.hwnd.is_null() || w32::IsWindow(self.hwnd) == 0 {
            return;
        }
        if nv_w32::SetTimer(self.hwnd, K_TIMER_ID, self.props.interval as u32, ptr::null()) != 0 {
            self.running = true;
        }
    }
}

#[cfg(windows)]
unsafe fn timer_msg_handler(
    state_raw: *mut c_void,
    hwnd: Handle,
    msg: u32,
    wparam: usize,
    _lparam: isize,
) -> Option<isize> {
    let st = &mut *(state_raw as *mut TimerState);
    if msg == nv_w32::WM_TIMER && wparam == K_TIMER_ID {
        if !st.in_design_mode && st.form_id != 0 {
            let _ = fire_unit_event_full(st.form_id, st.unit_id, 0, &[]);
        }
        return Some(0);
    }
    if msg == w32::WM_DESTROY {
        st.stop_timer();
    }
    handle_non_visual_design_msg(st.in_design_mode, 1003, hwnd, msg, wparam)
}

#[cfg(windows)]
unsafe fn timer_on_nc_destroy(state_raw: *mut c_void, _hwnd: Handle) {
    let st = &mut *(state_raw as *mut TimerState);
    st.stop_timer();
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
    let mut props = TimerProps::default();
    if !props.load(all_data, all_data_size) {
        return 0;
    }
    let design = in_design_mode != 0;
    let (hwnd, reflect_parent) =
        create_non_visual_hwnd("_EL_Timer", style, x, y, cx, cy, parent_wnd, id, design);
    if hwnd.is_null() {
        return 0;
    }

    let mut state = Box::new(TimerState {
        hwnd,
        form_id: win_form_id,
        unit_id,
        in_design_mode: design,
        props,
        running: false,
    });
    if !design {
        state.start_timer();
    }

    let hunit = ui_host::register_native_unit(
        hwnd,
        reflect_parent,
        win_form_id,
        unit_id,
        design,
        TIMER_KIND_TAG,
        state,
        Some(timer_msg_handler),
        None,
        Some(timer_on_nc_destroy),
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
    tip_text: *mut *mut core::ffi::c_char,
) -> Bool {
    if !tip_text.is_null() {
        *tip_text = ptr::null_mut();
    }
    if property_value.is_null() || property_index != 0 {
        return 0;
    }
    let next = ((*property_value).int_val).max(0);
    let _ = ui_host::with_unit_state::<TimerState, ()>(h_unit, TIMER_KIND_TAG, |st| {
        if st.props.interval != next {
            st.props.interval = next;
            if !st.in_design_mode {
                st.stop_timer();
                st.start_timer();
            }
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
    if property_value.is_null() || property_index != 0 {
        return 0;
    }
    ui_host::with_unit_state::<TimerState, Bool>(h_unit, TIMER_KIND_TAG, |st| {
        (*property_value).int_val = st.props.interval;
        1
    })
    .unwrap_or(0)
}

#[cfg(windows)]
unsafe extern "system" fn get_all_property_data(h_unit: HUnit) -> Handle {
    ui_host::with_unit_state::<TimerState, Handle>(h_unit, TIMER_KIND_TAG, |st| {
        let mut wr = PropWriter::with_capacity(8);
        st.props.save(&mut wr);
        wr.to_hglobal(None)
    })
    .unwrap_or(ptr::null_mut())
}

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = Timer,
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
            let _ = (id, transmute::<usize, usize>, ptr::null::<c_void>());
            None
        }
    }
}

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(31);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("时钟"),
    eg_name: edk::cstr!("Timer"),
    explain: core::ptr::null(),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::FUNCTION_PROVIDER.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 1003,
    event_count: 1,
    event_begin: EVENTS.as_ptr(),
    property_count: 9,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
