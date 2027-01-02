//! 数据源整表与局部单元格序列化读写、刷新提交及页面打印配置方法。

use core::ffi::c_void;
use core::mem::size_of;
use core::ptr;

#[cfg(windows)]
use edk::abi::{DT_IS_VAR, SDT_NULL};
use edk::abi::{MDataInf, SDT_BOOL};

#[cfg(windows)]
use crate::types::data_src::{
    ds_core_notify, ds_w32, grd, read_bytes_from_file, w32, write_bytes_to_file, DsNotifyKind,
};
use crate::types::data_src::{PrintInfAbi, PrintInfo};

#[cfg(windows)]
use super::{repaint_hwnd, resolve_ds, resolve_ds_prov};

pub(crate) fn ds_save_ds(unit: edk::UnitRef) -> edk::Bytes {
    #[cfg(windows)]
    {
        let bytes = resolve_ds_prov(unit).map_or_else(Vec::new, |(_, p, _)| {
            p.lock().unwrap_or_else(|e| e.into_inner()).save_ds()
        });
        edk::Bytes(bytes)
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
        edk::Bytes::new()
    }
}

pub(crate) fn ds_load_ds(unit: edk::UnitRef, bytes: &[u8]) -> bool {
    #[cfg(windows)]
    {
        let Some((core, p, hwnd)) = resolve_ds_prov(unit) else {
            return false;
        };
        let ok = p.lock().unwrap_or_else(|e| e.into_inner()).load_ds(bytes);
        if ok {
            ds_core_notify(&core, DsNotifyKind::Refresh);
            repaint_hwnd(hwnd);
        }
        ok
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, bytes);
        false
    }
}

pub(crate) fn ds_save_ds_file(unit: edk::UnitRef, path: &str) -> bool {
    #[cfg(windows)]
    {
        let Some((_, p, _)) = resolve_ds_prov(unit) else {
            return false;
        };
        let bytes = p.lock().unwrap_or_else(|e| e.into_inner()).save_ds();
        write_bytes_to_file(path, &bytes)
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, path);
        false
    }
}

pub(crate) fn ds_load_ds_file(unit: edk::UnitRef, path: &str) -> bool {
    #[cfg(windows)]
    {
        let Some((core, p, hwnd)) = resolve_ds_prov(unit) else {
            return false;
        };
        let Some(bytes) = read_bytes_from_file(path) else {
            return false;
        };
        let Some(table) = grd::Table::read(&bytes) else {
            return false;
        };
        let upgraded = grd::is_legacy_header(&bytes).then(|| table.to_utf8());
        if !table.apply(&mut *p.lock().unwrap_or_else(|e| e.into_inner())) {
            return false;
        }
        if let Some(upgraded) = upgraded {
            let _ = grd::save_upgrade(std::path::Path::new(path), &bytes, &upgraded);
        }
        ds_core_notify(&core, DsNotifyKind::Refresh);
        repaint_hwnd(hwnd);
        true
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, path);
        false
    }
}

pub(crate) fn ds_save_ds_cell(
    unit: edk::UnitRef,
    row1: i32,
    col1: i32,
    rows: Option<i32>,
    cols: Option<i32>,
) -> edk::Bytes {
    #[cfg(windows)]
    {
        let bytes = resolve_ds_prov(unit).map_or_else(Vec::new, |(_, p, _)| {
            p.lock().unwrap_or_else(|e| e.into_inner()).save_cells(
                row1 - 1,
                col1 - 1,
                rows.unwrap_or(1),
                cols.unwrap_or(1),
            )
        });
        edk::Bytes(bytes)
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, row1, col1, rows, cols);
        edk::Bytes::new()
    }
}

pub(crate) fn ds_load_ds_cell(
    unit: edk::UnitRef,
    row1: i32,
    col1: i32,
    bytes: &[u8],
    auto_extend: Option<bool>,
) -> bool {
    #[cfg(windows)]
    {
        let Some((core, p, hwnd)) = resolve_ds_prov(unit) else {
            return false;
        };
        let ok = p
            .lock()
            .unwrap_or_else(|e| e.into_inner())
            .load_cells(row1 - 1, col1 - 1, bytes, auto_extend.unwrap_or(true))
            .is_some();
        if ok {
            ds_core_notify(&core, DsNotifyKind::Refresh);
            repaint_hwnd(hwnd);
        }
        ok
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, row1, col1, bytes, auto_extend);
        false
    }
}

