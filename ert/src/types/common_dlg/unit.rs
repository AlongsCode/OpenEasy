//! 非可视 `_EL_CommonDlg` 窗口状态、消息处理与 EDK `ITF_*` 属性回调。

use core::ffi::{c_char, c_void};
use core::mem::zeroed;
use core::ptr;

use edk::abi::*;

use crate::runtime::ui_common::{
    apply_lang_cnv_string, create_window_utf8, cstr_to_string, ensure_window_class_registered, w32,
    write_cstring_cache, PropWriter,
};
use crate::runtime::ui_host;
use crate::types::catch_ffi_panic;

use super::dialog::paint_centered_bmp_resource;
use super::props::CommonDlgProps;
use super::COMMON_DLG_KIND_TAG;

pub(super) struct CommonDlgState {
    pub hwnd: Handle,
    pub form_id: u32,
    pub in_design_mode: bool,
    pub props: CommonDlgProps,
    pub caption_cache: Vec<u8>,
    pub file_name_cache: Vec<u8>,
    pub filter_cache: Vec<u8>,
    pub initial_dir_cache: Vec<u8>,
    pub def_ext_cache: Vec<u8>,
    pub font_name_cache: Vec<u8>,
    pub help_file_cache: Vec<u8>,
}

impl CommonDlgState {
    pub(super) unsafe fn resolve_owner_hwnd(&self) -> Handle {
        if self.form_id != 0 {
            let h = ui_host::resolve_unit_hwnd(self.form_id, 0, false);
            if !h.is_null() && w32::IsWindow(h) != 0 {
                return h;
            }
        }
        if !self.hwnd.is_null() && w32::IsWindow(self.hwnd) != 0 {
            let root = w32::GetAncestor(self.hwnd, w32::GA_ROOT);
            if !root.is_null() && w32::IsWindow(root) != 0 {
                return root;
            }
        }
        ptr::null_mut()
    }
}

unsafe fn common_dlg_msg_handler(
    state_raw: *mut c_void,
    hwnd: Handle,
    msg: u32,
    wparam: usize,
    _lparam: isize,
) -> Option<isize> {
    if state_raw.is_null() {
        return None;
    }
    let in_design = (*(state_raw as *const CommonDlgState)).in_design_mode;
    if in_design {
        match msg {
            w32::WM_ERASEBKGND => return Some(1),
            w32::WM_PAINT => {
                let mut ps: w32::PAINTSTRUCT = zeroed();
                let hdc = w32::BeginPaint(hwnd, &mut ps);
                if !hdc.is_null() {
                    let mut rc = w32::RECT::default();
                    w32::GetClientRect(hwnd, &mut rc);
                    paint_centered_bmp_resource(hdc, &rc, 1027);
                }
                w32::EndPaint(hwnd, &ps);
                return Some(0);
            }
            w32::WM_PRINTCLIENT => {
                if wparam != 0 {
                    let mut rc = w32::RECT::default();
                    w32::GetClientRect(hwnd, &mut rc);
                    paint_centered_bmp_resource(wparam as Handle, &rc, 1027);
                }
                return Some(0);
            }
            _ => {}
        }
    }
    if msg == 0x806F || msg == 0x8076 {
        return Some(0);
    }
    None
}

unsafe fn common_dlg_on_nc_destroy(state_raw: *mut c_void, _hwnd: Handle) {
    if !state_raw.is_null() {
        let st = &mut *(state_raw as *mut CommonDlgState);
        st.hwnd = ptr::null_mut();
    }
}

