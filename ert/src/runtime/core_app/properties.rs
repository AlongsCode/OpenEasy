use super::*;

// 8. Property Read & Write (`ReadProperty`, `WriteProperty`, `ReCreateUnit`)

/// Easy Language `字体` compound value (`ert/src/types/font.rs`, 7 fields:
/// 角度/加粗/倾斜/删除线/下划线/字体大小/字体名称).
#[repr(C)]
pub(super) struct EasyFontValue {
    pub(super) angle: i32,
    pub(super) bold: i32,
    pub(super) italic: i32,
    pub(super) strike_out: i32,
    pub(super) underline: i32,
    pub(super) point: i32,
    pub(super) face_name: *mut c_char,
}

#[cfg(windows)]
pub(super) fn get_font_point(lf: &win_sys::LogFontA) -> i32 {
    let dc = unsafe { w32::GetDC(ptr::null_mut()) };
    let log_y = if !dc.is_null() {
        let v = unsafe { win_sys::GetDeviceCaps(dc, 90) }; // LOGPIXELSY
        unsafe { w32::ReleaseDC(ptr::null_mut(), dc) };
        if v > 0 { v } else { 96 }
    } else {
        96
    };
    let h = lf.height.unsigned_abs() as i32;
    (h * 72 + log_y / 2) / log_y
}

#[cfg(windows)]
pub(super) fn set_font_point(lf: &mut win_sys::LogFontA, pt: i32) {
    let dc = unsafe { w32::GetDC(ptr::null_mut()) };
    let log_y = if !dc.is_null() {
        let v = unsafe { win_sys::GetDeviceCaps(dc, 90) };
        unsafe { w32::ReleaseDC(ptr::null_mut(), dc) };
        if v > 0 { v } else { 96 }
    } else {
        96
    };
    lf.height = -((pt * log_y + 36) / 72);
}

#[cfg(windows)]
pub(super) fn default_logfont_a() -> win_sys::LogFontA {
    let mut lf = win_sys::LogFontA::default();
    let hfont = unsafe { w32::GetStockObject(w32::DEFAULT_GUI_FONT) };
    if !hfont.is_null() {
        let mut lfw: w32::LOGFONTW = unsafe { core::mem::zeroed() };
        let got = unsafe {
            win_sys::GetObjectW(
                hfont,
                size_of::<w32::LOGFONTW>() as i32,
                &mut lfw as *mut _ as *mut c_void,
            )
        };
        if got > 0 {
            lf.height = lfw.lfHeight;
            lf.width = lfw.lfWidth;
            lf.escapement = lfw.lfEscapement;
            lf.orientation = lfw.lfOrientation;
            lf.weight = lfw.lfWeight;
            lf.italic = lfw.lfItalic;
            lf.underline = lfw.lfUnderline;
            lf.strike_out = lfw.lfStrikeOut;
            lf.char_set = lfw.lfCharSet;
            lf.out_precision = lfw.lfOutPrecision;
            lf.clip_precision = lfw.lfClipPrecision;
            lf.quality = lfw.lfQuality;
            lf.pitch_and_family = lfw.lfPitchAndFamily;
            let wlen = lfw.lfFaceName.iter().position(|&c| c == 0).unwrap_or(lfw.lfFaceName.len());
            let face = String::from_utf16_lossy(&lfw.lfFaceName[..wlen]);
            let mut end = face.len().min(lf.face_name.len().saturating_sub(1));
            while end > 0 && !face.is_char_boundary(end) {
                end -= 1;
            }
            write_cstr_to_fixed(&mut lf.face_name, &face.as_bytes()[..end]);
        }
    }
    lf
}

#[cfg(windows)]
pub(super) fn read_cstr_from_fixed(buf: &[u8]) -> &[u8] {
    let len = buf.iter().position(|&b| b == 0).unwrap_or(buf.len());
    &buf[..len]
}

#[cfg(windows)]
pub(super) fn write_cstr_to_fixed(dst: &mut [u8], src: &[u8]) {
    for b in dst.iter_mut() {
        *b = 0;
    }
    let n = src.len().min(dst.len().saturating_sub(1));
    dst[..n].copy_from_slice(&src[..n]);
}

