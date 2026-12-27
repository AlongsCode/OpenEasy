//! `GetQuickKeyName`, `RefrushMenu`, `QueryMenuItem`).

use core::ffi::{c_char, c_void};
use std::collections::HashMap;

use crate::runtime::form_archive::{
    FormEntry, MENU_FLAG_CHECKED, MENU_FLAG_DISABLED, MENU_FLAG_HIDDEN,
};

#[cfg(windows)]
use crate::runtime::ui_common::w32;

pub const MENU_CMD_BASE: u32 = 20000;

/// `(fVirt_base, vk_code, display_name)` for Easy Language's 78 menu shortcuts (`0..=77`).
pub fn quick_key_info(idx: u32) -> Option<(u8, u16, &'static str)> {
    const FSHIFT: u8 = 0x04;
    const FCONTROL: u8 = 0x08;
    const NAMES: [&str; 77] = [
        "（无）",
        "Ctrl+A", "Ctrl+B", "Ctrl+C", "Ctrl+D", "Ctrl+E", "Ctrl+F", "Ctrl+G",
        "Ctrl+H", "Ctrl+I", "Ctrl+J", "Ctrl+K", "Ctrl+L", "Ctrl+M", "Ctrl+N",
        "Ctrl+O", "Ctrl+P", "Ctrl+Q", "Ctrl+R", "Ctrl+S", "Ctrl+T", "Ctrl+U",
        "Ctrl+V", "Ctrl+W", "Ctrl+X", "Ctrl+Y", "Ctrl+Z",
        "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12",
        "Ctrl+F1", "Ctrl+F2", "Ctrl+F3", "Ctrl+F4", "Ctrl+F5", "Ctrl+F6",
        "Ctrl+F7", "Ctrl+F8", "Ctrl+F9", "Ctrl+F10", "Ctrl+F11", "Ctrl+F12",
        "Shift+F1", "Shift+F2", "Shift+F3", "Shift+F4", "Shift+F5", "Shift+F6",
        "Shift+F7", "Shift+F8", "Shift+F9", "Shift+F10", "Shift+F11", "Shift+F12",
        "Ctrl+Shift+F1", "Ctrl+Shift+F2", "Ctrl+Shift+F3", "Ctrl+Shift+F4",
        "Ctrl+Shift+F5", "Ctrl+Shift+F6", "Ctrl+Shift+F7", "Ctrl+Shift+F8",
        "Ctrl+Shift+F9", "Ctrl+Shift+F10", "Ctrl+Shift+F11", "Ctrl+Shift+F12",
        "Ins", "Del",
    ];
    let i = idx as usize;
    if i == 0 || i >= NAMES.len() {
        return None;
    }
    let (fvirt, vk) = match i {
        1..=26 => (FCONTROL, (0x41 + (i - 1)) as u16),
        27..=38 => (0, (0x70 + (i - 27)) as u16),
        39..=50 => (FCONTROL, (0x70 + (i - 39)) as u16),
        51..=62 => (FSHIFT, (0x70 + (i - 51)) as u16),
        63..=74 => (FCONTROL | FSHIFT, (0x70 + (i - 63)) as u16),
        75 => (0, 0x2D),
        76 => (0, 0x2E),
        _ => return None,
    };
    Some((fvirt, vk, NAMES[i]))
}

#[repr(C)]
pub struct MenuItemQuery {
    pub form_id: u32,
    pub command_id: u32,
    pub title: [c_char; 256],
    pub unit_id: u32,
    pub sort: u32,
    pub visible: i32,
}