#[allow(clippy::too_many_arguments)]
pub(super) unsafe extern "system" fn create_common_dlg(
    all_data: *mut Byte,
    all_data_size: i32,
    dw_style: Dword,
    h_parent_raw: Handle,
    u_id: u32,
    _h_menu_raw: Handle,
    x: i32,
    y: i32,
    cx: i32,
    cy: i32,
    win_form_id: Dword,
    unit_id: Dword,
    _h_design_raw: Handle,
    bl_in_design_mode: Bool,
) -> HUnit {
    catch_ffi_panic(0, || {
        let mut props = CommonDlgProps::default();
        if !props.load(all_data, all_data_size) {
            return 0;
        }

        let null_brush = w32::GetStockObject(w32::NULL_BRUSH);
        if !ensure_window_class_registered("_EL_CommonDlg", w32::CS_DBLCLKS, null_brush) {
            return 0;
        }

        let in_design = bl_in_design_mode != 0;
        let has_parent = !h_parent_raw.is_null() && w32::IsWindow(h_parent_raw) != 0;

        let (hwnd, parent_for_reflect) = if in_design {
            let style = dw_style | w32::WS_CHILD | w32::WS_CLIPSIBLINGS | w32::WS_BORDER;
            let w = if cx > 0 { cx } else { 28 };
            let h = if cy > 0 { cy } else { 28 };
            let h_wnd = create_window_utf8(
                0,
                "_EL_CommonDlg",
                "",
                style,
                x,
                y,
                w,
                h,
                h_parent_raw,
                (u_id as usize) as Handle,
            );
            (h_wnd, h_parent_raw)
        } else if has_parent {
            let style = (dw_style & !w32::WS_VISIBLE) | w32::WS_CHILD | w32::WS_CLIPSIBLINGS;
            let h_wnd = create_window_utf8(
                0,
                "_EL_CommonDlg",
                "",
                style,
                0,
                0,
                0,
                0,
                h_parent_raw,
                (u_id as usize) as Handle,
            );
            (h_wnd, h_parent_raw)
        } else {
            let h_wnd = create_window_utf8(
                0,
                "_EL_CommonDlg",
                "",
                w32::WS_POPUP,
                0,
                0,
                0,
                0,
                w32::HWND_MESSAGE,
                ptr::null_mut(),
            );
            (h_wnd, ptr::null_mut())
        };
        if hwnd.is_null() {
            return 0;
        }

        let state = Box::new(CommonDlgState {
            hwnd,
            form_id: win_form_id,
            in_design_mode: in_design,
            props,
            caption_cache: Vec::new(),
            file_name_cache: Vec::new(),
            filter_cache: Vec::new(),
            initial_dir_cache: Vec::new(),
            def_ext_cache: Vec::new(),
            font_name_cache: Vec::new(),
            help_file_cache: Vec::new(),
        });

        let hunit = ui_host::register_native_unit(
            hwnd,
            parent_for_reflect,
            win_form_id,
            unit_id,
            in_design,
            COMMON_DLG_KIND_TAG,
            state,
            Some(common_dlg_msg_handler),
            None,
            Some(common_dlg_on_nc_destroy),
        );
        if hunit == 0 {
            w32::DestroyWindow(hwnd);
            return 0;
        }
        hunit
    })
}

pub(super) unsafe extern "system" fn notify_property_changed_common_dlg(
    h_unit: HUnit,
    index: i32,
    value: *mut UnitPropertyValue,
    tip: *mut *mut c_char,
) -> Bool {
    catch_ffi_panic(0, || {
        if !tip.is_null() {
            *tip = ptr::null_mut();
        }
        if value.is_null() {
            return 0;
        }
        let val = &*value;
        ui_host::with_unit_state::<CommonDlgState, Bool>(h_unit, COMMON_DLG_KIND_TAG, |st| {
            let p = &mut st.props;
            match index {
                0 => p.style = val.int_val.clamp(0, 3),
                1 => p.caption = cstr_to_string(val.text),
                2 => p.file_name = cstr_to_string(val.text),
                3 => p.filter = cstr_to_string(val.text),
                4 => p.filter_index = val.int_val.max(0),
                5 => p.initial_dir = cstr_to_string(val.text),
                6 => p.def_ext = cstr_to_string(val.text),
                7 => p.create_prompt = if val.bool_val != 0 { 1 } else { 0 },
                8 => p.file_must_exist = if val.bool_val != 0 { 1 } else { 0 },
                9 => p.overwrite_prompt = if val.bool_val != 0 { 1 } else { 0 },
                10 => p.path_must_exist = if val.bool_val != 0 { 1 } else { 0 },
                11 => p.no_change_dir = if val.bool_val != 0 { 1 } else { 0 },
                12 => p.font_color = val.color,
                13 => p.font_bold = if val.bool_val != 0 { 1 } else { 0 },
                14 => p.font_italic = if val.bool_val != 0 { 1 } else { 0 },
                15 => p.strike_out = if val.bool_val != 0 { 1 } else { 0 },
                16 => p.underline = if val.bool_val != 0 { 1 } else { 0 },
                17 => p.font_name = cstr_to_string(val.text),
                18 => p.font_size = val.int_val.max(0),
                19 => p.help_file = cstr_to_string(val.text),
                20 => p.help_command = val.int_val.clamp(0, 5),
                21 => p.help_context = val.int_val,
                _ => {}
            }
            0
        })
        .unwrap_or(0)
    })
}

