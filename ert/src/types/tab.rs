//! 数据类型 20「选择夹」 (Tab) — Pure-Win32 `SysTabControl32` (`type_id = 20 / 0x00010015`).
//!   `GET_PROPERTY_DATA`, `LANG_CNV`), leaving `DLG_INIT_CUSTOMIZE_DATA` as `None` so host IDEs
//!   run core `TabUnit` `子夹管理` (`SerializeCStringArray` prop 3 + `childIds` sync) cleanly.

use core::ffi::{c_char, c_void};
use core::mem::{transmute, zeroed};
use core::ptr;

use edk::abi::*;

#[cfg(windows)]
use crate::runtime::ui_common::{
    apply_lang_cnv_font, apply_lang_cnv_string, create_font_from_bytes, create_window_utf8,
    ensure_common_controls, ensure_window_class_registered, fire_unit_event_full,
    handle_container_reflect, mark_reflected_handled, modify_style, reflect_msg,
    resolve_back_color, set_blob_from_prop, w32, PropReader, PropWriter, ScopedHFont, CLR_DEFAULT,
};
#[cfg(windows)]
use crate::runtime::ui_host;

static PROPERTIES: [UnitProperty; 16] = edk::edk_host_public_props![
    edk::edk_unit_prop!("表头方向", "HeaderWay", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "", "上\0下\0左\0右\0"),
    edk::edk_unit_prop!("允许多行表头", "AllowMultiLines", PropertyKind::BOOL, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("字体", "font", PropertyKind::FONT, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("子夹管理", "", PropertyKind::CUSTOMIZE, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("现行子夹", "CurTab", PropertyKind::INT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "本属性指定现行被选中子夹的索引，索引值从 0 开始"),
    edk::edk_unit_prop!("隐藏自身", "HideMe", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "本属性可以用来动态切换数个同一位置处子组件群的显示。此时选择夹本身不会被显示，但用户可以通过改变其“现行子夹”属性来显示指定子夹内的所有子组件。注意在设计时为方便用户定位子组件，表头方向始终为下。另外本属性不支持运行时修改"),
    edk::edk_unit_prop!("是否填充背景", "FillBack", PropertyKind::BOOL, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::OS_WINDOWS.raw()), "“隐藏自身”属性为真时如将本属性设置为假，可能会引起选择夹内一些子组件的刷新问题，此时将此属性设置为真并指定一个合适的背景颜色即可解决此问题"),
    edk::edk_unit_prop!("背景颜色", "BackColor", PropertyKind::COLOR_BACK, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::OS_WINDOWS.raw()), "用作填充被隐藏选择夹的背景的颜色"),
];

static EVENTS: [EventInfo2; 3] = [
    edk::edk_event2!("被单击", "当在选择夹上单击后产生此事件"),
    edk::edk_event2!("将改变子夹", "当现行被选择子夹即将被改变时产生此事件。返回假中止此改变，返回真或不返回值则允许此改变", EventState(EventState::RETURN_BOOL.raw() | EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()), SDT_BOOL),
    edk::edk_event2!("子夹被改变", "当现行被选择子夹已经被改变时产生此事件"),
];

/// Private component tag for `选择夹` (`'KTAB'`), distinct from `ui_common::kind_tag::*`.
#[cfg(windows)]
pub(crate) const TAB_KIND_TAG: u32 = 0x4B54_4142;

// 1. Private Win32 `SysTabControl32` FFI & Constants

#[cfg(windows)]
#[allow(dead_code, non_camel_case_types, non_snake_case)]
mod tab_w32 {
    use super::w32;

    pub const TCS_BOTTOM: u32 = 0x0002;
    pub const TCS_RIGHT: u32 = 0x0002;
    pub const TCS_VERTICAL: u32 = 0x0080;
    pub const TCS_MULTILINE: u32 = 0x0200;

    pub const TCIF_TEXT: u32 = 0x0001;

    pub const TCM_FIRST: u32 = 0x1300;
    pub const TCM_GETITEMCOUNT: u32 = TCM_FIRST + 4;
    pub const TCM_DELETEITEM: u32 = TCM_FIRST + 8;
    pub const TCM_DELETEALLITEMS: u32 = TCM_FIRST + 9;
    pub const TCM_GETCURSEL: u32 = TCM_FIRST + 11;
    pub const TCM_SETCURSEL: u32 = TCM_FIRST + 12;
    pub const TCM_GETITEMW: u32 = TCM_FIRST + 60;
    pub const TCM_SETITEMW: u32 = TCM_FIRST + 61;
    pub const TCM_INSERTITEMW: u32 = TCM_FIRST + 62;

    pub const NM_CLICK: u32 = 0u32.wrapping_sub(2);
    pub const TCN_FIRST: u32 = 0u32.wrapping_sub(550);
    pub const TCN_SELCHANGE: u32 = TCN_FIRST.wrapping_sub(1);
    pub const TCN_SELCHANGING: u32 = TCN_FIRST.wrapping_sub(2);
    /// 原版易语言设计期通知父窗体同步选择夹子组件显隐的私有消息（`WM_APP + 0x3F2`）。
    pub const WM_DESIGNER_CHK_TAB_VISIBLE: u32 = 0x83F2;

    #[repr(C)]
    #[derive(Copy, Clone)]
    pub struct TCITEMW {
        pub mask: u32,
        pub dwState: u32,
        pub dwStateMask: u32,
        pub pszText: *mut u16,
        pub cchTextMax: i32,
        pub iImage: i32,
        pub lParam: isize,
    }

    impl Default for TCITEMW {
        fn default() -> Self {
            Self {
                mask: 0,
                dwState: 0,
                dwStateMask: 0,
                pszText: core::ptr::null_mut(),
                cchTextMax: 0,
                iImage: 0,
                lParam: 0,
            }
        }
    }

    #[link(name = "user32")]
    extern "system" {
        pub fn IntersectRect(
            lprc_dst: *mut w32::RECT,
            lprc_src1: *const w32::RECT,
            lprc_src2: *const w32::RECT,
        ) -> w32::BOOL;
    }
}

// 2. Exact `CPITab` v1..v3 & MFC `CArchive` `SerializeCStringArray` Helpers

#[cfg(windows)]
fn read_string_array(rd: &mut PropReader<'_>) -> Option<Vec<String>> {
    let wcount = rd.read_u16()?;
    let count = if wcount == 0xFFFF {
        rd.read_u32()?
    } else {
        wcount as u32
    };
    if (count as usize) > rd.remaining() / 4 {
        return None;
    }
    let mut out = Vec::with_capacity(count as usize);
    for _ in 0..count {
        out.push(rd.read_string(false)?);
    }
    Some(out)
}

#[cfg(windows)]
fn write_string_array(wr: &mut PropWriter, items: &[String]) {
    if items.len() < 0xFFFF {
        wr.write_u16(items.len() as u16);
    } else {
        wr.write_u16(0xFFFF);
        wr.write_u32(items.len() as u32);
    }
    for s in items {
        wr.write_string(s);
    }
}

#[cfg(windows)]
unsafe fn load_string_array_blob(
    target: &mut Vec<String>,
    data: *const u8,
    size: i32,
    require_at_least_one: bool,
) -> bool {
    let mut parsed = if !data.is_null() && size > 0 {
        let mut rd = PropReader::from_raw(data, size);
        match read_string_array(&mut rd) {
            Some(v) if rd.is_ok() => v,
            _ => return false,
        }
    } else {
        Vec::new()
    };
    if require_at_least_one && parsed.is_empty() {
        parsed.push(String::new());
    }
    *target = parsed;
    true
}

#[cfg(windows)]
unsafe fn save_string_array_blob(
    items: &[String],
    cache: &mut Vec<u8>,
    out: &mut UnitPropertyValue,
) -> Bool {
    let mut wr = PropWriter::new();
    write_string_array(&mut wr, items);
    *cache = wr.into_bytes();
    out.data = UnitPropertyBinary {
        data: if cache.is_empty() {
            ptr::null_mut()
        } else {
            cache.as_mut_ptr()
        },
        data_size: cache.len() as i32,
    };
    1
}

#[cfg(windows)]
#[derive(Clone, Debug, PartialEq, Eq)]
struct TabProps {
    direction: i32, // 0=上, 1=下, 2=左, 3=右
    multiline: i32,
    current: i32,
    hidden: i32,
    fill_background: i32,
    background: u32,
    font: Vec<u8>,
    captions: Vec<String>,
}

#[cfg(windows)]
impl Default for TabProps {
    fn default() -> Self {
        Self {
            direction: 0,
            multiline: 0,
            current: 0,
            hidden: 0,
            fill_background: 1,
            background: CLR_DEFAULT,
            font: Vec::new(),
            captions: vec![String::new()],
        }
    }
}

#[cfg(windows)]
impl TabProps {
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
        if version > 3 {
            self.reset();
            return false;
        }
        if let Some(v) = rd.read_i32() {
            self.direction = v;
        }
        if let Some(v) = rd.read_i32() {
            self.multiline = v;
        }
        if let Some(v) = rd.read_i32() {
            self.current = v;
        }
        if version >= 2 {
            if let Some(v) = rd.read_i32() {
                self.hidden = v;
            }
        }
        if version >= 3 {
            if let Some(v) = rd.read_i32() {
                self.fill_background = v;
            }
            if let Some(v) = rd.read_u32() {
                self.background = v;
            }
        } else {
            self.fill_background = 0;
        }
        if let Some(b) = rd.read_blob() {
            self.font = b;
        }
        match read_string_array(&mut rd) {
            Some(mut caps) if rd.is_ok() => {
                if caps.is_empty() {
                    caps.push(String::new());
                }
                self.captions = caps;
                true
            }
            _ => {
                self.reset();
                false
            }
        }
    }

    fn save(&self, wr: &mut PropWriter) {
        wr.write_u32(3);
        wr.write_i32(self.direction);
        wr.write_i32(self.multiline);
        wr.write_i32(self.current);
        wr.write_i32(self.hidden);
        wr.write_i32(self.fill_background);
        wr.write_u32(self.background);
        wr.write_blob(&self.font);
        write_string_array(wr, &self.captions);
    }
}

