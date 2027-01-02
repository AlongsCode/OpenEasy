//! 窗口组件查询、动态副本登记、事件转发绑定与属性读取（`ReadProperty`）。

#[cfg(windows)]
use super::convert::process_read_property_value;
use crate::runtime::core_app::*;

// Register the copied HWND in the loaded form as well as in the native UI registry.
// The template snapshot stays unchanged, so unloading the form discards transient copies.
#[cfg(windows)]
pub fn register_live_copy(form_id: u32, source: u32, id: u32, handle: HUnit) -> bool {
    let mut state = app_state().lock().unwrap_or_else(|e| e.into_inner());
    // Standalone component hosts may manage their own forms.
    let Some(form) = state.forms.find_form_mut(form_id) else { return true };
    let Some(src) = form.find_unit(source) else { return false };
    if src.hunit == 0 || src.is_menu || src.raw.len() < 8 || form.find_unit(id).is_some() {
        return false;
    }
    let mut raw = src.raw.clone();
    raw[4..8].copy_from_slice(&source.to_le_bytes());
    let mut copy = form_archive::UnitEntry::from_raw(id, raw, 0);
    copy.hunit = handle;
    copy.handlers.clear();
    copy.set_flags(copy.flags() & !UNIT_FLAG_VISIBLE);
    form.units.push(copy);
    true
}

pub fn tagged_child(form_id: u32, tag: i32) -> Option<(u32, DataType)> {
    let state = app_state().lock().unwrap_or_else(|e| e.into_inner());
    let child = state.forms.find_form(form_id)?.tagged_child(tag)?;
    Some((child.id, child.data_type()))
}

#[cfg(windows)]
pub fn unit_name(form_id: u32, unit_id: u32) -> Option<String> {
    let state = app_state().lock().unwrap_or_else(|e| e.into_inner());
    let form = state.forms.find_form(form_id)?;
    let unit = if unit_id == 0 {
        form.units.first()?
    } else {
        form.find_unit(unit_id)?
    };
    if unit.is_menu {
        return None;
    }
    Some(unit.name())
}

#[cfg(windows)]
pub fn descendant_units(form_id: u32, parent_unit_id: u32) -> Vec<(u32, DataType, String, Vec<u8>)> {
    let state = app_state().lock().unwrap_or_else(|e| e.into_inner());
    let Some(form) = state.forms.find_form(form_id) else {
        return Vec::new();
    };
    let root_id = if parent_unit_id == 0 {
        form.main_unit_id()
    } else {
        parent_unit_id
    };
    if form.find_unit(root_id).is_none() {
        return Vec::new();
    }
    let mut visited = std::collections::HashSet::new();
    let mut stack = vec![root_id];
    visited.insert(root_id);
    let mut descendants = std::collections::HashSet::new();
    while let Some(cur_id) = stack.pop() {
        if let Some(cur) = form.find_unit(cur_id) {
            for cid in cur.child_ids() {
                if cid != 0 && visited.insert(cid) {
                    descendants.insert(cid);
                    stack.push(cid);
                }
            }
        }
        for u in &form.units {
            if !u.is_menu && u.parent_id() == cur_id && visited.insert(u.id) {
                descendants.insert(u.id);
                stack.push(u.id);
            }
        }
    }
    let mut out = Vec::with_capacity(descendants.len());
    for u in &form.units {
        if !u.is_menu && u.hunit != 0 && descendants.contains(&u.id) {
            out.push((u.id, u.data_type(), u.name(), u.tag_bytes().to_vec()));
        }
    }
    out
}

pub fn forward_events(source: edk::abi::UnitRef, target: Option<edk::abi::UnitRef>) -> bool {
    let mut state = app_state().lock().unwrap_or_else(|e| e.into_inner());
    let Some(form) = state.forms.find_form_mut(source.form_id) else { return false };
    if source.unit_id != 0 && source.unit_id != form.main_unit_id()
        && target.is_some_and(|unit| unit.form_id != source.form_id) {
        return false;
    }
    form.forward_events(source.unit_id, target.map(|unit| unit.unit_id))
}