pub(super) unsafe extern "system" fn get_property_data_common_dlg(
    h_unit: HUnit,
    index: i32,
    out: *mut UnitPropertyValue,
) -> Bool {
    catch_ffi_panic(0, || {
        if out.is_null() {
            return 0;
        }
        let out_ref = &mut *out;
        ui_host::with_unit_state::<CommonDlgState, Bool>(h_unit, COMMON_DLG_KIND_TAG, |st| {
            match index {
                0 => out_ref.int_val = st.props.style,
                1 => out_ref.text = write_cstring_cache(&mut st.caption_cache, &st.props.caption),
                2 => {
                    out_ref.text =
                        write_cstring_cache(&mut st.file_name_cache, &st.props.file_name)
                }
                3 => out_ref.text = write_cstring_cache(&mut st.filter_cache, &st.props.filter),
                4 => out_ref.int_val = st.props.filter_index,
                5 => {
                    out_ref.text =
                        write_cstring_cache(&mut st.initial_dir_cache, &st.props.initial_dir)
                }
                6 => out_ref.text = write_cstring_cache(&mut st.def_ext_cache, &st.props.def_ext),
                7 => out_ref.bool_val = st.props.create_prompt,
                8 => out_ref.bool_val = st.props.file_must_exist,
                9 => out_ref.bool_val = st.props.overwrite_prompt,
                10 => out_ref.bool_val = st.props.path_must_exist,
                11 => out_ref.bool_val = st.props.no_change_dir,
                12 => out_ref.color = st.props.font_color,
                13 => out_ref.bool_val = st.props.font_bold,
                14 => out_ref.bool_val = st.props.font_italic,
                15 => out_ref.bool_val = st.props.strike_out,
                16 => out_ref.bool_val = st.props.underline,
                17 => {
                    out_ref.text =
                        write_cstring_cache(&mut st.font_name_cache, &st.props.font_name)
                }
                18 => out_ref.int_val = st.props.font_size,
                19 => {
                    out_ref.text =
                        write_cstring_cache(&mut st.help_file_cache, &st.props.help_file)
                }
                20 => out_ref.int_val = st.props.help_command,
                21 => out_ref.int_val = st.props.help_context,
                _ => return 0,
            }
            1
        })
        .unwrap_or(0)
    })
}

pub(super) unsafe extern "system" fn get_all_property_data_common_dlg(h_unit: HUnit) -> Handle {
    catch_ffi_panic(ptr::null_mut(), || {
        ui_host::with_unit_state::<CommonDlgState, Handle>(h_unit, COMMON_DLG_KIND_TAG, |st| {
            let p = &st.props;
            let cap = 128
                + p.caption.len()
                + p.file_name.len()
                + p.filter.len()
                + p.initial_dir.len()
                + p.def_ext.len()
                + p.font_name.len()
                + p.help_file.len();
            let mut wr = PropWriter::with_capacity(cap);
            p.save(&mut wr);
            wr.to_hglobal(None)
        })
        .unwrap_or(ptr::null_mut())
    })
}

pub(super) unsafe extern "system" fn lang_cnv_common_dlg(
    all_data: *mut Byte,
    all_data_size: *mut i32,
    fn_cnv: Option<PfnCnv>,
    param: isize,
) -> Handle {
    catch_ffi_panic(ptr::null_mut(), || {
        if all_data_size.is_null() || fn_cnv.is_none() {
            return ptr::null_mut();
        }
        let mut p = CommonDlgProps::default();
        if !p.load(all_data, *all_data_size) {
            return ptr::null_mut();
        }
        apply_lang_cnv_string(&mut p.caption, fn_cnv, param);
        apply_lang_cnv_string(&mut p.file_name, fn_cnv, param);
        apply_lang_cnv_string(&mut p.filter, fn_cnv, param);
        apply_lang_cnv_string(&mut p.initial_dir, fn_cnv, param);
        apply_lang_cnv_string(&mut p.def_ext, fn_cnv, param);
        apply_lang_cnv_string(&mut p.font_name, fn_cnv, param);
        apply_lang_cnv_string(&mut p.help_file, fn_cnv, param);
        let cap = 128
            + p.caption.len()
            + p.file_name.len()
            + p.filter.len()
            + p.initial_dir.len()
            + p.def_ext.len()
            + p.font_name.len()
            + p.help_file.len();
        let mut wr = PropWriter::with_capacity(cap);
        p.save(&mut wr);
        wr.to_hglobal(Some(&mut *all_data_size))
    })
}
