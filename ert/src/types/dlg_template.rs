//! 数据类型 54「对话框模板」 (`DialogTemplate`, `0x0001_0037`) — Win32 原生内存对话框模板类。
//! 直接封装 Win32 `DLGTEMPLATE` 内存构造 + `DialogBoxIndirectParamW` / `CreateDialogIndirectParamW`：

use core::ffi::c_void;
use core::ptr;
use std::collections::{HashMap, HashSet};
use std::sync::{Arc, Mutex, OnceLock};

use edk::abi::*;

use crate::runtime::value;

pub const DLG_TPL_DATA_TYPE: u32 = 0x0001_0037;
pub const DLG_TPL_CMD_OS: CommandState = CommandState(CommandState::OS_WIN.raw());

/// 勾选列表框状态被用户改变时，通过 `WM_COMMAND` 发往对话框回调的高 16 位通知码 (`HIWORD(wParam)`)。
pub const LBN_CHKCHANGE: u32 = 0x8001;

static ELEMENTS: [LibDataTypeElement; 1] = [edk::edk_struct_field!(
    "句柄",
    "handle",
    SDT_PTR,
    "内部对话框模板对象句柄",
    ElementState::HIDDEN,
    0
)];

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(54);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("对话框模板"),
    eg_name: edk::cstr!("DialogTemplate"),
    explain: edk::cstr!(
        "Win32 原生内存对话框模板（包装 DLGTEMPLATE 与 DialogBoxIndirectParamW / CreateDialogIndirectParamW），支持按 DLU 坐标动态构建或直接载入二进制模板字节集，内置自绘勾选列表框与 UTF-8 控件文本读写，兼容 Tab/Enter/Esc 与助记键。"
    ),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 0,
    event_count: 0,
    event_begin: ptr::null(),
    property_count: 0,
    property_begin: ptr::null(),
    get_interface: None,
    element_count: 1,
    element_begin: ELEMENTS.as_ptr(),
};

// 1. 内存 DLGTEMPLATE 数据模型与句柄表（RAII 引用计数）

const DS_SETFONT: u32 = 0x0000_0040;
const DS_MODALFRAME: u32 = 0x0000_0080;
const DS_CENTER: u32 = 0x0000_0800;
const WS_POPUP: u32 = 0x8000_0000;
const WS_CAPTION: u32 = 0x00C0_0000;
const WS_SYSMENU: u32 = 0x0008_0000;
const WS_CHILD: u32 = 0x4000_0000;
const WS_VISIBLE: u32 = 0x1000_0000;
const WS_TABSTOP: u32 = 0x0001_0000;
const WS_GROUP: u32 = 0x0002_0000;
const WS_VSCROLL: u32 = 0x0020_0000;
const WS_HSCROLL: u32 = 0x0010_0000;
const WS_BORDER: u32 = 0x0080_0000;

pub const DEFAULT_DLG_STYLE: u32 = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME | DS_CENTER | DS_SETFONT;

#[derive(Clone, Debug)]
struct DlgItemSpec {
    id: u16,
    class_name: String,
    text: String,
    x: i16,
    y: i16,
    cx: i16,
    cy: i16,
    style: u32,
    ex_style: u32,
}

#[derive(Clone, Debug)]
struct DlgTemplateState {
    title: String,
    width: i16,
    height: i16,
    font_name: String,
    font_size: u16,
    style: u32,
    ex_style: u32,
    items: Vec<DlgItemSpec>,
    raw_override: Option<Vec<u8>>,
    check_list_ids: HashSet<u16>,
}

impl Default for DlgTemplateState {
    fn default() -> Self {
        Self {
            title: String::new(),
            width: 240,
            height: 160,
            font_name: "宋体".to_owned(),
            font_size: 9,
            style: DEFAULT_DLG_STYLE,
            ex_style: 0,
            items: Vec::new(),
            raw_override: None,
            check_list_ids: HashSet::new(),
        }
    }
}

impl DlgTemplateState {
    fn to_bytes(&self) -> Vec<u8> {
        if let Some(raw) = &self.raw_override {
            return raw.clone();
        }
        let mut buf = Vec::with_capacity(256 + self.items.len() * 64);
        let has_font = !self.font_name.is_empty() && self.font_size > 0;
        let style = if has_font {
            self.style | DS_SETFONT
        } else {
            self.style & !DS_SETFONT
        };

        // DLGTEMPLATE (18 bytes)
        push_u32(&mut buf, style);
        push_u32(&mut buf, self.ex_style);
        push_u16(&mut buf, self.items.len().min(u16::MAX as usize) as u16);
        push_i16(&mut buf, 0);
        push_i16(&mut buf, 0);
        push_i16(&mut buf, self.width);
        push_i16(&mut buf, self.height);

        // menu = 0, class = 0, title = UTF-16LE NUL
        push_u16(&mut buf, 0);
        push_u16(&mut buf, 0);
        push_wide_nul(&mut buf, &self.title);

        if has_font {
            push_u16(&mut buf, self.font_size);
            push_wide_nul(&mut buf, &self.font_name);
        }

        for item in &self.items {
            // Every DLGITEMTEMPLATE must be DWORD-aligned
            while buf.len() % 4 != 0 {
                buf.push(0);
            }
            push_u32(&mut buf, item.style);
            push_u32(&mut buf, item.ex_style);
            push_i16(&mut buf, item.x);
            push_i16(&mut buf, item.y);
            push_i16(&mut buf, item.cx);
            push_i16(&mut buf, item.cy);
            push_u16(&mut buf, item.id);

            // Standard predefined Win32 control atom ordinals vs custom class name
            if let Some(ord) = standard_class_ordinal(&item.class_name) {
                push_u16(&mut buf, 0xFFFF);
                push_u16(&mut buf, ord);
            } else {
                push_wide_nul(&mut buf, &item.class_name);
            }
            push_wide_nul(&mut buf, &item.text);
            push_u16(&mut buf, 0); // creation data bytes = 0
        }
        buf
    }
}

#[inline]
fn push_u16(buf: &mut Vec<u8>, v: u16) {
    buf.extend_from_slice(&v.to_le_bytes());
}
#[inline]
fn push_i16(buf: &mut Vec<u8>, v: i16) {
    buf.extend_from_slice(&v.to_le_bytes());
}
#[inline]
fn push_u32(buf: &mut Vec<u8>, v: u32) {
    buf.extend_from_slice(&v.to_le_bytes());
}
#[inline]
fn push_wide_nul(buf: &mut Vec<u8>, s: &str) {
    for u in s.encode_utf16() {
        push_u16(buf, u);
    }
    push_u16(buf, 0);
}

fn standard_class_ordinal(name: &str) -> Option<u16> {
    if name.eq_ignore_ascii_case("Button") {
        Some(0x0080)
    } else if name.eq_ignore_ascii_case("Edit") {
        Some(0x0081)
    } else if name.eq_ignore_ascii_case("Static") {
        Some(0x0082)
    } else if name.eq_ignore_ascii_case("ListBox") {
        Some(0x0083)
    } else if name.eq_ignore_ascii_case("ScrollBar") {
        Some(0x0084)
    } else if name.eq_ignore_ascii_case("ComboBox") {
        Some(0x0085)
    } else {
        None
    }
}

