//! parser, runtime store, event-address relocator, and unit metadata mutator.
//! Matches `edk/form_layout.hpp` and `easycl/src/codegen/packaging/form_serializer.h`
//! byte-for-byte across both x86 and x64 targets.

use core::ffi::c_void;
use std::collections::HashMap;

use edk::abi::{DataType, HUnit, Handle};

#[cfg(windows)]
use crate::runtime::{ui_common::w32, ui_host};

use crate::types::{DTP_MENU, DTP_TAB, DTP_WIN};

/// `0x2600_0000` (`kScopeMenu | kKindUnit`) — menu item unit ID prefix.
pub const KIND_FORM_MENU_MASK: u32 = 0xFF00_0000;
pub const KIND_FORM_MENU_PREFIX: u32 = 0x2600_0000;
/// `(core_lib=1 << 16) | 3` — built-in menu item data type ID.
pub const FORM_MENU_DATA_TYPE: DataType = DTP_MENU;
/// `(core_lib=1 << 16) | 1` — built-in top-level window data type ID.
pub const FORM_WINDOW_DATA_TYPE: DataType = DTP_WIN;
/// `(core_lib=1 << 16) | 21` (`0x10015`) — built-in Tab (`选择夹`) data type ID.
pub const FORM_TAB_DATA_TYPE: DataType = DTP_TAB;

pub(crate) fn window_data_type(original: DataType) -> DataType {
    #[cfg(feature = "win32-provider")]
    return super::core_app::provider::relocate_type(original);
    #[cfg(not(feature = "win32-provider"))]
    original
}

/// Live copies share one ID range. Never wrap into a design-time ID or reuse
/// an ID still held by user code after closing a document.
#[cfg(windows)]
pub(crate) fn allocate_copy_id() -> Option<u32> {
    use std::sync::atomic::{AtomicU32, Ordering};
    static NEXT: AtomicU32 = AtomicU32::new(0x4000_0001);
    NEXT.try_update(Ordering::Relaxed, Ordering::Relaxed, |id| {
        (id < 0x4100_0000).then_some(id + 1)
    }).ok()
}

pub const UNIT_FLAG_VISIBLE: u32 = 1 << 0;
pub const UNIT_FLAG_DISABLED: u32 = 1 << 1;
pub const UNIT_FLAG_TABSTOP: u32 = 1 << 2;
pub const UNIT_FLAG_OWNER_DRAW_MENU: u32 = 1 << 3;

pub const MENU_FLAG_HIDDEN: u32 = 1 << 0;
pub const MENU_FLAG_DISABLED: u32 = 1 << 1;
pub const MENU_FLAG_CHECKED: u32 = 1 << 2;

#[inline]
pub const fn is_menu_item_id(id: u32) -> bool {
    (id & KIND_FORM_MENU_MASK) == KIND_FORM_MENU_PREFIX
}

#[inline]
fn read_u32(data: &[u8], off: usize) -> Option<u32> {
    let bytes: [u8; 4] = data.get(off..off + 4)?.try_into().ok()?;
    Some(u32::from_le_bytes(bytes))
}

#[inline]
fn write_u32(data: &mut [u8], off: usize, v: u32) {
    if let Some(dst) = data.get_mut(off..off + 4) {
        dst.copy_from_slice(&v.to_le_bytes());
    }
}

#[inline]
fn scan_cstr(data: &[u8], pos: usize) -> Option<(usize, usize)> {
    if pos >= data.len() {
        return None;
    }
    let rel = data[pos..].iter().position(|&b| b == 0)?;
    Some((rel, pos + rel + 1))
}

/// Zero-copy parsed offsets within a standard (non-menu) unit record (`edk/form_layout.hpp`).
#[derive(Copy, Clone, Debug, Default)]
pub struct UnitSpans {
    pub name_off: usize,
    pub name_len: usize,
    pub remark_off: usize,
    pub remark_len: usize,
    pub body_off: usize,
    pub child_count: u32,
    pub cursor_len_off: usize,
    pub cursor_bytes: u32,
    pub tag_off: usize,
    pub tag_len: usize,
    pub after_tag_off: usize,
    pub event_count: u32,
    pub tail_off: usize,
    pub props_off: usize,
    pub props_len: usize,
}

/// Zero-copy parsed offsets within a menu item record (`edk/form_layout.hpp`).
#[derive(Copy, Clone, Debug, Default)]
pub struct MenuSpans {
    pub name_off: usize,
    pub name_len: usize,
    pub remark_off: usize,
    pub remark_len: usize,
    pub body_off: usize,
    pub caption_off: usize,
    pub caption_len: usize,
    pub tail_off: usize,
}