/// Answers `NRS_GET_MENU_ITEM_INFO (2038)`.
pub fn query_menu_item(form: &FormEntry, query: &mut MenuItemQuery) -> bool {
    if query.command_id < MENU_CMD_BASE {
        return false;
    }
    let (first, count) = form.menu_span();
    let offset = (query.command_id - MENU_CMD_BASE) as usize;
    if offset >= count {
        return false;
    }
    let item = &form.units[first + offset];
    let mut text = String::from_utf8_lossy(item.menu_caption_bytes()).into_owned();
    if let Some((_, _, key_name)) = quick_key_info(item.menu_hot_key()) {
        text.push('\t');
        text.push_str(key_name);
    }
    let bytes = text.as_bytes();
    let copy_len = bytes.len().min(250);
    for b in &mut query.title {
        *b = 0;
    }
    for i in 0..copy_len {
        query.title[i] = bytes[i] as c_char;
    }
    query.unit_id = item.id;
    query.sort = item.menu_level() as u32;
    query.visible = if (item.flags() & MENU_FLAG_HIDDEN) == 0 { 1 } else { 0 };
    true
}

#[cfg(windows)]
mod win_menu {
    use super::*;
    use core::ptr;

    #[repr(C)]
    #[derive(Copy, Clone)]
    struct Accel {
        f_virt: u8,
        pad: u8,
        key: u16,
        cmd: u16,
    }

    const MF_STRING: u32 = 0x0000_0000;
    const MF_GRAYED: u32 = 0x0000_0001;
    const MF_CHECKED: u32 = 0x0000_0008;
    const MF_POPUP: u32 = 0x0000_0010;
    const MF_SEPARATOR: u32 = 0x0000_0800;

    extern "system" {
        fn CreateMenu() -> *mut c_void;
        fn CreatePopupMenu() -> *mut c_void;
        fn AppendMenuW(
            h_menu: *mut c_void,
            u_flags: u32,
            u_id_new_item: usize,
            lp_new_item: *const u16,
        ) -> i32;
        fn CreateAcceleratorTableW(paccel: *const Accel, c_accel: i32) -> *mut c_void;
        fn DestroyAcceleratorTable(h_accel: *mut c_void) -> i32;
        fn SetMenu(h_wnd: *mut c_void, h_menu: *mut c_void) -> i32;
        fn GetMenu(h_wnd: *mut c_void) -> *mut c_void;
        fn DrawMenuBar(h_wnd: *mut c_void) -> i32;
        fn RegisterWindowMessageW(lp_string: *const u16) -> u32;
        fn SendMessageW(h_wnd: *mut c_void, msg: u32, w_param: usize, l_param: isize) -> isize;
    }

    fn detached_menu_swap_msg() -> u32 {
        static MSG: std::sync::OnceLock<u32> = std::sync::OnceLock::new();
        *MSG.get_or_init(|| {
            const NAME: &[u16] = &[
                b'E' as u16, b'R' as u16, b'T' as u16, b'_' as u16,
                b'D' as u16, b'E' as u16, b'T' as u16, b'A' as u16, b'C' as u16, b'H' as u16, b'E' as u16, b'D' as u16, b'_' as u16,
                b'H' as u16, b'M' as u16, b'E' as u16, b'N' as u16, b'U' as u16, b'_' as u16,
                b'S' as u16, b'W' as u16, b'A' as u16, b'P' as u16, 0,
            ];
            unsafe { RegisterWindowMessageW(NAME.as_ptr()) }
        })
    }

    pub fn destroy_accel(haccel: usize) {
        if haccel != 0 {
            unsafe {
                let _ = DestroyAcceleratorTable(haccel as *mut c_void);
            }
        }
    }

