#[cfg(windows)]
use core::ffi::CStr;
use core::ptr;
use std::collections::HashMap;
use std::sync::{Mutex, OnceLock};
use crate::runtime::value;
#[cfg(windows)]
use crate::runtime::{core_app, ui_common, ui_common::w32, ui_host};
#[cfg(windows)]
use crate::types::type_ids::{DTP_BUTTON, DTP_EDIT_BOX, DTP_LABEL, DTP_TAB};
use crate::types::type_ids::DTP_WIN;
use edk::abi::*;

#[derive(Copy, Clone, Debug, PartialEq, Eq)]
pub(crate) struct FoundUnitEntry {
    pub data_type: DataType,
    pub form_id: u32,
    pub unit_id: u32,
}

struct FoundStore {
    #[cfg_attr(not(windows), allow(dead_code))]
    next_id: isize,
    entries: HashMap<isize, Vec<FoundUnitEntry>>,
}

impl Default for FoundStore {
    fn default() -> Self {
        Self {
            next_id: 1,
            entries: HashMap::new(),
        }
    }
}

fn store() -> &'static Mutex<FoundStore> {
    static STORE: OnceLock<Mutex<FoundStore>> = OnceLock::new();
    STORE.get_or_init(|| Mutex::new(FoundStore::default()))
}

pub(crate) fn found_count(handle: isize) -> i32 {
    if handle <= 0 {
        return 0;
    }
    let g = store().lock().unwrap_or_else(|e| e.into_inner());
    g.entries.get(&handle).map(|v| v.len() as i32).unwrap_or(0)
}

pub(crate) fn found_get(handle: isize, index: i32) -> Option<FoundUnitEntry> {
    if handle <= 0 || index < 0 {
        return None;
    }
    let g = store().lock().unwrap_or_else(|e| e.into_inner());
    g.entries.get(&handle)?.get(index as usize).copied()
}

pub(crate) fn found_release(handle: isize) {
    if handle <= 0 {
        return;
    }
    let mut g = store().lock().unwrap_or_else(|e| e.into_inner());
    g.entries.remove(&handle);
}

pub(crate) fn get_found_unit_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    if ret.is_null() {
        return;
    }
    let found = if args.len() >= 2 {
        let handle = value::read_i64(&args[0]) as isize;
        let idx = value::read_i32(&args[1]);
        found_get(handle, idx)
    } else {
        None
    };
    let mut val = MDataValue::zeroed();
    let out = match found {
        Some(entry) => {
            val.unit = UnitRef {
                form_id: entry.form_id,
                unit_id: entry.unit_id,
            };
            MDataInf {
                value: val,
                dt_data_type: entry.data_type,
            }
        }
        None => {
            val.unit = UnitRef {
                form_id: 0,
                unit_id: 0,
            };
            MDataInf {
                value: val,
                dt_data_type: crate::runtime::form_archive::window_data_type(DTP_WIN),
            }
        }
    };
    unsafe { ptr::write_unaligned(ret, out) };
}

#[cfg(windows)]
fn parse_tag_atoi(bytes: &[u8]) -> i32 {
    let s = ui_common::decode_utf8_or_gbk(bytes);
    let trimmed = s.trim_start_matches(|c: char| c.is_ascii_whitespace());
    let mut chars = trimmed.chars().peekable();
    let neg = match chars.peek().copied() {
        Some('-') => {
            chars.next();
            true
        }
        Some('+') => {
            chars.next();
            false
        }
        _ => false,
    };
    let mut acc: i64 = 0;
    let mut any = false;
    for ch in chars {
        if let Some(d) = ch.to_digit(10) {
            any = true;
            acc = acc.saturating_mul(10).saturating_add(d as i64);
            if acc > (i32::MAX as i64) + 1 {
                break;
            }
        } else {
            break;
        }
    }
    if !any {
        return 0;
    }
    if neg {
        (-acc).clamp(i32::MIN as i64, i32::MAX as i64) as i32
    } else {
        acc.clamp(i32::MIN as i64, i32::MAX as i64) as i32
    }
}