#[cfg(windows)]
pub(super) fn process_read_property_value(prop: &UnitProperty, sub_index: i32, value: UnitPropertyValue) -> i64 {
    let kind = prop.kind;
    unsafe {
        match kind {
            PropertyKind::PICK_SPEC_INT
            | PropertyKind::INT
            | PropertyKind::PICK_INT
            | PropertyKind::COLOR
            | PropertyKind::COLOR_TRANS
            | PropertyKind::COLOR_BACK => value.int_val as u32 as i64,
            PropertyKind::DOUBLE | PropertyKind::DATE_TIME => value.double_val.to_bits() as i64,
            PropertyKind::BOOL => if value.int_val == 1 { 1 } else { 0 },
            PropertyKind::TEXT
            | PropertyKind::PICK_TEXT
            | PropertyKind::EDIT_PICK_TEXT
            | PropertyKind::FILE_NAME
            | PropertyKind::DATA_SOURCE
            | PropertyKind::DATA_PROVIDER
            | PropertyKind::DATA_COLUMN
            | PropertyKind::QUERY_TEXT
            | PropertyKind::QUERY_SQL => clone_cstr(value.text) as usize as i64,
            PropertyKind::PIC
            | PropertyKind::ICON
            | PropertyKind::MUSIC
            | PropertyKind::IMAGE_LIST
            | PropertyKind::CUSTOMIZE => {
                if value.data.data.is_null() || value.data.data_size <= 0 {
                    0
                } else {
                    let sl = core::slice::from_raw_parts(value.data.data, value.data.data_size as usize);
                    clone_bin_bytes(sl) as usize as i64
                }
            }
            PropertyKind::CURSOR => {
                if value.data.data.is_null() || value.data.data_size <= 0 {
                    0
                } else {
                    let mut buf = core::slice::from_raw_parts(
                        value.data.data,
                        value.data.data_size as usize,
                    )
                    .to_vec();
                    if buf.len() >= 4 {
                        let raw = i32::from_le_bytes([buf[0], buf[1], buf[2], buf[3]]);
                        buf[..4].copy_from_slice(&form_archive::win_id_to_cursor_index(raw).to_le_bytes());
                    }
                    clone_bin_bytes(&buf) as usize as i64
                }
            }
            PropertyKind::FONT => {
                let lf = if !value.data.data.is_null()
                    && value.data.data_size == size_of::<win_sys::LogFontA>() as i32
                {
                    *(value.data.data as *const win_sys::LogFontA)
                } else {
                    default_logfont_a()
                };
                match sub_index {
                    -1 => {
                        let out = krnl_malloc(size_of::<EasyFontValue>() as u32) as *mut EasyFontValue;
                        if !out.is_null() {
                            (*out).angle = lf.orientation;
                            (*out).bold = if lf.weight >= 700 { 1 } else { 0 };
                            (*out).italic = if lf.italic != 0 { 1 } else { 0 };
                            (*out).strike_out = if lf.strike_out != 0 { 1 } else { 0 };
                            (*out).underline = if lf.underline != 0 { 1 } else { 0 };
                            (*out).point = get_font_point(&lf);
                            let face = ui_common::decode_utf8_or_gbk(read_cstr_from_fixed(&lf.face_name));
                            (*out).face_name = clone_text_bytes(face.as_bytes());
                        }
                        out as usize as i64
                    }
                    0 => lf.orientation as u32 as i64,
                    1 => if lf.weight >= 700 { 1 } else { 0 },
                    2 => if lf.italic != 0 { 1 } else { 0 },
                    3 => if lf.strike_out != 0 { 1 } else { 0 },
                    4 => if lf.underline != 0 { 1 } else { 0 },
                    5 => get_font_point(&lf) as u32 as i64,
                    6 => {
                        let face = ui_common::decode_utf8_or_gbk(read_cstr_from_fixed(&lf.face_name));
                        clone_text_bytes(face.as_bytes()) as usize as i64
                    }
                    _ => 0,
                }
            }
            _ => 0,
        }
    }
}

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