pub fn parse_unit_spans(data: &[u8]) -> Option<UnitSpans> {
    if data.len() < 24 {
        return None;
    }
    let name_off = 24usize;
    let (name_len, remark_off) = scan_cstr(data, name_off)?;
    let (remark_len, body_off) = scan_cstr(data, remark_off)?;
    if data.len().checked_sub(body_off)? < 0x20 {
        return None;
    }
    let child_count = read_u32(data, body_off + 0x1C)?;
    let child_list_start = body_off + 0x20;
    let child_bytes = (child_count as usize).checked_mul(4)?;
    let cursor_len_off = child_list_start.checked_add(child_bytes)?;
    let cursor_bytes = read_u32(data, cursor_len_off)?;
    let cursor_data_start = cursor_len_off.checked_add(4)?;
    let tag_off = cursor_data_start.checked_add(cursor_bytes as usize)?;
    if tag_off >= data.len() {
        return None;
    }
    let (tag_len, after_tag_off) = scan_cstr(data, tag_off)?;
    if data.len().checked_sub(after_tag_off)? < 0x10 {
        return None;
    }
    let event_count = read_u32(data, after_tag_off + 0x0C)?;
    let events_start = after_tag_off + 0x10;
    let events_bytes = (event_count as usize).checked_mul(8)?;
    let tail_off = events_start.checked_add(events_bytes)?;
    let props_off = tail_off.checked_add(20)?;
    if props_off > data.len() {
        return None;
    }
    Some(UnitSpans {
        name_off,
        name_len,
        remark_off,
        remark_len,
        body_off,
        child_count,
        cursor_len_off,
        cursor_bytes,
        tag_off,
        tag_len,
        after_tag_off,
        event_count,
        tail_off,
        props_off,
        props_len: data.len() - props_off,
    })
}

pub fn parse_menu_spans(data: &[u8]) -> Option<MenuSpans> {
    if data.len() < 24 {
        return None;
    }
    let name_off = 24usize;
    let (name_len, remark_off) = scan_cstr(data, name_off)?;
    let (remark_len, body_off) = scan_cstr(data, remark_off)?;
    let caption_off = body_off.checked_add(0x0C)?;
    if caption_off >= data.len() {
        return None;
    }
    let (caption_len, tail_off) = scan_cstr(data, caption_off)?;
    if data.len().checked_sub(tail_off)? < 20 {
        return None;
    }
    Some(MenuSpans {
        name_off,
        name_len,
        remark_off,
        remark_len,
        body_off,
        caption_off,
        caption_len,
        tail_off,
    })
}

#[inline]
fn resolve_handler_offset(code_base: usize, raw: u32) -> usize {
    if raw == 0 || raw == 0xFFFF_FFFF {
        return 0;
    }
    if code_base != 0 {
        code_base.wrapping_add(raw as i32 as isize as usize)
    } else {
        raw as usize
    }
}

/// One serialized unit or menu item inside a form, augmented with pointer-width native slots.
#[derive(Clone, Debug)]
pub struct UnitEntry {
    pub id: u32,
    pub is_menu: bool,
    /// Nonzero only for the lifetime of a document template instance.
    #[cfg(feature = "win32-provider")]
    pub instance_root: u32,
    pub raw: Vec<u8>,
    pub hunit: HUnit,
    pub hcursor: usize,
    pub hmenu_sub: usize,
    pub hmenu_popup: usize,
    /// Pre-relocated native handler addresses (`(event_index, addr)`).
    /// For menu items, stores `[(0, click_handler_addr)]` when non-zero.
    pub handlers: Vec<(i32, usize)>,
}

impl UnitEntry {
    pub fn from_raw(id: u32, raw: Vec<u8>, code_base: usize) -> Self {
        let dt = read_u32(&raw, 0).unwrap_or(0);
        let is_menu = is_menu_item_id(id) || dt == window_data_type(FORM_MENU_DATA_TYPE);
        let mut handlers = Vec::new();
        if is_menu {
            if let Some(sp) = parse_menu_spans(&raw) {
                let raw_h = read_u32(&raw, sp.tail_off).unwrap_or(0xFFFF_FFFF);
                let addr = resolve_handler_offset(code_base, raw_h);
                if raw_h != u32::MAX {
                    handlers.push((0, addr));
                }
            }
        } else if let Some(sp) = parse_unit_spans(&raw) {
            let base = sp.after_tag_off + 0x10;
            for i in 0..sp.event_count as usize {
                let ev_idx = read_u32(&raw, base + i * 8).unwrap_or(0) as i32;
                let raw_h = read_u32(&raw, base + i * 8 + 4).unwrap_or(0xFFFF_FFFF);
                let addr = resolve_handler_offset(code_base, raw_h);
                if raw_h != u32::MAX {
                    handlers.push((ev_idx, addr));
                }
            }
        }
        Self {
            id,
            is_menu,
            #[cfg(feature = "win32-provider")]
            instance_root: 0,
            raw,
            hunit: 0,
            hcursor: 0,
            hmenu_sub: 0,
            hmenu_popup: 0,
            handlers,
        }
    }

