//! 数据类型 4「编辑框」 (EditBox)
//! all 21 custom properties (`0..=20`), UTF-8 BMP `PasswordChar`,
//! `WM_CTLCOLOREDIT` + `WM_CTLCOLORSTATIC`, `WM_CHAR` input-mode filtering,
//! `EN_KILLFOCUS` numeric/date clamping & formatting (modes `5..=11`),
//! live `EM_GETSEL` partial sync + `-1` semantics, sibling `"msctls_updown32"`
//! spin buddy (auto wrap-around + manual `Event[1] 调节钮被按下`),
//! `IsNeedThisKey(VK_RETURN)`, `PropertyUpdateUi`, `LangCnv`,
//! 12 automatic common events via `ui_host`, and exact `CPIEdit v1/v2` wire parity.

use core::ffi::{c_char, c_void};
use core::ptr;

use edk::abi::*;

use crate::runtime::datetime;
use crate::runtime::ui_common::{self, kind_tag, PropReader, PropWriter};
#[cfg(windows)]
use crate::runtime::ui_common::{ScopedHBrush, ScopedHFont};
use crate::runtime::ui_host;
use crate::runtime::value;

#[cfg(windows)]
use crate::runtime::ui_common::w32;
#[cfg(windows)]
use edk::ui::win32::ChildReflectionGuard;

#[cfg(windows)]
const EM_SCROLLCARET: u32 = 0x00B7;
#[cfg(windows)]
const WM_ENABLE: u32 = 0x000A;
#[cfg(windows)]
const WM_WINDOWPOSCHANGED: u32 = 0x0047;
#[cfg(windows)]
const EDIT_SPIN_SUBCLASS_ID: usize = 0x4544_5350; // 'EDSP'