pub(crate) fn ds_save_ds_cell_file(
    unit: edk::UnitRef,
    row1: i32,
    col1: i32,
    rows: Option<i32>,
    cols: Option<i32>,
    path: &str,
) -> bool {
    #[cfg(windows)]
    {
        let Some((_, p, _)) = resolve_ds_prov(unit) else {
            return false;
        };
        let bytes = p.lock().unwrap_or_else(|e| e.into_inner()).save_cells(
            row1 - 1,
            col1 - 1,
            rows.unwrap_or(1),
            cols.unwrap_or(1),
        );
        !bytes.is_empty() && write_bytes_to_file(path, &bytes)
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, row1, col1, rows, cols, path);
        false
    }
}

pub(crate) fn ds_load_ds_cell_file(
    unit: edk::UnitRef,
    row1: i32,
    col1: i32,
    path: &str,
    auto_extend: Option<bool>,
) -> bool {
    #[cfg(windows)]
    {
        let Some((core, p, hwnd)) = resolve_ds_prov(unit) else {
            return false;
        };
        let Some(bytes) = read_bytes_from_file(path) else {
            return false;
        };
        let ok = p
            .lock()
            .unwrap_or_else(|e| e.into_inner())
            .load_cells(row1 - 1, col1 - 1, &bytes, auto_extend.unwrap_or(true))
            .is_some();
        if ok {
            ds_core_notify(&core, DsNotifyKind::Refresh);
            repaint_hwnd(hwnd);
        }
        ok
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, row1, col1, path, auto_extend);
        false
    }
}

pub(crate) fn ds_refresh(unit: edk::UnitRef) {
    #[cfg(windows)]
    if let Some((core, hwnd)) = resolve_ds(unit) {
        ds_core_notify(&core, DsNotifyKind::Refresh);
        repaint_hwnd(hwnd);
    }
    #[cfg(not(windows))]
    let _ = unit;
}

pub(crate) fn ds_save_change(unit: edk::UnitRef) {
    #[cfg(windows)]
    if let Some((core, _)) = resolve_ds(unit) {
        ds_core_notify(&core, DsNotifyKind::SaveChange);
    }
    #[cfg(not(windows))]
    let _ = unit;
}

pub(crate) fn ds_setup_printer(unit: edk::UnitRef) -> bool {
    #[cfg(windows)]
    unsafe {
        let Some((_, p, hwnd)) = resolve_ds_prov(unit) else {
            return false;
        };
        let (lm, tm, rm, bm) = {
            let g = p.lock().unwrap_or_else(|e| e.into_inner());
            let pi = &g.base().print_info;
            (pi.left_margin, pi.top_margin, pi.right_margin, pi.bottom_margin)
        };
        let mut psd: ds_w32::PAGESETUPDLGW = core::mem::zeroed();
        psd.lStructSize = size_of::<ds_w32::PAGESETUPDLGW>() as u32;
        psd.hwndOwner = if !hwnd.is_null() {
            w32::GetAncestor(hwnd, ds_w32::GA_ROOT)
        } else {
            ds_w32::GetActiveWindow()
        };
        psd.Flags = ds_w32::PSD_INHUNDREDTHSOFMILLIMETERS | ds_w32::PSD_MARGINS;
        psd.rtMargin = w32::RECT {
            left: lm * 10,
            top: tm * 10,
            right: rm * 10,
            bottom: bm * 10,
        };
        if ds_w32::call_page_setup_dlg_w(&mut psd) == 0 {
            return false;
        }
        {
            let mut g = p.lock().unwrap_or_else(|e| e.into_inner());
            let pi = &mut g.base_mut().print_info;
            pi.left_margin = psd.rtMargin.left / 10;
            pi.top_margin = psd.rtMargin.top / 10;
            pi.right_margin = psd.rtMargin.right / 10;
            pi.bottom_margin = psd.rtMargin.bottom / 10;
            if !psd.hDevMode.is_null() {
                let dm_ptr = w32::GlobalLock(psd.hDevMode) as *const ds_w32::DEVMODEW_PREFIX;
                if !dm_ptr.is_null() {
                    let dm = &*dm_ptr;
                    if (dm.dmFields & ds_w32::DM_ORIENTATION) != 0 {
                        pi.orient = if dm.dmOrientation == ds_w32::DMORIENT_LANDSCAPE {
                            1
                        } else {
                            0
                        };
                    }
                    if (dm.dmFields & ds_w32::DM_COPIES) != 0 && dm.dmCopies >= 1 {
                        pi.print_copies = dm.dmCopies as i32;
                    }
                    if (dm.dmFields & ds_w32::DM_PAPERSIZE) != 0 {
                        match dm.dmPaperSize {
                            ds_w32::DMPAPER_A3 => pi.paper = 1,
                            ds_w32::DMPAPER_A4 => pi.paper = 2,
                            ds_w32::DMPAPER_A5 => pi.paper = 3,
                            ds_w32::DMPAPER_B4 => pi.paper = 4,
                            ds_w32::DMPAPER_B5 => pi.paper = 5,
                            ds_w32::DMPAPER_LETTER => pi.paper = 9,
                            ds_w32::DMPAPER_LEGAL => pi.paper = 10,
                            ds_w32::DMPAPER_EXECUTIVE => pi.paper = 11,
                            ds_w32::DMPAPER_STATEMENT => pi.paper = 12,
                            ds_w32::DMPAPER_TABLOID => pi.paper = 13,
                            ds_w32::DMPAPER_NOTE => pi.paper = 14,
                            ds_w32::DMPAPER_LEDGER => pi.paper = 15,
                            ds_w32::DMPAPER_FOLIO => pi.paper = 16,
                            _ => {}
                        }
                    }
                    w32::GlobalUnlock(psd.hDevMode);
                }
                w32::GlobalFree(psd.hDevMode);
            }
            if !psd.hDevNames.is_null() {
                w32::GlobalFree(psd.hDevNames);
            }
        }
        true
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
        false
    }
}

