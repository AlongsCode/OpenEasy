use std::collections::{HashMap, HashSet};
use std::sync::{Arc, Mutex, OnceLock};

use edk::abi::*;

use crate::runtime::value;

// 内存 DLGTEMPLATE 数据模型与句柄表（RAII 引用计数）

pub(super) const DS_SETFONT: u32 = 0x0000_0040;
const DS_MODALFRAME: u32 = 0x0000_0080;
const DS_CENTER: u32 = 0x0000_0800;
pub(super) const WS_POPUP: u32 = 0x8000_0000;
pub(super) const WS_CAPTION: u32 = 0x00C0_0000;
const WS_SYSMENU: u32 = 0x0008_0000;
pub(super) const WS_CHILD: u32 = 0x4000_0000;
pub(super) const WS_VISIBLE: u32 = 0x1000_0000;
pub(super) const WS_TABSTOP: u32 = 0x0001_0000;
pub(super) const WS_GROUP: u32 = 0x0002_0000;
pub(super) const WS_VSCROLL: u32 = 0x0020_0000;
pub(super) const WS_HSCROLL: u32 = 0x0010_0000;
pub(super) const WS_BORDER: u32 = 0x0080_0000;

pub const DEFAULT_DLG_STYLE: u32 =
    WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME | DS_CENTER | DS_SETFONT;

#[derive(Clone, Debug)]
pub(super) struct DlgItemSpec {
    pub(super) id: u16,
    pub(super) class_name: String,
    pub(super) text: String,
    pub(super) x: i16,
    pub(super) y: i16,
    pub(super) cx: i16,
    pub(super) cy: i16,
    pub(super) style: u32,
    pub(super) ex_style: u32,
}

#[derive(Clone, Debug)]
pub(super) struct DlgTemplateState {
    pub(super) title: String,
    pub(super) width: i16,
    pub(super) height: i16,
    pub(super) font_name: String,
    pub(super) font_size: u16,
    pub(super) style: u32,
    pub(super) ex_style: u32,
    pub(super) items: Vec<DlgItemSpec>,
    pub(super) raw_override: Option<Vec<u8>>,
    pub(super) check_list_ids: HashSet<u16>,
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
    pub(super) fn to_bytes(&self) -> Vec<u8> {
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

pub(super) fn ensure_obj(slot_ptr: *mut usize) -> Option<Arc<Mutex<DlgTemplateState>>> {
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
    let box_ptr = if (slot.dt_data_type & DT_IS_VAR) != 0 && !slot.value.pp_compound_data.is_null()
    {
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
