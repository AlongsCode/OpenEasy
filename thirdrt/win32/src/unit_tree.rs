//! Instantiate a designed container without serializing live control state.
//! This service uses the same UnitEntry, HUNIT and event-source rules as 复制窗口组件.
use super::*;
use std::collections::{HashMap, HashSet};

pub(super) const INSTANTIATE: i32 = 0x4552_5403;
pub(super) const FIND: i32 = 0x4552_5404;

struct Batch {
    root: Handle,
    committed: bool,
}

impl Drop for Batch {
    fn drop(&mut self) {
        if !self.committed && !self.root.is_null() {
            unsafe {
                w32::DestroyWindow(self.root);
            }
        }
        NO_EVENT_DEPTH.fetch_sub(1, Ordering::AcqRel);
    }
}

fn plan(form_id: u32, source: u32) -> Option<(HUnit, Vec<form_archive::UnitEntry>)> {
    let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
    let form = g.forms.find_form(form_id)?;
    let template = &form.template_units;
    let start = template.iter().find(|u| u.id == source && !u.is_menu)?;
    if source == 0 || start.parent_id() == 0 {
        return None;
    }
    let parent = form.find_unit(start.parent_id())?.hunit;
    if parent == 0 {
        return None;
    }
    let mut children = HashMap::<_, Vec<_>>::new();
    for u in template.iter().filter(|u| !u.is_menu) {
        children.entry(u.parent_id()).or_default().push(u);
    }
    let mut order = vec![start];
    let mut ids = HashMap::new();
    let mut hidden = HashSet::new();
    let mut index = 0;
    while index < order.len() {
        let u = order[index];
        let id = form_archive::allocate_copy_id()?;
        if ids.insert(u.id, id).is_some() || form.find_unit(id).is_some() {
            return None;
        }
        // A zero separates tab pages in the window archive.
        let mut later_page = false;
        for child in u.child_ids() {
            if child == 0 {
                later_page = true;
            } else if later_page {
                hidden.insert(child);
            }
        }
        if let Some(nested) = children.remove(&u.id) {
            order.extend(nested);
        }
        index += 1;
    }
    let mut copies = Vec::with_capacity(order.len());
    for u in order {
        let mut node = u.instantiate(ids[&source], &ids)?;
        if hidden.contains(&u.id) {
            node.set_flags(node.flags() & !UNIT_FLAG_VISIBLE);
        }
        copies.push(node);
    }
    Some((parent, copies))
}

pub(super) fn create(form_id: u32, source: u32) -> u32 {
    let Some((parent, mut nodes)) = plan(form_id, source) else {
        return 0;
    };
    let root = nodes[0].id;
    let mut parents = HashMap::from([(nodes[0].parent_id(), parent)]);
    let mut created = Vec::with_capacity(nodes.len());
    NO_EVENT_DEPTH.fetch_add(1, Ordering::AcqRel);
    let mut batch = Batch {
        root: ptr::null_mut(),
        committed: false,
    };
    // Never hold the form lock through a control factory or a window callback.
    for node in &mut nodes {
        let Some((factory, state)) = window::resolve_create_unit_fn(node.data_type()) else {
            return 0;
        };
        let Some(&owner) = parents.get(&node.parent_id()) else {
            return 0;
        };
        let hwnd = ui_host::get_hwnd_of_cwnd_object(owner);
        if hwnd.is_null() || unsafe { w32::IsWindow(hwnd) } == 0 {
            return 0;
        }
        let flags = node.flags();
        let mut style = w32::WS_CLIPSIBLINGS;
        if flags & UNIT_FLAG_DISABLED != 0 {
            style |= w32::WS_DISABLED;
        }
        if flags & UNIT_FLAG_TABSTOP != 0 {
            style |= w32::WS_TABSTOP;
        }
        let mut props = node.props_bytes().to_vec();
        let (x, y, w, h) = node.rect();
        let data = if props.is_empty() {
            ptr::null_mut()
        } else {
            props.as_mut_ptr()
        };
        let unit = unsafe {
            factory(
                data,
                props.len() as i32,
                style,
                hwnd,
                node.id,
                ptr::null_mut(),
                x,
                y,
                w,
                h,
                form_id,
                node.id,
                ptr::null_mut(),
                0,
            )
        };
        if unit == 0 {
            return 0;
        }
        let child = ui_host::get_hwnd_of_cwnd_object(unit);
        if child.is_null() || unsafe { w32::IsWindow(child) } == 0 {
            ui_host::delete_cwnd_object(unit, 0);
            return 0;
        }
        if node.id == root {
            batch.root = child;
        }
        node.hunit = unit;
        parents.insert(node.id, unit);
        created.push((
            unit,
            flags & UNIT_FLAG_VISIBLE != 0 && !state.contains(DataTypeState::FUNCTION_PROVIDER),
        ));
    }
    {
        let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
        let Some(form) = g.forms.find_form_mut(form_id) else {
            return 0;
        };
        if form.find_unit(nodes[0].parent_id()).map(|u| u.hunit) != Some(parent) {
            return 0;
        }
        for mut node in nodes {
            if !node.cursor_data().is_empty() {
                node.hcursor = form_archive::create_cursor_from_data(node.cursor_data());
            }
            form.units.push(node);
        }
    }
    for &(unit, _) in created.iter().rev() {
        let hwnd = ui_host::get_hwnd_of_cwnd_object(unit);
        if !hwnd.is_null() {
            unsafe {
                w32::SendMessageW(hwnd, 0x806F, 0, 0);
            }
        }
    }
    for &(unit, visible) in created.iter().skip(1) {
        let hwnd = ui_host::get_hwnd_of_cwnd_object(unit);
        if !hwnd.is_null() {
            unsafe {
                w32::ShowWindow(
                    hwnd,
                    if visible {
                        w32::SW_SHOWNA
                    } else {
                        w32::SW_HIDE
                    },
                );
            }
        }
    }
    batch.committed = true;
    root
}

// Look up the counterpart of a template control in this specific instance.
pub(super) unsafe fn find(root: *const edk::abi::UnitRef, source: u32) -> u32 {
    if root.is_null() || source == 0 {
        return 0;
    }
    let root = root.read_unaligned();
    let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
    let Some(form) = g.forms.find_form(root.form_id) else {
        return 0;
    };
    if root.unit_id == 0 || form.find_unit(root.unit_id).is_none() {
        return 0;
    }
    form.units
        .iter()
        .find(|u| {
            u.hunit != 0 && u.instance_root == root.unit_id && u.clone_source_unit_id() == source
        })
        .map_or(0, |u| u.id)
}