    #[inline]
    pub fn data_type(&self) -> DataType {
        read_u32(&self.raw, 0).unwrap_or(0)
    }

    #[inline]
    pub fn clone_source_unit_id(&self) -> u32 {
        read_u32(&self.raw, 4).unwrap_or(0)
    }

    #[cfg(windows)]
    pub fn name(&self) -> String {
        parse_unit_spans(&self.raw).map_or_else(String::new, |sp| {
            super::ui_common::decode_utf8_or_gbk(&self.raw[sp.name_off..sp.name_off + sp.name_len])
        })
    }

    /// Instantiate a template node with fresh parent/child references. Event
    /// dispatch follows the existing copy source without copying handler addresses.
    #[cfg(feature = "win32-provider")]
    pub(crate) fn instantiate(&self, root: u32, remap: &HashMap<u32, u32>) -> Option<Self> {
        let sp = parse_unit_spans(&self.raw)?;
        let mut copy = self.clone();
        copy.id = *remap.get(&self.id)?;
        copy.instance_root = root;
        copy.hunit = 0;
        copy.hcursor = 0;
        copy.handlers.clear();
        write_u32(&mut copy.raw, 4, self.id);
        let parent = self.parent_id();
        write_u32(&mut copy.raw, sp.body_off + 0x18, *remap.get(&parent).unwrap_or(&parent));
        for (idx, child) in self.child_ids().into_iter().enumerate() {
            if child != 0 {
                write_u32(&mut copy.raw, sp.body_off + 0x20 + idx * 4, *remap.get(&child)?);
            }
        }
        Some(copy)
    }

    pub fn rect(&self) -> (i32, i32, i32, i32) {
        let Some(sp) = parse_unit_spans(&self.raw) else {
            return (0, 0, 0, 0);
        };
        (
            read_u32(&self.raw, sp.body_off + 0x04).unwrap_or(0) as i32,
            read_u32(&self.raw, sp.body_off + 0x08).unwrap_or(0) as i32,
            read_u32(&self.raw, sp.body_off + 0x0C).unwrap_or(0) as i32,
            read_u32(&self.raw, sp.body_off + 0x10).unwrap_or(0) as i32,
        )
    }

    pub fn set_rect_field(&mut self, field_off: usize, val: i32) {
        if let Some(sp) = parse_unit_spans(&self.raw) {
            write_u32(&mut self.raw, sp.body_off + field_off, val as u32);
        }
    }

    pub fn parent_id(&self) -> u32 {
        parse_unit_spans(&self.raw)
            .and_then(|sp| read_u32(&self.raw, sp.body_off + 0x18))
            .unwrap_or(0)
    }

    pub fn child_ids(&self) -> Vec<u32> {
        let Some(sp) = parse_unit_spans(&self.raw) else {
            return Vec::new();
        };
        let mut out = Vec::with_capacity(sp.child_count as usize);
        let base = sp.body_off + 0x20;
        for i in 0..sp.child_count as usize {
            if let Some(v) = read_u32(&self.raw, base + i * 4) {
                out.push(v);
            }
        }
        out
    }

    pub fn flags(&self) -> u32 {
        if self.is_menu {
            parse_menu_spans(&self.raw)
                .and_then(|sp| read_u32(&self.raw, sp.body_off + 0x08))
                .unwrap_or(0)
        } else {
            parse_unit_spans(&self.raw)
                .and_then(|sp| read_u32(&self.raw, sp.after_tag_off + 0x04))
                .unwrap_or(0)
        }
    }

    pub fn set_flags(&mut self, flags: u32) {
        if self.is_menu {
            if let Some(sp) = parse_menu_spans(&self.raw) {
                write_u32(&mut self.raw, sp.body_off + 0x08, flags);
            }
        } else if let Some(sp) = parse_unit_spans(&self.raw) {
            write_u32(&mut self.raw, sp.after_tag_off + 0x04, flags);
        }
    }

    pub fn tag_bytes(&self) -> &[u8] {
        let Some(sp) = parse_unit_spans(&self.raw) else {
            return &[];
        };
        &self.raw[sp.tag_off..sp.tag_off + sp.tag_len]
    }