struct ObjSlot {
    ref_count: usize,
    data: Arc<Mutex<DlgTemplateState>>,
}

struct HandleStore {
    next_id: usize,
    slots: HashMap<usize, ObjSlot>,
}

static STORE: OnceLock<Mutex<HandleStore>> = OnceLock::new();

fn store() -> &'static Mutex<HandleStore> {
    STORE.get_or_init(|| {
        Mutex::new(HandleStore {
            next_id: 1,
            slots: HashMap::new(),
        })
    })
}

pub fn obj_retain(id: usize) -> usize {
    if id == 0 {
        return 0;
    }
    let mut g = store().lock().unwrap_or_else(|e| e.into_inner());
    if let Some(slot) = g.slots.get_mut(&id) {
        slot.ref_count += 1;
        id
    } else {
        0
    }
}

pub fn obj_release(id: usize) {
    if id == 0 {
        return;
    }
    let mut g = store().lock().unwrap_or_else(|e| e.into_inner());
    let remove = if let Some(slot) = g.slots.get_mut(&id) {
        if slot.ref_count > 1 {
            slot.ref_count -= 1;
            false
        } else {
            true
        }
    } else {
        false
    };
    if remove {
        g.slots.remove(&id);
    }
}

fn ensure_obj(slot_ptr: *mut usize) -> Option<Arc<Mutex<DlgTemplateState>>> {
    if slot_ptr.is_null() {
        return None;
    }
    let cur = unsafe { *slot_ptr };
    let mut g = store().lock().unwrap_or_else(|e| e.into_inner());
    if cur != 0 {
        if let Some(s) = g.slots.get(&cur) {
            return Some(Arc::clone(&s.data));
        }
    }
    let id = g.next_id;
    g.next_id = g.next_id.wrapping_add(1).max(1);
    let data = Arc::new(Mutex::new(DlgTemplateState::default()));
    g.slots.insert(
        id,
        ObjSlot {
            ref_count: 1,
            data: Arc::clone(&data),
        },
    );
    unsafe {
        *slot_ptr = id;
    }
    Some(data)
}

#[inline]
pub unsafe fn extract_slot(arg: &MDataInf) -> *mut usize {
    let slot = value::copy_slot(arg);
    let box_ptr = if (slot.dt_data_type & DT_IS_VAR) != 0 && !slot.value.pp_compound_data.is_null() {
        *slot.value.pp_compound_data
    } else {
        slot.value.compound_data
    };
    box_ptr as *mut usize
}

#[inline]
pub unsafe fn extract_handle(arg: &MDataInf) -> usize {
    let p = extract_slot(arg);
    if p.is_null() {
        0
    } else {
        *p
    }
}

#[inline]
pub unsafe fn arg_ptr_usize(arg: Option<&MDataInf>) -> usize {
    let Some(a) = arg else { return 0 };
    let slot = value::copy_slot(a);
    let is_var = (slot.dt_data_type & DT_IS_VAR) != 0;
    let base = slot.dt_data_type & !DT_IS_VAR;
    match base {
        SDT_SUB_PTR | SDT_PTR | SDT_INT_PTR => {
            if is_var && !slot.value.p_uintptr.is_null() {
                *slot.value.p_uintptr
            } else {
                slot.value.uintptr_val
            }
        }
        SDT_INT64 | SDT_UINT64 => (if is_var && !slot.value.p_uint64.is_null() {
            *slot.value.p_uint64
        } else {
            slot.value.uint64_val
        }) as usize,
        SDT_INT | SDT_UINT32 => (if is_var && !slot.value.p_uint.is_null() {
            *slot.value.p_uint
        } else {
            slot.value.uint_val
        }) as usize,
        _ => 0,
    }
}

// 2. 模板构建公共方法实现

pub fn op_init(args: &[MDataInf]) -> bool {
    let Some(data) = args.first().and_then(|a| unsafe { ensure_obj(extract_slot(a)) }) else {
        return false;
    };
    let title = value::arg_text(args, 1).to_owned();
    let width = value::arg_i32(args, 2, 240).clamp(16, 4096) as i16;
    let height = value::arg_i32(args, 3, 160).clamp(16, 4096) as i16;
    let font_name = if value::is_empty_arg(args, 4) {
        "宋体".to_owned()
    } else {
        value::arg_text(args, 4).to_owned()
    };
    let font_size = value::arg_i32(args, 5, 9).clamp(0, 200) as u16;
    let style = if value::is_empty_arg(args, 6) {
        DEFAULT_DLG_STYLE
    } else {
        value::arg_i32(args, 6, DEFAULT_DLG_STYLE as i32) as u32
    };
    let ex_style = if value::is_empty_arg(args, 7) {
        0
    } else {
        value::arg_i32(args, 7, 0) as u32
    };
    let mut st = data.lock().unwrap_or_else(|e| e.into_inner());
    st.title = title;
    st.width = width;
    st.height = height;
    st.font_name = font_name;
    st.font_size = font_size;
    st.style = style;
    st.ex_style = ex_style;
    st.items.clear();
    st.raw_override = None;
    st.check_list_ids.clear();
    true
}

pub fn op_load_bin(args: &[MDataInf]) -> bool {
    let Some(data) = args.first().and_then(|a| unsafe { ensure_obj(extract_slot(a)) }) else {
        return false;
    };
    let bytes = value::arg_bytes(args, 1);
    if bytes.len() < 18 {
        return false;
    }
    let mut st = data.lock().unwrap_or_else(|e| e.into_inner());
    st.items.clear();
    st.check_list_ids.clear();
    st.raw_override = Some(bytes.to_vec());
    true
}

pub fn op_to_bin(args: &[MDataInf]) -> Vec<u8> {
    let Some(data) = args.first().and_then(|a| unsafe { ensure_obj(extract_slot(a)) }) else {
        return Vec::new();
    };
    let st = data.lock().unwrap_or_else(|e| e.into_inner());
    st.to_bytes()
}

fn push_item(
    args: &[MDataInf],
    id: i32,
    class_name: &str,
    text: &str,
    x: i32,
    y: i32,
    cx: i32,
    cy: i32,
    style: u32,
    ex_style: u32,
    register_checklist: bool,
) -> bool {
    let Some(data) = args.first().and_then(|a| unsafe { ensure_obj(extract_slot(a)) }) else {
        return false;
    };
    let mut st = data.lock().unwrap_or_else(|e| e.into_inner());
    st.raw_override = None;
    let uid = (id & 0xFFFF) as u16;
    st.items.push(DlgItemSpec {
        id: uid,
        class_name: class_name.to_owned(),
        text: text.to_owned(),
        x: x as i16,
        y: y as i16,
        cx: cx as i16,
        cy: cy as i16,
        style,
        ex_style,
    });
    if register_checklist {
        st.check_list_ids.insert(uid);
    }
    true
}