pub(crate) fn ds_get_print_inf_raw(ret: *mut MDataInf, args: &[MDataInf]) {
    if ret.is_null() {
        return;
    }
    #[cfg(windows)]
    let pi = if !args.is_empty() {
        let u = unsafe { args[0].value.unit };
        resolve_ds_prov(edk::UnitRef {
            form_id: u.form_id,
            unit_id: u.unit_id,
        })
        .map(|(_, p, _)| p.lock().unwrap_or_else(|e| e.into_inner()).base().print_info.clone())
        .unwrap_or_default()
    } else {
        PrintInfo::default()
    };
    #[cfg(not(windows))]
    let pi = {
        let _ = args;
        PrintInfo::default()
    };

    let abi = pi.to_abi_alloc();
    let dst = edk::host::alloc(size_of::<PrintInfAbi>()) as *mut PrintInfAbi;
    unsafe {
        (*ret).dt_data_type = crate::types::DTP_PRINT_INFO;
        if dst.is_null() {
            (*ret).value.compound_data = ptr::null_mut();
        } else {
            ptr::write(dst, abi);
            (*ret).value.compound_data = dst as *mut c_void;
        }
    }
}

pub(crate) fn ds_set_print_inf_raw(ret: *mut MDataInf, args: &[MDataInf]) {
    if ret.is_null() {
        return;
    }
    unsafe {
        (*ret).dt_data_type = SDT_BOOL;
        (*ret).value.bool_val = 0;
    }
    #[cfg(windows)]
    unsafe {
        if args.len() < 2 {
            return;
        }
        let u = args[0].value.unit;
        let Some((_, p, _)) = resolve_ds_prov(edk::UnitRef {
            form_id: u.form_id,
            unit_id: u.unit_id,
        }) else {
            return;
        };
        let slot = &args[1];
        if slot.dt_data_type == SDT_NULL {
            return;
        }
        let ptr_abi: *const PrintInfAbi = if (slot.dt_data_type & DT_IS_VAR) != 0 {
            let pp = slot.value.pp_compound_data;
            if pp.is_null() || (*pp).is_null() {
                return;
            }
            (*pp) as *const PrintInfAbi
        } else {
            slot.value.compound_data as *const PrintInfAbi
        };
        if ptr_abi.is_null() {
            return;
        }
        let ok = p
            .lock()
            .unwrap_or_else(|e| e.into_inner())
            .base_mut()
            .print_info
            .validate_and_apply(&*ptr_abi);
        (*ret).value.bool_val = if ok { 1 } else { 0 };
    }
    #[cfg(not(windows))]
    let _ = args;
}

pub(crate) fn ds_get_page_width(unit: edk::UnitRef) -> i32 {
    #[cfg(windows)]
    {
        resolve_ds_prov(unit)
            .map(|(_, p, _)| p.lock().unwrap_or_else(|e| e.into_inner()).base().print_info.page_width())
            .unwrap_or_else(|| PrintInfo::default().page_width())
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
        PrintInfo::default().page_width()
    }
}

pub(crate) fn ds_get_page_height(unit: edk::UnitRef) -> i32 {
    #[cfg(windows)]
    {
        resolve_ds_prov(unit)
            .map(|(_, p, _)| p.lock().unwrap_or_else(|e| e.into_inner()).base().print_info.page_height())
            .unwrap_or_else(|| PrintInfo::default().page_height())
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
        PrintInfo::default().page_height()
    }
}