    pub fn set_tag_bytes(&mut self, new_tag: &[u8]) {
        let Some(sp) = parse_unit_spans(&self.raw) else {
            return;
        };
        let mut repl = Vec::with_capacity(new_tag.len() + 1);
        repl.extend_from_slice(new_tag);
        repl.push(0);
        self.raw
            .splice(sp.tag_off..sp.tag_off + sp.tag_len + 1, repl);
    }

    pub fn cursor_data(&self) -> &[u8] {
        let Some(sp) = parse_unit_spans(&self.raw) else {
            return &[];
        };
        let start = sp.cursor_len_off + 4;
        &self.raw[start..start + sp.cursor_bytes as usize]
    }

    pub fn set_cursor_data(&mut self, new_data: &[u8]) {
        let Some(sp) = parse_unit_spans(&self.raw) else {
            return;
        };
        write_u32(&mut self.raw, sp.cursor_len_off, new_data.len() as u32);
        let start = sp.cursor_len_off + 4;
        let end = start + sp.cursor_bytes as usize;
        self.raw.splice(start..end, new_data.iter().copied());
    }

    pub fn props_bytes(&self) -> &[u8] {
        let Some(sp) = parse_unit_spans(&self.raw) else {
            return &[];
        };
        &self.raw[sp.props_off..sp.props_off + sp.props_len]
    }

    // ---- Menu accessors ----

    pub fn menu_hot_key(&self) -> u32 {
        parse_menu_spans(&self.raw)
            .and_then(|sp| read_u32(&self.raw, sp.body_off))
            .unwrap_or(0)
    }

    pub fn menu_level(&self) -> i32 {
        parse_menu_spans(&self.raw)
            .and_then(|sp| read_u32(&self.raw, sp.body_off + 0x04))
            .unwrap_or(0) as i32
    }

    pub fn menu_caption_bytes(&self) -> &[u8] {
        let Some(sp) = parse_menu_spans(&self.raw) else {
            return &[];
        };
        &self.raw[sp.caption_off..sp.caption_off + sp.caption_len]
    }

    pub fn set_menu_caption_bytes(&mut self, new_caption: &[u8]) {
        let Some(sp) = parse_menu_spans(&self.raw) else {
            return;
        };
        let mut repl = Vec::with_capacity(new_caption.len() + 1);
        repl.extend_from_slice(new_caption);
        repl.push(0);
        self.raw
            .splice(sp.caption_off..sp.caption_off + sp.caption_len + 1, repl);
    }

    pub fn find_handler(&self, event_index: i32) -> usize {
        for &(idx, addr) in &self.handlers {
            if idx == event_index {
                return addr;
            }
        }
        0
    }
}

/// One deserialized form (`CWinForm`) owning both its pristine template snapshot and live units.
#[derive(Clone, Debug)]
pub struct FormEntry {
    pub form_id: u32,
    pub legacy_word0: u32,
    pub assembly_id: u32,
    pub units: Vec<UnitEntry>,
    pub template_units: Vec<UnitEntry>,
    pub haccel: usize,
    pub is_modal: bool,
    pub show_flag: i32,
    pub modal_disabled: Vec<(usize, bool)>,
    pub menu_cmd_to_unit_id: HashMap<u32, u32>,
    pub event_targets: HashMap<u32, u32>,
}

impl FormEntry {
    pub fn find_unit_index(&self, unit_id: u32) -> Option<usize> {
        if unit_id == 0 {
            return if self.units.is_empty() { None } else { Some(0) };
        }
        self.units.iter().position(|u| u.id == unit_id)
    }

    pub fn find_unit(&self, unit_id: u32) -> Option<&UnitEntry> {
        let idx = self.find_unit_index(unit_id)?;
        self.units.get(idx)
    }

    pub fn find_unit_mut(&mut self, unit_id: u32) -> Option<&mut UnitEntry> {
        let idx = self.find_unit_index(unit_id)?;
        self.units.get_mut(idx)
    }

    pub fn main_unit_id(&self) -> u32 {
        self.units.first().map(|u| u.id).unwrap_or(0)
    }

    pub fn main_hunit(&self) -> HUnit {
        self.units.first().map(|u| u.hunit).unwrap_or(0)
    }

    /// Returns `(first_menu_index, menu_count)` matching `CWinUnitIDManger::GetMenuCount`.
    pub fn menu_span(&self) -> (usize, usize) {
        let Some(first) = self.units.iter().position(|u| u.is_menu) else {
            return (0, 0);
        };
        let count = self.units[first..]
            .iter()
            .take_while(|u| u.is_menu)
            .count();
        (first, count)
    }