    /// Builds a Win32 menu bar (`HMENU`) + accelerator table (`HACCEL`) + command-ID map
    /// from `form`'s menu items.
    pub fn build_form_menu(form: &mut FormEntry) -> (usize, usize) {
        form.menu_cmd_to_unit_id.clear();
        let (first, count) = form.menu_span();
        if count == 0 {
            return (0, 0);
        }

        let top_menu = unsafe { CreateMenu() };
        if top_menu.is_null() {
            return (0, 0);
        }

        let mut accels: Vec<Accel> = Vec::new();
        let mut cmd_map: HashMap<u32, u32> = HashMap::new();

        // Snapshot menu descriptors so we can mutate `hmenu_sub` cleanly afterwards.
        struct ItemDesc {
            unit_idx: usize,
            unit_id: u32,
            cmd_id: u32,
            level: i32,
            flags: u32,
            hot_key: u32,
            caption: String,
        }
        let mut items = Vec::with_capacity(count);
        for off in 0..count {
            let u = &mut form.units[first + off];
            u.hmenu_sub = 0;
            u.hmenu_popup = 0;
            let cmd_id = MENU_CMD_BASE + off as u32;
            let caption = String::from_utf8_lossy(u.menu_caption_bytes()).into_owned();
            // Always register non-separator menu items in `cmd_map` so items under hidden
            // popup-only roots (e.g. `_启动窗口.弹出菜单(弹出菜单, ...)`) still dispatch `被选择`.
            if caption != "-" {
                cmd_map.insert(cmd_id, u.id);
            }
            items.push(ItemDesc {
                unit_idx: first + off,
                unit_id: u.id,
                cmd_id,
                level: u.menu_level(),
                flags: u.flags(),
                hot_key: u.menu_hot_key(),
                caption,
            });
        }

        // Stack of `(level, hmenu)`. Root menu bar is at synthetic level -1.
        let mut stack: Vec<(i32, *mut c_void)> = vec![(-1, top_menu)];
        let mut visible_top_count: usize = 0;
        let mut i = 0usize;
        while i < items.len() {
            let cur = &items[i];
            if (cur.flags & MENU_FLAG_HIDDEN) != 0 {
                // Skip hidden item AND its nested descendants in the visible menu bar
                let hidden_lvl = cur.level;
                i += 1;
                while i < items.len() && items[i].level > hidden_lvl {
                    i += 1;
                }
                continue;
            }

            // Pop stack until top has level < cur.level
            while stack.len() > 1 && stack.last().map(|x| x.0).unwrap_or(-1) >= cur.level {
                stack.pop();
            }
            let parent_menu = stack.last().map(|x| x.1).unwrap_or(top_menu);

            // Check if next item has strictly deeper level -> submenu popup
            let has_children = (i + 1) < items.len() && items[i + 1].level > cur.level;

            let mut label = cur.caption.clone();
            if let Some((fvirt, vk, key_name)) = quick_key_info(cur.hot_key) {
                if !has_children {
                    label.push('\t');
                    label.push_str(key_name);
                    if (cur.flags & MENU_FLAG_DISABLED) == 0 && vk != 0 {
                        accels.push(Accel {
                            f_virt: fvirt | 0x03, // FVIRTKEY | FNOINVERT
                            pad: 0,
                            key: vk,
                            cmd: cur.cmd_id as u16,
                        });
                    }
                }
            }
            let wide = edk::ui::to_wide_nul(&label);

            let mut mflags = MF_STRING;
            if (cur.flags & MENU_FLAG_DISABLED) != 0 {
                mflags |= MF_GRAYED;
            }
            if (cur.flags & MENU_FLAG_CHECKED) != 0 {
                mflags |= MF_CHECKED;
            }

            if has_children {
                let sub = unsafe { CreatePopupMenu() };
                if !sub.is_null() {
                    unsafe {
                        let _ = AppendMenuW(parent_menu, mflags | MF_POPUP, sub as usize, wide.as_ptr());
                    }
                    if parent_menu == top_menu {
                        visible_top_count += 1;
                    }
                    form.units[cur.unit_idx].hmenu_sub = sub as usize;
                    stack.push((cur.level, sub));
                }
            } else if cur.caption == "-" {
                unsafe {
                    let _ = AppendMenuW(parent_menu, MF_SEPARATOR, 0, ptr::null());
                }
                if parent_menu == top_menu {
                    visible_top_count += 1;
                }
            } else {
                unsafe {
                    let _ = AppendMenuW(parent_menu, mflags, cur.cmd_id as usize, wide.as_ptr());
                }
                if parent_menu == top_menu {
                    visible_top_count += 1;
                }
                cmd_map.insert(cur.cmd_id, cur.unit_id);
            }
            i += 1;
        }

        form.menu_cmd_to_unit_id = cmd_map;
        let haccel = if accels.is_empty() {
            0
        } else {
            unsafe { CreateAcceleratorTableW(accels.as_ptr(), accels.len() as i32) as usize }
        };
        if visible_top_count == 0 {
            unsafe {
                w32::DestroyMenu(top_menu);
            }
            return (0, haccel);
        }
        (top_menu as usize, haccel)
    }