pub fn op_add_control(args: &[MDataInf]) -> bool {
    let id = value::arg_i32(args, 1, 0);
    let cls = value::arg_text(args, 2);
    if cls.is_empty() {
        return false;
    }
    let text = value::arg_text(args, 3);
    let x = value::arg_i32(args, 4, 0);
    let y = value::arg_i32(args, 5, 0);
    let cx = value::arg_i32(args, 6, 40);
    let cy = value::arg_i32(args, 7, 14);
    let style = if value::is_empty_arg(args, 8) {
        WS_CHILD | WS_VISIBLE
    } else {
        (value::arg_i32(args, 8, 0) as u32) | WS_CHILD
    };
    let ex_style = value::arg_i32(args, 9, 0) as u32;
    push_item(args, id, cls, text, x, y, cx, cy, style, ex_style, false)
}

pub fn op_add_static(args: &[MDataInf]) -> bool {
    let id = value::arg_i32(args, 1, -1);
    let text = value::arg_text(args, 2);
    let x = value::arg_i32(args, 3, 0);
    let y = value::arg_i32(args, 4, 0);
    let cx = value::arg_i32(args, 5, 60);
    let cy = value::arg_i32(args, 6, 10);
    let extra = value::arg_i32(args, 7, 0) as u32;
    push_item(args, id, "Static", text, x, y, cx, cy, WS_CHILD | WS_VISIBLE | WS_GROUP | extra, 0, false)
}

pub fn op_add_edit(args: &[MDataInf]) -> bool {
    let id = value::arg_i32(args, 1, 1001);
    let text = value::arg_text(args, 2);
    let x = value::arg_i32(args, 3, 0);
    let y = value::arg_i32(args, 4, 0);
    let cx = value::arg_i32(args, 5, 100);
    let cy = value::arg_i32(args, 6, 14);
    let multiline = value::arg_bool(args, 7, false);
    let readonly = value::arg_bool(args, 8, false);
    let extra = value::arg_i32(args, 9, 0) as u32;
    const ES_MULTILINE: u32 = 0x0004;
    const ES_AUTOVSCROLL: u32 = 0x0040;
    const ES_AUTOHSCROLL: u32 = 0x0080;
    const ES_READONLY: u32 = 0x0800;
    let mut style = WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_BORDER;
    if multiline {
        style |= WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL;
    } else {
        style |= ES_AUTOHSCROLL;
    }
    if readonly {
        style |= ES_READONLY;
    }
    style |= extra;
    push_item(args, id, "Edit", text, x, y, cx, cy, style, 0, false)
}

pub fn op_add_button(args: &[MDataInf]) -> bool {
    let id = value::arg_i32(args, 1, 1);
    let text = value::arg_text(args, 2);
    let x = value::arg_i32(args, 3, 0);
    let y = value::arg_i32(args, 4, 0);
    let cx = value::arg_i32(args, 5, 50);
    let cy = value::arg_i32(args, 6, 16);
    let is_default = value::arg_bool(args, 7, false);
    let extra = value::arg_i32(args, 8, 0) as u32;
    let base = WS_CHILD | WS_VISIBLE | WS_TABSTOP | if is_default { 1 } else { 0 };
    push_item(args, id, "Button", text, x, y, cx, cy, base | extra, 0, false)
}

pub fn op_add_checkbox(args: &[MDataInf]) -> bool {
    let id = value::arg_i32(args, 1, 1002);
    let text = value::arg_text(args, 2);
    let x = value::arg_i32(args, 3, 0);
    let y = value::arg_i32(args, 4, 0);
    let cx = value::arg_i32(args, 5, 80);
    let cy = value::arg_i32(args, 6, 12);
    let extra = value::arg_i32(args, 7, 0) as u32;
    const BS_AUTOCHECKBOX: u32 = 0x0003;
    push_item(
        args,
        id,
        "Button",
        text,
        x,
        y,
        cx,
        cy,
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX | extra,
        0,
        false,
    )
}

pub fn op_add_listbox(args: &[MDataInf]) -> bool {
    let id = value::arg_i32(args, 1, 1036);
    let x = value::arg_i32(args, 2, 0);
    let y = value::arg_i32(args, 3, 0);
    let cx = value::arg_i32(args, 4, 140);
    let cy = value::arg_i32(args, 5, 90);
    let extra = value::arg_i32(args, 6, 0) as u32;
    const LBS_NOTIFY: u32 = 0x0001;
    const LBS_NOINTEGRALHEIGHT: u32 = 0x0100;
    push_item(
        args,
        id,
        "ListBox",
        "",
        x,
        y,
        cx,
        cy,
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | WS_BORDER | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | extra,
        0,
        false,
    )
}

pub fn op_add_check_listbox(args: &[MDataInf]) -> bool {
    let id = value::arg_i32(args, 1, 1036);
    let x = value::arg_i32(args, 2, 0);
    let y = value::arg_i32(args, 3, 0);
    let cx = value::arg_i32(args, 4, 140);
    let cy = value::arg_i32(args, 5, 90);
    let extra = value::arg_i32(args, 6, 0) as u32;
    const LBS_NOTIFY: u32 = 0x0001;
    const LBS_OWNERDRAWFIXED: u32 = 0x0010;
    const LBS_HASSTRINGS: u32 = 0x0040;
    const LBS_NOINTEGRALHEIGHT: u32 = 0x0100;
    push_item(
        args,
        id,
        "ListBox",
        "",
        x,
        y,
        cx,
        cy,
        WS_CHILD
            | WS_VISIBLE
            | WS_TABSTOP
            | WS_VSCROLL
            | WS_HSCROLL
            | WS_BORDER
            | LBS_NOTIFY
            | LBS_OWNERDRAWFIXED
            | LBS_HASSTRINGS
            | LBS_NOINTEGRALHEIGHT
            | extra,
        0,
        true,
    )
}

pub fn op_add_combobox(args: &[MDataInf]) -> bool {
    let id = value::arg_i32(args, 1, 1040);
    let x = value::arg_i32(args, 2, 0);
    let y = value::arg_i32(args, 3, 0);
    let cx = value::arg_i32(args, 4, 100);
    let cy = value::arg_i32(args, 5, 80);
    let drop_list = value::arg_bool(args, 6, true);
    let extra = value::arg_i32(args, 7, 0) as u32;
    let mode = if drop_list { 0x0003u32 } else { 0x0002u32 };
    push_item(
        args,
        id,
        "ComboBox",
        "",
        x,
        y,
        cx,
        cy,
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | mode | extra,
        0,
        false,
    )
}

pub fn op_attach_check_list(args: &[MDataInf]) -> bool {
    let Some(data) = args.first().and_then(|a| unsafe { ensure_obj(extract_slot(a)) }) else {
        return false;
    };
    let id = (value::arg_i32(args, 1, 0) & 0xFFFF) as u16;
    if id == 0 {
        return false;
    }
    let mut st = data.lock().unwrap_or_else(|e| e.into_inner());
    st.check_list_ids.insert(id);
    true
}