pub fn read_property(form_id: u32, unit_id: u32, prop_index: i32, arg: i32) -> i64 {
    #[cfg(not(windows))]
    {
        let _ = (form_id, unit_id, prop_index, arg);
        0
    }
    #[cfg(windows)]
    {
        // Fast path: check form & unit existence and handle menu / cached standard props.
        enum ReadPlan {
            Done(i64),
            StdWithHwnd {
                hunit: HUnit,
                rect: (i32, i32, i32, i32),
            },
            TypeProp {
                dt: DataType,
                hunit: HUnit,
            },
        }

        let plan = {
            let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
            let Some(form) = g.forms.find_form(form_id) else {
                return {
                    drop(g);
                    report_error("未载入欲访问窗口组件所在的窗口", 0, form_id, prop_index as u32);
                    0
                };
            };
            let Some(unit) = form.find_unit(unit_id) else {
                return 0;
            };
            if unit.is_menu {
                let flags = unit.flags();
                let res = match prop_index {
                    0 => clone_text_bytes(unit.menu_caption_bytes()) as usize as i64,
                    1 => if (flags & MENU_FLAG_CHECKED) != 0 { 1 } else { 0 },
                    2 => if (flags & MENU_FLAG_DISABLED) != 0 { 1 } else { 0 },
                    3 => if (flags & MENU_FLAG_HIDDEN) != 0 { 0 } else { 1 },
                    _ => 0,
                };
                ReadPlan::Done(res)
            } else if prop_index >= 8 {
                ReadPlan::TypeProp {
                    dt: unit.data_type(),
                    hunit: unit.hunit,
                }
            } else {
                match prop_index {
                    0 | 1 | 2 | 3 => ReadPlan::StdWithHwnd {
                        hunit: unit.hunit,
                        rect: unit.rect(),
                    },
                    4 => ReadPlan::Done(clone_text_bytes(unit.tag_bytes()) as usize as i64),
                    5 => ReadPlan::Done(if (unit.flags() & UNIT_FLAG_VISIBLE) != 0 { 1 } else { 0 }),
                    6 => ReadPlan::Done(if (unit.flags() & UNIT_FLAG_DISABLED) != 0 { 1 } else { 0 }),
                    7 => {
                        let mut buf = unit.cursor_data().to_vec();
                        if buf.len() >= 4 {
                            let raw = i32::from_le_bytes([buf[0], buf[1], buf[2], buf[3]]);
                            buf[..4].copy_from_slice(
                                &form_archive::win_id_to_cursor_index(raw).to_le_bytes(),
                            );
                        }
                        ReadPlan::Done(clone_bin_bytes(&buf) as usize as i64)
                    }
                    _ => ReadPlan::Done(0),
                }
            }
        };

        match plan {
            ReadPlan::Done(v) => v,
            ReadPlan::StdWithHwnd { hunit, rect } => {
                let hwnd = if hunit != 0 {
                    ui_host::get_hwnd_of_cwnd_object(hunit)
                } else {
                    ptr::null_mut()
                };
                if !hwnd.is_null() && unsafe { w32::IsWindow(hwnd) != 0 } {
                    let mut rc = w32::RECT::default();
                    unsafe { w32::GetWindowRect(hwnd, &mut rc) };
                    match prop_index {
                        0 | 1 => {
                            let parent = unsafe { w32::GetParent(hwnd) };
                            let is_popup = unsafe {
                                (win_sys::get_window_style(hwnd) & w32::WS_POPUP) != 0
                            };
                            if !parent.is_null() && !is_popup {
                                let mut pt = w32::POINT {
                                    x: rc.left,
                                    y: rc.top,
                                };
                                unsafe {
                                    win_sys::ScreenToClient(parent, &mut pt);
                                }
                                if prop_index == 0 {
                                    pt.x as u32 as i64
                                } else {
                                    pt.y as u32 as i64
                                }
                            } else if prop_index == 0 {
                                rc.left as u32 as i64
                            } else {
                                rc.top as u32 as i64
                            }
                        }
                        2 => (rc.right - rc.left) as u32 as i64,
                        3 => (rc.bottom - rc.top) as u32 as i64,
                        _ => 0,
                    }
                } else {
                    match prop_index {
                        0 => rect.0 as u32 as i64,
                        1 => rect.1 as u32 as i64,
                        2 => rect.2 as u32 as i64,
                        3 => rect.3 as u32 as i64,
                        _ => 0,
                    }
                }
            }
            ReadPlan::TypeProp { dt, hunit } => {
                let ti = get_lib_data_type_info(dt, None);
                if ti.is_null() {
                    return 0;
                }
                let info = unsafe { &*ti };
                if info.property_begin.is_null() || prop_index >= info.property_count {
                    return 0;
                }
                let hwnd = if hunit != 0 {
                    ui_host::get_hwnd_of_cwnd_object(hunit)
                } else {
                    ptr::null_mut()
                };
                if hwnd.is_null() || unsafe { w32::IsWindow(hwnd) == 0 } {
                    report_error("读取组件属性时发现指定窗口尚未载入", 0, form_id, unit_id);
                    return 0;
                }
                let prop = unsafe { &*info.property_begin.add(prop_index as usize) };
                let mut val = UnitPropertyValue::zeroed();
                if let Some(get_if) = info.get_interface {
                    if let Some(raw_fn) = unsafe { get_if(InterfaceId::GET_PROPERTY_DATA) } {
                        let pfn: PfnGetPropertyData = unsafe { core::mem::transmute(raw_fn) };
                        unsafe {
                            let _ = pfn(hunit, prop_index - 8, &mut val);
                        }
                    }
                }
                process_read_property_value(prop, arg, val)
            }
        }
    }
}
