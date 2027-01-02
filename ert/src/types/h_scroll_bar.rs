//! 数据类型 16「横向滚动条」 (HScrollBar)
//! implementation reused by `VScrollBar` (`[17] 纵向滚动条`).
//! Reflected `WM_HSCROLL`/`WM_VSCROLL` -> `Event[0] 位置被改变`, exact `CPIHScrollBar v1` wire parity.

use core::ffi::{c_char, c_void};
use core::ptr;

use edk::abi::*;

use crate::runtime::ui_common::{self, PropReader, PropWriter};
use crate::runtime::ui_host;

#[cfg(windows)]
use crate::runtime::ui_common::w32;

const KIND_TAG_H_SCROLL_BAR: u32 = 0x4B00_0010;

#[cfg(windows)]
const SBS_HORZ: u32 = 0x0000;
#[cfg(windows)]
pub(crate) const SBS_VERT: u32 = 0x0001;
#[cfg(windows)]
const SB_CTL: i32 = 2;

#[cfg(windows)]
const SB_LINE_PREV: u16 = 0; // SB_LINELEFT / SB_LINEUP
#[cfg(windows)]
const SB_LINE_NEXT: u16 = 1; // SB_LINERIGHT / SB_LINEDOWN
#[cfg(windows)]
const SB_PAGE_PREV: u16 = 2; // SB_PAGELEFT / SB_PAGEUP
#[cfg(windows)]
const SB_PAGE_NEXT: u16 = 3; // SB_PAGERIGHT / SB_PAGEDOWN
#[cfg(windows)]
const SB_THUMBPOSITION: u16 = 4;
#[cfg(windows)]
const SB_THUMBTRACK: u16 = 5;
#[cfg(windows)]
const SB_EDGE_START: u16 = 6; // SB_LEFT / SB_TOP
#[cfg(windows)]
const SB_EDGE_END: u16 = 7; // SB_RIGHT / SB_BOTTOM
#[cfg(windows)]
const SB_ENDSCROLL: u16 = 8;

#[cfg(windows)]
#[allow(clashing_extern_declarations)]
#[link(name = "user32")]
extern "system" {
    fn SetScrollRange(hwnd: Handle, n_bar: i32, min_pos: i32, max_pos: i32, redraw: i32) -> i32;
    fn GetScrollRange(hwnd: Handle, n_bar: i32, lp_min: *mut i32, lp_max: *mut i32) -> i32;
    fn SetScrollPos(hwnd: Handle, n_bar: i32, pos: i32, redraw: i32) -> i32;
}