#[cfg(windows)]
#[inline]
fn tab_direction_style(dir: i32) -> u32 {
    match dir {
        1 => tab_w32::TCS_BOTTOM,
        2 => tab_w32::TCS_VERTICAL,
        3 => tab_w32::TCS_VERTICAL | tab_w32::TCS_RIGHT,
        _ => 0,
    }
}

#[cfg(windows)]
fn ensure_hidden_tab_class() -> bool {
    let cls_style = w32::CS_HREDRAW | w32::CS_VREDRAW | w32::CS_DBLCLKS;
    let null_brush = unsafe { w32::GetStockObject(w32::NULL_BRUSH) };
    ensure_window_class_registered("_EL_HiddenTab", cls_style, null_brush)
}

// 2.1 Win32 残留滚动按钮清理

/// 延时清理消息：comctl32 在自身的 WM_SIZE 里才创建/显示滚动按钮，因此清理必须
/// 排在其后执行（PostMessage 回到消息队列，等默认过程返回后才处理）。
#[cfg(windows)]
const K_MSG_PRUNE_TAB_UPDOWN: u32 = 0x8000 + 220; // WM_APP + 220

/// Win32 的 `SysTabControl32` 在表头溢出且控件尺寸被反复改变时，会重复创建
/// `msctls_updown32`（表头左右滚动按钮）子窗口而不销毁旧的，表现为设计期把
/// 窗体拉宽再缩窄后，表头右侧出现两组调节按钮。这里只保留一个（优先保留仍
/// 位于当前控件区域内、且可见的那个，即系统正在使用的那一个），其余全部隐藏。
#[cfg(windows)]
struct TabUpdownPrune {
    parent: Handle,
    tab: w32::RECT,
    // (窗口, 左边屏幕坐标, 是否可见, 是否完全位于选择夹区域内)
    items: Vec<(Handle, i32, bool, bool)>,
}

#[cfg(windows)]
unsafe extern "system" fn tab_updown_prune_cb(hwnd: w32::HWND, lparam: w32::LPARAM) -> w32::BOOL {
    let ctx = &mut *(lparam as *mut TabUpdownPrune);
    if w32::GetParent(hwnd) != ctx.parent as w32::HWND {
        return 1;
    }
    let mut buf = [0u16; 64];
    let n = w32::GetClassNameW(hwnd, buf.as_mut_ptr(), buf.len() as i32);
    if n <= 0 {
        return 1;
    }
    let cls = buf[..n as usize]
        .iter()
        .map(|c| *c as u8)
        .eq(b"msctls_updown32".iter().copied());
    if !cls {
        return 1;
    }
    let mut rc: w32::RECT = zeroed();
    if w32::GetWindowRect(hwnd, &mut rc) == 0 {
        return 1;
    }
    // 残留按钮会停留在控件变窄之前的旧位置（已被裁掉），据此区分「系统正在用的」和「残留的」。
    let t = &ctx.tab;
    let inside = rc.left >= t.left - 2
        && rc.top >= t.top - 2
        && rc.right <= t.right + 2
        && rc.bottom <= t.bottom + 2;
    let visible = w32::IsWindowVisible(hwnd) != 0 && rc.left > -10000;
    ctx.items
        .push((hwnd as *mut c_void as Handle, rc.left, visible, inside));
    1
}