static PROPERTIES: [UnitProperty; 29] = edk::edk_host_public_props![
    edk::edk_unit_prop!("内容", "context", PropertyKind::TEXT, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("边框", "border", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "", "无边框\0凹入式\0凸出式\0浅凹入式\0镜框式\0单线边框式\0"),
    edk::edk_unit_prop!("文本颜色", "TextColor", PropertyKind::COLOR, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("背景颜色", "BackColor", PropertyKind::COLOR_BACK, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("字体", "font", PropertyKind::FONT, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("隐藏选择", "HideSel", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "本属性指定失去输入焦点后是否还显示当前被选择的区域"),
    edk::edk_unit_prop!("最大允许长度", "MaxAllowLength", PropertyKind::INT, PropertyState::OS_WINDOWS, "本属性设置最大允许输入到本组件中的字符数目，如为0则输入字符数目不受限制。"),
    edk::edk_unit_prop!("是否允许多行", "AllowMultiLines", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "本属性设置本组件是否允许输入多行文本。"),
    edk::edk_unit_prop!("滚动条", "ScrollBar", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "滚动条只有在多行方式下才有效", "无\0横向滚动条\0纵向滚动条\0横向及纵向滚动条\0"),
    edk::edk_unit_prop!("对齐方式", "AlignMode", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "", "左对齐\0居中\0右对齐\0"),
    edk::edk_unit_prop!("输入方式", "InputMode", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "", "通常方式\0只读方式\0密码输入\0整数文本输入\0小数文本输入\0输入字节\0输入短整数\0输入整数\0输入长整数\0输入小数\0输入双精度小数\0输入日期时间\0"),
    edk::edk_unit_prop!("密码遮盖字符", "PasswordChar", PropertyKind::TEXT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::OS_WINDOWS.raw()), "本属性设置当输入方式为“密码输入”时输入字符后显示在输入框中的替代字符。"),
    edk::edk_unit_prop!("转换方式", "ConvertMode", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "", "无\0大写->小写\0小写->大写\0"),
    edk::edk_unit_prop!("调节器方式", "spin", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "调节器只有在单行方式下才有效", "无调节器\0自动调节器\0手动调节器\0"),
    edk::edk_unit_prop!("调节器底限值", "SpinMin", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::OS_WINDOWS.raw()), "只有在自动调节器方式下才有效，最小不能小于-32767"),
    edk::edk_unit_prop!("调节器上限值", "SpinMax", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::OS_WINDOWS.raw()), "只有在自动调节器方式下才有效，最大不能超过32767"),
    edk::edk_unit_prop!("起始选择位置", "SelStart", PropertyKind::INT, PropertyState::OS_WINDOWS, "返回或设置所选择文本的起始点；0 为位置 1 ，1 为位置 2，如此类推。如果没有文本被选中，则指出光标位置。如果设置位置时使用值 -1，则将当前光标位置移动到文本尾部"),
    edk::edk_unit_prop!("被选择字符数", "SelLength", PropertyKind::INT, PropertyState::OS_WINDOWS, "返回或设置所选择的字符数。如果设置字符数时使用值 -1，则选择文本框内的所有字符"),
    edk::edk_unit_prop!("被选择文本", "SelText", PropertyKind::TEXT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或替换当前所选择的文本"),
    edk::edk_unit_prop!("数据源", "DataSource", PropertyKind::DATA_SOURCE, PropertyState::OS_WINDOWS, "指定提供数据的数据源组件名"),
    edk::edk_unit_prop!("数据列", "DataCol", PropertyKind::DATA_COLUMN, PropertyState::OS_WINDOWS, "指定数据源中的数据列，可以是列名或以1开始的列序号文本"),
];

static EVENTS: [EventInfo2; 2] = [
    edk::edk_event2!("内容被改变", "当编辑框的内容被修改后即产生此事件"),
    edk::edk_event2!("调节钮被按下", "只有调节器方式为“手动调节器”时才会产生此事件", EventState(EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()), [
        edk::edk_event_arg2!("按钮值", "如果按下的是调节器的向上箭头按钮，参数值为 1，否则为 -1", EventArgState::NONE, SDT_INT),
    ], SDT_NULL),
];

/// Exact `CPIEdit v1/v2` wire layout (`krnl2.cpp:740-792`).
#[derive(Clone, Debug)]
struct EditBoxProps {
    text: String,
    source: String,
    column: String,
    font: Vec<u8>,
    values: [u32; 18],
    password_char: u16,
}

impl Default for EditBoxProps {
    fn default() -> Self {
        let mut p = Self {
            text: String::new(),
            source: String::new(),
            column: String::new(),
            font: Vec::new(),
            values: [0u32; 18],
            password_char: b'*' as u16,
        };
        p.values[1] = 1; // 凹入式
        p.values[3] = 0x00FF_FFFF; // 白
        p.values[5] = 1; // 隐藏选择 = 真
        p.values[15] = 100; // 调节器上限值 = 100
        p
    }
}

impl EditBoxProps {
    fn reset(&mut self) {
        *self = Self::default();
    }

    unsafe fn load_raw(&mut self, data: *const u8, size: i32) -> bool {
        self.reset();
        if data.is_null() || size <= 0 {
            return true;
        }
        let mut rd = PropReader::from_raw(data, size);
        let Some(version) = rd.read_u32() else {
            self.reset();
            return false;
        };
        if version > 2 {
            self.reset();
            return false;
        }
        for idx in 1..=17 {
            if idx == 4 {
                continue; // font blob follows numeric properties
            }
            if idx == 11 {
                if let Some(ch) = rd.read_u16() {
                    self.password_char = ch;
                }
            } else if let Some(v) = rd.read_u32() {
                self.values[idx] = v;
            }
        }
        if let Some(f) = rd.read_blob() {
            self.font = f;
        }
        if let Some(t) = rd.read_string(false) {
            self.text = t;
        }
        if version == 2 {
            if let Some(s) = rd.read_string(false) {
                self.source = s;
            }
            if let Some(c) = rd.read_string(false) {
                self.column = c;
            }
        }
        if !rd.is_ok() {
            self.reset();
            return false;
        }
        true
    }

    fn save(&self, wr: &mut PropWriter) {
        wr.write_u32(2);
        for idx in 1..=17 {
            if idx == 4 {
                continue;
            }
            if idx == 11 {
                wr.write_u16(self.password_char);
            } else {
                wr.write_u32(self.values[idx]);
            }
        }
        wr.write_blob(&self.font);
        wr.write_string(&self.text);
        wr.write_string(&self.source);
        wr.write_string(&self.column);
    }
}

/// Decodes the first UTF-16 BMP code unit from a UTF-8 string (0 when empty).
/// Preserves multi-byte BMP symbols such as `'●'` (`U+25CF`) in the 2-byte wire slot.
#[inline]
fn decode_first_bmp_codepoint(s: &str) -> u16 {
    s.encode_utf16().next().unwrap_or(0)
}

/// Encodes a 16-bit BMP code unit into `cache` as NUL-terminated UTF-8.
#[inline]
fn encode_bmp_codepoint_utf8(cp: u16, cache: &mut Vec<u8>) -> *mut c_char {
    if cp == 0 {
        ui_common::write_cstring_cache(cache, "")
    } else {
        let s = String::from_utf16_lossy(&[cp]);
        ui_common::write_cstring_cache(cache, &s)
    }
}

/// Pure-Rust C `printf("%.*g", sig, val)` matching `EN_KILLFOCUS` modes 9 (`%.7g`) & 10 (`%.15g`).
fn format_general_g(val: f64, sig: usize) -> String {
    if !val.is_finite() || val == 0.0 {
        return "0".to_owned();
    }
    let neg = val.is_sign_negative();
    let abs = val.abs();
    let prec = sig.saturating_sub(1);
    let sci = format!("{abs:.prec$e}");
    let Some((mant, exp_str)) = sci.split_once('e') else {
        return format!("{val}");
    };
    let exp: i32 = exp_str.parse().unwrap_or(0);

    let mut digits = String::with_capacity(sig + 2);
    for ch in mant.chars() {
        if ch.is_ascii_digit() {
            digits.push(ch);
        }
    }

    let body = if exp < -4 || exp >= sig as i32 {
        let mut frac = digits[1..].trim_end_matches('0').to_owned();
        let sign_char = if exp < 0 { '-' } else { '+' };
        let exp_abs = exp.unsigned_abs();
        if frac.is_empty() {
            format!("{}e{}{:02}", &digits[..1], sign_char, exp_abs)
        } else {
            frac.insert(0, '.');
            format!("{}{}e{}{:02}", &digits[..1], frac, sign_char, exp_abs)
        }
    } else if exp >= 0 {
        let int_len = (exp + 1) as usize;
        if int_len >= digits.len() {
            let mut s = digits;
            for _ in 0..(int_len - s.len()) {
                s.push('0');
            }
            s
        } else {
            let int_part = &digits[..int_len];
            let frac_part = digits[int_len..].trim_end_matches('0');
            if frac_part.is_empty() {
                int_part.to_owned()
            } else {
                format!("{int_part}.{frac_part}")
            }
        }
    } else {
        let leading_zeros = (-exp - 1) as usize;
        let trimmed = digits.trim_end_matches('0');
        if trimmed.is_empty() {
            "0".to_owned()
        } else {
            let mut s = String::with_capacity(2 + leading_zeros + trimmed.len());
            s.push_str("0.");
            for _ in 0..leading_zeros {
                s.push('0');
            }
            s.push_str(trimmed);
            s
        }
    };

    if neg && body != "0" {
        format!("-{body}")
    } else {
        body
    }
}

/// Exact `krnln` `CUEdit::GetConvertContext` (`krnl2.cpp:890-932`) for input modes `5..=11`.
fn convert_text_for_mode(mode: u32, cur: &str) -> Option<String> {
    if !(5..=11).contains(&mode) {
        return None;
    }
    let mut converted = match mode {
        5..=8 => {
            let mut num = value::parse_text_to_i64(cur);
            match mode {
                5 => num = num.clamp(0, 255),
                6 => num = num.clamp(-32_768, 32_767),
                7 => num = num.clamp(i32::MIN as i64, i32::MAX as i64),
                _ => {}
            }
            num.to_string()
        }
        9 => {
            let num = value::parse_text_to_f64(cur);
            let f = if num.is_finite() { num as f32 } else { 0.0f32 };
            let v = if f == 0.0 || !f.is_finite() {
                0.0
            } else {
                f as f64
            };
            format_general_g(v, 7)
        }
        10 => {
            let num = value::parse_text_to_f64(cur);
            let v = if num == 0.0 || !num.is_finite() {
                0.0
            } else {
                num
            };
            format_general_g(v, 15)
        }
        11 => match datetime::parse_datetime_utf8(cur) {
            Some(ole) if ole != 0.0 => datetime::format_datetime_utf8(ole, 1),
            _ => String::new(),
        },
        _ => return None,
    };

    if mode != 11 && (converted == "0" || converted == "-0") {
        converted.clear();
    }
    if converted != cur {
        Some(converted)
    } else {
        None
    }
}

#[cfg(windows)]
struct SendSpinGuard(ChildReflectionGuard);

#[cfg(windows)]
unsafe impl Send for SendSpinGuard {}

#[cfg(windows)]
use crate::types::data_src::{self, RecordBinding};

#[cfg(windows)]
struct EditBoxState {
    binding: RecordBinding,
    hwnd: Handle,
    form_id: u32,
    unit_id: u32,
    in_design_mode: bool,
    props: EditBoxProps,
    font_handle: ScopedHFont,
    back_brush: ScopedHBrush,
    spin_hwnd: Handle,
    spin_automatic: bool,
    spin_reflect: Option<SendSpinGuard>,
    text_cache: Vec<u8>,
    source_cache: Vec<u8>,
    column_cache: Vec<u8>,
    selected_cache: Vec<u8>,
    pwd_cache: Vec<u8>,
    refreshing: bool,
    adjusting_z_order: bool,
}

#[cfg(windows)]
impl EditBoxState {
    fn new(form_id: u32, unit_id: u32, in_design_mode: bool, props: EditBoxProps) -> Self {
        Self {
            hwnd: ptr::null_mut(),
            form_id,
            unit_id,
            in_design_mode,
            props,
            font_handle: ScopedHFont::default(),
            back_brush: ScopedHBrush::default(),
            spin_hwnd: ptr::null_mut(),
            spin_automatic: false,
            spin_reflect: None,
            text_cache: Vec::new(),
            binding: RecordBinding::default(),
        source_cache: Vec::new(),
            column_cache: Vec::new(),
            selected_cache: Vec::new(),
            pwd_cache: Vec::new(),
            refreshing: false,
            adjusting_z_order: false,
        }
    }

    fn rebuild_back_brush(&mut self) {
        let color = ui_common::resolve_back_color(self.props.values[3]);
        self.back_brush.reset(unsafe { w32::CreateSolidBrush(color) });
    }

    fn apply_font(&mut self) {
        if self.hwnd.is_null() || unsafe { w32::IsWindow(self.hwnd) } == 0 {
            return;
        }
        unsafe {
            let mut chosen = w32::GetStockObject(w32::DEFAULT_GUI_FONT);
            self.font_handle
                .reset(ui_common::create_font_from_bytes(&self.props.font));
            if self.font_handle.is_valid() {
                chosen = self.font_handle.get();
            }
            let _ = w32::SendMessageW(self.hwnd, w32::WM_SETFONT, chosen as usize, 1);
        }
    }

    fn sync_text_from_hwnd(&mut self) {
        if !self.hwnd.is_null() && unsafe { w32::IsWindow(self.hwnd) } != 0 {
            self.props.text = unsafe { edk::ui::win32::get_window_text_utf8(self.hwnd) };
        }
    }

    #[inline]
    fn spin_range(&self) -> (i32, i32) {
        let mut low = self.props.values[14] as i32;
        let mut high = self.props.values[15] as i32;
        if low > high {
            core::mem::swap(&mut low, &mut high);
        }
        (low, high)
    }

    fn sync_spin_range(&self) {
        if self.spin_hwnd.is_null() || unsafe { w32::IsWindow(self.spin_hwnd) } == 0 {
            return;
        }
        let (low, high) = self.spin_range();
        unsafe {
            let _ = w32::SendMessageW(
                self.spin_hwnd,
                w32::UDM_SETRANGE32,
                (low as isize) as usize,
                high as isize,
            );
        }
    }

    fn destroy_spin(&mut self) {
        self.spin_reflect = None;
        let h_spin = self.spin_hwnd;
        self.spin_hwnd = ptr::null_mut();
        if !h_spin.is_null() && unsafe { w32::IsWindow(h_spin) } != 0 {
            unsafe {
                let _ = w32::RemoveWindowSubclass(h_spin, spin_subclass_proc, EDIT_SPIN_SUBCLASS_ID);
                let _ = w32::DestroyWindow(h_spin);
            }
        }
    }

    unsafe fn attach_spin_buddy(
        state_ptr: *mut Self,
        h_parent: Handle,
        u_id: u32,
        x: i32,
        y: i32,
        cx: i32,
        cy: i32,
        edit_style: u32,
    ) {
        let (v1, v7, v13) = {
            let s = &*state_ptr;
            (s.props.values[1], s.props.values[7], s.props.values[13])
        };
        if v7 != 0 || v13 == 0 || h_parent.is_null() || w32::IsWindow(h_parent) == 0 {
            return;
        }
        ui_common::ensure_common_controls();
        let spin_ex = if v1 < 2 || v1 == 3 {
            w32::WS_EX_STATICEDGE
        } else {
            0
        };
        let mut spin_style = w32::WS_CHILD | w32::WS_CLIPSIBLINGS;
        if (edit_style & w32::WS_VISIBLE) != 0 {
            spin_style |= w32::WS_VISIBLE;
        }
        let h_spin = ui_common::create_window_utf8(
            spin_ex,
            "msctls_updown32",
            "",
            spin_style,
            x + cx,
            y,
            18,
            cy,
            h_parent,
            (u_id.wrapping_add(1)) as usize as Handle,
        );
        if h_spin.is_null() {
            (*state_ptr).props.values[13] = 0;
            return;
        }
        if w32::SetWindowSubclass(
            h_spin,
            spin_subclass_proc,
            EDIT_SPIN_SUBCLASS_ID,
            state_ptr as usize,
        ) == 0
        {
            let _ = w32::DestroyWindow(h_spin);
            (*state_ptr).props.values[13] = 0;
            return;
        }
        let guard = SendSpinGuard(ChildReflectionGuard::attach(h_spin, h_parent));
        {
            let s = &mut *state_ptr;
            s.spin_hwnd = h_spin;
            s.spin_automatic = v13 == 1;
            s.spin_reflect = Some(guard);
            s.sync_spin_range();
        }
        if (edit_style & w32::WS_DISABLED) != 0 {
            let _ = w32::EnableWindow(h_spin, 0);
        }
        adjust_spin_pos_raw(state_ptr);
    }
}

#[cfg(windows)]
impl Drop for EditBoxState {
    fn drop(&mut self) {
        self.destroy_spin();
    }
}

#[cfg(windows)]
unsafe fn apply_ctlcolor_raw(state_ptr: *mut EditBoxState, hdc: Handle) -> Option<isize> {
    if state_ptr.is_null() || hdc.is_null() {
        return None;
    }
    let s = &*state_ptr;
    if !s.back_brush.is_valid() {
        return None;
    }
    let text_color = s.props.values[2] & 0x00FF_FFFF;
    let back_color = ui_common::resolve_back_color(s.props.values[3]);
    let brush = s.back_brush.get();
    let _ = w32::SetTextColor(hdc, text_color);
    let _ = w32::SetBkColor(hdc, back_color);
    Some(brush as isize)
}

#[cfg(windows)]
unsafe fn adjust_spin_pos_raw(state_ptr: *mut EditBoxState) {
    if state_ptr.is_null() {
        return;
    }
    let (h_edit, h_spin) = {
        let s = &*state_ptr;
        (s.hwnd, s.spin_hwnd)
    };
    if h_spin.is_null()
        || h_edit.is_null()
        || w32::IsWindow(h_spin) == 0
        || w32::IsWindow(h_edit) == 0
    {
        return;
    }
    let h_parent = w32::GetParent(h_edit);
    if h_parent.is_null() || w32::IsWindow(h_parent) == 0 {
        return;
    }
    if w32::GetParent(h_spin) != h_parent {
        let _ = w32::SetParent(h_spin, h_parent);
        if let Some(ref mut g) = (*state_ptr).spin_reflect {
            g.0.check_parent_change();
        }
    }
    let mut rc = w32::RECT::default();
    if w32::GetWindowRect(h_edit, &mut rc) == 0 {
        return;
    }
    let _ = w32::MapWindowPoints(
        ptr::null_mut(),
        h_parent,
        (&mut rc as *mut w32::RECT) as *mut w32::POINT,
        2,
    );
    let _ = w32::MoveWindow(h_spin, rc.right, rc.top, 18, rc.bottom - rc.top, 1);
}

#[cfg(windows)]
unsafe extern "system" fn spin_subclass_proc(
    h_spin: w32::HWND,
    msg: w32::UINT,
    wparam: w32::WPARAM,
    lparam: w32::LPARAM,
    u_id_subclass: w32::UINT_PTR,
    dw_ref_data: w32::DWORD_PTR,
) -> w32::LRESULT {
    if msg == w32::WM_NCDESTROY {
        let _ = w32::RemoveWindowSubclass(h_spin, spin_subclass_proc, u_id_subclass);
        return w32::DefSubclassProc(h_spin, msg, wparam, lparam);
    }

    let owner_ptr = dw_ref_data as *mut EditBoxState;
    if owner_ptr.is_null() {
        return w32::DefSubclassProc(h_spin, msg, wparam, lparam);
    }

    if msg == ui_common::reflect_msg(w32::WM_NOTIFY) && lparam != 0 {
        let nm = &*(lparam as *const w32::NMHDR);
        if nm.code == w32::UDN_DELTAPOS {
            ui_common::mark_reflected_handled(h_spin, msg);
            let (buddy_hwnd, automatic, in_design, form_id, unit_id, low, high) = {
                let s = &*owner_ptr;
                let (lo, hi) = s.spin_range();
                (
                    s.hwnd,
                    s.spin_automatic,
                    s.in_design_mode,
                    s.form_id,
                    s.unit_id,
                    lo,
                    hi,
                )
            };
            if buddy_hwnd.is_null()
                || w32::IsWindow(buddy_hwnd) == 0
                || w32::IsWindowEnabled(buddy_hwnd) == 0
                || ((w32::get_window_long_ptr(buddy_hwnd, w32::GWL_STYLE) as u32)
                    & w32::WS_VISIBLE)
                    == 0
            {
                return 0;
            }
            let ud = &*(lparam as *const w32::NMUPDOWN);
            let step: i32 = if ud.iDelta >= 0 { 1 } else { -1 };

            if !automatic {
                if !in_design {
                    let _ = ui_common::fire_unit_event_full(form_id, unit_id, 1, &[step]);
                }
                return 0;
            }

            let cur_text = edk::ui::win32::get_window_text_utf8(buddy_hwnd);
            let mut next = value::parse_text_to_i64(&cur_text).saturating_add(step as i64);
            if next < (low as i64) || next > (high as i64) {
                next = if step > 0 { low as i64 } else { high as i64 };
            }
            let new_text = next.to_string();
            (*owner_ptr).props.text = new_text.clone();
            let _ = edk::ui::win32::set_window_text_utf8(buddy_hwnd, &new_text);
            if w32::IsWindow(buddy_hwnd) != 0 {
                let _ = w32::SendMessageW(buddy_hwnd, w32::EM_SETSEL, 0, -1);
                let _ = w32::SendMessageW(buddy_hwnd, EM_SCROLLCARET, 0, 0);
                let _ = w32::SetFocus(buddy_hwnd);
            }
            return 0;
        }
    }

    if ui_common::is_reflected_msg(msg) {
        let orig = ui_common::unreflect_msg(msg);
        if (w32::WM_CTLCOLORMSGBOX..=w32::WM_CTLCOLORSTATIC).contains(&orig) {
            if let Some(lr) = apply_ctlcolor_raw(owner_ptr, wparam as Handle) {
                ui_common::mark_reflected_handled(h_spin, msg);
                return lr;
            }
        }
    }

    w32::DefSubclassProc(h_spin, msg, wparam, lparam)
}

#[cfg(windows)]
unsafe fn edit_msg_handler(
    state_ptr: *mut c_void,
    hwnd: Handle,
    msg: u32,
    wparam: usize,
    lparam: isize,
) -> Option<isize> {
    let state = state_ptr as *mut EditBoxState;
    if state.is_null() {
        return None;
    }

    if msg == data_src::WM_BOUND_RECORD_CHANGED {
        if let Some(text) = (*state).binding.text(&(*state).props.column) {
            let was_refreshing = (*state).refreshing;
            (*state).refreshing = true;
            edk::ui::win32::set_window_text_utf8(hwnd, &text);
            (*state).refreshing = was_refreshing;
        }
        return Some(0);
    }
    if msg == ui_common::reflect_msg(w32::WM_COMMAND) {
        let notify_code = edk::ui::win32::hiword(wparam);
        if notify_code == w32::EN_CHANGE {
            let (refreshing, in_design, form_id, unit_id) = {
                let s = &*state;
                (s.refreshing, s.in_design_mode, s.form_id, s.unit_id)
            };
            if !refreshing && !in_design {
                let _ = ui_common::fire_unit_event_full(form_id, unit_id, 0, &[]);
            }
            return Some(0);
        }
        if notify_code == w32::EN_KILLFOCUS {
            let (refreshing, in_design, mode) = {
                let s = &*state;
                (s.refreshing, s.in_design_mode, s.props.values[10])
            };
            if !in_design && !refreshing && !hwnd.is_null() && w32::IsWindow(hwnd) != 0 {
                let cur = edk::ui::win32::get_window_text_utf8(hwnd);
                if let Some(converted) = convert_text_for_mode(mode, &cur) {
                    let mut start: u32 = 0;
                    let _ = w32::SendMessageW(
                        hwnd,
                        w32::EM_GETSEL,
                        (&mut start as *mut u32) as usize,
                        0,
                    );
                    (*state).props.text = converted.clone();
                    let _ = edk::ui::win32::set_window_text_utf8(hwnd, &converted);
                    if w32::IsWindow(hwnd) != 0 {
                        let _ = w32::SendMessageW(
                            hwnd,
                            w32::EM_SETSEL,
                            start as usize,
                            start as isize,
                        );
                        let _ = w32::SendMessageW(hwnd, EM_SCROLLCARET, 0, 0);
                    }
                }
            }
            return Some(0);
        }
        return None;
    }

    if ui_common::is_reflected_msg(msg) {
        let orig = ui_common::unreflect_msg(msg);
        if (w32::WM_CTLCOLORMSGBOX..=w32::WM_CTLCOLORSTATIC).contains(&orig) {
            return apply_ctlcolor_raw(state, wparam as Handle);
        }
        return None;
    }

    match msg {
        w32::WM_CHAR => {
            let (in_design, mode) = {
                let s = &*state;
                (s.in_design_mode, s.props.values[10])
            };
            if !in_design {
                let ch = wparam as u32;
                if ch >= 0x20 {
                    let digit = (b'0' as u32..=b'9' as u32).contains(&ch);
                    if mode == 5 && !digit {
                        return Some(0);
                    }
                    if (mode == 3 || (6..=8).contains(&mode)) && !digit && ch != (b'-' as u32) {
                        return Some(0);
                    }
                    if (mode == 4 || mode == 9 || mode == 10)
                        && !digit
                        && ch != (b'-' as u32)
                        && ch != (b'.' as u32)
                    {
                        return Some(0);
                    }
                }
            }
            None
        }
        w32::WM_SIZE | w32::WM_MOVE => {
            let lr = w32::DefSubclassProc(hwnd, msg, wparam, lparam);
            adjust_spin_pos_raw(state);
            Some(lr)
        }
        WM_WINDOWPOSCHANGED => {
            let lr = w32::DefSubclassProc(hwnd, msg, wparam, lparam);
            let (h_spin, already) = {
                let s = &*state;
                (s.spin_hwnd, s.adjusting_z_order)
            };
            if !h_spin.is_null() && w32::IsWindow(h_spin) != 0 && !already {
                (*state).adjusting_z_order = true;
                let zflags = w32::SWP_NOSIZE | w32::SWP_NOMOVE | w32::SWP_NOACTIVATE;
                let _ = w32::SetWindowPos(h_spin, hwnd, 0, 0, 0, 0, zflags);
                let _ = w32::SetWindowPos(hwnd, h_spin, 0, 0, 0, 0, zflags);
                adjust_spin_pos_raw(state);
                (*state).adjusting_z_order = false;
            }
            Some(lr)
        }
        w32::WM_SHOWWINDOW => {
            let h_spin = (*state).spin_hwnd;
            if !h_spin.is_null() && w32::IsWindow(h_spin) != 0 {
                let _ = w32::ShowWindow(
                    h_spin,
                    if wparam != 0 {
                        w32::SW_SHOWNA
                    } else {
                        w32::SW_HIDE
                    },
                );
            }
            None
        }
        WM_ENABLE => {
            let h_spin = (*state).spin_hwnd;
            if !h_spin.is_null() && w32::IsWindow(h_spin) != 0 {
                let _ = w32::EnableWindow(h_spin, if wparam != 0 { 1 } else { 0 });
            }
            None
        }
        w32::WM_DESTROY => {
            (*state).destroy_spin();
            None
        }
        0x806F | 0x8076 => Some(0),
        _ => None,
    }
}

#[cfg(windows)]
unsafe fn edit_wants_dialog_key(state_ptr: *mut c_void, vk: u32) -> bool {
    if state_ptr.is_null() {
        return false;
    }
    let s = &*(state_ptr as *const EditBoxState);
    (vk as usize) == w32::VK_RETURN && s.props.values[7] == 1
}

#[cfg(windows)]
unsafe fn edit_on_nc_destroy(state_ptr: *mut c_void, _hwnd: Handle) {
    if !state_ptr.is_null() {
        (*(state_ptr as *mut EditBoxState)).destroy_spin();
    }
}

// EDK Unit Interface Callbacks

#[allow(clippy::too_many_arguments)]
unsafe extern "system" fn create_edit_box(
    p_all_data: *mut u8,
    n_all_data_size: i32,
    dw_style: u32,
    h_parent: Handle,
    u_id: u32,
    _h_menu: Handle,
    x: i32,
    y: i32,
    cx: i32,
    cy: i32,
    dw_win_form_id: u32,
    dw_unit_id: u32,
    _h_wnd: Handle,
    bl_in_design_mode: Bool,
) -> HUnit {
    #[cfg(windows)]
    {
        let mut props = EditBoxProps::default();
        if !props.load_raw(p_all_data, n_all_data_size) {
            return 0;
        }
        let v = props.values;
        let mut style = dw_style | w32::WS_CHILD | w32::WS_CLIPSIBLINGS;
        if v[5] == 0 {
            style |= w32::ES_NOHIDESEL;
        }
        if v[7] == 1 {
            style |= w32::ES_MULTILINE | w32::ES_AUTOVSCROLL | w32::ES_WANTRETURN;
            if v[8] == 1 || v[8] == 3 {
                style |= w32::WS_HSCROLL | w32::ES_AUTOHSCROLL;
            }
            if v[8] == 2 || v[8] == 3 {
                style |= w32::WS_VSCROLL;
            }
        } else {
            style |= w32::ES_AUTOHSCROLL;
        }
        if v[9] == 1 {
            style |= w32::ES_CENTER;
        } else if v[9] == 2 {
            style |= w32::ES_RIGHT;
        }
        if v[10] == 1 {
            style |= w32::ES_READONLY;
        } else if v[10] == 2 {
            style |= w32::ES_PASSWORD;
        }
        if v[12] == 1 {
            style |= w32::ES_LOWERCASE;
        } else if v[12] == 2 {
            style |= w32::ES_UPPERCASE;
        }

        let in_design = bl_in_design_mode != 0;
        let mut state = Box::new(EditBoxState::new(dw_win_form_id, dw_unit_id, in_design, props));
        state.rebuild_back_brush();

        let hwnd = ui_common::create_window_utf8(
            0,
            "Edit",
            &state.props.text,
            style,
            x,
            y,
            cx,
            cy,
            h_parent,
            u_id as usize as Handle,
        );
        if hwnd.is_null() {
            return 0;
        }
        state.hwnd = hwnd;
        state.binding = RecordBinding::new(hwnd, dw_win_form_id, in_design, &state.props.source);
        state.apply_font();

        let _ = w32::SendMessageW(hwnd, w32::EM_LIMITTEXT, v[6] as usize, 0);
        if v[10] == 2 {
            let _ = w32::SendMessageW(
                hwnd,
                w32::EM_SETPASSWORDCHAR,
                state.props.password_char as usize,
                0,
            );
        }

        let hunit = ui_host::register_native_unit(
            hwnd,
            h_parent,
            dw_win_form_id,
            dw_unit_id,
            in_design,
            kind_tag::EDIT_BOX,
            state,
            Some(edit_msg_handler),
            Some(edit_wants_dialog_key),
            Some(edit_on_nc_destroy),
        );
        if hunit == 0 {
            let _ = w32::DestroyWindow(hwnd);
            return 0;
        }

        let state_ptr = ui_host::find_unit_state_ptr(hunit, kind_tag::EDIT_BOX) as *mut EditBoxState;
        if !state_ptr.is_null() {
            EditBoxState::attach_spin_buddy(state_ptr, h_parent, u_id, x, y, cx, cy, style);
            let _ = w32::SendMessageW(
                hwnd,
                w32::EM_SETSEL,
                v[16] as usize,
                (v[16].wrapping_add(v[17])) as isize,
            );
            let _ = w32::SendMessageW(hwnd, EM_SCROLLCARET, 0, 0);
            ui_common::apply_control_border(hwnd, v[1] as i32);
            adjust_spin_pos_raw(state_ptr);
        }
        hunit
    }
    #[cfg(not(windows))]
    {
        let _ = (
            p_all_data,
            n_all_data_size,
            dw_style,
            h_parent,
            u_id,
            x,
            y,
            cx,
            cy,
            dw_win_form_id,
            dw_unit_id,
            bl_in_design_mode,
        );
        0
    }
}

unsafe extern "system" fn property_update_ui_edit_box(hunit: HUnit, index: i32) -> Bool {
    #[cfg(windows)]
    {
        ui_host::with_unit_state::<EditBoxState, Bool>(hunit, kind_tag::EDIT_BOX, |s| {
            let v = s.props.values;
            let enabled = match index {
                8 => v[7] == 1,                 // 滚动条 (multiline only)
                11 => v[10] == 2,               // 密码遮盖字符 (password mode only)
                13 => v[7] == 0,                // 调节器方式 (single-line only)
                14 | 15 => v[7] == 0 && v[13] == 1, // 调节器底/上限值
                _ => true,
            };
            if enabled { 1 } else { 0 }
        })
        .unwrap_or(0)
    }
    #[cfg(not(windows))]
    {
        let _ = (hunit, index);
        0
    }
}

unsafe extern "system" fn get_property_data_edit_box(
    hunit: HUnit,
    index: i32,
    out: *mut UnitPropertyValue,
) -> Bool {
    #[cfg(windows)]
    {
        if out.is_null() || !(0..=20).contains(&index) {
            return 0;
        }
        ui_host::with_unit_state::<EditBoxState, Bool>(hunit, kind_tag::EDIT_BOX, |s| {
            match index {
                0 => {
                    if !s.in_design_mode {
                        s.sync_text_from_hwnd();
                    }
                    (*out).text = ui_common::write_cstring_cache(&mut s.text_cache, &s.props.text);
                }
                4 => {
                    (*out).data = UnitPropertyBinary {
                        data: if s.props.font.is_empty() {
                            ptr::null_mut()
                        } else {
                            s.props.font.as_mut_ptr()
                        },
                        data_size: s.props.font.len() as i32,
                    };
                }
                11 => {
                    (*out).text =
                        encode_bmp_codepoint_utf8(s.props.password_char, &mut s.pwd_cache);
                }
                16 | 17 if !s.in_design_mode => {
                    let (mut first, mut last): (u32, u32) = (0, 0);
                    if !s.hwnd.is_null() && w32::IsWindow(s.hwnd) != 0 {
                        let _ = w32::SendMessageW(
                            s.hwnd,
                            w32::EM_GETSEL,
                            (&mut first as *mut u32) as usize,
                            (&mut last as *mut u32) as isize,
                        );
                    }
                    (*out).int_val = if index == 16 {
                        first as i32
                    } else {
                        last.saturating_sub(first) as i32
                    };
                }
                18 => {
                    let (mut first, mut last): (u32, u32) = (0, 0);
                    let mut sel_str = String::new();
                    if !s.hwnd.is_null() && w32::IsWindow(s.hwnd) != 0 {
                        let _ = w32::SendMessageW(
                            s.hwnd,
                            w32::EM_GETSEL,
                            (&mut first as *mut u32) as usize,
                            (&mut last as *mut u32) as isize,
                        );
                        if last > first {
                            let wlen = w32::GetWindowTextLengthW(s.hwnd);
                            if wlen > 0 {
                                let mut wbuf = vec![0u16; (wlen as usize) + 1];
                                let got =
                                    w32::GetWindowTextW(s.hwnd, wbuf.as_mut_ptr(), wlen + 1);
                                if got > 0 && (first as usize) < (got as usize) {
                                    let end = (last as usize).min(got as usize);
                                    sel_str = edk::ui::from_wide(&wbuf[first as usize..end]);
                                }
                            }
                        }
                    }
                    (*out).text =
                        ui_common::write_cstring_cache(&mut s.selected_cache, &sel_str);
                }
                19 => {
                    (*out).text =
                        ui_common::write_cstring_cache(&mut s.source_cache, &s.props.source);
                }
                20 => {
                    (*out).text =
                        ui_common::write_cstring_cache(&mut s.column_cache, &s.props.column);
                }
                _ => {
                    (*out).int_val = s.props.values[index as usize] as i32;
                }
            }
            1
        })
        .unwrap_or(0)
    }
    #[cfg(not(windows))]
    {
        let _ = (hunit, index, out);
        0
    }
}

unsafe extern "system" fn notify_property_changed_edit_box(
    hunit: HUnit,
    index: i32,
    val: *mut UnitPropertyValue,
    tip: *mut *mut c_char,
) -> Bool {
    if !tip.is_null() {
        *tip = ptr::null_mut();
    }
    #[cfg(windows)]
    {
        if val.is_null() || !(0..=20).contains(&index) {
            return 0;
        }
        let state_ptr = ui_host::find_unit_state_ptr(hunit, kind_tag::EDIT_BOX) as *mut EditBoxState;
        if state_ptr.is_null() {
            return 0;
        }
        let prop_val = &*val;
        match index {
            0 => {
                let text = ui_common::cstr_to_string(prop_val.text);
                let (hwnd, in_design, form_id, unit_id) = {
                    let s = &mut *state_ptr;
                    s.props.text = text.clone();
                    s.refreshing = true;
                    (s.hwnd, s.in_design_mode, s.form_id, s.unit_id)
                };
                let _ = edk::ui::win32::set_window_text_utf8(hwnd, &text);
                (*state_ptr).refreshing = false;
                if !in_design {
                    let _ = ui_common::fire_unit_event_full(form_id, unit_id, 0, &[]);
                }
            }
            1 => {
                let border = prop_val.int_val.clamp(0, 5) as u32;
                let (hwnd, h_spin) = {
                    let s = &mut *state_ptr;
                    s.props.values[1] = border;
                    (s.hwnd, s.spin_hwnd)
                };
                ui_common::apply_control_border(hwnd, border as i32);
                if !h_spin.is_null() && w32::IsWindow(h_spin) != 0 {
                    ui_common::modify_ex_style(
                        h_spin,
                        w32::WS_EX_STATICEDGE,
                        if border < 2 || border == 3 {
                            w32::WS_EX_STATICEDGE
                        } else {
                            0
                        },
                        w32::SWP_FRAMECHANGED,
                    );
                    adjust_spin_pos_raw(state_ptr);
                }
            }
            2 => {
                let hwnd = {
                    let s = &mut *state_ptr;
                    s.props.values[2] = prop_val.color;
                    s.hwnd
                };
                if !hwnd.is_null() {
                    let _ = w32::InvalidateRect(hwnd, ptr::null(), 1);
                }
            }
            3 => {
                let hwnd = {
                    let s = &mut *state_ptr;
                    s.props.values[3] = prop_val.color;
                    s.rebuild_back_brush();
                    s.hwnd
                };
                if !hwnd.is_null() {
                    let _ = w32::RedrawWindow(
                        hwnd,
                        ptr::null(),
                        ptr::null_mut(),
                        w32::RDW_INVALIDATE | w32::RDW_ERASE | w32::RDW_FRAME,
                    );
                }
            }
            4 => {
                let ok = {
                    let s = &mut *state_ptr;
                    ui_common::set_blob_from_prop(&mut s.props.font, prop_val)
                };
                if !ok {
                    return 0;
                }
                (*state_ptr).apply_font();
            }
            5 | 7 | 8 | 9 | 12 | 13 => {
                let n = if index >= 8 {
                    prop_val.int_val.clamp(0, if index == 8 { 3 } else { 2 }) as u32
                } else if prop_val.int_val != 0 {
                    1
                } else {
                    0
                };
                let s = &mut *state_ptr;
                let changed = s.props.values[index as usize] != n;
                s.props.values[index as usize] = n;
                return if changed && (index != 5 || !s.in_design_mode) {
                    1
                } else {
                    0
                };
            }
            6 => {
                let lim = prop_val.int_val.max(0) as u32;
                let hwnd = {
                    let s = &mut *state_ptr;
                    s.props.values[6] = lim;
                    s.hwnd
                };
                if !hwnd.is_null() {
                    let _ = w32::SendMessageW(hwnd, w32::EM_LIMITTEXT, lim as usize, 0);
                }
            }
            10 => {
                let mode = prop_val.int_val.clamp(0, 11) as u32;
                let (hwnd, pwd_ch) = {
                    let s = &mut *state_ptr;
                    s.props.values[10] = mode;
                    (s.hwnd, s.props.password_char)
                };
                if !hwnd.is_null() {
                    let _ = w32::SendMessageW(
                        hwnd,
                        w32::EM_SETREADONLY,
                        if mode == 1 { 1 } else { 0 },
                        0,
                    );
                    let _ = w32::SendMessageW(
                        hwnd,
                        w32::EM_SETPASSWORDCHAR,
                        if mode == 2 { pwd_ch as usize } else { 0 },
                        0,
                    );
                    let _ = w32::InvalidateRect(hwnd, ptr::null(), 1);
                }
            }
            11 => {
                if !prop_val.text.is_null() {
                    let text = ui_common::cstr_to_string(prop_val.text);
                    let cp = decode_first_bmp_codepoint(&text);
                    let (hwnd, mode) = {
                        let s = &mut *state_ptr;
                        s.props.password_char = cp;
                        (s.hwnd, s.props.values[10])
                    };
                    if mode == 2 && !hwnd.is_null() {
                        let _ = w32::SendMessageW(hwnd, w32::EM_SETPASSWORDCHAR, cp as usize, 0);
                        let _ = w32::InvalidateRect(hwnd, ptr::null(), 1);
                    }
                }
            }
            14 | 15 => {
                let s = &mut *state_ptr;
                s.props.values[index as usize] = prop_val.int_val as u32;
                s.sync_spin_range();
            }
            16 | 17 => {
                let (hwnd, in_design) = {
                    let s = &*state_ptr;
                    (s.hwnd, s.in_design_mode)
                };
                let wlen = if !hwnd.is_null() && w32::IsWindow(hwnd) != 0 {
                    w32::GetWindowTextLengthW(hwnd).max(0) as u32
                } else {
                    0
                };
                let (sel_start, sel_len) = if prop_val.int_val == -1 {
                    let st = if index == 16 { wlen } else { 0 };
                    let ln = if index == 17 { wlen } else { 0 };
                    let s = &mut *state_ptr;
                    s.props.values[16] = st;
                    s.props.values[17] = ln;
                    (st, ln)
                } else {
                    if !in_design && !hwnd.is_null() && w32::IsWindow(hwnd) != 0 {
                        let (mut first, mut last): (u32, u32) = (0, 0);
                        let _ = w32::SendMessageW(
                            hwnd,
                            w32::EM_GETSEL,
                            (&mut first as *mut u32) as usize,
                            (&mut last as *mut u32) as isize,
                        );
                        let s = &mut *state_ptr;
                        s.props.values[16] = first;
                        s.props.values[17] = last.saturating_sub(first);
                    }
                    let s = &mut *state_ptr;
                    s.props.values[index as usize] = prop_val.int_val.max(0) as u32;
                    (s.props.values[16], s.props.values[17])
                };
                if !hwnd.is_null() {
                    let _ = w32::SendMessageW(
                        hwnd,
                        w32::EM_SETSEL,
                        sel_start as usize,
                        sel_start.wrapping_add(sel_len) as isize,
                    );
                    let _ = w32::SendMessageW(hwnd, EM_SCROLLCARET, 0, 0);
                }
            }
            18 => {
                let hwnd = (*state_ptr).hwnd;
                if !prop_val.text.is_null() && !hwnd.is_null() {
                    let rep = ui_common::cstr_to_string(prop_val.text);
                    let wide = edk::ui::to_wide_nul(&rep);
                    let _ = w32::SendMessageW(
                        hwnd,
                        w32::EM_REPLACESEL,
                        0,
                        wide.as_ptr() as isize,
                    );
                }
            }
            19 => {
                (*state_ptr).props.source = ui_common::cstr_to_string(prop_val.text);
                (*state_ptr).binding.set_source(&(*state_ptr).props.source);
            }
            20 => {
                (*state_ptr).props.column = ui_common::cstr_to_string(prop_val.text);
                (*state_ptr).binding.refresh();
            }
            _ => {}
        }
        0
    }
    #[cfg(not(windows))]
    {
        let _ = (hunit, index, val);
        0
    }
}

unsafe extern "system" fn get_all_property_data_edit_box(hunit: HUnit) -> Handle {
    #[cfg(windows)]
    {
        ui_host::with_unit_state::<EditBoxState, Handle>(hunit, kind_tag::EDIT_BOX, |s| {
            if !s.in_design_mode {
                s.sync_text_from_hwnd();
            }
            let mut wr = PropWriter::new();
            s.props.save(&mut wr);
            wr.to_hglobal(None)
        })
        .unwrap_or(ptr::null_mut())
    }
    #[cfg(not(windows))]
    {
        let _ = hunit;
        ptr::null_mut()
    }
}

unsafe extern "system" fn is_need_this_key_edit_box(hunit: HUnit, key: u16) -> Bool {
    #[cfg(windows)]
    {
        ui_host::with_unit_state::<EditBoxState, Bool>(hunit, kind_tag::EDIT_BOX, |s| {
            if (key as usize) == w32::VK_RETURN && s.props.values[7] == 1 {
                1
            } else {
                0
            }
        })
        .unwrap_or(0)
    }
    #[cfg(not(windows))]
    {
        let _ = (hunit, key);
        0
    }
}

unsafe extern "system" fn lang_cnv_edit_box(
    p_all_data: *mut u8,
    pn_all_data_size: *mut i32,
    fn_cnv: Option<PfnCnv>,
    n_param: isize,
) -> Handle {
    #[cfg(windows)]
    {
        if pn_all_data_size.is_null() || fn_cnv.is_none() {
            return ptr::null_mut();
        }
        let mut p = EditBoxProps::default();
        if !p.load_raw(p_all_data, *pn_all_data_size) {
            return ptr::null_mut();
        }
        ui_common::apply_lang_cnv_string(&mut p.text, fn_cnv, n_param);
        ui_common::apply_lang_cnv_font(&mut p.font, fn_cnv, n_param);
        ui_common::apply_lang_cnv_string(&mut p.source, fn_cnv, n_param);
        ui_common::apply_lang_cnv_string(&mut p.column, fn_cnv, n_param);
        let mut wr = PropWriter::new();
        p.save(&mut wr);
        wr.to_hglobal(Some(&mut *pn_all_data_size))
    }
    #[cfg(not(windows))]
    {
        let _ = (p_all_data, pn_all_data_size, fn_cnv, n_param);
        ptr::null_mut()
    }
}

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = EditBox,
    |id| {
        #[cfg(windows)]
        {
            match id {
                InterfaceId::CREATE_UNIT => Some(core::mem::transmute::<PfnCreateUnit, PfnInterface>(create_edit_box)),
                InterfaceId::PROPERTY_UPDATE_UI => Some(core::mem::transmute::<PfnPropertyUpdateUi, PfnInterface>(property_update_ui_edit_box)),
                InterfaceId::NOTIFY_PROPERTY_CHANGED => Some(core::mem::transmute::<PfnNotifyPropertyChanged, PfnInterface>(notify_property_changed_edit_box)),
                InterfaceId::GET_ALL_PROPERTY_DATA => Some(core::mem::transmute::<PfnGetAllPropertyData, PfnInterface>(get_all_property_data_edit_box)),
                InterfaceId::GET_PROPERTY_DATA => Some(core::mem::transmute::<PfnGetPropertyData, PfnInterface>(get_property_data_edit_box)),
                InterfaceId::IS_NEED_THIS_KEY => Some(core::mem::transmute::<PfnIsNeedThisKey, PfnInterface>(is_need_this_key_edit_box)),
                InterfaceId::LANG_CNV => Some(core::mem::transmute::<PfnLangCnv, PfnInterface>(lang_cnv_edit_box)),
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

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(4);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("编辑框"),
    eg_name: edk::cstr!("EditBox"),
    explain: core::ptr::null(),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 261,
    event_count: 2,
    event_begin: EVENTS.as_ptr(),
    property_count: 29,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};

#[cfg(all(test, windows))]
mod tests {
    use super::*;

    fn make_test_logfont_a(height: i32, face: &str) -> Vec<u8> {
        let mut lf = vec![0u8; 60];
        lf[0..4].copy_from_slice(&height.to_le_bytes());
        lf[16..20].copy_from_slice(&700i32.to_le_bytes());
        let b = face.as_bytes();
        let n = b.len().min(31);
        lf[28..28 + n].copy_from_slice(&b[..n]);
        lf
    }

    #[test]
    fn edit_box_props_wire_v1_v2_and_convert() {
        // 1. CPIEdit v2 round-trip including BMP U+25CF '●'
        let mut p = EditBoxProps::default();
        p.text = "测试UTF8🚀".to_owned();
        p.source = "DS1".to_owned();
        p.column = "Col1".to_owned();
        p.font = make_test_logfont_a(-16, "Microsoft YaHei");
        p.values[1] = 3;
        p.values[2] = 0x0011_2233;
        p.values[3] = 0x00EE_DDCC;
        p.values[6] = 64;
        p.values[10] = 2;
        p.password_char = decode_first_bmp_codepoint("●");
        p.values[14] = (-10i32) as u32;
        p.values[15] = 250;

        let mut wr = PropWriter::new();
        p.save(&mut wr);
        let bytes = wr.into_bytes();
        // Exact CPIEdit v2 byte length: 4(ver) + 15*4(vals excl. 4 & 11) + 2(pwd_u16)
        // + 4+font + 4+text + 4+source + 4+column
        let expected_v2_len =
            66 + (4 + p.font.len()) + (4 + p.text.len()) + (4 + p.source.len()) + (4 + p.column.len());
        assert_eq!(bytes.len(), expected_v2_len);

        let mut p2 = EditBoxProps::default();
        assert!(unsafe { p2.load_raw(bytes.as_ptr(), bytes.len() as i32) });
        assert_eq!(p2.text, p.text);
        assert_eq!(p2.source, p.source);
        assert_eq!(p2.column, p.column);
        assert_eq!(p2.font, p.font);
        assert_eq!(p2.values, p.values);
        assert_eq!(p2.password_char, 0x25CF);

        // 2. Synthetic CPIEdit v1 payload (no source/column trailing strings)
        let mut v1 = PropWriter::new();
        v1.write_u32(1);
        for idx in 1..=17 {
            if idx == 4 {
                continue;
            }
            if idx == 11 {
                v1.write_u16(b'#' as u16);
            } else if idx == 1 {
                v1.write_u32(2);
            } else {
                v1.write_u32(0);
            }
        }
        v1.write_blob(&[]);
        v1.write_string("LegacyV1");
        let v1_bytes = v1.into_bytes();
        assert_eq!(v1_bytes.len(), 66 + 4 + (4 + "LegacyV1".len()));
        let mut pv1 = EditBoxProps::default();
        assert!(unsafe { pv1.load_raw(v1_bytes.as_ptr(), v1_bytes.len() as i32) });
        assert_eq!(pv1.text, "LegacyV1");
        assert_eq!(pv1.values[1], 2);
        assert_eq!(pv1.password_char, b'#' as u16);
        assert!(pv1.source.is_empty());

        // 3. EN_KILLFOCUS numeric & datetime normalization
        assert_eq!(convert_text_for_mode(5, "999").as_deref(), Some("255"));
        assert_eq!(convert_text_for_mode(6, "99999").as_deref(), Some("32767"));
        assert_eq!(
            convert_text_for_mode(6, "-99999").as_deref(),
            Some("-32768")
        );
        assert_eq!(
            convert_text_for_mode(7, "999999999999").as_deref(),
            Some("2147483647")
        );
        assert_eq!(
            convert_text_for_mode(8, "0001234567890123").as_deref(),
            Some("1234567890123")
        );
        assert_eq!(convert_text_for_mode(9, "003.50").as_deref(), Some("3.5"));
        assert_eq!(convert_text_for_mode(10, "0").as_deref(), Some(""));
        assert_eq!(convert_text_for_mode(11, "not_a_date").as_deref(), Some(""));
        assert_eq!(
            convert_text_for_mode(11, "2026-12-07").as_deref(),
            Some("2026年12月7日")
        );
    }

}
