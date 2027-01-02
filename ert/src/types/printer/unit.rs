//! Non-visual `_EL_Printer` window, state lookup, and EDK `ITF_*` callbacks.

use core::ffi::{c_char, c_void, CStr};
use core::ptr;

use edk::abi::*;
use edk::ui::to_wide_nul as to_utf16;

use crate::runtime::ui_common::{
    apply_lang_cnv_font, apply_lang_cnv_string, decode_utf8_or_gbk,
    ensure_window_class_registered, w32, PropWriter,
};
use crate::runtime::ui_host;
use crate::runtime::value;
use crate::types::catch_ffi_panic;
use crate::types::draw_panel::draw_common::paint_non_visual_design_icon;

use super::props::PrinterProps;
use super::state::PrinterState;
use super::PRINTER_KIND_TAG;

fn ensure_printer_class() -> bool {
    let cls_style = w32::CS_HREDRAW | w32::CS_VREDRAW;
    let face_brush = unsafe { w32::GetSysColorBrush(w32::COLOR_BTNFACE) };
    ensure_window_class_registered("_EL_Printer", cls_style, face_brush)
}

unsafe fn printer_msg_handler(
    state_raw: *mut c_void,
    hwnd: Handle,
    msg: w32::UINT,
    _wparam: w32::WPARAM,
    _lparam: w32::LPARAM,
) -> Option<w32::LRESULT> {
    if state_raw.is_null() {
        return None;
    }
    let st = &mut *(state_raw as *mut PrinterState);
    match msg {
        w32::WM_DESTROY => {
            st.finish_doc(true);
            None
        }
        w32::WM_ERASEBKGND if st.in_design_mode => Some(1),
        w32::WM_PAINT if st.in_design_mode => {
            let mut ps = w32::PAINTSTRUCT::default();
            let hdc = w32::BeginPaint(hwnd, &mut ps);
            if !hdc.is_null() {
                paint_non_visual_design_icon(hwnd, hdc, 1035);
            }
            w32::EndPaint(hwnd, &ps);
            Some(0)
        }
        _ => None,
    }
}

unsafe fn printer_on_nc_destroy(state_raw: *mut c_void, _hwnd: Handle) {
    if !state_raw.is_null() {
        let st = &mut *(state_raw as *mut PrinterState);
        st.finish_doc(true);
        st.hwnd = ptr::null_mut();
    }
}

unsafe fn create_non_visual_printer_hwnd(
    style: u32,
    x: i32,
    y: i32,
    cx: i32,
    cy: i32,
    parent: Handle,
    u_id: u32,
    in_design_mode: bool,
) -> Handle {
    let _ = ensure_printer_class();
    let cls_w = to_utf16("_EL_Printer");
    let title_w = to_utf16("");
    if in_design_mode {
        let w = cx.max(28);
        let h = cy.max(28);
        let st = (style & !w32::WS_DISABLED)
            | w32::WS_CHILD
            | w32::WS_VISIBLE
            | w32::WS_CLIPSIBLINGS
            | w32::WS_BORDER;
        w32::CreateWindowExW(
            0,
            cls_w.as_ptr(),
            title_w.as_ptr(),
            st,
            x,
            y,
            w,
            h,
            parent,
            (u_id as usize) as Handle,
            crate::runtime::ui_common::current_hmodule(),
            ptr::null_mut(),
        )
    } else if !parent.is_null() {
        w32::CreateWindowExW(
            0,
            cls_w.as_ptr(),
            title_w.as_ptr(),
            w32::WS_CHILD,
            0,
            0,
            0,
            0,
            parent,
            (u_id as usize) as Handle,
            crate::runtime::ui_common::current_hmodule(),
            ptr::null_mut(),
        )
    } else {
        w32::CreateWindowExW(
            0,
            cls_w.as_ptr(),
            title_w.as_ptr(),
            w32::WS_POPUP,
            0,
            0,
            0,
            0,
            (-3isize) as Handle, // HWND_MESSAGE
            ptr::null_mut(),
            crate::runtime::ui_common::current_hmodule(),
            ptr::null_mut(),
        )
    }
}

pub(super) unsafe fn find_printer_ptr(hunit: HUnit) -> *mut PrinterState {
    if hunit == 0 {
        return ptr::null_mut();
    }
    ui_host::find_unit_state_ptr(hunit, PRINTER_KIND_TAG) as *mut PrinterState
}