// 3. Win32 原生对话框执行引擎（DialogBoxIndirectParamW / CreateDialogIndirectParamW）

#[cfg(windows)]
mod win_impl {
    use super::*;
    use core::cell::RefCell;
    use crate::runtime::ui_common::w32;
    type Handle = *mut c_void;
    const GWLP_WNDPROC: i32 = -4;

    type DlgUserCallback = unsafe extern "system" fn(usize, u32, usize, isize, isize) -> i32;
    type DlgProc = unsafe extern "system" fn(Handle, u32, usize, isize) -> isize;
    type WndProc = unsafe extern "system" fn(Handle, u32, usize, isize) -> isize;

    #[repr(C)]
    struct MEASUREITEMSTRUCT {
        ctl_type: u32,
        ctl_id: u32,
        item_id: u32,
        item_width: u32,
        item_height: u32,
        item_data: usize,
    }

    #[link(name = "user32")]
    extern "system" {
        fn DialogBoxIndirectParamW(
            hinstance: Handle,
            template: *const c_void,
            parent: Handle,
            dlg_proc: Option<DlgProc>,
            init_param: isize,
        ) -> isize;
        fn CreateDialogIndirectParamW(
            hinstance: Handle,
            template: *const c_void,
            parent: Handle,
            dlg_proc: Option<DlgProc>,
            init_param: isize,
        ) -> Handle;
        fn EndDialog(hdlg: Handle, result: isize) -> i32;
        fn GetDlgItem(hdlg: Handle, id: i32) -> Handle;
        fn GetDlgItemTextW(hdlg: Handle, id: i32, buf: *mut u16, max_count: i32) -> u32;
        fn SetDlgItemTextW(hdlg: Handle, id: i32, text: *const u16) -> i32;
        fn DrawFrameControl(hdc: Handle, lprc: *mut w32::RECT, u_type: u32, u_state: u32) -> i32;
        fn DrawFocusRect(hdc: Handle, lprc: *const w32::RECT) -> i32;
        fn CallWindowProcW(prev: WndProc, hwnd: Handle, msg: u32, wp: usize, lp: isize) -> isize;
        fn GetParent(hwnd: Handle) -> Handle;
        fn GetWindowTextLengthW(hwnd: Handle) -> i32;
        fn GetActiveWindow() -> Handle;
        fn ShowWindow(hwnd: Handle, cmd: i32) -> i32;
    }

    #[inline]
    unsafe fn set_wnd_long_ptr(hwnd: Handle, idx: i32, val: isize) -> isize {
        #[cfg(target_pointer_width = "64")]
        {
            w32::SetWindowLongPtrW(hwnd, idx, val)
        }
        #[cfg(target_pointer_width = "32")]
        {
            w32::SetWindowLongW(hwnd, idx, val as i32) as isize
        }
    }

    const WM_INITDIALOG: u32 = 0x0110;
    const WM_MEASUREITEM: u32 = 0x002C;
    const WM_DRAWITEM: u32 = 0x002B;
    const WM_COMMAND: u32 = 0x0111;
    const WM_CLOSE: u32 = 0x0010;
    const WM_NCDESTROY: u32 = 0x0082;
    const WM_GETFONT: u32 = 0x0031;
    const WM_LBUTTONDOWN: u32 = 0x0201;
    const WM_LBUTTONDBLCLK: u32 = 0x0203;
    const WM_KEYDOWN: u32 = 0x0100;

    const ODT_LISTBOX: u32 = 2;
    const ODS_SELECTED: u32 = 0x0001;
    const ODS_FOCUS: u32 = 0x0010;
    const COLOR_HIGHLIGHT: i32 = 13;
    const COLOR_HIGHLIGHTTEXT: i32 = 14;
    const DFC_BUTTON: u32 = 4;
    const DFCS_BUTTONCHECK: u32 = 0x0000;
    const DFCS_INACTIVE: u32 = 0x0100;
    const DFCS_CHECKED: u32 = 0x0400;

    const LB_ADDSTRING: u32 = 0x0180;
    const LB_DELETESTRING: u32 = 0x0182;
    const LB_RESETCONTENT: u32 = 0x0184;
    const LB_SETCURSEL: u32 = 0x0186;
    const LB_GETCURSEL: u32 = 0x0188;
    const LB_GETTEXT: u32 = 0x0189;
    const LB_GETTEXTLEN: u32 = 0x018A;
    const LB_GETCOUNT: u32 = 0x018B;
    const LB_GETITEMDATA: u32 = 0x0199;
    const LB_SETITEMDATA: u32 = 0x019A;
    const LB_SETITEMHEIGHT: u32 = 0x01A0;
    const LB_ITEMFROMPOINT: u32 = 0x01A9;

    const CHECK_ITEM_HEIGHT: i32 = 17;

    #[derive(Copy, Clone, Debug)]
    struct CheckItemState {
        checked: bool,
        enabled: bool,
    }

    impl Default for CheckItemState {
        fn default() -> Self {
            Self {
                checked: false,
                enabled: true,
            }
        }
    }

    struct CheckListCtrl {
        hwnd: usize,
        orig_proc: usize,
        items: Vec<CheckItemState>,
    }

    struct DlgLaunchSpec {
        callback: Option<DlgUserCallback>,
        user_data: isize,
        is_modal: bool,
        check_list_ids: HashSet<u16>,
    }

    struct DlgSession {
        callback: Option<DlgUserCallback>,
        user_data: isize,
        is_modal: bool,
        check_list_ids: HashSet<u16>,
        check_lists: HashMap<u16, CheckListCtrl>,
    }

    struct ActiveTable {
        dialogs: HashMap<usize, DlgSession>,
        /// list_hwnd -> (hdlg, ctrl_id)
        lists: HashMap<usize, (usize, u16)>,
    }

    static ACTIVE: OnceLock<Mutex<ActiveTable>> = OnceLock::new();

