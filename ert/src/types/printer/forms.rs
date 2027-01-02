//! Printer member methods: WinSpool custom paper forms, unit conversion, and device name.

#[cfg(windows)]
use core::mem::size_of;
#[cfg(windows)]
use core::ptr;

use edk::abi::*;
#[cfg(windows)]
use edk::ui::{from_wide as from_utf16, to_wide_nul as to_utf16};

#[cfg(windows)]
use crate::runtime::ui_common::w32;
#[cfg(windows)]
use crate::types::draw_panel::draw_common::gdi;

#[cfg(windows)]
use super::dyn_print;
#[cfg(windows)]
use super::unit::find_printer_ptr_from_unit;

#[cfg(windows)]
unsafe fn open_printer_for_forms(unit: UnitRef, want_admin: bool) -> Option<Handle> {
    let ws = dyn_print::winspool();
    let open_p = ws.open_printer_w?;
    let st_ptr = find_printer_ptr_from_unit(unit);
    let mut dev_w = if !st_ptr.is_null() {
        (*st_ptr).resolve_active_or_default_device_wide_z()
    } else {
        dyn_print::get_default_printer_wide_z()
    };
    if dev_w.is_empty() {
        return None;
    }
    let mut h_printer: Handle = ptr::null_mut();
    let mut pd = dyn_print::PRINTER_DEFAULTSW {
        pDatatype: ptr::null_mut(),
        pDevMode: ptr::null_mut(),
        DesiredAccess: if want_admin {
            dyn_print::PRINTER_ALL_ACCESS
        } else {
            dyn_print::PRINTER_ACCESS_USE
        },
    };
    if open_p(dev_w.as_mut_ptr(), &mut h_printer, &mut pd) == 0
        && open_p(dev_w.as_mut_ptr(), &mut h_printer, ptr::null_mut()) == 0
    {
        return None;
    }
    if h_printer.is_null() {
        None
    } else {
        Some(h_printer)
    }
}

/// `[634]` 置自定义纸张类型 (`SetCustomPaperType`)
#[allow(clippy::too_many_arguments)]
pub(crate) fn prt_set_custom_paper_type(
    unit: UnitRef,
    name: &str,
    width_01mm: i32,
    height_01mm: i32,
    top_01mm: Option<i32>,
    bottom_01mm: Option<i32>,
    left_01mm: Option<i32>,
    right_01mm: Option<i32>,
) -> bool {
    #[cfg(windows)]
    unsafe {
        if name.is_empty() {
            return false;
        }
        let ws = dyn_print::winspool();
        let (Some(add_f), Some(set_f), Some(close_p)) =
            (ws.add_form_w, ws.set_form_w, ws.close_printer)
        else {
            return false;
        };
        let Some(h_printer) = open_printer_for_forms(unit, true) else {
            return false;
        };
        let mut form_w = to_utf16(name);
        let w = width_01mm.saturating_mul(100);
        let h = height_01mm.saturating_mul(100);
        let top = top_01mm.unwrap_or(0).saturating_mul(100);
        let bottom_m = bottom_01mm.unwrap_or(0).saturating_mul(100);
        let left = left_01mm.unwrap_or(0).saturating_mul(100);
        let right_m = right_01mm.unwrap_or(0).saturating_mul(100);

        let mut fi = dyn_print::FORM_INFO_1W {
            Flags: dyn_print::FORM_USER,
            pName: form_w.as_mut_ptr(),
            Size: w32::SIZE { cx: w, cy: h },
            ImageableArea: w32::RECT {
                left,
                top,
                right: w.saturating_sub(right_m),
                bottom: h.saturating_sub(bottom_m),
            },
        };
        let mut ok = add_f(h_printer, 1, (&mut fi as *mut dyn_print::FORM_INFO_1W) as *mut u8) != 0;
        if !ok {
            ok = set_f(
                h_printer,
                form_w.as_mut_ptr(),
                1,
                (&mut fi as *mut dyn_print::FORM_INFO_1W) as *mut u8,
            ) != 0;
        }
        let _ = close_p(h_printer);
        return ok;
    }
    #[cfg(not(windows))]
    {
        let _ = (
            unit,
            name,
            width_01mm,
            height_01mm,
            top_01mm,
            bottom_01mm,
            left_01mm,
            right_01mm,
        );
        false
    }
}

/// `[635]` 删除自定义纸张类型 (`DeleteCustomPaperType`)
pub(crate) fn prt_delete_custom_paper_type(unit: UnitRef, name: &str) -> bool {
    #[cfg(windows)]
    unsafe {
        if name.is_empty() {
            return false;
        }
        let ws = dyn_print::winspool();
        let (Some(del_f), Some(close_p)) = (ws.delete_form_w, ws.close_printer) else {
            return false;
        };
        let Some(h_printer) = open_printer_for_forms(unit, true) else {
            return false;
        };
        let mut form_w = to_utf16(name);
        let ok = del_f(h_printer, form_w.as_mut_ptr()) != 0;
        let _ = close_p(h_printer);
        return ok;
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, name);
        false
    }
}