pub(super) unsafe fn find_printer_ptr_from_unit(unit: UnitRef) -> *mut PrinterState {
    let hunit = ui_host::resolve_unit_handle(unit.form_id, unit.unit_id, true);
    if hunit != 0 {
        return find_printer_ptr(hunit);
    }
    #[cfg(target_pointer_width = "64")]
    let raw_hwnd = ((unit.form_id as usize) | ((unit.unit_id as usize) << 32)) as Handle;
    #[cfg(target_pointer_width = "32")]
    let raw_hwnd = (unit.form_id as usize) as Handle;
    if !raw_hwnd.is_null() && w32::IsWindow(raw_hwnd) != 0 {
        let h2 = ui_host::find_hunit_by_hwnd(raw_hwnd);
        if h2 != 0 {
            return find_printer_ptr(h2);
        }
    }
    ptr::null_mut()
}

pub(super) unsafe fn find_printer_ptr_from_args(args: &[MDataInf], idx: usize) -> *mut PrinterState {
    if idx >= args.len() {
        return ptr::null_mut();
    }
    let slot = value::copy_slot(&args[idx]);
    find_printer_ptr_from_unit(slot.value.unit)
}

pub(super) unsafe extern "system" fn create_unit(
    all_data: *mut Byte,
    all_data_size: i32,
    style: u32,
    parent_hwnd: Handle,
    id: u32,
    _h_menu: Handle,
    x: i32,
    y: i32,
    cx: i32,
    cy: i32,
    win_form_id: u32,
    unit_id: u32,
    _reserved: Handle,
    in_design_mode: Bool,
) -> HUnit {
    catch_ffi_panic(0, || {
        let mut props = PrinterProps::default();
        if !props.load(all_data, all_data_size) {
            return 0;
        }
        let design = in_design_mode != 0;
        let hwnd = create_non_visual_printer_hwnd(style, x, y, cx, cy, parent_hwnd, id, design);
        if hwnd.is_null() {
            return 0;
        }

        let mut state = Box::new(PrinterState::new(design, props));
        state.hwnd = hwnd;
        state.recreate_pen();
        state.recreate_brush();
        state.recreate_font();

        let hunit = ui_host::register_native_unit(
            hwnd,
            parent_hwnd,
            win_form_id,
            unit_id,
            design,
            PRINTER_KIND_TAG,
            state,
            Some(printer_msg_handler),
            None,
            Some(printer_on_nc_destroy),
        );
        if hunit == 0 {
            w32::DestroyWindow(hwnd);
            return 0;
        }
        hunit
    })
}

pub(super) unsafe extern "system" fn notify_property_changed(
    hunit: HUnit,
    prop_index: i32,
    val: *mut UnitPropertyValue,
    tip: *mut *mut c_char,
) -> Bool {
    catch_ffi_panic(0, || {
        if !tip.is_null() {
            *tip = ptr::null_mut();
        }
        if val.is_null() {
            return 0;
        }
        let st_ptr = find_printer_ptr(hunit);
        if st_ptr.is_null() {
            return 0;
        }
        let st = &mut *st_ptr;
        let v = &*val;

        match prop_index {
            0 => {
                let u = v.int_val.clamp(0, 5);
                if st.props.unit != u {
                    st.props.unit = u;
                    st.recreate_font();
                }
            }
            1 => {
                let ps = v.int_val.clamp(0, 6);
                if st.props.pen_style != ps {
                    st.props.pen_style = ps;
                    st.recreate_pen();
                }
            }
            2 => st.props.draw_rop2 = v.int_val.clamp(0, 15),
            3 => {
                let pw = v.int_val.clamp(0, 0x7FFF);
                if st.props.pen_width != pw {
                    st.props.pen_width = pw;
                    st.recreate_pen();
                }
            }
            4 => {
                if st.props.pen_color != v.color {
                    st.props.pen_color = v.color;
                    st.recreate_pen();
                }
            }
            5 => {
                let bs = v.int_val.clamp(0, 55);
                if st.props.brush_style != bs {
                    st.props.brush_style = bs;
                    st.recreate_brush();
                }
            }
            6 => {
                if st.props.brush_color != v.color {
                    st.props.brush_color = v.color;
                    st.recreate_brush();
                }
            }
            7 => st.props.text_color = v.color,
            8 => st.props.text_back_color = v.color,
            9 => {
                if !v.data.data.is_null() && v.data.data_size > 0 {
                    st.props.font =
                        core::slice::from_raw_parts(v.data.data, v.data.data_size as usize).to_vec();
                } else {
                    st.props.font.clear();
                }
                st.recreate_font();
            }
            10 => {
                if v.text.is_null() {
                    st.props.title.clear();
                } else {
                    st.props.title = decode_utf8_or_gbk(CStr::from_ptr(v.text).to_bytes());
                }
                st.sync_title_cache();
            }
            11 => st.props.print_copies = v.int_val,
            12 => st.props.collate = if v.bool_val != 0 { 1 } else { 0 },
            13 => st.props.min_page = v.int_val,
            14 => st.props.max_page = v.int_val,
            15 => st.props.from_page = v.int_val,
            16 => st.props.to_page = v.int_val,
            17 => st.props.print_sel = v.int_val,
            18 => st.props.left_space = v.int_val.max(0),
            19 => st.props.top_space = v.int_val.max(0),
            20 => st.props.right_space = v.int_val.max(0),
            21 => st.props.bottom_space = v.int_val.max(0),
            _ => {}
        }
        0
    })
}