    /// Snapshots active units into `template_units` right before creating a form window.
    pub fn save_template_snapshot(&mut self) {
        self.template_units = self.units.clone();
        for u in &mut self.template_units {
            u.hunit = 0;
            u.hcursor = 0;
            u.hmenu_sub = 0;
            u.hmenu_popup = 0;
        }
    }

    /// Restores pristine template units after the main form window is destroyed.
    pub fn restore_template_snapshot(&mut self) {
        if !self.template_units.is_empty() {
            self.units = self.template_units.clone();
        } else {
            for u in &mut self.units {
                u.hunit = 0;
                u.hcursor = 0;
                u.hmenu_sub = 0;
                u.hmenu_popup = 0;
            }
        }
        self.is_modal = false;
        self.show_flag = 0;
        self.menu_cmd_to_unit_id.clear();
        self.event_targets.clear();
    }

    // Tags can change at runtime. Read the current archive in component order.
    pub fn tagged_child(&self, tag: i32) -> Option<&UnitEntry> {
        self.units.iter().skip(1).find(|u| {
            !u.is_menu && u.hunit != 0
                && std::str::from_utf8(u.tag_bytes()).ok()
                    .and_then(|s| s.trim().parse::<i32>().ok()) == Some(tag)
        })
    }

    pub fn forward_events(&mut self, source: u32, target: Option<u32>) -> bool {
        if source == 0 || source == self.main_unit_id() {
            self.event_targets.clear();
            return true;
        }
        let Some(from) = self.find_unit(source) else { return false };
        if from.is_menu || from.hunit == 0 { return false; }
        if let Some(id) = target.filter(|&id| id != source) {
            let Some(to) = self.find_unit(id) else { return false };
            if to.hunit == 0 || to.is_menu || to.data_type() != from.data_type() {
                return false;
            }
            self.event_targets.insert(source, id);
        } else {
            self.event_targets.remove(&source);
        }
        true
    }

    /// Resolves the C-ABI event adapter address for `(unit_id, event_index)`,
    /// following `clone_source_unit_id` chain.
    pub fn find_event_handler(&self, unit_id: u32, event_index: i32) -> Option<usize> {
        // Resolve only the handler. The host keeps the original event source.
        let target = self.event_targets.get(&unit_id).copied().unwrap_or(unit_id);
        let mut cur = self.find_unit(target)?;
        let dt = cur.data_type();
        // Follow copy-unit (`复制窗口组件`) source chain up to original template unit
        let mut hops = 0usize;
        while hops < 32 {
            let src_id = cur.clone_source_unit_id();
            if src_id == 0 {
                break;
            }
            let Some(parent) = self.find_unit(src_id) else {
                break;
            };
            if parent.data_type() != dt {
                break;
            }
            cur = parent;
            hops += 1;
        }
        let target_idx = if cur.is_menu { 0 } else { event_index };
        let address = cur.find_handler(target_idx);
        (address != 0).then_some(address)
    }

    /// Snapshots all parent `选择夹` (`0x10015`) `(tab_hwnd, page_index)` entries owning `unit_id`.
    /// Call under lock, then pass the result to [`eval_on_selected_tab`] AFTER releasing the lock
    /// so user-subclassed tab WndProcs cannot re-enter `app_state()` and deadlock.
    #[cfg(windows)]
    pub fn tab_owners_of_unit(&self, unit_id: u32) -> Vec<(Handle, u32)> {
        let mut owners = Vec::new();
        for u in &self.units {
            if u.is_menu || u.data_type() != window_data_type(FORM_TAB_DATA_TYPE) {
                continue;
            }
            let children = u.child_ids();
            let mut page = 0u32;
            for &cid in &children {
                if cid == 0 {
                    page += 1;
                } else if cid == unit_id {
                    owners.push((ui_host::get_hwnd_of_cwnd_object(u.hunit), page));
                    break;
                }
            }
        }
        owners
    }

    /// Snapshots `(tab_hwnd, [(page, child_hwnd, is_visible)])` for a `选择夹` (`0x10015`) tab control.
    /// Call under lock, then pass to [`apply_tab_visibility`] AFTER releasing `app_state()`.
    #[cfg(windows)]
    pub fn tab_children_snapshot(&self, tab_unit_id: u32) -> Option<(Handle, Vec<(u32, Handle, bool)>)> {
        let tab = self.find_unit(tab_unit_id)?;
        let tab_hwnd = ui_host::get_hwnd_of_cwnd_object(tab.hunit);
        if tab_hwnd.is_null() {
            return None;
        }
        let mut page = 0u32;
        let mut children = Vec::new();
        for &cid in &tab.child_ids() {
            if cid == 0 {
                page += 1;
                continue;
            }
            if let Some(child) = self.find_unit(cid) {
                let child_hwnd = ui_host::get_hwnd_of_cwnd_object(child.hunit);
                if !child_hwnd.is_null() {
                    children.push((page, child_hwnd, (child.flags() & UNIT_FLAG_VISIBLE) != 0));
                }
            }
        }
        Some((tab_hwnd, children))
    }