/// `[636]` 取自定义纸张大小 (`GetCustomPaperType`) -> `Some((w, h, top, bottom, left, right))` in 0.1mm.
pub(crate) fn prt_get_custom_paper_type_size(
    unit: UnitRef,
    name: &str,
) -> Option<(i32, i32, i32, i32, i32, i32)> {
    #[cfg(windows)]
    unsafe {
        if name.is_empty() {
            return None;
        }
        let ws = dyn_print::winspool();
        let (Some(get_f), Some(close_p)) = (ws.get_form_w, ws.close_printer) else {
            return None;
        };
        let h_printer = open_printer_for_forms(unit, false)?;
        let mut form_w = to_utf16(name);
        let mut needed: u32 = 0;
        let _ = get_f(h_printer, form_w.as_mut_ptr(), 1, ptr::null_mut(), 0, &mut needed);
        let mut result = None;
        if needed >= size_of::<dyn_print::FORM_INFO_1W>() as u32 {
            let mut buf = vec![0u8; needed as usize];
            if get_f(
                h_printer,
                form_w.as_mut_ptr(),
                1,
                buf.as_mut_ptr(),
                needed,
                &mut needed,
            ) != 0
            {
                let fi = &*(buf.as_ptr() as *const dyn_print::FORM_INFO_1W);
                let w = fi.Size.cx / 100;
                let h = fi.Size.cy / 100;
                let top = fi.ImageableArea.top / 100;
                let bottom = fi.Size.cy.saturating_sub(fi.ImageableArea.bottom) / 100;
                let left = fi.ImageableArea.left / 100;
                let right = fi.Size.cx.saturating_sub(fi.ImageableArea.right) / 100;
                result = Some((w, h, top, bottom, left, right));
            }
        }
        let _ = close_p(h_printer);
        return result;
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, name);
        None
    }
}

/// `[637]` 取所有纸张类型 (`SetCustomPaperType` / returns 1D text array)
pub(crate) fn prt_get_custom_paper_types(unit: UnitRef) -> Vec<String> {
    #[cfg(windows)]
    unsafe {
        let ws = dyn_print::winspool();
        let (Some(enum_f), Some(close_p)) = (ws.enum_forms_w, ws.close_printer) else {
            return Vec::new();
        };
        let Some(h_printer) = open_printer_for_forms(unit, false) else {
            return Vec::new();
        };
        let mut needed: u32 = 0;
        let mut returned: u32 = 0;
        let _ = enum_f(h_printer, 1, ptr::null_mut(), 0, &mut needed, &mut returned);
        let mut names = Vec::new();
        if needed > 0 {
            let mut buf = vec![0u8; needed as usize];
            if enum_f(
                h_printer,
                1,
                buf.as_mut_ptr(),
                needed,
                &mut needed,
                &mut returned,
            ) != 0
                && returned > 0
            {
                let forms = buf.as_ptr() as *const dyn_print::FORM_INFO_1W;
                let max_count = (buf.len() / size_of::<dyn_print::FORM_INFO_1W>()) as u32;
                let count = returned.min(max_count);
                names.reserve(count as usize);
                for i in 0..count {
                    let fi = &*forms.add(i as usize);
                    names.push(dyn_print::string_from_wide_ptr(fi.pName));
                }
            }
        }
        let _ = close_p(h_printer);
        return names;
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
        Vec::new()
    }
}

/// `[649]` 单位转换 (`UnitCnv`)
pub(crate) fn prt_unit_cnv(unit: UnitRef, coord: i32, mode: i32) -> i32 {
    #[cfg(windows)]
    unsafe {
        let st_ptr = find_printer_ptr_from_unit(unit);
        if st_ptr.is_null() || !(*st_ptr).print_dc.is_valid() {
            return 0;
        }
        let st = &*st_ptr;
        let mut pt = w32::POINT::default();
        if mode == 2 || mode == 4 {
            pt.y = coord;
        } else {
            pt.x = coord;
        }
        let hdc = st.print_dc.get();
        let saved = w32::SaveDC(hdc);
        st.apply_map_mode();
        if mode == 3 || mode == 4 {
            gdi::DPtoLP(hdc, &mut pt, 1);
        } else {
            gdi::LPtoDP(hdc, &mut pt, 1);
        }
        if saved != 0 {
            w32::RestoreDC(hdc, saved);
        }
        return if mode == 2 || mode == 4 { pt.y } else { pt.x };
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, coord, mode);
        0
    }
}

/// `[657]` 取设备名称 (`GetPrinterDeviceName`)
pub(crate) fn prt_get_device_name(unit: UnitRef) -> String {
    #[cfg(windows)]
    unsafe {
        let st_ptr = find_printer_ptr_from_unit(unit);
        if !st_ptr.is_null() {
            let st = &*st_ptr;
            if !st.device_name_u8.is_empty() {
                return st.device_name_u8.clone();
            }
        }
        let def_w = dyn_print::get_default_printer_wide_z();
        if def_w.is_empty() {
            String::new()
        } else {
            from_utf16(&def_w)
        }
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
        String::new()
    }
}