pub(super) unsafe extern "system" fn get_property_data(
    hunit: HUnit,
    prop_index: i32,
    out: *mut UnitPropertyValue,
) -> Bool {
    catch_ffi_panic(0, || {
        if out.is_null() {
            return 0;
        }
        let st_ptr = find_printer_ptr(hunit);
        if st_ptr.is_null() {
            return 0;
        }
        let st = &mut *st_ptr;
        let o = &mut *out;

        match prop_index {
            0 => o.int_val = st.props.unit,
            1 => o.int_val = st.props.pen_style,
            2 => o.int_val = st.props.draw_rop2,
            3 => o.int_val = st.props.pen_width,
            4 => o.color = st.props.pen_color,
            5 => o.int_val = st.props.brush_style,
            6 => o.color = st.props.brush_color,
            7 => o.color = st.props.text_color,
            8 => o.color = st.props.text_back_color,
            9 => {
                o.data = UnitPropertyBinary {
                    data: if st.props.font.is_empty() {
                        ptr::null_mut()
                    } else {
                        st.props.font.as_mut_ptr()
                    },
                    data_size: st.props.font.len() as i32,
                };
            }
            10 => {
                st.sync_title_cache();
                o.text = st.title_cache.as_mut_ptr() as *mut c_char;
            }
            11 => o.int_val = st.props.print_copies,
            12 => o.bool_val = st.props.collate,
            13 => o.int_val = st.props.min_page,
            14 => o.int_val = st.props.max_page,
            15 => o.int_val = st.props.from_page,
            16 => o.int_val = st.props.to_page,
            17 => o.int_val = st.props.print_sel,
            18 => o.int_val = st.props.left_space,
            19 => o.int_val = st.props.top_space,
            20 => o.int_val = st.props.right_space,
            21 => o.int_val = st.props.bottom_space,
            22 => o.int_val = st.props.page,
            23 => o.int_val = st.props.copies,
            24 => o.int_val = st.printable_width_units(),
            25 => o.int_val = st.printable_height_units(),
            26 => o.bool_val = st.props.abort,
            _ => return 0,
        }
        1
    })
}

pub(super) unsafe extern "system" fn get_all_property_data(hunit: HUnit) -> Handle {
    catch_ffi_panic(ptr::null_mut(), || {
        let st_ptr = find_printer_ptr(hunit);
        if st_ptr.is_null() {
            return ptr::null_mut();
        }
        let st = &*st_ptr;
        let mut wr = PropWriter::new();
        st.props.save(&mut wr);
        wr.to_hglobal(None)
    })
}

pub(super) unsafe extern "system" fn lang_cnv(
    all_data: *mut Byte,
    all_data_size: *mut i32,
    fn_cnv: Option<PfnCnv>,
    param: isize,
) -> Handle {
    catch_ffi_panic(ptr::null_mut(), || {
        if all_data_size.is_null() || fn_cnv.is_none() {
            return ptr::null_mut();
        }
        let mut p = PrinterProps::default();
        if !p.load(all_data, *all_data_size) {
            return ptr::null_mut();
        }
        apply_lang_cnv_string(&mut p.title, fn_cnv, param);
        apply_lang_cnv_font(&mut p.font, fn_cnv, param);
        let mut wr = PropWriter::new();
        p.save(&mut wr);
        wr.to_hglobal(Some(&mut *all_data_size))
    })
}