    fn active() -> &'static Mutex<ActiveTable> {
        ACTIVE.get_or_init(|| {
            Mutex::new(ActiveTable {
                dialogs: HashMap::new(),
                lists: HashMap::new(),
            })
        })
    }

    thread_local! {
        static PENDING_CHECK_IDS: RefCell<Vec<HashSet<u16>>> = const { RefCell::new(Vec::new()) };
    }

    fn read_lb_text_utf8(hlist: Handle, idx: i32) -> String {
        unsafe {
            let len = w32::SendMessageW(hlist, LB_GETTEXTLEN, idx as usize, 0);
            if len <= 0 {
                return String::new();
            }
            let mut buf = vec![0u16; (len as usize) + 2];
            let got = w32::SendMessageW(hlist, LB_GETTEXT, idx as usize, buf.as_mut_ptr() as isize);
            if got <= 0 {
                return String::new();
            }
            String::from_utf16_lossy(&buf[..got as usize])
        }
    }

    fn toggle_check_at(hdlg: usize, ctrl_id: u16, idx: i32) -> Option<Handle> {
        let mut g = active().lock().unwrap_or_else(|e| e.into_inner());
        let sess = g.dialogs.get_mut(&hdlg)?;
        let ctrl = sess.check_lists.get_mut(&ctrl_id)?;
        let ui = idx as usize;
        if ui >= ctrl.items.len() {
            ctrl.items.resize(ui + 1, CheckItemState::default());
        }
        if !ctrl.items[ui].enabled {
            return None;
        }
        ctrl.items[ui].checked = !ctrl.items[ui].checked;
        Some(ctrl.hwnd as Handle)
    }

    unsafe extern "system" fn checklist_subclass_proc(
        hwnd: Handle,
        msg: u32,
        wparam: usize,
        lparam: isize,
    ) -> isize {
        let (hdlg, ctrl_id, orig_proc) = {
            let g = active().lock().unwrap_or_else(|e| e.into_inner());
            let Some(&(hdlg, cid)) = g.lists.get(&(hwnd as usize)) else {
                return w32::DefWindowProcW(hwnd, msg, wparam, lparam);
            };
            let orig = g
                .dialogs
                .get(&hdlg)
                .and_then(|s| s.check_lists.get(&cid))
                .map(|c| c.orig_proc)
                .unwrap_or(0);
            (hdlg, cid, orig)
        };
        let call_orig = |m, wp, lp| -> isize {
            if orig_proc != 0 {
                let proc: WndProc = core::mem::transmute(orig_proc);
                CallWindowProcW(proc, hwnd, m, wp, lp)
            } else {
                w32::DefWindowProcW(hwnd, m, wp, lp)
            }
        };

        match msg {
            WM_LBUTTONDOWN | WM_LBUTTONDBLCLK => {
                let x = (lparam as i16) as i32;
                let res = w32::SendMessageW(hwnd, LB_ITEMFROMPOINT, 0, lparam) as u32;
                let outside = (res >> 16) != 0;
                let idx = (res & 0xFFFF) as i32;
                if !outside && idx >= 0 && (x <= 18 || msg == WM_LBUTTONDBLCLK) {
                    let prev_ret = call_orig(WM_LBUTTONDOWN, wparam, lparam);
                    if let Some(hl) = toggle_check_at(hdlg, ctrl_id, idx) {
                        w32::InvalidateRect(hl, ptr::null(), 0);
                        let parent = GetParent(hl);
                        if !parent.is_null() {
                            let wp = ((LBN_CHKCHANGE as usize) << 16) | (ctrl_id as usize);
                            w32::SendMessageW(parent, WM_COMMAND, wp, hl as isize);
                        }
                    }
                    return prev_ret;
                }
            }
            WM_KEYDOWN => {
                if wparam == 0x20 {
                    // VK_SPACE
                    let idx = w32::SendMessageW(hwnd, LB_GETCURSEL, 0, 0) as i32;
                    if idx >= 0 {
                        if let Some(hl) = toggle_check_at(hdlg, ctrl_id, idx) {
                            w32::InvalidateRect(hl, ptr::null(), 0);
                            let parent = GetParent(hl);
                            if !parent.is_null() {
                                let wp = ((LBN_CHKCHANGE as usize) << 16) | (ctrl_id as usize);
                                w32::SendMessageW(parent, WM_COMMAND, wp, hl as isize);
                            }
                        }
                        return 0;
                    }
                }
            }
            LB_RESETCONTENT => {
                let mut g = active().lock().unwrap_or_else(|e| e.into_inner());
                if let Some(ctrl) = g.dialogs.get_mut(&hdlg).and_then(|s| s.check_lists.get_mut(&ctrl_id)) {
                    ctrl.items.clear();
                }
            }
            LB_DELETESTRING => {
                let mut g = active().lock().unwrap_or_else(|e| e.into_inner());
                if let Some(ctrl) = g.dialogs.get_mut(&hdlg).and_then(|s| s.check_lists.get_mut(&ctrl_id)) {
                    if wparam < ctrl.items.len() {
                        ctrl.items.remove(wparam);
                    }
                }
            }
            WM_NCDESTROY => {
                let mut g = active().lock().unwrap_or_else(|e| e.into_inner());
                g.lists.remove(&(hwnd as usize));
            }
            _ => {}
        }

        call_orig(msg, wparam, lparam)
    }

    unsafe fn draw_checklist_item(hdlg: usize, dis: &w32::DRAWITEMSTRUCT) -> bool {
        if dis.ctl_type != ODT_LISTBOX || dis.hdc.is_null() {
            return false;
        }
        let cid = (dis.ctl_id & 0xFFFF) as u16;
        let (hlist, state) = {
            let g = active().lock().unwrap_or_else(|e| e.into_inner());
            let Some(ctrl) = g.dialogs.get(&hdlg).and_then(|s| s.check_lists.get(&cid)) else {
                return false;
            };
            if dis.item_id == u32::MAX {
                return true;
            }
            let st = ctrl
                .items
                .get(dis.item_id as usize)
                .copied()
                .unwrap_or_default();
            (ctrl.hwnd as Handle, st)
        };

        let idx = dis.item_id as i32;
        let selected = (dis.item_state & ODS_SELECTED) != 0;
        let bg = w32::GetSysColor(if selected && state.enabled {
            COLOR_HIGHLIGHT
        } else {
            w32::COLOR_WINDOW
        });
        let fg = if state.enabled {
            w32::GetSysColor(if selected {
                COLOR_HIGHLIGHTTEXT
            } else {
                w32::COLOR_WINDOWTEXT
            })
        } else {
            w32::GetSysColor(w32::COLOR_GRAYTEXT)
        };

        let hbr = w32::CreateSolidBrush(bg);
        if !hbr.is_null() {
            w32::FillRect(dis.hdc, &dis.rc_item, hbr);
            w32::DeleteObject(hbr);
        }

        const GLYPH: i32 = 13;
        const CHECK_AREA_W: i32 = 18;
        let item_h = dis.rc_item.bottom - dis.rc_item.top;
        let gy = dis.rc_item.top + 0.max((item_h - GLYPH) / 2);
        let mut rc_chk = w32::RECT {
            left: dis.rc_item.left + 2,
            top: gy,
            right: dis.rc_item.left + 2 + GLYPH,
            bottom: gy + GLYPH,
        };
        let mut flags = DFCS_BUTTONCHECK;
        if state.checked {
            flags |= DFCS_CHECKED;
        }
        if !state.enabled {
            flags |= DFCS_INACTIVE;
        }
        DrawFrameControl(dis.hdc, &mut rc_chk, DFC_BUTTON, flags);

        let text = read_lb_text_utf8(hlist, idx);
        let wtxt = edk::ui::to_wide_nul(&text);
        let mut rc_text = dis.rc_item;
        rc_text.left += CHECK_AREA_W;
        let hf_msg = w32::SendMessageW(hlist, WM_GETFONT, 0, 0) as Handle;
        let hf = if !hf_msg.is_null() {
            hf_msg
        } else {
            w32::GetStockObject(w32::DEFAULT_GUI_FONT)
        };
        let old_font = w32::SelectObject(dis.hdc, hf);
        let old_bk = w32::SetBkMode(dis.hdc, w32::TRANSPARENT);
        let old_fg = w32::SetTextColor(dis.hdc, fg);
        w32::DrawTextW(
            dis.hdc,
            wtxt.as_ptr(),
            -1,
            &mut rc_text,
            w32::DT_LEFT | w32::DT_VCENTER | w32::DT_SINGLELINE | w32::DT_NOPREFIX,
        );
        w32::SetTextColor(dis.hdc, old_fg);
        w32::SetBkMode(dis.hdc, old_bk);
        if !old_font.is_null() {
            w32::SelectObject(dis.hdc, old_font);
        }

        if (dis.item_state & ODS_FOCUS) != 0 {
            let mut rc_focus = dis.rc_item;
            rc_focus.left += CHECK_AREA_W - 1;
            DrawFocusRect(dis.hdc, &rc_focus);
        }
        true
    }

    unsafe extern "system" fn dlg_trampoline(
        hdlg: Handle,
        msg: u32,
        wparam: usize,
        lparam: isize,
    ) -> isize {
        let key = hdlg as usize;

        if msg == WM_MEASUREITEM && lparam != 0 {
            let mis = &mut *(lparam as *mut MEASUREITEMSTRUCT);
            if mis.ctl_type == ODT_LISTBOX {
                let cid = (mis.ctl_id & 0xFFFF) as u16;
                let is_chk = PENDING_CHECK_IDS.with(|st| {
                    st.borrow().last().map(|s| s.contains(&cid)).unwrap_or(false)
                }) || {
                    let g = active().lock().unwrap_or_else(|e| e.into_inner());
                    g.dialogs
                        .get(&key)
                        .map(|s| s.check_list_ids.contains(&cid))
                        .unwrap_or(false)
                };
                if is_chk {
                    mis.item_height = CHECK_ITEM_HEIGHT as u32;
                    return 1;
                }
            }
            return 0;
        }

        if msg == WM_INITDIALOG {
            if lparam != 0 {
                let spec = Box::from_raw(lparam as *mut DlgLaunchSpec);
                let mut check_lists = HashMap::new();
                let mut list_links = Vec::new();
                for &cid in &spec.check_list_ids {
                    let hlist = GetDlgItem(hdlg, cid as i32);
                    if !hlist.is_null() {
                        w32::SendMessageW(hlist, LB_SETITEMHEIGHT, 0, CHECK_ITEM_HEIGHT as isize);
                        let orig = set_wnd_long_ptr(
                            hlist,
                            GWLP_WNDPROC,
                            checklist_subclass_proc as *const () as isize,
                        ) as usize;
                        check_lists.insert(
                            cid,
                            CheckListCtrl {
                                hwnd: hlist as usize,
                                orig_proc: orig,
                                items: Vec::new(),
                            },
                        );
                        list_links.push((hlist as usize, cid));
                    }
                }
                let cb = spec.callback;
                let udata = spec.user_data;
                {
                    let mut g = active().lock().unwrap_or_else(|e| e.into_inner());
                    for (lh, cid) in list_links {
                        g.lists.insert(lh, (key, cid));
                    }
                    g.dialogs.insert(
                        key,
                        DlgSession {
                            callback: cb,
                            user_data: udata,
                            is_modal: spec.is_modal,
                            check_list_ids: spec.check_list_ids,
                            check_lists,
                        },
                    );
                }
                if let Some(f) = cb {
                    let r = f(key, msg, wparam, lparam, udata);
                    return if r != 0 { r as isize } else { 1 };
                }
                return 1;
            }
            return 1;
        }

        if msg == WM_DRAWITEM && lparam != 0 {
            let dis = &*(lparam as *const w32::DRAWITEMSTRUCT);
            if draw_checklist_item(key, dis) {
                return 1;
            }
        }

        let (cb, udata) = {
            let g = active().lock().unwrap_or_else(|e| e.into_inner());
            match g.dialogs.get(&key) {
                Some(s) => (s.callback, s.user_data),
                None => (None, 0),
            }
        };

        if msg == WM_NCDESTROY {
            if let Some(f) = cb {
                let _ = f(key, msg, wparam, lparam, udata);
            }
            let mut g = active().lock().unwrap_or_else(|e| e.into_inner());
            if let Some(sess) = g.dialogs.remove(&key) {
                for ctrl in sess.check_lists.values() {
                    g.lists.remove(&ctrl.hwnd);
                }
            }
            return 0;
        }

        if let Some(f) = cb {
            let r = f(key, msg, wparam, lparam, udata);
            if r != 0 {
                return r as isize;
            }
        }

        // 默认处理 Esc / 关闭按钮 / 取消(IDCANCEL=2)
        if msg == WM_CLOSE {
            end_dialog_hwnd(hdlg, 2);
            return 1;
        }
        if msg == WM_COMMAND && (wparam & 0xFFFF) == 2 && ((wparam >> 16) & 0xFFFF) == 0 {
            end_dialog_hwnd(hdlg, 2);
            return 1;
        }
        0
    }

    pub fn end_dialog_hwnd(hdlg: Handle, result: i32) -> bool {
        if hdlg.is_null() {
            return false;
        }
        let is_modal = {
            let g = active().lock().unwrap_or_else(|e| e.into_inner());
            g.dialogs.get(&(hdlg as usize)).map(|s| s.is_modal).unwrap_or(true)
        };
        unsafe {
            if is_modal {
                EndDialog(hdlg, result as isize) != 0
            } else {
                w32::DestroyWindow(hdlg) != 0
            }
        }
    }

    fn resolve_parent(arg: Option<&MDataInf>) -> Handle {
        let mut h = crate::runtime::file_io::sys::resolve_parent_hwnd(arg);
        if h.is_null() {
            if let Some(a) = arg {
                let raw = unsafe { arg_ptr_usize(Some(a)) };
                if raw != 0 {
                    h = raw as Handle;
                }
            }
        }
        if h.is_null() {
            h = unsafe { GetActiveWindow() };
        }
        h
    }

    pub fn do_modal(args: &[MDataInf]) -> i32 {
        let Some(data) = args.first().and_then(|a| unsafe { ensure_obj(extract_slot(a)) }) else {
            return -1;
        };
        let (tpl_bytes, check_ids) = {
            let st = data.lock().unwrap_or_else(|e| e.into_inner());
            (st.to_bytes(), st.check_list_ids.clone())
        };
        if tpl_bytes.len() < 18 {
            return -1;
        }
        let parent = resolve_parent(args.get(1));
        let cb_addr = unsafe { arg_ptr_usize(args.get(2)) };
        let user_data = unsafe { arg_ptr_usize(args.get(3)) } as isize;
        let callback = if cb_addr != 0 {
            Some(unsafe { core::mem::transmute::<usize, DlgUserCallback>(cb_addr) })
        } else {
            None
        };
        let spec = Box::new(DlgLaunchSpec {
            callback,
            user_data,
            is_modal: true,
            check_list_ids: check_ids.clone(),
        });
        PENDING_CHECK_IDS.with(|st| st.borrow_mut().push(check_ids));
        let hinst = unsafe { w32::GetModuleHandleW(ptr::null()) };
        let res = unsafe {
            DialogBoxIndirectParamW(
                hinst,
                tpl_bytes.as_ptr() as *const c_void,
                parent,
                Some(dlg_trampoline),
                Box::into_raw(spec) as isize,
            )
        };
        PENDING_CHECK_IDS.with(|st| {
            let _ = st.borrow_mut().pop();
        });
        res as i32
    }

    pub fn create_modeless(args: &[MDataInf]) -> usize {
        let Some(data) = args.first().and_then(|a| unsafe { ensure_obj(extract_slot(a)) }) else {
            return 0;
        };
        let (tpl_bytes, check_ids) = {
            let st = data.lock().unwrap_or_else(|e| e.into_inner());
            (st.to_bytes(), st.check_list_ids.clone())
        };
        if tpl_bytes.len() < 18 {
            return 0;
        }
        let parent = resolve_parent(args.get(1));
        let cb_addr = unsafe { arg_ptr_usize(args.get(2)) };
        let user_data = unsafe { arg_ptr_usize(args.get(3)) } as isize;
        let callback = if cb_addr != 0 {
            Some(unsafe { core::mem::transmute::<usize, DlgUserCallback>(cb_addr) })
        } else {
            None
        };
        let spec = Box::new(DlgLaunchSpec {
            callback,
            user_data,
            is_modal: false,
            check_list_ids: check_ids.clone(),
        });
        PENDING_CHECK_IDS.with(|st| st.borrow_mut().push(check_ids));
        let hinst = unsafe { w32::GetModuleHandleW(ptr::null()) };
        let hdlg = unsafe {
            CreateDialogIndirectParamW(
                hinst,
                tpl_bytes.as_ptr() as *const c_void,
                parent,
                Some(dlg_trampoline),
                Box::into_raw(spec) as isize,
            )
        };
        PENDING_CHECK_IDS.with(|st| {
            let _ = st.borrow_mut().pop();
        });
        if !hdlg.is_null() {
            unsafe {
                ShowWindow(hdlg, 5); // SW_SHOW
            }
        }
        hdlg as usize
    }

    pub fn get_item(hdlg: usize, id: i32) -> usize {
        if hdlg == 0 {
            return 0;
        }
        unsafe { GetDlgItem(hdlg as Handle, id) as usize }
    }

    pub fn get_item_text(hdlg: usize, id: i32) -> String {
        if hdlg == 0 {
            return String::new();
        }
        unsafe {
            let hctrl = GetDlgItem(hdlg as Handle, id);
            if hctrl.is_null() {
                return String::new();
            }
            let len = GetWindowTextLengthW(hctrl);
            if len <= 0 {
                return String::new();
            }
            let mut buf = vec![0u16; (len as usize) + 2];
            let got = GetDlgItemTextW(hdlg as Handle, id, buf.as_mut_ptr(), buf.len() as i32);
            String::from_utf16_lossy(&buf[..got as usize])
        }
    }

    pub fn set_item_text(hdlg: usize, id: i32, text: &str) -> bool {
        if hdlg == 0 {
            return false;
        }
        let wide = edk::ui::to_wide_nul(text);
        unsafe { SetDlgItemTextW(hdlg as Handle, id, wide.as_ptr()) != 0 }
    }

    pub fn chk_clear(hdlg: usize, id: i32) {
        let hlist = get_item(hdlg, id) as Handle;
        if !hlist.is_null() {
            unsafe {
                w32::SendMessageW(hlist, LB_RESETCONTENT, 0, 0);
            }
        }
    }

    pub fn chk_add(hdlg: usize, id: i32, text: &str, item_data: i32, checked: bool, enabled: bool) -> i32 {
        let hlist = get_item(hdlg, id) as Handle;
        if hlist.is_null() {
            return -1;
        }
        let wide = edk::ui::to_wide_nul(text);
        let idx = unsafe { w32::SendMessageW(hlist, LB_ADDSTRING, 0, wide.as_ptr() as isize) } as i32;
        if idx < 0 {
            return -1;
        }
        unsafe {
            w32::SendMessageW(hlist, LB_SETITEMDATA, idx as usize, item_data as isize);
        }
        let cid = (id & 0xFFFF) as u16;
        {
            let mut g = active().lock().unwrap_or_else(|e| e.into_inner());
            if let Some(ctrl) = g.dialogs.get_mut(&hdlg).and_then(|s| s.check_lists.get_mut(&cid)) {
                let ui = idx as usize;
                if ui >= ctrl.items.len() {
                    ctrl.items.resize(ui + 1, CheckItemState::default());
                }
                ctrl.items[ui] = CheckItemState { checked, enabled };
            }
        }
        unsafe {
            w32::InvalidateRect(hlist, ptr::null(), 0);
        }
        idx
    }

    pub fn chk_count(hdlg: usize, id: i32) -> i32 {
        let hlist = get_item(hdlg, id) as Handle;
        if hlist.is_null() {
            return 0;
        }
        unsafe { w32::SendMessageW(hlist, LB_GETCOUNT, 0, 0) as i32 }.max(0)
    }

    pub fn chk_get_cur_sel(hdlg: usize, id: i32) -> i32 {
        let hlist = get_item(hdlg, id) as Handle;
        if hlist.is_null() {
            return -1;
        }
        unsafe { w32::SendMessageW(hlist, LB_GETCURSEL, 0, 0) as i32 }
    }

    pub fn chk_set_cur_sel(hdlg: usize, id: i32, idx: i32) -> bool {
        let hlist = get_item(hdlg, id) as Handle;
        if hlist.is_null() {
            return false;
        }
        unsafe { w32::SendMessageW(hlist, LB_SETCURSEL, idx as usize, 0) >= 0 || idx < 0 }
    }

    pub fn chk_get_data(hdlg: usize, id: i32, idx: i32) -> i32 {
        let hlist = get_item(hdlg, id) as Handle;
        if hlist.is_null() || idx < 0 {
            return 0;
        }
        unsafe { w32::SendMessageW(hlist, LB_GETITEMDATA, idx as usize, 0) as i32 }
    }

    pub fn chk_is_checked(hdlg: usize, id: i32, idx: i32) -> bool {
        if idx < 0 {
            return false;
        }
        let cid = (id & 0xFFFF) as u16;
        let g = active().lock().unwrap_or_else(|e| e.into_inner());
        g.dialogs
            .get(&hdlg)
            .and_then(|s| s.check_lists.get(&cid))
            .and_then(|c| c.items.get(idx as usize))
            .map(|it| it.checked)
            .unwrap_or(false)
    }

    pub fn chk_set_checked(hdlg: usize, id: i32, idx: i32, checked: bool) -> bool {
        if idx < 0 {
            return false;
        }
        let cid = (id & 0xFFFF) as u16;
        let hlist = {
            let mut g = active().lock().unwrap_or_else(|e| e.into_inner());
            let Some(ctrl) = g.dialogs.get_mut(&hdlg).and_then(|s| s.check_lists.get_mut(&cid)) else {
                return false;
            };
            let ui = idx as usize;
            if ui >= ctrl.items.len() {
                ctrl.items.resize(ui + 1, CheckItemState::default());
            }
            ctrl.items[ui].checked = checked;
            ctrl.hwnd as Handle
        };
        if !hlist.is_null() {
            unsafe {
                w32::InvalidateRect(hlist, ptr::null(), 0);
            }
        }
        true
    }

    pub fn chk_set_enabled(hdlg: usize, id: i32, idx: i32, enabled: bool) -> bool {
        if idx < 0 {
            return false;
        }
        let cid = (id & 0xFFFF) as u16;
        let hlist = {
            let mut g = active().lock().unwrap_or_else(|e| e.into_inner());
            let Some(ctrl) = g.dialogs.get_mut(&hdlg).and_then(|s| s.check_lists.get_mut(&cid)) else {
                return false;
            };
            let ui = idx as usize;
            if ui >= ctrl.items.len() {
                ctrl.items.resize(ui + 1, CheckItemState::default());
            }
            ctrl.items[ui].enabled = enabled;
            ctrl.hwnd as Handle
        };
        if !hlist.is_null() {
            unsafe {
                w32::InvalidateRect(hlist, ptr::null(), 0);
            }
        }
        true
    }
}