#[cfg(windows)]
pub(super) fn recreate_unit(form_id: u32, unit_idx: usize) {
    let (unit_id, dt, h_old, is_tab, is_container, unit_name) = {
        let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
        let Some(form) = g.forms.find_form(form_id) else {
            return;
        };
        let Some(u) = form.units.get(unit_idx) else {
            return;
        };
        let dt = u.data_type();
        let ti = get_lib_data_type_info_from_libs(&g.libraries, dt, None);
        if ti.is_null() {
            return;
        }
        let st = unsafe { (*ti).state };
        if (st.raw() & 0x10) != 0 {
            return;
        }
        (
            u.id,
            dt,
            u.hunit,
            st.contains(DataTypeState::TAB_UNIT),
            st.contains(DataTypeState::CONTAINER),
            u.name(),
        )
    };
    if h_old == 0 {
        return;
    }
    let old_hwnd = ui_host::get_hwnd_of_cwnd_object(h_old);
    if old_hwnd.is_null() || unsafe { w32::IsWindow(old_hwnd) == 0 } {
        return;
    }
    let ti = get_lib_data_type_info(dt, None);
    let Some(get_if) = (unsafe { (*ti).get_interface }) else {
        return;
    };
    let (Some(raw_create), Some(raw_get_all)) = (unsafe {
        (
            get_if(InterfaceId::CREATE_UNIT),
            get_if(InterfaceId::GET_ALL_PROPERTY_DATA),
        )
    }) else {
        return;
    };
    let pfn_create: PfnCreateUnit = unsafe { core::mem::transmute(raw_create) };
    let pfn_get_all: PfnGetAllPropertyData = unsafe { core::mem::transmute(raw_get_all) };

    let hglob = unsafe { pfn_get_all(h_old) };
    if hglob.is_null() {
        return;
    }

    let focus = unsafe { w32::GetFocus() };
    let was_focused = focus == old_hwnd;
    let mut rc = w32::RECT::default();
    unsafe { w32::GetWindowRect(old_hwnd, &mut rc) };
    let parent = unsafe { w32::GetParent(old_hwnd) };
    let ref_wnd = if !parent.is_null() {
        parent
    } else {
        unsafe { win_sys::GetDesktopWindow() }
    };
    unsafe {
        let _ = win_sys::MapWindowPoints(ptr::null_mut(), ref_wnd, &mut rc as *mut _ as *mut w32::POINT, 2);
    }
    let style = if unsafe { win_sys::IsWindowEnabled(old_hwnd) == 0 } {
        w32::WS_DISABLED
    } else {
        0
    };
    let ctrl_id = unsafe { win_sys::GetDlgCtrlID(old_hwnd) as u32 };
    let was_visible = unsafe { (win_sys::get_window_style(old_hwnd) & w32::WS_VISIBLE) != 0 };
    let prev_tab_sel = if is_tab {
        unsafe { w32::SendMessageW(old_hwnd, 0x130B, 0, 0) }
    } else {
        0
    };

    let data_size = unsafe { win_sys::GlobalSize(hglob) };
    let locked = unsafe { win_sys::GlobalLock(hglob) as *mut u8 };
    let h_new = if !locked.is_null() {
        let h = unsafe {
            pfn_create(
                locked,
                data_size as i32,
                style,
                parent,
                ctrl_id,
                ptr::null_mut(),
                rc.left,
                rc.top,
                rc.right - rc.left,
                rc.bottom - rc.top,
                form_id,
                unit_id,
                ptr::null_mut(),
                0,
            )
        };
        unsafe {
            let _ = win_sys::GlobalUnlock(hglob);
        }
        h
    } else {
        0
    };
    unsafe {
        let _ = win_sys::GlobalFree(hglob);
    }

    if h_new == 0 {
        return;
    }
    let new_hwnd = ui_host::get_hwnd_of_cwnd_object(h_new);
    if new_hwnd.is_null() || unsafe { w32::IsWindow(new_hwnd) == 0 } {
        return;
    }

    if is_container {
        let mut children = Vec::new();
        let mut ch = unsafe { win_sys::GetTopWindow(old_hwnd) };
        while !ch.is_null() {
            children.push(ch);
            ch = unsafe { win_sys::GetWindow(ch, 2) }; // GW_HWNDNEXT
        }
        for c in children.into_iter().rev() {
            unsafe {
                w32::SetParent(c, new_hwnd);
            }
        }
    }

    {
        let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
        if let Some(form) = g.forms.find_form_mut(form_id) {
            if let Some(u) = form.units.get_mut(unit_idx) {
                u.hunit = h_new;
            }
        }
    }

    unsafe {
        crate::types::data_src::register_unit_name(form_id, unit_id, &unit_name);
        w32::SendMessageW(new_hwnd, 0x806F, 0, 0);
        w32::SendMessageW(new_hwnd, 0x8076, 0, 0);
        if was_visible {
            w32::ShowWindow(new_hwnd, w32::SW_SHOWNA);
        }
        if is_tab {
            w32::SendMessageW(new_hwnd, 0x130C, prev_tab_sel as usize, 0);
        }
    }
    if is_tab {
        let tab_snapshot = {
            let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
            g.forms
                .find_form(form_id)
                .and_then(|form| form.tab_children_snapshot(unit_id))
        };
        if let Some((tab_hwnd, children)) = tab_snapshot {
            form_archive::apply_tab_visibility(tab_hwnd, &children);
        }
    }

    let prev_skip = SKIP_UNIT_DESTROYED.swap(true, Ordering::AcqRel);
    let _ = ui_host::delete_cwnd_object(h_old, 0);
    SKIP_UNIT_DESTROYED.store(prev_skip, Ordering::Release);

    if was_focused {
        unsafe {
            let _ = w32::SetFocus(new_hwnd);
        }
    }
}