    /// Checks whether `unit_id` is on the currently selected page of every parent `选择夹` (`0x10015`).
    /// NOTE: Must NOT be called while holding `app_state().lock()`; prefer `tab_owners_of_unit` + `eval_on_selected_tab`.
    #[cfg(windows)]
    pub fn is_on_selected_tab(&self, unit_id: u32) -> bool {
        let owners = self.tab_owners_of_unit(unit_id);
        eval_on_selected_tab(&owners)
    }

    /// Synchronizes visibility of all child units belonging to a `选择夹` (`0x10015`) tab control
    /// (`NRS_CHK_TAB_VISIBLE`, matching `CWinUnitIDManger::ChkTabVisible`).
    /// NOTE: Must NOT be called while holding `app_state().lock()`; prefer `tab_children_snapshot` + `apply_tab_visibility`.
    #[cfg(windows)]
    pub fn chk_tab_visible(&self, tab_unit_id: u32) {
        if let Some((tab_hwnd, children)) = self.tab_children_snapshot(tab_unit_id) {
            apply_tab_visibility(tab_hwnd, &children);
        }
    }

    /// Finds unit index (>= 1) matching `hwnd` (or direct child of a composite unit).
    #[cfg(windows)]
    pub fn find_unit_index_by_hwnd(&self, mut hwnd: Handle, allow_parent_hop: bool) -> Option<usize> {
        if hwnd.is_null() {
            return None;
        }
        for hop in 0..=usize::from(allow_parent_hop) {
            // Pass 1: exact HWND match (avoid matching parent container or root form before the child unit itself).
            for (i, u) in self.units.iter().enumerate() {
                if u.is_menu || u.hunit == 0 {
                    continue;
                }
                let uh = ui_host::get_hwnd_of_cwnd_object(u.hunit);
                if uh == hwnd {
                    return if i == 0 { None } else { Some(i) };
                }
            }
            // Pass 2: internal child HWND (e.g., ComboBox inner Edit / ListView Header) under a non-root control.
            for (i, u) in self.units.iter().enumerate().skip(1) {
                if u.is_menu || u.hunit == 0 {
                    continue;
                }
                let uh = ui_host::get_hwnd_of_cwnd_object(u.hunit);
                if !uh.is_null() && unsafe { w32::IsChild(uh, hwnd) != 0 } {
                    return Some(i);
                }
            }
            if hop == 0 && allow_parent_hop {
                hwnd = unsafe { w32::GetParent(hwnd) };
                if hwnd.is_null() {
                    break;
                }
            }
        }
        None
    }
}

/// Process-wide store of deserialized forms (`CWinIDManger` replacement).
#[derive(Default, Debug)]
pub struct FormStore {
    pub forms: Vec<FormEntry>,
}

impl FormStore {
    pub fn clear(&mut self) {
        self.forms.clear();
    }

    pub fn find_form(&self, form_id: u32) -> Option<&FormEntry> {
        self.forms.iter().find(|f| f.form_id == form_id)
    }

    pub fn find_form_mut(&mut self, form_id: u32) -> Option<&mut FormEntry> {
        self.forms.iter_mut().find(|f| f.form_id == form_id)
    }

    pub fn is_empty(&self) -> bool {
        self.forms.is_empty()
    }

    pub fn len(&self) -> usize {
        self.forms.len()
    }

    /// Parses a binary Easy Language form archive produced by `SerializeForms` / `e.exe`
    /// and appends all parsed forms into this store.
    pub fn load_archive(&mut self, data: &[u8], code_base: usize) -> Result<usize, &'static str> {
        if data.is_empty() {
            return Ok(0);
        }
        let mut pos = 0usize;
        let table_bytes = read_u32(data, pos).ok_or("truncated form table length")? as usize;
        pos += 4;
        if table_bytes % 8 != 0 {
            return Err("unaligned form table length");
        }
        let form_count = table_bytes / 8;
        if pos.checked_add(table_bytes).map_or(true, |end| end > data.len()) {
            return Err("truncated form ID table");
        }

        let mut form_ids = Vec::with_capacity(form_count);
        for i in 0..form_count {
            form_ids.push(read_u32(data, pos + i * 4).unwrap_or(0));
        }
        pos += table_bytes; // skip form_ids[N] + placeholders[N]