#[cfg(not(windows))]
mod win_impl {
    use super::*;
    pub fn do_modal(_: &[MDataInf]) -> i32 { -1 }
    pub fn create_modeless(_: &[MDataInf]) -> usize { 0 }
    pub fn get_item(_: usize, _: i32) -> usize { 0 }
    pub fn get_item_text(_: usize, _: i32) -> String { String::new() }
    pub fn set_item_text(_: usize, _: i32, _: &str) -> bool { false }
    pub fn end_dialog_hwnd(_: *mut c_void, _: i32) -> bool { false }
    pub fn chk_clear(_: usize, _: i32) {}
    pub fn chk_add(_: usize, _: i32, _: &str, _: i32, _: bool, _: bool) -> i32 { -1 }
    pub fn chk_count(_: usize, _: i32) -> i32 { 0 }
    pub fn chk_get_cur_sel(_: usize, _: i32) -> i32 { -1 }
    pub fn chk_set_cur_sel(_: usize, _: i32, _: i32) -> bool { false }
    pub fn chk_get_data(_: usize, _: i32, _: i32) -> i32 { 0 }
    pub fn chk_is_checked(_: usize, _: i32, _: i32) -> bool { false }
    pub fn chk_set_checked(_: usize, _: i32, _: i32, _: bool) -> bool { false }
    pub fn chk_set_enabled(_: usize, _: i32, _: i32, _: bool) -> bool { false }
}