#[cfg(windows)]
unsafe fn prune_extra_tab_updowns(hwnd: Handle) {
    if hwnd.is_null() || w32::IsWindow(hwnd) == 0 {
        return;
    }
    let mut tab_rect: w32::RECT = zeroed();
    if w32::GetWindowRect(hwnd as w32::HWND, &mut tab_rect) == 0 {
        return;
    }
    let mut ctx = TabUpdownPrune {
        parent: hwnd,
        tab: tab_rect,
        items: Vec::new(),
    };
    w32::EnumChildWindows(
        hwnd as w32::HWND,
        tab_updown_prune_cb,
        &mut ctx as *mut TabUpdownPrune as w32::LPARAM,
    );
    if ctx.items.len() <= 1 {
        return;
    }
    // 选择优先级：① 可见且在当前控件区域内 ② 在当前控件区域内 ③ 全部。
    // 同一优先级内取最右侧那个（表头滚动按钮固定在表头右端）。
    let mut keep: Option<usize> = None;
    for pass in 0..3 {
        let need_visible = pass == 0;
        let need_inside = pass < 2;
        keep = None;
        for (i, (_, left, visible, inside)) in ctx.items.iter().enumerate() {
            if need_visible && !*visible {
                continue;
            }
            if need_inside && !*inside {
                continue;
            }
            keep = Some(match keep {
                Some(k) if ctx.items[k].1 >= *left => k,
                _ => i,
            });
        }
        if keep.is_some() {
            break;
        }
    }
    let keep = keep.unwrap_or(0);
    for (i, (h, _, _, _)) in ctx.items.iter().enumerate() {
        if i != keep && w32::IsWindowVisible(*h as w32::HWND) != 0 {
            w32::ShowWindow(*h as w32::HWND, w32::SW_HIDE);
        }
    }
}

// 3. Pure-Rust `TabState`, Painting, & Child-Tab Visibility Switching

#[cfg(windows)]
struct TabState {
    hwnd: Handle,
    form_id: u32,
    unit_id: u32,
    in_design_mode: bool,
    design_host: Handle,
    props: TabProps,
    font_handle: ScopedHFont,
    caption_archive_cache: Vec<u8>,
}

#[cfg(windows)]
impl TabState {
    fn new(
        props: TabProps,
        form_id: u32,
        unit_id: u32,
        design_host: Handle,
        in_design_mode: bool,
    ) -> Self {
        Self {
            hwnd: ptr::null_mut(),
            form_id,
            unit_id,
            in_design_mode,
            design_host: if in_design_mode {
                design_host
            } else {
                ptr::null_mut()
            },
            props,
            font_handle: ScopedHFont::default(),
            caption_archive_cache: Vec::new(),
        }
    }

    #[inline]
    fn is_native_tab(&self) -> bool {
        self.in_design_mode || self.props.hidden == 0
    }

    unsafe fn apply_font(&mut self) {
        if self.hwnd.is_null() || w32::IsWindow(self.hwnd) == 0 {
            return;
        }
        w32::SendMessageW(
            self.hwnd,
            w32::WM_SETFONT,
            w32::GetStockObject(w32::DEFAULT_GUI_FONT) as usize,
            0,
        );
        self.font_handle.reset(create_font_from_bytes(&self.props.font));
        if self.font_handle.is_valid() {
            w32::SendMessageW(
                self.hwnd,
                w32::WM_SETFONT,
                self.font_handle.get() as usize,
                0,
            );
        }
        w32::InvalidateRect(self.hwnd, ptr::null(), 1);
    }

    unsafe fn rebuild_native_tab_items(&mut self) {
        if !self.is_native_tab() || self.hwnd.is_null() || w32::IsWindow(self.hwnd) == 0 {
            return;
        }
        w32::SendMessageW(self.hwnd, tab_w32::TCM_DELETEALLITEMS, 0, 0);
        for (i, cap) in self.props.captions.iter().enumerate() {
            let mut wcap = edk::ui::to_wide_nul(cap);
            let item = tab_w32::TCITEMW {
                mask: tab_w32::TCIF_TEXT,
                pszText: wcap.as_mut_ptr(),
                ..Default::default()
            };
            w32::SendMessageW(
                self.hwnd,
                tab_w32::TCM_INSERTITEMW,
                i,
                (&item as *const tab_w32::TCITEMW) as isize,
            );
        }
        let cnt = w32::SendMessageW(self.hwnd, tab_w32::TCM_GETITEMCOUNT, 0, 0) as i32;
        if cnt > 0 {
            let sel = self.props.current.clamp(0, cnt - 1);
            self.props.current = sel;
            w32::SendMessageW(self.hwnd, tab_w32::TCM_SETCURSEL, sel as usize, 0);
        } else {
            self.props.current = 0;
        }
        w32::InvalidateRect(self.hwnd, ptr::null(), 1);
    }

    unsafe fn get_cur_tab(&self) -> i32 {
        if !self.in_design_mode && self.props.hidden == 1 {
            return self.props.current;
        }
        if self.hwnd.is_null() || w32::IsWindow(self.hwnd) == 0 {
            return self.props.current;
        }
        w32::SendMessageW(self.hwnd, tab_w32::TCM_GETCURSEL, 0, 0) as i32
    }

    unsafe fn pick_tab(&mut self, index: i32) {
        let last = (self.props.captions.len() as i32) - 1;
        self.props.current = index.clamp(0, last.max(0));
        if self.is_native_tab() && !self.hwnd.is_null() && w32::IsWindow(self.hwnd) != 0 {
            w32::SendMessageW(
                self.hwnd,
                tab_w32::TCM_SETCURSEL,
                self.props.current as usize,
                0,
            );
            w32::InvalidateRect(self.hwnd, ptr::null(), 1);
        }
    }

    fn notify_tab_visible_params(&self) -> (Handle, Handle, bool, u32, u32) {
        (
            self.hwnd,
            self.design_host,
            self.in_design_mode,
            self.form_id,
            self.unit_id,
        )
    }
}

#[cfg(windows)]
unsafe fn chk_cur_child_tab_detached(
    hwnd: Handle,
    design_host: Handle,
    in_design_mode: bool,
    form_id: u32,
    unit_id: u32,
) {
    if in_design_mode {
        if !design_host.is_null() && w32::IsWindow(design_host) != 0 {
            w32::SendMessageW(
                design_host,
                tab_w32::WM_DESIGNER_CHK_TAB_VISIBLE,
                hwnd as usize,
                0,
            );
        }
    } else if form_id != 0 && unit_id != 0 {
        let _ = edk::host::notify(
            NotifySys::NRS_CHK_TAB_VISIBLE,
            form_id as usize,
            unit_id as usize,
        );
    }
}