pub(crate) fn find_unit_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_intptr(ret, 0);
    #[cfg(windows)]
    {
        let Some(s0) = value::arg_at(args, 0) else {
            return;
        };
        let parent_dt = s0.dt_data_type;
        let is_numeric_parent = ui_common::is_numeric_handle_type(parent_dt);
        if !is_numeric_parent {
            let raw = edk::host::notify(NotifySys::NAS_GET_LIB_DATA_TYPE_INFO, parent_dt as usize, 0);
            if raw != 0 && raw != notify_result::ERR {
                let info = unsafe { &*(raw as *const LibDataTypeInfo) };
                if (info.state.raw() & DataTypeState::WINDOW_UNIT.raw()) == 0 {
                    return;
                }
            }
        }
        let raw_name = value::arg_at(args, 1)
            .filter(|s| s.dt_data_type != SDT_NULL)
            .map(|s| value::read_text_lossy(&s))
            .unwrap_or_default();
        let (exact_name, name_filter) = if let Some(stripped) = raw_name.strip_prefix('@') {
            (true, stripped)
        } else {
            (false, raw_name.as_str())
        };
        let type_filter = value::arg_at(args, 2)
            .filter(|s| s.dt_data_type != SDT_NULL)
            .map(|s| value::read_text_lossy(&s))
            .unwrap_or_default();
        let min_tag = value::arg_at(args, 3)
            .filter(|s| s.dt_data_type != SDT_NULL)
            .map(|s| value::read_i32(&s))
            .unwrap_or(i32::MIN);
        let max_tag = value::arg_at(args, 4)
            .filter(|s| s.dt_data_type != SDT_NULL)
            .map(|s| value::read_i32(&s))
            .unwrap_or(i32::MAX);

        let mut matched: Vec<FoundUnitEntry> = Vec::new();
        if !is_numeric_parent {
            let uref = unsafe { s0.value.unit };
            if uref.form_id != 0 {
                let descendants = core_app::descendant_units(uref.form_id, uref.unit_id);
                for (uid, data_type, unit_name, tag_bytes) in descendants {
                    let tag_val = parse_tag_atoi(&tag_bytes);
                    if tag_val < min_tag || tag_val > max_tag {
                        continue;
                    }
                    if !type_filter.is_empty() {
                        let (cn, eg) = resolve_type_names(data_type);
                        let ok_type = cn == type_filter || eg.eq_ignore_ascii_case(&type_filter);
                        if !ok_type {
                            continue;
                        }
                    }
                    if !name_filter.is_empty() {
                        let ok_name = if exact_name {
                            unit_name == name_filter
                        } else {
                            unit_name.starts_with(name_filter)
                        };
                        if !ok_name {
                            continue;
                        }
                    }
                    matched.push(FoundUnitEntry {
                        data_type,
                        form_id: uref.form_id,
                        unit_id: uid,
                    });
                }
            }
        } else {
            let h_root = ui_host::resolve_arg_hwnd(args, 0, true);
            if h_root.is_null() {
                return;
            }
            let mut children: Vec<Handle> = Vec::new();
            unsafe {
                w32::EnumChildWindows(
                    h_root,
                    collect_child_hwnds,
                    (&mut children as *mut Vec<Handle>) as isize,
                );
            }
            static PROP_FORM: OnceLock<Vec<u16>> = OnceLock::new();
            static PROP_UNIT: OnceLock<Vec<u16>> = OnceLock::new();
            let pf = PROP_FORM.get_or_init(|| edk::ui::to_wide_nul("EDK_FORM_ID"));
            let pu = PROP_UNIT.get_or_init(|| edk::ui::to_wide_nul("EDK_UNIT_ID"));
            for h_child in children {
                let hunit = ui_host::find_hunit_by_hwnd(h_child);
                let prop_fid = unsafe { w32::GetPropW(h_child, pf.as_ptr()) as usize as u32 };
                let prop_uid = unsafe { w32::GetPropW(h_child, pu.as_ptr()) as usize as u32 };
                let ctl_id = unsafe { w32::get_window_long_ptr(h_child, w32::GWLP_ID) as u32 };
                let form_id = prop_fid;
                let unit_id = if prop_uid != 0 { prop_uid } else { ctl_id };
                if hunit == 0 && unit_id == 0 {
                    continue;
                }
                if 0 < min_tag || 0 > max_tag {
                    continue;
                }
                let host_dt = if form_id != 0 && unit_id != 0 {
                    let r = edk::host::notify(
                        NotifySys::NRS_GET_UNIT_DATA_TYPE,
                        form_id as usize,
                        unit_id as usize,
                    );
                    if r != 0 && r != notify_result::ERR {
                        r as DataType
                    } else {
                        0
                    }
                } else {
                    0
                };
                let data_type = if host_dt != 0 {
                    host_dt
                } else if hunit != 0 {
                    data_type_from_kind_tag(ui_host::find_kind_tag(hunit))
                } else {
                    crate::runtime::form_archive::window_data_type(DTP_WIN)
                };
                if !type_filter.is_empty() {
                    let (cn, eg) = resolve_type_names(data_type);
                    let cls = unsafe { get_class_name_utf8(h_child) };
                    let ok_type = cn == type_filter
                        || eg.eq_ignore_ascii_case(&type_filter)
                        || cls.eq_ignore_ascii_case(&type_filter);
                    if !ok_type {
                        continue;
                    }
                }
                if !name_filter.is_empty() {
                    let uname = if form_id != 0 && unit_id != 0 {
                        core_app::unit_name(form_id, unit_id).unwrap_or_default()
                    } else {
                        unsafe { get_window_text_utf8(h_child) }
                    };
                    let ok_name = if exact_name {
                        uname == name_filter
                    } else {
                        uname.starts_with(name_filter)
                    };
                    if !ok_name {
                        continue;
                    }
                }
                let entry = FoundUnitEntry {
                    data_type,
                    form_id,
                    unit_id,
                };
                if !matched.iter().any(|e| {
                    e.form_id == entry.form_id && e.unit_id == entry.unit_id && entry.unit_id != 0
                }) {
                    matched.push(entry);
                }
            }
        }
        if matched.is_empty() {
            return;
        }
        let mut g = store().lock().unwrap_or_else(|e| e.into_inner());
        let handle = g.next_id;
        g.next_id = g.next_id.wrapping_add(1).max(1);
        g.entries.insert(handle, matched);
        value::write_intptr(ret, handle);
    }
    #[cfg(not(windows))]
    {
        let _ = args;
    }
}