pub fn write_property(form_id: u32, unit_id: u32, prop_index: i32, arg: i32, bits: u64) {
    #[cfg(not(windows))]
    {
        let _ = (form_id, unit_id, prop_index, arg, bits);
    }
    #[cfg(windows)]
    {
        let val1 = bits as usize;

        // 1. Check menu item writes & standard props 0..7 under lock.
        enum WriteAction {
            Done,
            RefreshMenu(menu_runtime::PendingMenuRefresh),
            MoveOrSize { hwnd: Handle, val: i32, is_pos: bool },
            ShowMain,
            ShowChild { hwnd: Handle, show: bool },
            ShowChildIfOnTab { hwnd: Handle, tab_owners: Vec<(Handle, u32)> },
            EnableChild { hwnd: Handle, enable: bool },
            RefreshCursor,
            TypeProp { dt: DataType, hunit: HUnit },
        }

        let action = {
            let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
            let Some(form) = g.forms.find_form_mut(form_id) else {
                drop(g);
                report_error("未载入欲访问窗口组件所在的窗口", 0, form_id, unit_id);
                return;
            };
            let main_hunit = form.main_hunit();
            let main_uid = form.main_unit_id();
            let Some(unit_idx) = form.find_unit_index(unit_id) else {
                return;
            };

            if form.units[unit_idx].is_menu {
                let mut changed = false;
                match prop_index {
                    0 => {
                        let new_bytes = if val1 != 0 {
                            unsafe { CStr::from_ptr(val1 as *const c_char).to_bytes() }
                        } else {
                            b""
                        };
                        if form.units[unit_idx].menu_caption_bytes() != new_bytes {
                            form.units[unit_idx].set_menu_caption_bytes(new_bytes);
                            changed = true;
                        }
                    }
                    1 | 2 | 3 => {
                        let old = form.units[unit_idx].flags();
                        let set = val1 != 0;
                        let new = match prop_index {
                            1 => if set { old | MENU_FLAG_CHECKED } else { old & !MENU_FLAG_CHECKED },
                            2 => if set { old | MENU_FLAG_DISABLED } else { old & !MENU_FLAG_DISABLED },
                            _ => if set { old & !MENU_FLAG_HIDDEN } else { old | MENU_FLAG_HIDDEN },
                        };
                        if new != old {
                            form.units[unit_idx].set_flags(new);
                            changed = true;
                        }
                    }
                    _ => {}
                }
                if changed {
                    let mw = ui_host::get_hwnd_of_cwnd_object(main_hunit);
                    if let Some(pending) = menu_runtime::prepare_refresh_form_menu(form, mw) {
                        WriteAction::RefreshMenu(pending)
                    } else {
                        WriteAction::Done
                    }
                } else {
                    WriteAction::Done
                }
            } else if prop_index >= 8 {
                WriteAction::TypeProp {
                    dt: form.units[unit_idx].data_type(),
                    hunit: form.units[unit_idx].hunit,
                }
            } else {
                let u_hunit = form.units[unit_idx].hunit;
                let u_dt = form.units[unit_idx].data_type();
                let hwnd = if u_hunit != 0 {
                    ui_host::get_hwnd_of_cwnd_object(u_hunit)
                } else {
                    ptr::null_mut()
                };
                let alive = !hwnd.is_null() && unsafe { w32::IsWindow(hwnd) != 0 };
                match prop_index {
                    0 | 1 => {
                        let v = (val1 as i32).clamp(-32627, 32627);
                        form.units[unit_idx].set_rect_field(if prop_index == 0 { 0x04 } else { 0x08 }, v);
                        if alive {
                            WriteAction::MoveOrSize { hwnd, val: v, is_pos: true }
                        } else {
                            WriteAction::Done
                        }
                    }
                    2 | 3 => {
                        let v = (val1 as i32).clamp(0, 32627);
                        form.units[unit_idx].set_rect_field(if prop_index == 2 { 0x0C } else { 0x10 }, v);
                        if alive {
                            WriteAction::MoveOrSize { hwnd, val: v, is_pos: false }
                        } else {
                            WriteAction::Done
                        }
                    }
                    4 => {
                        let new_tag = if val1 != 0 {
                            unsafe { CStr::from_ptr(val1 as *const c_char).to_bytes() }
                        } else {
                            b""
                        };
                        form.units[unit_idx].set_tag_bytes(new_tag);
                        WriteAction::Done
                    }
                    5 => {
                        let old = form.units[unit_idx].flags();
                        let show = val1 != 0;
                        form.units[unit_idx].set_flags(if show {
                            old | UNIT_FLAG_VISIBLE
                        } else {
                            old & !UNIT_FLAG_VISIBLE
                        });
                        if !alive {
                            WriteAction::Done
                        } else if show {
                            if unit_id == 0 || unit_id == main_uid {
                                WriteAction::ShowMain
                            } else {
                                let tab_owners = form.tab_owners_of_unit(form.units[unit_idx].id);
                                let ti = get_lib_data_type_info_from_libs(&g.libraries, u_dt, None);
                                let is_fp = !ti.is_null()
                                    && unsafe { (*ti).state.contains(DataTypeState::FUNCTION_PROVIDER) };
                                if !is_fp {
                                    if tab_owners.is_empty() {
                                        WriteAction::ShowChild { hwnd, show: true }
                                    } else {
                                        WriteAction::ShowChildIfOnTab { hwnd, tab_owners }
                                    }
                                } else {
                                    WriteAction::Done
                                }
                            }
                        } else {
                            WriteAction::ShowChild { hwnd, show: false }
                        }
                    }
                    6 => {
                        let old = form.units[unit_idx].flags();
                        let disabled = val1 != 0;
                        form.units[unit_idx].set_flags(if disabled {
                            old | UNIT_FLAG_DISABLED
                        } else {
                            old & !UNIT_FLAG_DISABLED
                        });
                        if alive {
                            WriteAction::EnableChild { hwnd, enable: !disabled }
                        } else {
                            WriteAction::Done
                        }
                    }
                    7 => {
                        let mut cur_bytes = Vec::new();
                        if val1 != 0 {
                            let hdr = val1 as *const u32;
                            let sz = unsafe { *hdr.add(1) as usize };
                            if sz > 0 {
                                let src = unsafe { core::slice::from_raw_parts((val1 as *const u8).add(8), sz) };
                                cur_bytes.extend_from_slice(src);
                                if cur_bytes.len() >= 4 {
                                    let idx = i32::from_le_bytes([
                                        cur_bytes[0],
                                        cur_bytes[1],
                                        cur_bytes[2],
                                        cur_bytes[3],
                                    ]);
                                    cur_bytes[..4].copy_from_slice(
                                        &form_archive::cursor_index_to_win_id(idx).to_le_bytes(),
                                    );
                                }
                            }
                        }
                        form_archive::destroy_cursor_handle(form.units[unit_idx].hcursor);
                        form.units[unit_idx].hcursor = if !cur_bytes.is_empty() {
                            form_archive::create_cursor_from_data(&cur_bytes)
                        } else {
                            0
                        };
                        form.units[unit_idx].set_cursor_data(&cur_bytes);
                        if alive {
                            WriteAction::RefreshCursor
                        } else {
                            WriteAction::Done
                        }
                    }
                    _ => WriteAction::Done,
                }
            }
        };

        match action {
            WriteAction::Done => {}
            WriteAction::RefreshMenu(pending) => menu_runtime::apply_refresh_form_menu(pending),
            WriteAction::MoveOrSize { hwnd, val, is_pos } => {
                let mut rc = w32::RECT::default();
                unsafe { w32::GetWindowRect(hwnd, &mut rc) };
                if is_pos {
                    let parent = unsafe { w32::GetParent(hwnd) };
                    let is_popup = unsafe {
                        (win_sys::get_window_style(hwnd) & w32::WS_POPUP) != 0
                    };
                    if !parent.is_null() && !is_popup {
                        unsafe {
                            let _ = win_sys::MapWindowPoints(
                                ptr::null_mut(),
                                parent,
                                &mut rc as *mut _ as *mut w32::POINT,
                                2,
                            );
                        }
                    }
                    let nx = if prop_index == 0 { val } else { rc.left };
                    let ny = if prop_index == 1 { val } else { rc.top };
                    unsafe {
                        w32::MoveWindow(hwnd, nx, ny, rc.right - rc.left, rc.bottom - rc.top, 1);
                    }
                } else {
                    let nw = if prop_index == 2 { val } else { rc.right - rc.left };
                    let nh = if prop_index == 3 { val } else { rc.bottom - rc.top };
                    unsafe {
                        w32::SetWindowPos(hwnd, ptr::null_mut(), 0, 0, nw, nh, 0x0016);
                    }
                }
            }
            WriteAction::ShowMain => show_form_window(form_id, false),
            WriteAction::ShowChild { hwnd, show } => unsafe {
                w32::ShowWindow(hwnd, if show { w32::SW_SHOW } else { w32::SW_HIDE });
            },
            WriteAction::ShowChildIfOnTab { hwnd, tab_owners } => {
                if form_archive::eval_on_selected_tab(&tab_owners) {
                    unsafe {
                        w32::ShowWindow(hwnd, w32::SW_SHOW);
                    }
                }
            }
            WriteAction::EnableChild { hwnd, enable } => unsafe {
                w32::EnableWindow(hwnd, if enable { 1 } else { 0 });
            },
            WriteAction::RefreshCursor => {
                let mut pt = w32::POINT::default();
                unsafe {
                    if w32::GetCursorPos(&mut pt) != 0 {
                        let _ = win_sys::SetCursorPos(pt.x, pt.y);
                    }
                }
            }
            WriteAction::TypeProp { dt, hunit } => {
                let ti = get_lib_data_type_info(dt, None);
                if ti.is_null() {
                    return;
                }
                let info = unsafe { &*ti };
                if info.property_begin.is_null() || prop_index >= info.property_count {
                    return;
                }
                let hwnd = if hunit != 0 {
                    ui_host::get_hwnd_of_cwnd_object(hunit)
                } else {
                    ptr::null_mut()
                };
                if hwnd.is_null() || unsafe { w32::IsWindow(hwnd) == 0 } {
                    report_error("修改组件属性时发现指定窗口尚未载入", 0, form_id, unit_id);
                    return;
                }
                let prop = unsafe { &*info.property_begin.add(prop_index as usize) };
                let mut val = UnitPropertyValue::zeroed();
                let mut tmp_buf: Vec<u8> = Vec::new();
                let mut lf_storage = win_sys::LogFontA::default();

                match prop.kind {
                    PropertyKind::PICK_SPEC_INT
                    | PropertyKind::INT
                    | PropertyKind::COLOR
                    | PropertyKind::COLOR_TRANS
                    | PropertyKind::COLOR_BACK => {
                        val.int_val = val1 as i32;
                    }
                    PropertyKind::PICK_INT => {
                        val.int_val = (val1 as i32).max(0);
                    }
                    PropertyKind::DOUBLE | PropertyKind::DATE_TIME => {
                        val.double_val = f64::from_bits(bits);
                    }
                    PropertyKind::BOOL => {
                        val.bool_val = if val1 != 0 { 1 } else { 0 };
                    }
                    PropertyKind::TEXT
                    | PropertyKind::PICK_TEXT
                    | PropertyKind::EDIT_PICK_TEXT
                    | PropertyKind::FILE_NAME
                    | PropertyKind::DATA_SOURCE
                    | PropertyKind::DATA_PROVIDER
                    | PropertyKind::DATA_COLUMN
                    | PropertyKind::QUERY_TEXT
                    | PropertyKind::QUERY_SQL => {
                        val.text = if val1 != 0 {
                            val1 as *mut c_char
                        } else {
                            b"\0".as_ptr() as *mut c_char
                        };
                    }
                    PropertyKind::PIC
                    | PropertyKind::ICON
                    | PropertyKind::CURSOR
                    | PropertyKind::MUSIC
                    | PropertyKind::IMAGE_LIST
                    | PropertyKind::CUSTOMIZE => {
                        if val1 != 0 {
                            let hdr = val1 as *const u32;
                            let sz = unsafe { *hdr.add(1) as usize };
                            if sz > 0 {
                                let src = unsafe {
                                    core::slice::from_raw_parts((val1 as *const u8).add(8), sz)
                                };
                                if prop.kind == PropertyKind::CURSOR && sz >= 4 {
                                    tmp_buf.extend_from_slice(src);
                                    let idx = i32::from_le_bytes([
                                        tmp_buf[0],
                                        tmp_buf[1],
                                        tmp_buf[2],
                                        tmp_buf[3],
                                    ]);
                                    tmp_buf[..4].copy_from_slice(
                                        &form_archive::cursor_index_to_win_id(idx).to_le_bytes(),
                                    );
                                    val.data = UnitPropertyBinary {
                                        data: tmp_buf.as_mut_ptr(),
                                        data_size: tmp_buf.len() as i32,
                                    };
                                } else {
                                    val.data = UnitPropertyBinary {
                                        data: (val1 as *mut u8).wrapping_add(8),
                                        data_size: sz as i32,
                                    };
                                }
                            }
                        }
                    }
                    PropertyKind::FONT => {
                        if arg == -1 {
                            if val1 != 0 {
                                let fv = unsafe { &*(val1 as *const EasyFontValue) };
                                lf_storage.escapement = fv.angle;
                                lf_storage.orientation = fv.angle;
                                lf_storage.weight = if fv.bold != 0 { 700 } else { 0 };
                                lf_storage.italic = if fv.italic != 0 { 1 } else { 0 };
                                lf_storage.strike_out = if fv.strike_out != 0 { 1 } else { 0 };
                                lf_storage.underline = if fv.underline != 0 { 1 } else { 0 };
                                set_font_point(&mut lf_storage, fv.point);
                                let name_bytes = if !fv.face_name.is_null() {
                                    unsafe { CStr::from_ptr(fv.face_name).to_bytes() }
                                } else {
                                    b""
                                };
                                if !name_bytes.is_empty() && name_bytes.len() < 32 {
                                    write_cstr_to_fixed(&mut lf_storage.face_name, name_bytes);
                                } else {
                                    write_cstr_to_fixed(&mut lf_storage.face_name, "宋体".as_bytes());
                                }
                                val.data = UnitPropertyBinary {
                                    data: &mut lf_storage as *mut _ as *mut u8,
                                    data_size: size_of::<win_sys::LogFontA>() as i32,
                                };
                            }
                        } else {
                            let mut got = false;
                            if let Some(get_if) = info.get_interface {
                                if let Some(raw_get) = unsafe { get_if(InterfaceId::GET_PROPERTY_DATA) } {
                                    let pfn: PfnGetPropertyData = unsafe { core::mem::transmute(raw_get) };
                                    let mut cur = UnitPropertyValue::zeroed();
                                    if unsafe { pfn(hunit, prop_index - 8, &mut cur) != 0 } {
                                        unsafe {
                                            if !cur.data.data.is_null()
                                                && cur.data.data_size == size_of::<win_sys::LogFontA>() as i32
                                            {
                                                lf_storage = *(cur.data.data as *const win_sys::LogFontA);
                                                got = true;
                                            }
                                        }
                                    }
                                }
                            }
                            if !got {
                                lf_storage = default_logfont_a();
                            }
                            match arg {
                                0 => {
                                    let mut ang = (val1 as i32) % 3600;
                                    if ang < 0 {
                                        ang += 3600;
                                    }
                                    lf_storage.escapement = ang;
                                    lf_storage.orientation = ang;
                                }
                                1 => lf_storage.weight = if val1 != 0 { 700 } else { 0 },
                                2 => lf_storage.italic = if val1 != 0 { 1 } else { 0 },
                                3 => lf_storage.strike_out = if val1 != 0 { 1 } else { 0 },
                                4 => lf_storage.underline = if val1 != 0 { 1 } else { 0 },
                                5 => set_font_point(&mut lf_storage, val1 as i32),
                                6 => {
                                    let nb = if val1 != 0 {
                                        unsafe { CStr::from_ptr(val1 as *const c_char).to_bytes() }
                                    } else {
                                        b""
                                    };
                                    if !nb.is_empty() && nb.len() < 32 {
                                        write_cstr_to_fixed(&mut lf_storage.face_name, nb);
                                    } else {
                                        write_cstr_to_fixed(&mut lf_storage.face_name, "宋体".as_bytes());
                                    }
                                }
                                _ => {}
                            }
                            val.data = UnitPropertyBinary {
                                data: &mut lf_storage as *mut _ as *mut u8,
                                data_size: size_of::<win_sys::LogFontA>() as i32,
                            };
                        }
                    }
                    _ => {}
                }

                let mut need_recreate = false;
                if let Some(get_if) = info.get_interface {
                    if let Some(raw_notify) = unsafe { get_if(InterfaceId::NOTIFY_PROPERTY_CHANGED) } {
                        let pfn: PfnNotifyPropertyChanged = unsafe { core::mem::transmute(raw_notify) };
                        need_recreate =
                            unsafe { pfn(hunit, prop_index - 8, &mut val, ptr::null_mut()) != 0 };
                    }
                }

                if need_recreate && unsafe { w32::IsWindow(hwnd) != 0 } {
                    let edit_idx = {
                        let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
                        g.forms.find_form(form_id).and_then(|f| {
                            f.find_unit_index(unit_id)
                                .filter(|&idx| idx != 0)
                                .or_else(|| f.find_unit_index_by_hwnd(hwnd, false))
                        })
                    };
                    if let Some(idx) = edit_idx {
                        do_events();
                        NO_EVENT_DEPTH.fetch_add(1, Ordering::AcqRel);
                        recreate_unit(form_id, idx);
                        do_events();
                        if NO_EVENT_DEPTH.load(Ordering::Acquire) > 0 {
                            NO_EVENT_DEPTH.fetch_sub(1, Ordering::AcqRel);
                        }
                    }
                }
            }
        }
    }
}