#[cfg(windows)]
unsafe fn fill_tab_background(hwnd: Handle, hdc: Handle, bg_color: u32) {
    if hdc.is_null() || hwnd.is_null() {
        return;
    }
    let mut clip = w32::RECT::default();
    let mut bounds = w32::RECT::default();
    let mut area = w32::RECT::default();
    w32::GetClipBox(hdc, &mut clip);
    w32::GetClientRect(hwnd, &mut bounds);
    if tab_w32::IntersectRect(&mut area, &clip, &bounds) != 0 {
        let hbr = w32::CreateSolidBrush(resolve_back_color(bg_color));
        if !hbr.is_null() {
            w32::FillRect(hdc, &area, hbr);
            w32::DeleteObject(hbr);
        }
    }
}

// 4. Subclass Message Handler (EDK Container Reflection + Reflected WM_NOTIFY)

#[cfg(windows)]
unsafe fn tab_msg_handler(
    state_raw: *mut c_void,
    hwnd: Handle,
    msg: u32,
    wparam: usize,
    lparam: isize,
) -> Option<isize> {
    // 0. Win32 残留滚动按钮清理（放在反射之前，避免被反射路径提前 return 掉）。
    if msg == w32::WM_SIZE || msg == K_MSG_PRUNE_TAB_UPDOWN {
        prune_extra_tab_updowns(hwnd);
        if msg == w32::WM_SIZE {
            w32::PostMessageW(hwnd as w32::HWND, K_MSG_PRUNE_TAB_UPDOWN, 0, 0);
        }
    }

    // 1. EDK Fast Path container reflection for child controls hosted inside Tab.
    if let Some(lr) = handle_container_reflect(hwnd, msg, wparam, lparam) {
        return Some(lr);
    }

    if state_raw.is_null() {
        return None;
    }

    // 2. Reflected WM_NOTIFY from parent (NM_CLICK, TCN_SELCHANGING, TCN_SELCHANGE).
    if msg == reflect_msg(w32::WM_NOTIFY) {
        if lparam == 0 {
            return None;
        }
        let code = (*(lparam as *const w32::NMHDR)).code;
        let (in_design, form_id, unit_id, design_host) = {
            let st = &*(state_raw as *const TabState);
            (st.in_design_mode, st.form_id, st.unit_id, st.design_host)
        };
        match code {
            tab_w32::NM_CLICK => {
                mark_reflected_handled(hwnd, msg);
                if !in_design {
                    let _ = fire_unit_event_full(form_id, unit_id, 0, &[]); // 被单击
                }
                return Some(0);
            }
            tab_w32::TCN_SELCHANGING => {
                mark_reflected_handled(hwnd, msg);
                if !in_design {
                    let (handled, has_ret, ret) = fire_unit_event_full(form_id, unit_id, 1, &[]); // 将改变子夹
                    return Some(if handled && has_ret && ret == 0 { 1 } else { 0 });
                }
                return Some(0);
            }
            tab_w32::TCN_SELCHANGE => {
                mark_reflected_handled(hwnd, msg);
                if !in_design {
                    let _ = fire_unit_event_full(form_id, unit_id, 2, &[]); // 子夹被改变
                }
                if w32::IsWindow(hwnd) != 0 && ui_host::find_hunit_by_hwnd(hwnd) != 0 {
                    let sel = w32::SendMessageW(hwnd, tab_w32::TCM_GETCURSEL, 0, 0) as i32;
                    if sel >= 0 {
                        let st = &mut *(state_raw as *mut TabState);
                        st.props.current = sel;
                    }
                    chk_cur_child_tab_detached(hwnd, design_host, in_design, form_id, unit_id);
                }
                return Some(0);
            }
            _ => return None,
        }
    }

    // 3. Hidden-mode background painting & designer init messages.
    match msg {
        K_MSG_PRUNE_TAB_UPDOWN => Some(0),
        w32::WM_PAINT => {
            prune_extra_tab_updowns(hwnd);
            let (should_fill, bg) = {
                let st = &*(state_raw as *const TabState);
                (
                    !st.in_design_mode && st.props.hidden == 1 && st.props.fill_background != 0,
                    st.props.background,
                )
            };
            if should_fill {
                let mut ps: w32::PAINTSTRUCT = zeroed();
                let hdc = w32::BeginPaint(hwnd, &mut ps);
                if !hdc.is_null() {
                    fill_tab_background(hwnd, hdc, bg);
                }
                w32::EndPaint(hwnd, &ps);
                return Some(0);
            }
            None
        }
        w32::WM_PRINTCLIENT => {
            let (should_fill, bg) = {
                let st = &*(state_raw as *const TabState);
                (
                    !st.in_design_mode && st.props.hidden == 1 && st.props.fill_background != 0,
                    st.props.background,
                )
            };
            if wparam != 0 {
                let hdc = wparam as Handle;
                if should_fill {
                    let saved = w32::SaveDC(hdc);
                    fill_tab_background(hwnd, hdc, bg);
                    if saved != 0 {
                        w32::RestoreDC(hdc, saved);
                    }
                    return Some(0);
                }
                // ComCtl32 v6 SysTabControl32 selects its own HFONT during WM_PRINTCLIENT
                // and never restores the caller's font, clobbering child GroupBox captions
                // during DrawThemeParentBackground.
                let saved = w32::SaveDC(hdc);
                let lr = w32::DefSubclassProc(hwnd, msg, wparam, lparam);
                if saved != 0 {
                    w32::RestoreDC(hdc, saved);
                }
                return Some(lr);
            }
            None
        }
        tab_w32::TCM_GETCURSEL => {
            let st = &*(state_raw as *const TabState);
            if !st.is_native_tab() {
                return Some(st.props.current as isize);
            }
            None
        }
        tab_w32::TCM_SETCURSEL => {
            let is_native = (*(state_raw as *const TabState)).is_native_tab();
            if !is_native {
                let st = &mut *(state_raw as *mut TabState);
                let prev = st.props.current;
                let count = st.props.captions.len() as i32;
                let idx = wparam as i32;
                if idx >= 0 && idx < count {
                    st.props.current = idx;
                    return Some(prev as isize);
                }
                return Some(-1);
            }
            None
        }
        tab_w32::TCM_GETITEMCOUNT => {
            let st = &*(state_raw as *const TabState);
            if !st.is_native_tab() {
                return Some(st.props.captions.len() as isize);
            }
            None
        }
        0x8076 => {
            let (h, dh, design, fid, uid) = {
                let st = &*(state_raw as *const TabState);
                st.notify_tab_visible_params()
            };
            chk_cur_child_tab_detached(h, dh, design, fid, uid);
            Some(0)
        }
        0x806F => Some(0),
        _ => None,
    }
}