static PROPERTIES: [UnitProperty; 14] = edk::edk_host_public_props![
    edk::edk_unit_prop!("最小位置", "MinPos", PropertyKind::INT, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("最大位置", "MaxPos", PropertyKind::INT, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("页改变值", "PageChange", PropertyKind::INT, PropertyState::OS_WINDOWS, "本属性指定当用户在滚动条的空隙处单击后滚动条位置的增减数值"),
    edk::edk_unit_prop!("行改变值", "LineChange", PropertyKind::INT, PropertyState::OS_WINDOWS, "本属性指定当用户按下滚动条的左右箭头按钮后滚动条位置的增减数值"),
    edk::edk_unit_prop!("位置", "pos", PropertyKind::INT, PropertyState::OS_WINDOWS, "本属性设定滚动条的现行位置"),
    edk::edk_unit_prop!("允许拖动跟踪", "AllowTrack", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "本属性设定当用户拖动滚动条的位置盒的过程中是否产生位置改变事件"),
];

static EVENTS: [EventInfo2; 1] = [
    edk::edk_event2!("位置被改变", ""),
];

/// Exact `CPIHScrollBar` / `CPIVScrollBar` v1 wire layout (`krnl2.cpp:4559-4613`).
#[derive(Clone, Debug, PartialEq, Eq)]
pub(crate) struct ScrollBarProps {
    pub minimum: i32,
    pub maximum: i32,
    pub page_step: i32,
    pub line_step: i32,
    pub position: i32,
    pub track_thumb: i32,
}

impl Default for ScrollBarProps {
    fn default() -> Self {
        Self {
            minimum: 1,
            maximum: 100,
            page_step: 10,
            line_step: 1,
            position: 1,
            track_thumb: 1,
        }
    }
}

impl ScrollBarProps {
    pub(crate) fn reset(&mut self) {
        *self = Self::default();
    }

    pub(crate) unsafe fn load_raw(&mut self, data: *const u8, size: i32) -> bool {
        self.reset();
        if data.is_null() || size <= 0 {
            return true;
        }
        let mut rd = PropReader::from_raw(data, size);
        let Some(version) = rd.read_u32() else {
            self.reset();
            return false;
        };
        if version > 1 {
            self.reset();
            return false;
        }
        if let Some(v) = rd.read_i32() {
            self.minimum = v;
        }
        if let Some(v) = rd.read_i32() {
            self.maximum = v;
        }
        if let Some(v) = rd.read_i32() {
            self.page_step = v;
        }
        if let Some(v) = rd.read_i32() {
            self.line_step = v;
        }
        if let Some(v) = rd.read_i32() {
            self.position = v;
        }
        if let Some(v) = rd.read_i32() {
            self.track_thumb = v;
        }
        if !rd.is_ok() {
            self.reset();
            return false;
        }
        true
    }

    pub(crate) fn save(&self, wr: &mut PropWriter) {
        wr.write_u32(1);
        wr.write_i32(self.minimum);
        wr.write_i32(self.maximum);
        wr.write_i32(self.page_step);
        wr.write_i32(self.line_step);
        wr.write_i32(self.position);
        wr.write_i32(self.track_thumb);
    }
}

#[cfg(windows)]
pub(crate) struct ScrollBarState {
    pub hwnd: Handle,
    pub form_id: u32,
    pub unit_id: u32,
    pub in_design_mode: bool,
    pub is_vertical: bool,
    pub props: ScrollBarProps,
}

#[cfg(windows)]
impl ScrollBarState {
    fn clamped_range(&self) -> (i32, i32) {
        let a = self.props.minimum.clamp(0, 0x7FFF);
        let b = self.props.maximum.clamp(0, 0x7FFF);
        (a.min(b), a.max(b))
    }

    fn sync_range(&self) {
        if self.hwnd.is_null() || unsafe { w32::IsWindow(self.hwnd) } == 0 {
            return;
        }
        let (lo, hi) = self.clamped_range();
        unsafe {
            SetScrollRange(self.hwnd, SB_CTL, lo, hi, 1);
        }
    }

    fn sync_pos(&mut self, preserve_disabled: bool) {
        let (lo, hi) = self.clamped_range();
        self.props.position = self.props.position.clamp(lo, hi);
        if self.hwnd.is_null() || unsafe { w32::IsWindow(self.hwnd) } == 0 {
            return;
        }
        let was_enabled = if preserve_disabled {
            unsafe { w32::IsWindowEnabled(self.hwnd) != 0 }
        } else {
            true
        };
        unsafe {
            SetScrollPos(self.hwnd, SB_CTL, self.props.position, 1);
            if preserve_disabled && !was_enabled {
                w32::EnableWindow(self.hwnd, 0);
            }
        }
    }
}

#[cfg(windows)]
unsafe fn scroll_bar_msg_handler(
    state_ptr: *mut c_void,
    hwnd: Handle,
    msg: u32,
    wparam: usize,
    _lparam: isize,
) -> Option<isize> {
    if state_ptr.is_null() || !ui_common::is_reflected_msg(msg) {
        return None;
    }
    let orig = ui_common::unreflect_msg(msg);
    let st_raw = state_ptr as *mut ScrollBarState;
    let (is_vertical, in_design, form_id, unit_id, cur_pos, line_step, page_step, track_thumb) = {
        let s = &*st_raw;
        (
            s.is_vertical,
            s.in_design_mode,
            s.form_id,
            s.unit_id,
            s.props.position,
            s.props.line_step,
            s.props.page_step,
            s.props.track_thumb,
        )
    };
    let expected = if is_vertical {
        w32::WM_VSCROLL
    } else {
        w32::WM_HSCROLL
    };
    if orig != expected {
        return None;
    }

    let scroll_code = edk::ui::win32::loword(wparam);
    let thumb_pos = edk::ui::win32::hiword(wparam);
    if scroll_code == SB_ENDSCROLL || (scroll_code == SB_THUMBTRACK && track_thumb == 0) {
        return Some(0);
    }

    let mut lo = 0i32;
    let mut hi = 0i32;
    GetScrollRange(hwnd, SB_CTL, &mut lo, &mut hi);
    let mut next = cur_pos as i64;
    match scroll_code {
        SB_LINE_PREV => next -= line_step as i64,
        SB_LINE_NEXT => next += line_step as i64,
        SB_PAGE_PREV => next -= page_step as i64,
        SB_PAGE_NEXT => next += page_step as i64,
        SB_THUMBTRACK | SB_THUMBPOSITION => next = thumb_pos as i64,
        SB_EDGE_START => next = lo as i64,
        SB_EDGE_END => next = hi as i64,
        _ => {}
    }
    let clamped = next.clamp(lo as i64, hi as i64) as i32;
    if clamped == cur_pos {
        return Some(0);
    }
    (*st_raw).props.position = clamped;
    SetScrollPos(hwnd, SB_CTL, clamped, 1);
    if !in_design {
        let _ = ui_common::fire_unit_event_full(form_id, unit_id, 0, &[]);
    }
    Some(0)
}

#[cfg(windows)]
#[allow(clippy::too_many_arguments)]
pub(crate) unsafe fn create_scroll_bar_unit(
    kind_tag: u32,
    is_vertical: bool,
    all_data: *mut Byte,
    all_data_size: i32,
    dw_style: Dword,
    parent_wnd: Handle,
    id: u32,
    x: i32,
    y: i32,
    cx: i32,
    cy: i32,
    win_form_id: Dword,
    unit_id: Dword,
    in_design_mode: Bool,
) -> HUnit {
    let mut props = ScrollBarProps::default();
    if !props.load_raw(all_data, all_data_size) {
        return 0;
    }

    let orient_style = if is_vertical { SBS_VERT } else { SBS_HORZ };
    let style = dw_style | w32::WS_CHILD | w32::WS_CLIPSIBLINGS | orient_style;
    let hwnd = ui_common::create_window_utf8(
        0,
        "ScrollBar",
        "",
        style,
        x,
        y,
        cx,
        cy,
        parent_wnd,
        id as usize as Handle,
    );
    if hwnd.is_null() {
        return 0;
    }

    let mut state = Box::new(ScrollBarState {
        hwnd,
        form_id: win_form_id,
        unit_id,
        in_design_mode: in_design_mode != 0,
        is_vertical,
        props,
    });
    state.sync_range();
    state.sync_pos(false);

    ui_host::register_native_unit(
        hwnd,
        parent_wnd,
        win_form_id,
        unit_id,
        in_design_mode != 0,
        kind_tag,
        state,
        Some(scroll_bar_msg_handler),
        None,
        None,
    )
}

#[cfg(windows)]
pub(crate) unsafe fn notify_scroll_bar_property_changed(
    kind_tag: u32,
    hunit: HUnit,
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
    let state_ptr = ui_host::find_unit_state_ptr(hunit, kind_tag) as *mut ScrollBarState;
    if state_ptr.is_null() {
        return 0;
    }
    let st = &mut *state_ptr;
    let val = &*value;

    match index {
        0 => {
            st.props.minimum = val.int_val.clamp(0, 0x7FFF);
            st.sync_range();
            st.sync_pos(true);
        }
        1 => {
            st.props.maximum = val.int_val.clamp(0, 0x7FFF);
            st.sync_range();
            st.sync_pos(true);
        }
        2 => {
            st.props.page_step = val.int_val.clamp(1, 0x7FFF);
        }
        3 => {
            st.props.line_step = val.int_val.clamp(1, 0x7FFF);
        }
        4 => {
            let (lo, hi) = st.clamped_range();
            st.props.position = val.int_val.clamp(lo, hi);
            st.sync_pos(true);
        }
        5 => {
            st.props.track_thumb = if val.bool_val != 0 { 1 } else { 0 };
        }
        _ => {}
    }
    0
}

#[cfg(windows)]
pub(crate) unsafe fn get_scroll_bar_property_data(
    kind_tag: u32,
    hunit: HUnit,
    index: i32,
    value: *mut UnitPropertyValue,
) -> Bool {
    if value.is_null() {
        return 0;
    }
    let state_ptr = ui_host::find_unit_state_ptr(hunit, kind_tag) as *const ScrollBarState;
    if state_ptr.is_null() {
        return 0;
    }
    let p = &(*state_ptr).props;
    let out = &mut *value;

    match index {
        0 => out.int_val = p.minimum,
        1 => out.int_val = p.maximum,
        2 => out.int_val = p.page_step,
        3 => out.int_val = p.line_step,
        4 => out.int_val = p.position,
        5 => out.bool_val = p.track_thumb,
        _ => return 0,
    }
    1
}

#[cfg(windows)]
pub(crate) unsafe fn get_scroll_bar_all_property_data(kind_tag: u32, hunit: HUnit) -> Handle {
    let state_ptr = ui_host::find_unit_state_ptr(hunit, kind_tag) as *const ScrollBarState;
    if state_ptr.is_null() {
        return ptr::null_mut();
    }
    let mut wr = PropWriter::new();
    (*state_ptr).props.save(&mut wr);
    wr.to_hglobal(None)
}

#[cfg(windows)]
#[allow(clippy::too_many_arguments)]
unsafe extern "system" fn create_unit(
    all_data: *mut Byte,
    all_data_size: i32,
    dw_style: Dword,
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
    create_scroll_bar_unit(
        KIND_TAG_H_SCROLL_BAR,
        false,
        all_data,
        all_data_size,
        dw_style,
        parent_wnd,
        id,
        x,
        y,
        cx,
        cy,
        win_form_id,
        unit_id,
        in_design_mode,
    )
}

#[cfg(windows)]
unsafe extern "system" fn notify_property_changed(
    hunit: HUnit,
    index: i32,
    value: *mut UnitPropertyValue,
    tip: *mut *mut c_char,
) -> Bool {
    notify_scroll_bar_property_changed(KIND_TAG_H_SCROLL_BAR, hunit, index, value, tip)
}

#[cfg(windows)]
unsafe extern "system" fn get_property_data(
    hunit: HUnit,
    index: i32,
    value: *mut UnitPropertyValue,
) -> Bool {
    get_scroll_bar_property_data(KIND_TAG_H_SCROLL_BAR, hunit, index, value)
}

#[cfg(windows)]
unsafe extern "system" fn get_all_property_data(hunit: HUnit) -> Handle {
    get_scroll_bar_all_property_data(KIND_TAG_H_SCROLL_BAR, hunit)
}

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = HScrollBar,
    |id| {
        #[cfg(windows)]
        {
            match id {
                InterfaceId::CREATE_UNIT => Some(core::mem::transmute::<PfnCreateUnit, PfnInterface>(create_unit)),
                InterfaceId::NOTIFY_PROPERTY_CHANGED => Some(core::mem::transmute::<PfnNotifyPropertyChanged, PfnInterface>(notify_property_changed)),
                InterfaceId::GET_PROPERTY_DATA => Some(core::mem::transmute::<PfnGetPropertyData, PfnInterface>(get_property_data)),
                InterfaceId::GET_ALL_PROPERTY_DATA => Some(core::mem::transmute::<PfnGetAllPropertyData, PfnInterface>(get_all_property_data)),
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

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(16);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("横向滚动条"),
    eg_name: edk::cstr!("HScrollBar"),
    explain: core::ptr::null(),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::DEFAULT_NO_TAB_STOP.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 270,
    event_count: 1,
    event_begin: EVENTS.as_ptr(),
    property_count: 14,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};

#[cfg(all(test, windows))]
mod tests {
    use super::*;
    use std::sync::atomic::{AtomicI32, Ordering};

    #[link(name = "user32")]
    extern "system" {
        fn GetScrollPos(hwnd: Handle, n_bar: i32) -> i32;
    }

    static POS_CHANGED_COUNT: AtomicI32 = AtomicI32::new(0);

    unsafe extern "system" fn mock_sb_notify(
        msg: NotifySys,
        p1: NotifyParam,
        _p2: NotifyParam,
    ) -> NotifyRet {
        if msg == NotifySys::NRS_EVENT_NOTIFY && p1 != 0 {
            let ev = &*(p1 as *const EventNotify);
            if ev.event_index == 0 {
                POS_CHANGED_COUNT.fetch_add(1, Ordering::SeqCst);
            }
            return 1;
        }
        0
    }

    unsafe fn set_int_prop(kind_tag: u32, hunit: HUnit, index: i32, val: i32) {
        let mut v = UnitPropertyValue::zeroed();
        v.int_val = val;
        notify_scroll_bar_property_changed(kind_tag, hunit, index, &mut v, ptr::null_mut());
    }

    unsafe fn get_int_prop(kind_tag: u32, hunit: HUnit, index: i32) -> i32 {
        let mut v = UnitPropertyValue::zeroed();
        assert_eq!(get_scroll_bar_property_data(kind_tag, hunit, index, &mut v), 1);
        v.int_val
    }

    #[test]
    fn scroll_bar_position_clamps_to_range_and_reclamps_on_range_shrink() {
        const FORM_ID: u32 = 0x5200_0091;
        const KIND_V: u32 = 0x4B00_0011;

        struct Cleanup {
            parent_hwnd: Handle,
            prev_notify: Option<PfnNotifySys>,
        }
        impl Drop for Cleanup {
            fn drop(&mut self) {
                if !self.parent_hwnd.is_null() && unsafe { w32::IsWindow(self.parent_hwnd) != 0 } {
                    unsafe { w32::DestroyWindow(self.parent_hwnd) };
                }
                edk::host::set_notify_sys(self.prev_notify);
            }
        }

        let _lock = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
        let prev_notify = edk::host::get_notify_sys();
        edk::host::set_notify_sys(Some(mock_sb_notify));
        POS_CHANGED_COUNT.store(0, Ordering::SeqCst);

        let parent_hunit = unsafe {
            let get_if = crate::types::window::TYPE_INFO.get_interface.unwrap();
            let raw = get_if(InterfaceId::CREATE_UNIT).unwrap();
            let create_fn: PfnCreateUnit = core::mem::transmute(raw);
            create_fn(
                ptr::null_mut(),
                0,
                0,
                ptr::null_mut(),
                0,
                ptr::null_mut(),
                10,
                10,
                260,
                180,
                FORM_ID,
                0x0600_0001,
                ptr::null_mut(),
                0,
            )
        };
        assert_ne!(parent_hunit, 0);
        let parent_hwnd = ui_host::get_hwnd_of_cwnd_object(parent_hunit);
        assert!(!parent_hwnd.is_null());
        let _cleanup = Cleanup {
            parent_hwnd,
            prev_notify,
        };

        for &(kind_tag, is_vertical, unit_id, ctrl_id) in &[
            (KIND_TAG_H_SCROLL_BAR, false, 0x1601_0001u32, 101u32),
            (KIND_V, true, 0x1601_0002u32, 102u32),
        ] {
            POS_CHANGED_COUNT.store(0, Ordering::SeqCst);

            // Create with raw props whose initial position (250) exceeds maximum (100).
            let mut wr = PropWriter::new();
            ScrollBarProps {
                minimum: 10,
                maximum: 100,
                page_step: 10,
                line_step: 2,
                position: 250,
                track_thumb: 1,
            }
            .save(&mut wr);
            let mut raw_props = wr.bytes().to_vec();

            let hunit = unsafe {
                create_scroll_bar_unit(
                    kind_tag,
                    is_vertical,
                    raw_props.as_mut_ptr(),
                    raw_props.len() as i32,
                    w32::WS_VISIBLE,
                    parent_hwnd,
                    ctrl_id,
                    10,
                    10,
                    if is_vertical { 20 } else { 180 },
                    if is_vertical { 120 } else { 20 },
                    FORM_ID,
                    unit_id,
                    0,
                )
            };
            assert_ne!(hunit, 0);
            let hwnd = ui_host::get_hwnd_of_cwnd_object(hunit);
            assert!(!hwnd.is_null());

            unsafe {
                // Initial out-of-range position clamped to [10, 100] -> 100.
                assert_eq!(get_int_prop(kind_tag, hunit, 4), 100);
                assert_eq!(GetScrollPos(hwnd, SB_CTL), 100);

                // Writing position above max clamps to max.
                set_int_prop(kind_tag, hunit, 4, 150);
                assert_eq!(get_int_prop(kind_tag, hunit, 4), 100);
                assert_eq!(GetScrollPos(hwnd, SB_CTL), 100);

                // Writing position below min (including negative) clamps to min.
                set_int_prop(kind_tag, hunit, 4, -50);
                assert_eq!(get_int_prop(kind_tag, hunit, 4), 10);
                assert_eq!(GetScrollPos(hwnd, SB_CTL), 10);

                set_int_prop(kind_tag, hunit, 4, 5);
                assert_eq!(get_int_prop(kind_tag, hunit, 4), 10);
                assert_eq!(GetScrollPos(hwnd, SB_CTL), 10);

                // Shrinking maximum re-clamps position and updates Win32 thumb.
                set_int_prop(kind_tag, hunit, 4, 80);
                assert_eq!(get_int_prop(kind_tag, hunit, 4), 80);
                assert_eq!(GetScrollPos(hwnd, SB_CTL), 80);
                set_int_prop(kind_tag, hunit, 1, 50);
                assert_eq!(get_int_prop(kind_tag, hunit, 4), 50);
                assert_eq!(GetScrollPos(hwnd, SB_CTL), 50);

                // Raising minimum re-clamps position and updates Win32 thumb.
                set_int_prop(kind_tag, hunit, 4, 20);
                assert_eq!(get_int_prop(kind_tag, hunit, 4), 20);
                assert_eq!(GetScrollPos(hwnd, SB_CTL), 20);
                set_int_prop(kind_tag, hunit, 0, 35);
                assert_eq!(get_int_prop(kind_tag, hunit, 4), 35);
                assert_eq!(GetScrollPos(hwnd, SB_CTL), 35);

                // Inverted [min, max] orders into lo..=hi before clamping.
                set_int_prop(kind_tag, hunit, 0, 90);
                assert_eq!(get_int_prop(kind_tag, hunit, 4), 50);
                assert_eq!(GetScrollPos(hwnd, SB_CTL), 50);
                set_int_prop(kind_tag, hunit, 1, 30);
                assert_eq!(get_int_prop(kind_tag, hunit, 4), 50);
                assert_eq!(GetScrollPos(hwnd, SB_CTL), 50);
                set_int_prop(kind_tag, hunit, 4, 10);
                assert_eq!(get_int_prop(kind_tag, hunit, 4), 30);
                assert_eq!(GetScrollPos(hwnd, SB_CTL), 30);
                set_int_prop(kind_tag, hunit, 4, 120);
                assert_eq!(get_int_prop(kind_tag, hunit, 4), 90);
                assert_eq!(GetScrollPos(hwnd, SB_CTL), 90);

                // Values beyond 0x7FFF clamp to 0x7FFF.
                set_int_prop(kind_tag, hunit, 0, 0);
                set_int_prop(kind_tag, hunit, 1, 100_000);
                set_int_prop(kind_tag, hunit, 4, 200_000);
                assert_eq!(get_int_prop(kind_tag, hunit, 1), 0x7FFF);
                assert_eq!(get_int_prop(kind_tag, hunit, 4), 0x7FFF);
                assert_eq!(GetScrollPos(hwnd, SB_CTL), 0x7FFF);

                // Programmatic writes must NOT fire 位置被改变 (event 0).
                assert_eq!(POS_CHANGED_COUNT.load(Ordering::SeqCst), 0);

                // Interactive scroll reflected via parent form DOES update pos and fire event 0.
                set_int_prop(kind_tag, hunit, 0, 0);
                set_int_prop(kind_tag, hunit, 1, 100);
                set_int_prop(kind_tag, hunit, 4, 10);
                assert_eq!(POS_CHANGED_COUNT.load(Ordering::SeqCst), 0);

                let scroll_msg = if is_vertical {
                    w32::WM_VSCROLL
                } else {
                    w32::WM_HSCROLL
                };
                w32::SendMessageW(parent_hwnd, scroll_msg, SB_LINE_NEXT as usize, hwnd as isize);
                assert_eq!(get_int_prop(kind_tag, hunit, 4), 12);
                assert_eq!(GetScrollPos(hwnd, SB_CTL), 12);
                assert_eq!(POS_CHANGED_COUNT.load(Ordering::SeqCst), 1);
            }
        }
    }
}