    /// Builds a fresh standalone Win32 popup `HMENU` containing all visible descendants of
    /// `target_unit_id` (works for hidden top-level popup menus like `弹出菜单`, visible top-level
    /// menus, and nested submenus). Caller must `DestroyMenu` the returned handle when done.
    pub fn build_popup_menu_for_unit(form: &mut FormEntry, target_unit_id: u32) -> *mut c_void {
        let (first, count) = form.menu_span();
        if count == 0 {
            return ptr::null_mut();
        }
        let Some(target_off) = (0..count).find(|&off| form.units[first + off].id == target_unit_id) else {
            return ptr::null_mut();
        };
        let root_level = form.units[first + target_off].menu_level();

        // Collect all strictly deeper descendants immediately following `target_off`.
        let mut end_off = target_off + 1;
        while end_off < count && form.units[first + end_off].menu_level() > root_level {
            end_off += 1;
        }
        if end_off <= target_off + 1 {
            return ptr::null_mut();
        }

        let popup = unsafe { CreatePopupMenu() };
        if popup.is_null() {
            return ptr::null_mut();
        }

        struct ChildDesc {
            unit_id: u32,
            cmd_id: u32,
            level: i32,
            flags: u32,
            hot_key: u32,
            caption: String,
        }
        let mut children = Vec::with_capacity(end_off - (target_off + 1));
        for off in (target_off + 1)..end_off {
            let u = &form.units[first + off];
            children.push(ChildDesc {
                unit_id: u.id,
                cmd_id: MENU_CMD_BASE + off as u32,
                level: u.menu_level(),
                flags: u.flags(),
                hot_key: u.menu_hot_key(),
                caption: String::from_utf8_lossy(u.menu_caption_bytes()).into_owned(),
            });
        }

        let mut stack: Vec<(i32, *mut c_void)> = vec![(root_level, popup)];
        let mut added: usize = 0;
        let mut i = 0usize;
        while i < children.len() {
            let cur = &children[i];
            if (cur.flags & MENU_FLAG_HIDDEN) != 0 {
                let hidden_lvl = cur.level;
                i += 1;
                while i < children.len() && children[i].level > hidden_lvl {
                    i += 1;
                }
                continue;
            }
            while stack.len() > 1 && stack.last().map(|x| x.0).unwrap_or(root_level) >= cur.level {
                stack.pop();
            }
            let parent_menu = stack.last().map(|x| x.1).unwrap_or(popup);
            let has_children = (i + 1) < children.len() && children[i + 1].level > cur.level;

            let mut label = cur.caption.clone();
            if let Some((_, _, key_name)) = quick_key_info(cur.hot_key) {
                if !has_children {
                    label.push('\t');
                    label.push_str(key_name);
                }
            }
            let wide = edk::ui::to_wide_nul(&label);

            let mut mflags = MF_STRING;
            if (cur.flags & MENU_FLAG_DISABLED) != 0 {
                mflags |= MF_GRAYED;
            }
            if (cur.flags & MENU_FLAG_CHECKED) != 0 {
                mflags |= MF_CHECKED;
            }

            if has_children {
                let sub = unsafe { CreatePopupMenu() };
                if !sub.is_null() {
                    unsafe {
                        let _ = AppendMenuW(parent_menu, mflags | MF_POPUP, sub as usize, wide.as_ptr());
                    }
                    added += 1;
                    stack.push((cur.level, sub));
                }
            } else if cur.caption == "-" {
                unsafe {
                    let _ = AppendMenuW(parent_menu, MF_SEPARATOR, 0, ptr::null());
                }
                added += 1;
            } else {
                unsafe {
                    let _ = AppendMenuW(parent_menu, mflags, cur.cmd_id as usize, wide.as_ptr());
                }
                form.menu_cmd_to_unit_id.insert(cur.cmd_id, cur.unit_id);
                added += 1;
            }
            i += 1;
        }

        if added == 0 {
            unsafe {
                w32::DestroyMenu(popup);
            }
            return ptr::null_mut();
        }
        popup
    }