#[cfg(windows)]
unsafe fn tab_on_nc_destroy(state_raw: *mut c_void, _hwnd: Handle) {
    if !state_raw.is_null() {
        let st = &mut *(state_raw as *mut TabState);
        st.hwnd = ptr::null_mut();
    }
}

// 5. `ITF_*` Component Callbacks

#[cfg(windows)]
#[allow(clippy::too_many_arguments)]
unsafe extern "system" fn create_tab(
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
    h_design_raw: Handle,
    bl_in_design_mode: Bool,
) -> HUnit {
    let mut props = TabProps::default();
    if !props.load(all_data, all_data_size) {
        return 0;
    }

    let in_design = bl_in_design_mode != 0;
    let native_tab = in_design || props.hidden == 0;
    let mut style = dw_style | w32::WS_CHILD;
    let mut ex_style = 0u32;
    let cls_name: &str;

    if native_tab {
        ensure_common_controls();
        cls_name = "SysTabControl32";
        if props.hidden == 1 {
            style |= tab_w32::TCS_BOTTOM;
        } else {
            style |= tab_direction_style(props.direction);
            if props.multiline == 1 {
                style |= tab_w32::TCS_MULTILINE;
            }
        }
    } else {
        if !ensure_hidden_tab_class() {
            return 0;
        }
        cls_name = "_EL_HiddenTab";
        if props.fill_background == 0 {
            ex_style |= w32::WS_EX_TRANSPARENT;
        }
        style |= w32::WS_CLIPSIBLINGS;
    }

    let hwnd = create_window_utf8(
        ex_style,
        cls_name,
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

    let mut state = Box::new(TabState::new(
        props,
        win_form_id,
        unit_id,
        h_design_raw,
        in_design,
    ));
    state.hwnd = hwnd;
    state.apply_font();
    if native_tab {
        state.rebuild_native_tab_items();
    }

    let hunit = ui_host::register_native_unit(
        hwnd,
        h_parent_raw,
        win_form_id,
        unit_id,
        in_design,
        TAB_KIND_TAG,
        state,
        Some(tab_msg_handler),
        None,
        Some(tab_on_nc_destroy),
    );
    if hunit == 0 {
        w32::DestroyWindow(hwnd);
        return 0;
    }
    hunit
}

#[cfg(windows)]
unsafe extern "system" fn notify_property_changed_tab(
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
    let mut chk_params: Option<(Handle, Handle, bool, u32, u32)> = None;
    let need_recreate = ui_host::with_unit_state::<TabState, Bool>(h_unit, TAB_KIND_TAG, |st| {
        match index {
            0 => {
                st.props.direction = val.int_val.clamp(0, 3);
                if st.props.hidden == 0 {
                    if st.props.direction == 3 {
                        return 1;
                    }
                    modify_style(
                        st.hwnd,
                        tab_w32::TCS_VERTICAL | tab_w32::TCS_BOTTOM,
                        tab_direction_style(st.props.direction),
                        w32::SWP_NOACTIVATE | w32::SWP_NOZORDER,
                    );
                    w32::InvalidateRect(st.hwnd, ptr::null(), 1);
                }
                0
            }
            1 => {
                st.props.multiline = if val.bool_val != 0 { 1 } else { 0 };
                if st.props.hidden == 0 || st.in_design_mode {
                    modify_style(
                        st.hwnd,
                        tab_w32::TCS_MULTILINE,
                        if st.props.multiline == 1 {
                            tab_w32::TCS_MULTILINE
                        } else {
                            0
                        },
                        w32::SWP_NOSIZE
                            | w32::SWP_NOMOVE
                            | w32::SWP_NOZORDER
                            | w32::SWP_NOACTIVATE,
                    );
                    w32::InvalidateRect(st.hwnd, ptr::null(), 1);
                }
                0
            }
            2 => {
                if !set_blob_from_prop(&mut st.props.font, val) {
                    return 0;
                }
                st.apply_font();
                0
            }
            3 => {
                let d = val.data;
                if load_string_array_blob(&mut st.props.captions, d.data, d.data_size, true) {
                    // Sync live control items immediately too, AND return 1 for host rebuild parity.
                    st.rebuild_native_tab_items();
                    chk_params = Some(st.notify_tab_visible_params());
                    1
                } else {
                    0
                }
            }
            4 => {
                st.pick_tab(val.int_val);
                chk_params = Some(st.notify_tab_visible_params());
                0
            }
            5 => {
                st.props.hidden = if val.bool_val != 0 { 1 } else { 0 };
                if st.props.hidden == 1 {
                    modify_style(
                        st.hwnd,
                        tab_w32::TCS_VERTICAL | tab_w32::TCS_BOTTOM,
                        tab_w32::TCS_BOTTOM,
                        w32::SWP_NOSIZE
                            | w32::SWP_NOMOVE
                            | w32::SWP_NOZORDER
                            | w32::SWP_NOACTIVATE,
                    );
                    w32::InvalidateRect(st.hwnd, ptr::null(), 1);
                    0
                } else {
                    if st.props.direction == 3 {
                        return 1;
                    }
                    modify_style(
                        st.hwnd,
                        tab_w32::TCS_VERTICAL | tab_w32::TCS_BOTTOM,
                        tab_direction_style(st.props.direction),
                        w32::SWP_NOACTIVATE | w32::SWP_NOZORDER,
                    );
                    w32::InvalidateRect(st.hwnd, ptr::null(), 1);
                    0
                }
            }
            6 => {
                st.props.fill_background = if val.bool_val != 0 { 1 } else { 0 };
                w32::InvalidateRect(st.hwnd, ptr::null(), 1);
                0
            }
            7 => {
                st.props.background = val.color;
                w32::InvalidateRect(st.hwnd, ptr::null(), 1);
                0
            }
            _ => 0,
        }
    })
    .unwrap_or(0);

    if let Some((h, dh, design, fid, uid)) = chk_params {
        chk_cur_child_tab_detached(h, dh, design, fid, uid);
    }
    need_recreate
}

#[cfg(windows)]
unsafe extern "system" fn get_property_data_tab(
    h_unit: HUnit,
    index: i32,
    out: *mut UnitPropertyValue,
) -> Bool {
    if out.is_null() {
        return 0;
    }
    let out_ref = &mut *out;
    ui_host::with_unit_state::<TabState, Bool>(h_unit, TAB_KIND_TAG, |st| {
        match index {
            0 => out_ref.int_val = st.props.direction,
            1 => out_ref.bool_val = if st.props.multiline != 0 { 1 } else { 0 },
            2 => {
                out_ref.data = UnitPropertyBinary {
                    data: if st.props.font.is_empty() {
                        ptr::null_mut()
                    } else {
                        st.props.font.as_mut_ptr()
                    },
                    data_size: st.props.font.len() as i32,
                };
            }
            3 => {
                return save_string_array_blob(
                    &st.props.captions,
                    &mut st.caption_archive_cache,
                    out_ref,
                );
            }
            4 => out_ref.int_val = st.get_cur_tab(),
            5 => out_ref.bool_val = if st.props.hidden != 0 { 1 } else { 0 },
            6 => out_ref.bool_val = if st.props.fill_background != 0 { 1 } else { 0 },
            7 => out_ref.color = st.props.background,
            _ => return 0,
        }
        1
    })
    .unwrap_or(0)
}

#[cfg(windows)]
unsafe extern "system" fn get_all_property_data_tab(h_unit: HUnit) -> Handle {
    ui_host::with_unit_state::<TabState, Handle>(h_unit, TAB_KIND_TAG, |st| {
        if st.is_native_tab() && !st.hwnd.is_null() && w32::IsWindow(st.hwnd) != 0 {
            let sel = w32::SendMessageW(st.hwnd, tab_w32::TCM_GETCURSEL, 0, 0) as i32;
            if sel >= 0 {
                st.props.current = sel;
            }
        }
        let mut wr = PropWriter::with_capacity(64 + st.props.font.len());
        st.props.save(&mut wr);
        wr.to_hglobal(None)
    })
    .unwrap_or(ptr::null_mut())
}

#[cfg(windows)]
unsafe extern "system" fn lang_cnv_tab(
    all_data: *mut Byte,
    all_data_size: *mut i32,
    fn_cnv: Option<PfnCnv>,
    param: isize,
) -> Handle {
    if all_data_size.is_null() || fn_cnv.is_none() {
        return ptr::null_mut();
    }
    let mut p = TabProps::default();
    if !p.load(all_data, *all_data_size) {
        return ptr::null_mut();
    }
    apply_lang_cnv_font(&mut p.font, fn_cnv, param);
    for cap in &mut p.captions {
        apply_lang_cnv_string(cap, fn_cnv, param);
    }
    let mut wr = PropWriter::with_capacity(64 + p.font.len());
    p.save(&mut wr);
    wr.to_hglobal(Some(&mut *all_data_size))
}

// 6. Member Method Helpers (`230: 取子夹数目`, `231: 取子夹名称`, `232: 置子夹名称`)

#[cfg(windows)]
unsafe fn with_tab_state<R>(unit: UnitRef, f: impl FnOnce(&mut TabState) -> R) -> Option<R> {
    let hunit = ui_host::resolve_unit_handle(unit.form_id, unit.unit_id, true);
    if hunit != 0 {
        return ui_host::with_unit_state::<TabState, R>(hunit, TAB_KIND_TAG, f);
    }
    // Fallback if caller passed a raw HWND packed into UnitRef slot.
    #[cfg(target_pointer_width = "64")]
    let raw_hwnd = ((unit.form_id as usize) | ((unit.unit_id as usize) << 32)) as Handle;
    #[cfg(target_pointer_width = "32")]
    let raw_hwnd = (unit.form_id as usize) as Handle;
    if !raw_hwnd.is_null() && w32::IsWindow(raw_hwnd) != 0 {
        let h2 = ui_host::find_hunit_by_hwnd(raw_hwnd);
        if h2 != 0 {
            return ui_host::with_unit_state::<TabState, R>(h2, TAB_KIND_TAG, f);
        }
    }
    None
}

pub(crate) fn tab_get_count(unit: UnitRef) -> i32 {
    #[cfg(windows)]
    unsafe {
        with_tab_state(unit, |st| st.props.captions.len() as i32).unwrap_or(0)
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
        0
    }
}

pub(crate) fn tab_get_name(unit: UnitRef, index_1based: i32) -> String {
    #[cfg(windows)]
    unsafe {
        with_tab_state(unit, |st| {
            let idx = index_1based - 1;
            if idx >= 0 && (idx as usize) < st.props.captions.len() {
                st.props.captions[idx as usize].clone()
            } else {
                String::new()
            }
        })
        .unwrap_or_default()
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, index_1based);
        String::new()
    }
}