        let mut parsed = Vec::with_capacity(form_count);
        for &form_id in &form_ids {
            if pos.checked_add(24).map_or(true, |end| end > data.len()) {
                return Err("truncated form header");
            }
            let legacy_word0 = read_u32(data, pos).unwrap_or(0);
            let assembly_id = read_u32(data, pos + 4).unwrap_or(0);
            // pos+8, pos+12 are reserved (0, 0)
            let unit_count = read_u32(data, pos + 16).unwrap_or(0) as usize;
            let data_and_table_bytes = read_u32(data, pos + 20).unwrap_or(0) as usize;
            pos += 24;

            let unit_table_bytes = unit_count.checked_mul(8).ok_or("unit count overflow")?;
            if data_and_table_bytes < unit_table_bytes {
                return Err("invalid unit data size");
            }
            let records_bytes = data_and_table_bytes - unit_table_bytes;
            if pos
                .checked_add(data_and_table_bytes)
                .map_or(true, |end| end > data.len())
            {
                return Err("truncated form unit payload");
            }

            let mut unit_ids = Vec::with_capacity(unit_count);
            for i in 0..unit_count {
                unit_ids.push(read_u32(data, pos + i * 4).unwrap_or(0));
            }
            let offsets_base = pos + unit_count * 4;
            let mut offsets = Vec::with_capacity(unit_count);
            for i in 0..unit_count {
                offsets.push(read_u32(data, offsets_base + i * 4).unwrap_or(0) as usize);
            }
            let records_base = pos + unit_table_bytes;
            let records_slice = &data[records_base..records_base + records_bytes];
            pos += data_and_table_bytes;

            let mut units = Vec::with_capacity(unit_count);
            for i in 0..unit_count {
                let off = offsets[i];
                let rec_len = read_u32(records_slice, off).ok_or("truncated unit length")? as usize;
                let rec_start = off.checked_add(4).ok_or("unit record offset overflow")?;
                let rec_end = rec_start
                    .checked_add(rec_len)
                    .ok_or("unit record end overflow")?;
                if rec_end > records_slice.len() {
                    return Err("unit record out of bounds");
                }
                let raw = records_slice[rec_start..rec_end].to_vec();
                units.push(UnitEntry::from_raw(unit_ids[i], raw, code_base));
            }

            let form = FormEntry {
                form_id,
                legacy_word0,
                assembly_id,
                template_units: Vec::new(),
                units,
                haccel: 0,
                is_modal: false,
                show_flag: 0,
                modal_disabled: Vec::new(),
                menu_cmd_to_unit_id: HashMap::new(),
                event_targets: HashMap::new(),
            };
            parsed.push(form);
        }

        for form in &mut parsed { form.save_template_snapshot(); }
        let added = parsed.len();
        self.forms.extend(parsed);
        Ok(added)
    }

    #[cfg(windows)]
    pub fn has_live_window(&self) -> bool {
        for f in &self.forms {
            let h = f.main_hunit();
            if h != 0 {
                let hwnd = ui_host::get_hwnd_of_cwnd_object(h);
                if !hwnd.is_null() && unsafe { w32::IsWindow(hwnd) != 0 } {
                    return true;
                }
            }
        }
        false
    }

    #[cfg(not(windows))]
    pub fn has_live_window(&self) -> bool {
        false
    }

    #[cfg(windows)]
    pub fn is_e_win(&self, hwnd: Handle) -> bool {
        if hwnd.is_null() || unsafe { w32::IsWindow(hwnd) == 0 } {
            return false;
        }
        for f in &self.forms {
            for u in &f.units {
                if !u.is_menu && u.hunit != 0 && ui_host::get_hwnd_of_cwnd_object(u.hunit) == hwnd {
                    return true;
                }
            }
        }
        false
    }

    #[cfg(not(windows))]
    pub fn is_e_win(&self, _hwnd: Handle) -> bool {
        false
    }

    /// Finds `(form_id, menu_unit_id)` for a `WM_COMMAND` menu item ID (`>= 20000`).
    pub fn resolve_menu_command(&self, form_id: u32, cmd_id: u32) -> Option<u32> {
        let form = self.find_form(form_id)?;
        form.menu_cmd_to_unit_id.get(&cmd_id).copied()
    }

    /// Collects all live top-level form HWNDs (used for modal disabling and shutdown cleanup).
    #[cfg(windows)]
    pub fn live_top_level_hwnds(&self, exclude_form_id: u32) -> Vec<(u32, Handle)> {
        let mut out = Vec::new();
        for f in &self.forms {
            if f.form_id == exclude_form_id {
                continue;
            }
            let h = f.main_hunit();
            if h != 0 {
                let hwnd = ui_host::get_hwnd_of_cwnd_object(h);
                if !hwnd.is_null() && unsafe { w32::IsWindow(hwnd) != 0 } {
                    out.push((f.form_id, hwnd));
                }
            }
        }
        out
    }
}