// 9. Event Dispatch (`EVENT_NOTIFY` & `EVENT_NOTIFY2`)

pub(super) fn begin_process_event(form_id: u32, unit_id: u32, event_index: i32) -> Option<usize> {
    if NO_EVENT_DEPTH.load(Ordering::Acquire) > 0 {
        return None;
    }
    let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
    let Some(form) = g.forms.find_form(form_id) else {
        return None;
    };
    let effective_uid = if unit_id != 0 {
        unit_id
    } else {
        form.main_unit_id()
    };
    let address = form.find_event_handler(unit_id, event_index)?;
    g.event_form_id = form_id;
    g.event_unit_id = effective_uid;
    Some(address)
}

pub(super) fn end_process_event() {
    let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
    g.event_form_id = 0;
}

/// Unified C-ABI event adapter invocation shared across all architectures.
/// A zero `dt_data_type` (`SDT_NULL`) means the handler returned without an explicit value.
pub(super) fn invoke_typed_event(address: usize, args: &mut [EventArgValue]) -> MDataInf {
    type Adapter = unsafe extern "C" fn(u32, *mut EventArgValue, *mut MDataInf);
    let adapter: Adapter = unsafe { core::mem::transmute(address) };
    let mut result = MDataInf::zeroed();
    unsafe { adapter(args.len() as u32, args.as_mut_ptr(), &mut result) };
    result
}