pub(crate) fn tab_set_name(unit: UnitRef, index_1based: i32, name: &str) -> bool {
    #[cfg(windows)]
    unsafe {
        with_tab_state(unit, |st| {
            let idx = index_1based - 1;
            if idx < 0 || (idx as usize) >= st.props.captions.len() {
                return false;
            }
            st.props.captions[idx as usize] = name.to_owned();
            if st.is_native_tab() && !st.hwnd.is_null() && w32::IsWindow(st.hwnd) != 0 {
                let mut wname = edk::ui::to_wide_nul(name);
                let item = tab_w32::TCITEMW {
                    mask: tab_w32::TCIF_TEXT,
                    pszText: wname.as_mut_ptr(),
                    ..Default::default()
                };
                let ok = w32::SendMessageW(
                    st.hwnd,
                    tab_w32::TCM_SETITEMW,
                    idx as usize,
                    (&item as *const tab_w32::TCITEMW) as isize,
                );
                if ok == 0 {
                    return false;
                }
                w32::InvalidateRect(st.hwnd, ptr::null(), 0);
            }
            true
        })
        .unwrap_or(false)
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, index_1based, name);
        false
    }
}

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = Tab,
    |id| {
        #[cfg(windows)]
        {
            match id {
                InterfaceId::CREATE_UNIT => {
                    Some(transmute::<PfnCreateUnit, PfnInterface>(create_tab))
                }
                InterfaceId::NOTIFY_PROPERTY_CHANGED => {
                    Some(transmute::<PfnNotifyPropertyChanged, PfnInterface>(
                        notify_property_changed_tab,
                    ))
                }
                InterfaceId::GET_ALL_PROPERTY_DATA => {
                    Some(transmute::<PfnGetAllPropertyData, PfnInterface>(
                        get_all_property_data_tab,
                    ))
                }
                InterfaceId::GET_PROPERTY_DATA => {
                    Some(transmute::<PfnGetPropertyData, PfnInterface>(
                        get_property_data_tab,
                    ))
                }
                InterfaceId::LANG_CNV => {
                    Some(transmute::<PfnLangCnv, PfnInterface>(lang_cnv_tab))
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

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(20);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("选择夹"),
    eg_name: edk::cstr!("Tab"),
    explain: core::ptr::null(),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::CONTAINER.raw() | DataTypeState::TAB_UNIT.raw() | DataTypeState::CANNOT_GET_FOCUS.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 1004,
    event_count: 3,
    event_begin: EVENTS.as_ptr(),
    property_count: 16,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};

#[cfg(all(test, windows))]
mod tests {
    use super::*;
    use core::mem::size_of;

    #[test]
    fn tab_tcitemw_abi_size_and_cpitab_wire_v1_v2_v3_roundtrip() {
        #[cfg(target_pointer_width = "32")]
        assert_eq!(size_of::<tab_w32::TCITEMW>(), 28);
        #[cfg(target_pointer_width = "64")]
        assert_eq!(size_of::<tab_w32::TCITEMW>(), 40);

        // v3 full round-trip
        let mut p = TabProps::default();
        p.direction = 2;
        p.multiline = 1;
        p.current = 1;
        p.hidden = 1;
        p.fill_background = 1;
        p.background = 0x00AA_BBCC;
        p.font = vec![0x11; 60];
        p.captions = vec![
            "子夹一".to_owned(),
            "子夹二".to_owned(),
            "设置页面".to_owned(),
        ];

        let mut wr = PropWriter::new();
        p.save(&mut wr);
        let bytes = wr.bytes();

        let mut p2 = TabProps::default();
        assert!(p2.load(bytes.as_ptr(), bytes.len() as i32));
        assert_eq!(p, p2);

        // v1 legacy compatibility (fill_background defaults to 0 on v1/v2)
        let mut wr1 = PropWriter::new();
        wr1.write_u32(1);
        wr1.write_i32(1); // direction = 下
        wr1.write_i32(0); // multiline
        wr1.write_i32(0); // current
        wr1.write_blob(&[]); // font
        write_string_array(&mut wr1, &["页A".to_owned(), "页B".to_owned()]);
        let b1 = wr1.bytes();
        let mut p1 = TabProps::default();
        assert!(p1.load(b1.as_ptr(), b1.len() as i32));
        assert_eq!(p1.direction, 1);
        assert_eq!(p1.hidden, 0);
        assert_eq!(p1.fill_background, 0);
        assert_eq!(p1.captions, vec!["页A".to_owned(), "页B".to_owned()]);
    }

    const PRF_CLIENT: isize = 0x0000_0004;
    const OBJ_FONT: u32 = 6;
    const TCM_GETITEMRECT: u32 = tab_w32::TCM_FIRST + 10;

    #[link(name = "gdi32")]
    extern "system" {
        fn CreateCompatibleBitmap(hdc: w32::HDC, cx: i32, cy: i32) -> w32::HBITMAP;
        fn GetCurrentObject(hdc: w32::HDC, obj_type: u32) -> w32::HGDIOBJ;
    }

    #[link(name = "kernel32")]
    extern "system" {
        fn GlobalLock(hmem: Handle) -> *mut c_void;
        fn GlobalUnlock(hmem: Handle) -> w32::BOOL;
        fn GlobalSize(hmem: Handle) -> usize;
    }

    #[link(name = "user32")]
    extern "system" {
        fn DefWindowProcW(hwnd: w32::HWND, msg: u32, wp: usize, lp: isize) -> isize;
    }

    static LAST_0X83F2_TAB_HWND: core::sync::atomic::AtomicUsize =
        core::sync::atomic::AtomicUsize::new(0);
    static COUNT_0X83F2: core::sync::atomic::AtomicUsize =
        core::sync::atomic::AtomicUsize::new(0);

    unsafe extern "system" fn test_tab_design_host_proc(
        hwnd: w32::HWND,
        msg: u32,
        wparam: usize,
        lparam: isize,
    ) -> isize {
        if let Some(lr) = handle_container_reflect(hwnd, msg, wparam, lparam) {
            return lr;
        }
        if msg == tab_w32::WM_DESIGNER_CHK_TAB_VISIBLE {
            LAST_0X83F2_TAB_HWND.store(wparam, core::sync::atomic::Ordering::SeqCst);
            COUNT_0X83F2.fetch_add(1, core::sync::atomic::Ordering::SeqCst);
            return 0;
        }
        DefWindowProcW(hwnd, msg, wparam, lparam)
    }

    unsafe fn create_test_tab_host() -> Handle {
        use std::sync::Once;
        static REG: Once = Once::new();
        REG.call_once(|| {
            let class_w = edk::ui::to_wide_nul("_EL_TestTabDesignHost");
            let wc = w32::WNDCLASSEXW {
                cb_size: size_of::<w32::WNDCLASSEXW>() as u32,
                style: 0,
                lpfn_wnd_proc: Some(test_tab_design_host_proc),
                cb_cls_extra: 0,
                cb_wnd_extra: 0,
                h_instance: crate::runtime::ui_common::current_hmodule(),
                h_icon: ptr::null_mut(),
                h_cursor: ptr::null_mut(),
                hbr_background: ptr::null_mut(),
                lpsz_menu_name: ptr::null(),
                lpsz_class_name: class_w.as_ptr(),
                h_icon_sm: ptr::null_mut(),
            };
            w32::RegisterClassExW(&wc);
        });
        create_window_utf8(
            0,
            "_EL_TestTabDesignHost",
            "",
            w32::WS_POPUP,
            0,
            0,
            400,
            300,
            ptr::null_mut(),
            ptr::null_mut(),
        )
    }

    #[test]
    fn tab_wm_printclient_preserves_caller_font() {
        unsafe {
            let host = create_test_tab_host();
            assert!(!host.is_null());

            let mut lfa: w32::LOGFONTA = zeroed();
            lfa.lfHeight = -19;
            lfa.lfWeight = 700;
            for (dst, &src) in lfa.lfFaceName.iter_mut().zip(b"SimSun".iter()) {
                *dst = src;
            }
            let font_bytes = core::slice::from_raw_parts(
                (&lfa as *const w32::LOGFONTA) as *const u8,
                size_of::<w32::LOGFONTA>(),
            )
            .to_vec();

            let mut props = TabProps::default();
            props.font = font_bytes;
            props.captions = vec!["页0".to_owned(), "页1".to_owned(), "页2".to_owned()];
            let mut wr = PropWriter::new();
            props.save(&mut wr);
            let mut blob = wr.into_bytes();

            let hunit = create_tab(
                blob.as_mut_ptr(),
                blob.len() as i32,
                w32::WS_VISIBLE,
                host,
                201,
                ptr::null_mut(),
                10,
                10,
                320,
                220,
                2,
                201,
                host,
                1,
            );
            assert_ne!(hunit, 0);
            let tab_hwnd = ui_host::get_hwnd_of_cwnd_object(hunit);
            assert!(!tab_hwnd.is_null());

            let hdc = w32::CreateCompatibleDC(ptr::null_mut());
            assert!(!hdc.is_null());
            let bmp = CreateCompatibleBitmap(hdc, 320, 220);
            assert!(!bmp.is_null());
            let old_bmp = w32::SelectObject(hdc, bmp);

            let def_font = w32::GetStockObject(w32::DEFAULT_GUI_FONT);
            let prev_font = w32::SelectObject(hdc, def_font);
            w32::SendMessageW(tab_hwnd, w32::WM_PRINTCLIENT, hdc as usize, PRF_CLIENT);
            assert_eq!(
                GetCurrentObject(hdc, OBJ_FONT),
                def_font,
                "Tab WM_PRINTCLIENT must not overwrite caller HFONT with Tab's font"
            );

            w32::SelectObject(hdc, prev_font);
            w32::SelectObject(hdc, old_bmp);
            w32::DeleteObject(bmp);
            w32::DeleteDC(hdc);
            w32::DestroyWindow(host);
        }
    }

    #[test]
    fn tab_design_mode_property_switch_click_and_0x83f2_notify() {
        unsafe {
            let host = create_test_tab_host();
            assert!(!host.is_null());

            let mut props = TabProps::default();
            props.captions = vec![
                "子夹0".to_owned(),
                "子夹1".to_owned(),
                "子夹2".to_owned(),
                "子夹3".to_owned(),
            ];
            let mut wr = PropWriter::new();
            props.save(&mut wr);
            let mut blob = wr.into_bytes();

            let hunit = create_tab(
                blob.as_mut_ptr(),
                blob.len() as i32,
                w32::WS_VISIBLE,
                host,
                202,
                ptr::null_mut(),
                10,
                10,
                360,
                220,
                3,
                202,
                host,
                1,
            );
            assert_ne!(hunit, 0);
            let tab_hwnd = ui_host::get_hwnd_of_cwnd_object(hunit);
            assert!(!tab_hwnd.is_null());

            // 1. Property write (`现行子夹` = 2) switches selection and notifies design_host via 0x83F2.
            let before_cnt = COUNT_0X83F2.load(core::sync::atomic::Ordering::SeqCst);
            let mut val: UnitPropertyValue = zeroed();
            val.int_val = 2;
            let mut tip: *mut c_char = ptr::null_mut();
            let recreate = notify_property_changed_tab(hunit, 4, &mut val, &mut tip);
            assert_eq!(recreate, 0);
            assert_eq!(
                w32::SendMessageW(tab_hwnd, tab_w32::TCM_GETCURSEL, 0, 0),
                2
            );
            let mut out_val: UnitPropertyValue = zeroed();
            assert_eq!(get_property_data_tab(hunit, 4, &mut out_val), 1);
            assert_eq!(out_val.int_val, 2);
            assert!(COUNT_0X83F2.load(core::sync::atomic::Ordering::SeqCst) > before_cnt);
            assert_eq!(
                LAST_0X83F2_TAB_HWND.load(core::sync::atomic::Ordering::SeqCst),
                tab_hwnd as usize
            );

            // Exported blob preserves current = 2.
            let hg = get_all_property_data_tab(hunit);
            assert!(!hg.is_null());
            let sz = GlobalSize(hg);
            let p = GlobalLock(hg) as *const u8;
            let mut saved_props = TabProps::default();
            assert!(saved_props.load(p, sz as i32));
            GlobalUnlock(hg);
            w32::GlobalFree(hg);
            assert_eq!(saved_props.current, 2);

            // 2. Clicking tab header 3 via WM_LBUTTONDOWN switches to 3 and notifies 0x83F2.
            let mut rc = w32::RECT::default();
            let got_rc = w32::SendMessageW(
                tab_hwnd,
                TCM_GETITEMRECT,
                3,
                (&mut rc as *mut w32::RECT) as isize,
            );
            assert_ne!(got_rc, 0);
            let cx = (rc.left + rc.right) / 2;
            let cy = (rc.top + rc.bottom) / 2;
            let lp = (((cy as u16) as usize) << 16 | ((cx as u16) as usize)) as isize;
            let before_click = COUNT_0X83F2.load(core::sync::atomic::Ordering::SeqCst);
            w32::SendMessageW(tab_hwnd, w32::WM_LBUTTONDOWN, 1, lp);
            w32::SendMessageW(tab_hwnd, w32::WM_LBUTTONUP, 0, lp);
            assert_eq!(
                w32::SendMessageW(tab_hwnd, tab_w32::TCM_GETCURSEL, 0, 0),
                3
            );
            assert_eq!(get_property_data_tab(hunit, 4, &mut out_val), 1);
            assert_eq!(out_val.int_val, 3);
            assert!(COUNT_0X83F2.load(core::sync::atomic::Ordering::SeqCst) > before_click);

            w32::DestroyWindow(host);
        }
    }

    #[test]
    fn tab_hidden_runtime_tcm_messages_track_current() {
        unsafe {
            let host = create_test_tab_host();
            assert!(!host.is_null());

            let mut props = TabProps::default();
            props.hidden = 1;
            props.captions = vec![
                "A".to_owned(),
                "B".to_owned(),
                "C".to_owned(),
                "D".to_owned(),
            ];
            let mut wr = PropWriter::new();
            props.save(&mut wr);
            let mut blob = wr.into_bytes();

            let hunit = create_tab(
                blob.as_mut_ptr(),
                blob.len() as i32,
                w32::WS_VISIBLE,
                host,
                203,
                ptr::null_mut(),
                10,
                10,
                200,
                150,
                0,
                0,
                ptr::null_mut(),
                0,
            );
            assert_ne!(hunit, 0);
            let tab_hwnd = ui_host::get_hwnd_of_cwnd_object(hunit);
            assert!(!tab_hwnd.is_null());

            assert_eq!(
                w32::SendMessageW(tab_hwnd, tab_w32::TCM_GETITEMCOUNT, 0, 0),
                4
            );
            let mut val: UnitPropertyValue = zeroed();
            val.int_val = 2;
            notify_property_changed_tab(hunit, 4, &mut val, ptr::null_mut());
            assert_eq!(
                w32::SendMessageW(tab_hwnd, tab_w32::TCM_GETCURSEL, 0, 0),
                2
            );
            assert_eq!(
                w32::SendMessageW(tab_hwnd, tab_w32::TCM_SETCURSEL, 1, 0),
                2
            );
            assert_eq!(
                w32::SendMessageW(tab_hwnd, tab_w32::TCM_GETCURSEL, 0, 0),
                1
            );

            w32::DestroyWindow(host);
        }
    }
}