    /// Win32 handles prepared while holding `app_state()`, to be applied after dropping the lock
    /// so synchronous `WM_NCCALCSIZE` / `WM_SIZE` messages dispatched by `SetMenu` / `DrawMenuBar`
    /// cannot deadlock on subclassed windows that re-enter `krnln`.
    pub struct PendingMenuRefresh {
        pub hwnd: *mut c_void,
        pub old_menu: *mut c_void,
        pub new_menu: *mut c_void,
    }

    /// Rebuilds the Win32 menu/accelerator handles under the lock without invoking `SetMenu`/`DrawMenuBar`.
    pub fn prepare_refresh_form_menu(form: &mut FormEntry, hwnd: *mut c_void) -> Option<PendingMenuRefresh> {
        if hwnd.is_null() || unsafe { w32::IsWindow(hwnd) == 0 } {
            return None;
        }
        let old_menu = unsafe { GetMenu(hwnd) };
        let (new_menu, new_accel) = build_form_menu(form);
        destroy_accel(form.haccel);
        form.haccel = new_accel;
        Some(PendingMenuRefresh {
            hwnd,
            old_menu,
            new_menu: new_menu as *mut c_void,
        })
    }

    /// Applies a prepared menu refresh outside any `app_state()` lock.
    pub fn apply_refresh_form_menu(pending: PendingMenuRefresh) {
        if pending.hwnd.is_null() || unsafe { w32::IsWindow(pending.hwnd) == 0 } {
            if !pending.new_menu.is_null() {
                unsafe {
                    w32::DestroyMenu(pending.new_menu);
                }
            }
            return;
        }
        unsafe {
            // If a docked menu strip (e.g. winworkspace) detached the native menu bar,
            // hand over the rebuilt HMENU directly without calling SetMenu/DrawMenuBar,
            // avoiding synchronous WM_NCCALCSIZE/WM_SIZE client-area shrink/grow flicker.
            if pending.old_menu.is_null() {
                if pending.new_menu.is_null() {
                    return;
                }
                let swap_msg = detached_menu_swap_msg();
                if swap_msg != 0
                    && SendMessageW(pending.hwnd, swap_msg, pending.new_menu as usize, 0) != 0
                {
                    return;
                }
            }
            let _ = SetMenu(pending.hwnd, pending.new_menu);
            let _ = DrawMenuBar(pending.hwnd);
            if !pending.old_menu.is_null() && pending.old_menu != pending.new_menu {
                w32::DestroyMenu(pending.old_menu);
            }
        }
    }

    /// Rebuilds and re-attaches a form's Win32 menu bar and accelerator table (`RefrushMenu`).
    pub fn refresh_form_menu(form: &mut FormEntry, hwnd: *mut c_void) {
        if let Some(pending) = prepare_refresh_form_menu(form, hwnd) {
            apply_refresh_form_menu(pending);
        }
    }
}

#[cfg(windows)]
pub use win_menu::{
    apply_refresh_form_menu, build_form_menu, build_popup_menu_for_unit, destroy_accel,
    prepare_refresh_form_menu, refresh_form_menu, PendingMenuRefresh,
};

#[cfg(not(windows))]
pub fn build_form_menu(_form: &mut FormEntry) -> (usize, usize) {
    (0, 0)
}

#[cfg(not(windows))]
pub fn destroy_accel(_haccel: usize) {}

#[cfg(not(windows))]
pub fn refresh_form_menu(_form: &mut FormEntry, _hwnd: *mut c_void) {}