pub fn process_event1(notify: &mut EventNotify) -> i32 {
    if notify.arg_count < 0 || notify.arg_count > 5 {
        return 0;
    }
    let Some(address) = begin_process_event(notify.form_id, notify.unit_id, notify.event_index) else {
        return 0;
    };
    let count = notify.arg_count as usize;
    let mut slots = [EventArgValue::zeroed(); 5];
    for (slot, value) in slots[..count].iter_mut().zip(&notify.arg_value) {
        slot.inf.dt_data_type = SDT_INT;
        slot.inf.value.int_val = *value;
    }
    let result = invoke_typed_event(address, &mut slots[..count]);
    notify.has_ret_val = (result.dt_data_type != SDT_NULL) as i32;
    notify.ret_val = unsafe { result.value.int_val };
    end_process_event();
    1
}

pub fn process_event2(notify: &mut EventNotify2) -> i32 {
    if notify.arg_count < 0 || notify.arg_count > MAX_EVENT2_ARG_COUNT as i32 {
        return 0;
    }
    let Some(address) = begin_process_event(notify.form_id, notify.unit_id, notify.event_index) else {
        return 0;
    };
    notify.ret_data = invoke_typed_event(address, &mut notify.args[..notify.arg_count as usize]);
    notify.has_ret_val = (notify.ret_data.dt_data_type != SDT_NULL) as i32;
    end_process_event();
    1
}
