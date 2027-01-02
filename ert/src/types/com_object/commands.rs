//! `对象` (ComObject) 成员方法入口（`582..607, 621`）。

use edk::abi::*;

#[cfg(not(windows))]
use crate::runtime::value;

#[cfg(windows)]
use crate::types::variant::{args_ptr, ensure_host_api, ffi};

pub(crate) fn run_com(ret: *mut MDataInf, args: &[MDataInf], ret_dt: DataType, mode: i32) {
    #[cfg(windows)]
    {
        ensure_host_api();
        unsafe { ffi::easy_com_cmd_invoke(ret, args.len() as i32, args_ptr(args), ret_dt, mode) };
    }
    #[cfg(not(windows))]
    {
        let _ = (args, mode);
        match ret_dt {
            SDT_TEXT => value::write_text(ret, ""),
            SDT_DOUBLE => value::write_double(ret, 0.0),
            SDT_BOOL => value::write_bool(ret, false),
            SDT_DATE_TIME => value::write_date(ret, crate::types::variant::MIN_OLE_DATE),
            _ => value::write_null(ret),
        }
    }
}

crate::__krnln_com_var_shims! {
    com_copy                => easy_com_cmd_copy,                fallback: |r| value::write_null(r);
    com_create_object       => easy_com_cmd_create_object,       fallback: |r| value::write_bool(r, false);
    com_get_object          => easy_com_cmd_get_object,          fallback: |r| value::write_bool(r, false);
    com_clear               => easy_com_cmd_clear,               fallback: |r| value::write_null(r);
    com_is_empty            => easy_com_cmd_is_empty,            fallback: |r| value::write_bool(r, true);
    com_is_equal            => easy_com_cmd_is_equal,            fallback: |r| value::write_bool(r, false);
    com_create_pic_disp_obj => easy_com_cmd_create_pic_disp_obj, fallback: |r| value::write_bool(r, false);
    com_create_font_disp_obj => easy_com_cmd_create_font_disp_obj, fallback: |r| value::write_bool(r, false);
    com_get_pic             => easy_com_cmd_get_pic,             fallback: |r| value::write_bytes(r, &[]);
    com_get_font            => easy_com_cmd_get_font,            fallback: |r| value::write_null(r);
    com_get_error_text      => easy_com_cmd_get_error_text,      fallback: |r| value::write_text(r, "");
    com_view_obj_inf        => easy_com_cmd_view_obj_inf,        fallback: |r| value::write_null(r);
    com_query_interface     => easy_com_cmd_query_interface,     fallback: |r| value::write_bool(r, false);
}