pub use win_impl::*;

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn dlg_template_dword_alignment_and_roundtrip() {
        let mut st = DlgTemplateState::default();
        st.title = "测试对话框".to_owned();
        st.width = 322;
        st.height = 290;
        st.items.push(DlgItemSpec {
            id: 1115,
            class_name: "Static".to_owned(),
            text: "查找：".to_owned(),
            x: 7,
            y: 10,
            cx: 28,
            cy: 8,
            style: WS_CHILD | WS_VISIBLE,
            ex_style: 0,
        });
        st.items.push(DlgItemSpec {
            id: 1,
            class_name: "Button".to_owned(),
            text: "确认(&O)".to_owned(),
            x: 219,
            y: 265,
            cx: 45,
            cy: 18,
            style: WS_CHILD | WS_VISIBLE | WS_TABSTOP | 1,
            ex_style: 0,
        });
        let raw = st.to_bytes();
        assert!(raw.len() > 40);
        // Header cdit == 2 at offset 8
        let cdit = u16::from_le_bytes([raw[8], raw[9]]);
        assert_eq!(cdit, 2);
        let cx = i16::from_le_bytes([raw[14], raw[15]]);
        let cy = i16::from_le_bytes([raw[16], raw[17]]);
        assert_eq!((cx, cy), (322, 290));
    }

    #[cfg(windows)]
    #[test]
    fn dlg_template_modeless_live_checklist_smoke() {
        let mut st = DlgTemplateState::default();
        st.title = "Win32烟雾测试".to_owned();
        st.width = 200;
        st.height = 120;
        st.style = WS_POPUP | WS_CAPTION | DS_SETFONT;
        st.items.push(DlgItemSpec {
            id: 1036,
            class_name: "ListBox".to_owned(),
            text: String::new(),
            x: 6,
            y: 6,
            cx: 180,
            cy: 80,
            style: WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | WS_BORDER | 0x0151,
            ex_style: 0,
        });
        st.items.push(DlgItemSpec {
            id: 1011,
            class_name: "Edit".to_owned(),
            text: "初始文本".to_owned(),
            x: 6,
            y: 92,
            cx: 180,
            cy: 14,
            style: WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_BORDER,
            ex_style: 0,
        });
        st.check_list_ids.insert(1036);

        let mut slot_val: usize = 0;
        let data = ensure_obj(&mut slot_val).unwrap();
        *data.lock().unwrap() = st;

        let mut recv = MDataInf::default();
        recv.dt_data_type = DLG_TPL_DATA_TYPE;
        recv.value.compound_data = (&mut slot_val as *mut usize).cast();

        let hdlg = create_modeless(&[recv]);
        assert_ne!(hdlg, 0);
        assert_eq!(get_item_text(hdlg, 1011), "初始文本");
        assert!(set_item_text(hdlg, 1011, "更新后的UTF8文本"));
        assert_eq!(get_item_text(hdlg, 1011), "更新后的UTF8文本");

        let r0 = chk_add(hdlg, 1036, "系统核心支持库 5.7 版", 1, true, false);
        let r1 = chk_add(hdlg, 1036, "扩展界面支持库一 2.0 版", 2, false, true);
        assert_eq!(r0, 0);
        assert_eq!(r1, 1);
        assert_eq!(chk_count(hdlg, 1036), 2);
        assert!(chk_is_checked(hdlg, 1036, 0));
        assert!(!chk_is_checked(hdlg, 1036, 1));
        assert!(chk_set_checked(hdlg, 1036, 1, true));
        assert!(chk_is_checked(hdlg, 1036, 1));
        assert_eq!(chk_get_data(hdlg, 1036, 1), 2);

        assert!(end_dialog_hwnd(hdlg as *mut c_void, 0));
        obj_release(slot_val);
    }
}