/// Evaluates whether a child unit's parent `选择夹` tabs all have the child's page selected.
/// Must be called WITHOUT holding `app_state().lock()` because `SendMessageW(TCM_GETCURSEL)`
/// invokes subclassed tab WndProcs synchronously on the current thread.
#[cfg(windows)]
pub fn eval_on_selected_tab(owners: &[(Handle, u32)]) -> bool {
    let mut visible = true;
    for &(hwnd, page) in owners {
        if hwnd.is_null() || unsafe { w32::IsWindow(hwnd) == 0 } {
            return visible;
        }
        // TCM_GETCURSEL = 0x130B
        let sel = unsafe { w32::SendMessageW(hwnd, 0x130B, 0, 0) };
        let sel_u = if sel < 0 { 0u32 } else { sel as u32 };
        visible = visible && (page == sel_u);
    }
    visible
}

/// Applies `NRS_CHK_TAB_VISIBLE` child visibility updates WITHOUT holding `app_state().lock()`.
#[cfg(windows)]
pub fn apply_tab_visibility(tab_hwnd: Handle, children: &[(u32, Handle, bool)]) {
    if tab_hwnd.is_null() || unsafe { w32::IsWindow(tab_hwnd) == 0 } {
        return;
    }
    // TCM_GETCURSEL = 0x130B
    let sel = unsafe { w32::SendMessageW(tab_hwnd, 0x130B, 0, 0) };
    let sel_u = if sel < 0 { 0u32 } else { sel as u32 };
    for &(page, child_hwnd, is_vis) in children {
        if !child_hwnd.is_null() && unsafe { w32::IsWindow(child_hwnd) != 0 } {
            let want_show = (page == sel_u) && is_vis;
            unsafe {
                w32::ShowWindow(
                    child_hwnd,
                    if want_show { w32::SW_SHOWNA } else { w32::SW_HIDE },
                );
            }
        }
    }
}

/// Cursor ID mapping helper matching `GetWinCursorType` / `GetWinCursorTypeIndex` (`krnl2.cpp`).
pub fn cursor_index_to_win_id(idx: i32) -> i32 {
    match idx {
        -1 => 32512, // IDC_ARROW
        -2 => 32515, // IDC_CROSS
        -3 => 32513, // IDC_IBEAM
        -4 => 32648, // IDC_NO
        -5 => 32646, // IDC_SIZEALL
        -6 => 32643, // IDC_SIZENESW
        -7 => 32645, // IDC_SIZENS
        -8 => 32642, // IDC_SIZENWSE
        -9 => 32644, // IDC_SIZEWE
        -10 => 32516, // IDC_UPARROW
        -11 => 32514, // IDC_WAIT
        -12 => 32650, // IDC_APPSTARTING
        -13 => 32651, // IDC_HELP
        -14 => 32649, // IDC_HAND
        other => other,
    }
}

pub fn win_id_to_cursor_index(id: i32) -> i32 {
    match id {
        32512 => -1,
        32515 => -2,
        32513 => -3,
        32648 => -4,
        32646 => -5,
        32643 => -6,
        32645 => -7,
        32642 => -8,
        32644 => -9,
        32516 => -10,
        32514 => -11,
        32650 => -12,
        32651 => -13,
        32649 => -14,
        other => other,
    }
}

/// Builds a Win32 `HCURSOR` from an Easy Language cursor blob (4-byte built-in ID or `.CUR` bytes).
#[cfg(windows)]
pub fn create_cursor_from_data(data: &[u8]) -> usize {
    if data.len() == 4 {
        let raw_id = i32::from_le_bytes([data[0], data[1], data[2], data[3]]);
        if raw_id == 0 {
            return 0;
        }
        let win_id = if raw_id < 0 {
            cursor_index_to_win_id(raw_id)
        } else {
            raw_id
        };
        if win_id > 0 && win_id <= 0xFFFF {
            let h = unsafe { w32::LoadCursorW(core::ptr::null_mut(), win_id as usize as *const u16) };
            return h as usize;
        }
        return 0;
    }
    if data.len() > 4 {
        if let Some(img) = crate::runtime::image::decode(data, 0) {
            let h = crate::runtime::ui_common::create_hicon_from_rgba(&img, true);
            return h as usize;
        }
    }
    0
}

#[cfg(windows)]
pub fn destroy_cursor_handle(h: usize) {
    extern "system" {
        fn DestroyCursor(h_cursor: *mut c_void) -> i32;
    }
    if h != 0 {
        unsafe {
            let _ = DestroyCursor(h as *mut c_void);
        }
    }
}