#[cfg(windows)]
fn data_type_from_kind_tag(tag: u32) -> DataType {
    crate::runtime::form_archive::window_data_type(match tag {
        ui_common::kind_tag::WIN_FORM => DTP_WIN,
        ui_common::kind_tag::EDIT_BOX => DTP_EDIT_BOX,
        ui_common::kind_tag::LABEL => DTP_LABEL,
        ui_common::kind_tag::BUTTON => DTP_BUTTON,
        0x4B54_4142 => DTP_TAB,
        t if (t & 0xFFFF_FF00) == 0x4B00_0000 => DTP_WIN + (t & 0xFF),
        _ => DTP_WIN,
    })
}

#[cfg(windows)]
pub(super) fn resolve_type_names(dt: DataType) -> (String, String) {
    let raw = edk::host::notify(NotifySys::NAS_GET_LIB_DATA_TYPE_INFO, dt as usize, 0);
    if raw != 0 && raw != notify_result::ERR {
        let info = unsafe { &*(raw as *const LibDataTypeInfo) };
        let cn = if info.name.is_null() {
            String::new()
        } else {
            unsafe { CStr::from_ptr(info.name).to_string_lossy().into_owned() }
        };
        let eg = if info.eg_name.is_null() {
            String::new()
        } else {
            unsafe { CStr::from_ptr(info.eg_name).to_string_lossy().into_owned() }
        };
        return (cn, eg);
    }
    let lib_id = dt >> 16;
    let win32_lib = crate::runtime::form_archive::window_data_type(DTP_WIN) >> 16;
    let local_1based = (dt & 0xFFFF) as usize;
    if (lib_id == 0 || lib_id == 1 || lib_id == win32_lib) && local_1based >= 1 {
        let idx = local_1based - 1;
        let arr = unsafe { &*crate::types::TYPES.get() };
        if let Some(info) = arr.get(idx) {
            let cn = if info.name.is_null() {
                String::new()
            } else {
                unsafe { CStr::from_ptr(info.name).to_string_lossy().into_owned() }
            };
            let eg = if info.eg_name.is_null() {
                String::new()
            } else {
                unsafe { CStr::from_ptr(info.eg_name).to_string_lossy().into_owned() }
            };
            return (cn, eg);
        }
    }
    (String::new(), String::new())
}

#[cfg(windows)]
unsafe extern "system" fn collect_child_hwnds(hwnd: w32::HWND, lparam: w32::LPARAM) -> w32::BOOL {
    crate::runtime::ffi_guard::guard_or(0, || {
        if lparam != 0 && !hwnd.is_null() {
            let list = &mut *(lparam as *mut Vec<Handle>);
            list.push(hwnd);
        }
        1
    })
}

#[cfg(windows)]
unsafe fn get_window_text_utf8(hwnd: Handle) -> String {
    let len = w32::GetWindowTextLengthW(hwnd);
    if len <= 0 {
        return String::new();
    }
    let mut buf = vec![0u16; (len as usize) + 1];
    let got = w32::GetWindowTextW(hwnd, buf.as_mut_ptr(), buf.len() as i32);
    if got <= 0 {
        String::new()
    } else {
        String::from_utf16_lossy(&buf[..got as usize])
    }
}

#[cfg(windows)]
unsafe fn get_class_name_utf8(hwnd: Handle) -> String {
    let mut buf = [0u16; 128];
    let got = w32::GetClassNameW(hwnd, buf.as_mut_ptr(), buf.len() as i32);
    if got <= 0 {
        String::new()
    } else {
        String::from_utf16_lossy(&buf[..got as usize])
    }
}
