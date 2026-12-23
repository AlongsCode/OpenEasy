//! 数据类型 48「变体型」 (Variant) — Thin Rust FFI shim over `krnln_com_variant.lib`.
//! All Windows COM/OLE `VARIANT` and `SAFEARRAY` operations live in the C++20
//! static library `ert/native/com_variant/` (compiled only on Windows when
//! `feature = "ert"` is disabled). This module holds the EDK type metadata,
//! Win32-provider slot resolution helpers, the `EasyComHostApi` callback bridge,
//! and the 14 `变体型` command entry points.

#[cfg(windows)]
use core::ffi::{c_char, c_void};
#[cfg(windows)]
use core::mem::{align_of, size_of};
#[cfg(windows)]
use core::ptr;

use edk::abi::*;

#[cfg(not(windows))]
use crate::runtime::value;

#[cfg(target_pointer_width = "64")]
const VARIANT_ELEM_DT: DataType = SDT_INT64;
#[cfg(target_pointer_width = "32")]
const VARIANT_ELEM_DT: DataType = SDT_INT;

static ELEMENTS: [LibDataTypeElement; 4] = [
    edk::edk_struct_field!(
        "数据1",
        "data1",
        VARIANT_ELEM_DT,
        "",
        ElementState(ElementState::HAS_DEFAULT_VALUE.raw() | ElementState::HIDDEN.raw()),
        3
    ),
    edk::edk_struct_field!("数据2", "data2", VARIANT_ELEM_DT, "", ElementState::HIDDEN, 0),
    edk::edk_struct_field!("数据3", "data3", VARIANT_ELEM_DT, "", ElementState::HIDDEN, 0),
    edk::edk_struct_field!("数据4", "data4", VARIANT_ELEM_DT, "", ElementState::HIDDEN, 0),
];

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(48);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("变体型"),
    eg_name: edk::cstr!("Variant"),
    explain: edk::cstr!(
        "提供对COM接口中Variant数据类型(即VB中的Any数据类型)的支持，它可以容纳文本、数值、逻辑值、日期时间值、COM对象型数据类型，还可以容纳这些数据类型以及“变体型”数据类型本身的数组"
    ),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState::OS_WIN,
    unit_bmp_id: 0,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 0,
    property_begin: core::ptr::null(),
    get_interface: None,
    element_count: 4,
    element_begin: ELEMENTS.as_ptr(),
};

#[allow(dead_code)]
pub(crate) const TYPE_FONT: DataType = 0x0001_0004;
#[allow(dead_code)]
pub(crate) const TYPE_COM_OBJECT: DataType = 0x0001_0030;
#[allow(dead_code)]
pub(crate) const TYPE_VARIANT: DataType = 0x0001_0031;
#[allow(dead_code)]
pub(crate) const MIN_OLE_DATE: f64 = -657_434.0; // 100-01-01 00:00:00

/// Resolves a core/Win32 built-in `DataType` (`TYPE_COM_OBJECT`, `TYPE_VARIANT`, `TYPE_FONT`)
/// to its active runtime library slot (e.g. `0x0003_0030` under ERT + Win32, or `0x0001_0030`
/// in legacy monolithic `krnln`), working on both the UI thread and background threads.
#[inline]
#[allow(dead_code)]
pub(crate) fn resolved_win32_type(base_dt: DataType) -> DataType {
    let dt = crate::runtime::form_archive::window_data_type(base_dt);
    #[cfg(feature = "win32-provider")]
    if dt == base_dt {
        if let Some(slot) = crate::runtime::core_app::win32_provider_slot() {
            return (((slot + 1) << 16) | (base_dt & 0xFFFF)) as DataType;
        }
    }
    dt
}

/// Checks whether `dt` matches a core or Win32-provider built-in type (`base_dt` with slot 1,
/// e.g. `TYPE_COM_OBJECT` or `TYPE_VARIANT`), accepting both legacy `0x0001_xxxx` and the
/// active Win32-provider library slot `0xN00xx` without falsely matching third-party libraries.
#[inline]
#[allow(dead_code)]
pub(crate) fn is_win32_builtin_type(dt: DataType, base_dt: DataType) -> bool {
    let ordinal = (base_dt & 0xFFFF) as u16;
    if get_data_type_kind(dt) != DataTypeKind::LIBRARY || (dt & 0xFFFF) as u16 != ordinal {
        return false;
    }
    if dt == base_dt || dt == resolved_win32_type(base_dt) {
        return true;
    }
    if crate::runtime::core_app::is_core_or_win32_type(dt, ordinal) {
        return true;
    }
    let idx = (ordinal as usize).saturating_sub(1);
    if idx < crate::types::TYPES.len() {
        let info_ptr = edk::host::notify(NotifySys::NAS_GET_LIB_DATA_TYPE_INFO, dt as usize, 0);
        if info_ptr != 0 && info_ptr != notify_result::ERR {
            let expected = unsafe { crate::types::TYPES.as_ptr().add(idx) } as usize;
            if info_ptr == expected {
                return true;
            }
        }
    }
    false
}

#[inline]
#[allow(dead_code)]
pub(crate) fn is_com_object_type(dt: DataType) -> bool {
    is_win32_builtin_type(dt, TYPE_COM_OBJECT)
}

#[inline]
#[allow(dead_code)]
pub(crate) fn is_variant_type(dt: DataType) -> bool {
    is_win32_builtin_type(dt, TYPE_VARIANT)
}

// 1. C ABI Bindings to `krnln_com_variant.lib` (`native/com_variant/com_variant_capi.h`)

#[cfg(windows)]
#[allow(dead_code)]
pub(crate) mod ffi {
    use super::*;

    pub const EASY_COM_HOST_API_VERSION: u32 = 1;

    pub const VT_EMPTY: u16 = 0;
    pub const VT_DISPATCH: u16 = 9;
    pub const VT_VARIANT: u16 = 12;
    pub const VT_UNKNOWN: u16 = 13;

    #[repr(C)]
    #[derive(Copy, Clone)]
    pub struct EasyComObjectStorage {
        pub unk: *mut c_void,
        pub data: *mut c_void,
    }

    #[repr(C)]
    #[derive(Copy, Clone)]
    pub struct EasyVariantStorage {
        #[cfg(target_pointer_width = "64")]
        pub words: [u64; 4],
        #[cfg(target_pointer_width = "32")]
        pub words: [u64; 2],
    }

    #[cfg(test)]
    impl EasyVariantStorage {
        #[inline]
        pub fn vt(&self) -> u16 {
            (self.words[0] & 0xFFFF) as u16
        }

        #[inline]
        pub fn ptr_val(&self) -> *mut c_void {
            (self.words[1] as usize) as *mut c_void
        }
    }

    #[repr(C)]
    #[derive(Copy, Clone)]
    pub struct EasyFontData {
        pub orient: i32,
        pub bold: i32,
        pub italic: i32,
        pub strikeout: i32,
        pub underline: i32,
        pub points: i32,
        pub face_name: *mut c_char,
    }

    #[repr(C)]
    #[derive(Copy, Clone)]
    pub struct EasyComHostApi {
        pub abi_version: u32,
        pub struct_size: u32,
        pub krnl_malloc: Option<unsafe extern "C" fn(bytes: usize) -> *mut c_void>,
        pub krnl_free: Option<unsafe extern "C" fn(ptr: *mut c_void)>,
        pub is_utf8_charset: Option<unsafe extern "C" fn() -> i32>,
        pub resolve_win32_type: Option<unsafe extern "C" fn(ordinal: u16) -> u32>,
        pub is_win32_type: Option<unsafe extern "C" fn(dt: u32, ordinal: u16) -> i32>,
        pub notify_sys: Option<unsafe extern "C" fn(msg: i32, p1: usize, p2: usize) -> usize>,
        pub decode_picture_handle: Option<
            unsafe extern "C" fn(data: *const u8, len: usize, out_is_icon: *mut i32) -> *mut c_void,
        >,
    }

    // Compile-time ABI layout lock against `com_variant_capi.h` & `records.inc`.
    const _: () = {
        assert!(size_of::<EasyComObjectStorage>() == 2 * size_of::<usize>());
        assert!(size_of::<EasyVariantStorage>() == 4 * size_of::<usize>());
        assert!(align_of::<EasyVariantStorage>() == 8);
        assert!(size_of::<EasyFontData>() == 24 + size_of::<usize>());
        #[cfg(target_pointer_width = "64")]
        {
            assert!(size_of::<MDataInf>() == 20);
            assert!(size_of::<EasyComObjectStorage>() == 16);
            assert!(size_of::<EasyVariantStorage>() == 32);
            assert!(size_of::<EasyFontData>() == 32);
        }
        #[cfg(target_pointer_width = "32")]
        {
            assert!(size_of::<MDataInf>() == 12);
            assert!(size_of::<EasyComObjectStorage>() == 8);
            assert!(size_of::<EasyVariantStorage>() == 16);
            assert!(size_of::<EasyFontData>() == 28);
        }
    };

    extern "C" {
        pub fn easy_com_variant_set_host_api(api: *const EasyComHostApi) -> i32;
        pub fn easy_com_variant_get_host_api(out_api: *mut EasyComHostApi);
        pub fn easy_com_ensure_init();

        pub fn easy_variant_init(storage: *mut EasyVariantStorage);
        pub fn easy_variant_clear(storage: *mut EasyVariantStorage);
        pub fn easy_variant_copy(
            dst: *mut EasyVariantStorage,
            src: *const EasyVariantStorage,
        ) -> i32;
        pub fn easy_variant_alloc() -> *mut EasyVariantStorage;

        pub fn easy_com_obj_init(storage: *mut EasyComObjectStorage);
        pub fn easy_com_obj_clear(storage: *mut EasyComObjectStorage);
        pub fn easy_com_obj_copy(
            dst: *mut EasyComObjectStorage,
            src: *const EasyComObjectStorage,
        );
        pub fn easy_com_obj_alloc(unk: *mut c_void, add_ref: i32) -> *mut EasyComObjectStorage;

        pub fn easy_com_font_from_ifont(
            unk: *mut c_void,
            out_font: *mut EasyFontData,
            out_err_code: *mut i32,
        ) -> i32;
        pub fn easy_com_ifont_from_font(font: *const EasyFontData) -> *mut c_void;
        pub fn easy_com_marshal_arg_to_variant(
            arg: *const MDataInf,
            preferred_vt: u16,
            out_var: *mut EasyVariantStorage,
        ) -> i32;

        // Variant (Type 48) — 14 command entry points
        pub fn easy_variant_cmd_copy(ret: *mut MDataInf, argc: i32, args: *const MDataInf);
        pub fn easy_variant_cmd_clear(ret: *mut MDataInf, argc: i32, args: *const MDataInf);
        pub fn easy_variant_cmd_get_type(ret: *mut MDataInf, argc: i32, args: *const MDataInf);
        pub fn easy_variant_cmd_get_count(ret: *mut MDataInf, argc: i32, args: *const MDataInf);
        pub fn easy_variant_cmd_get_text(ret: *mut MDataInf, argc: i32, args: *const MDataInf);
        pub fn easy_variant_cmd_get_num(ret: *mut MDataInf, argc: i32, args: *const MDataInf);
        pub fn easy_variant_cmd_get_bool(ret: *mut MDataInf, argc: i32, args: *const MDataInf);
        pub fn easy_variant_cmd_get_date(ret: *mut MDataInf, argc: i32, args: *const MDataInf);
        pub fn easy_variant_cmd_get_object(ret: *mut MDataInf, argc: i32, args: *const MDataInf);
        pub fn easy_variant_cmd_get_variant(ret: *mut MDataInf, argc: i32, args: *const MDataInf);
        pub fn easy_variant_cmd_get_bin(ret: *mut MDataInf, argc: i32, args: *const MDataInf);
        pub fn easy_variant_cmd_set(ret: *mut MDataInf, argc: i32, args: *const MDataInf);
        pub fn easy_variant_cmd_create_array(ret: *mut MDataInf, argc: i32, args: *const MDataInf);
        pub fn easy_variant_cmd_set_type(ret: *mut MDataInf, argc: i32, args: *const MDataInf);

        // ComObject (Type 47) — 13 direct + 1 unified invoke command entry points
        pub fn easy_com_cmd_copy(ret: *mut MDataInf, argc: i32, args: *const MDataInf);
        pub fn easy_com_cmd_clear(ret: *mut MDataInf, argc: i32, args: *const MDataInf);
        pub fn easy_com_cmd_create_object(ret: *mut MDataInf, argc: i32, args: *const MDataInf);
        pub fn easy_com_cmd_get_object(ret: *mut MDataInf, argc: i32, args: *const MDataInf);
        pub fn easy_com_cmd_is_empty(ret: *mut MDataInf, argc: i32, args: *const MDataInf);
        pub fn easy_com_cmd_is_equal(ret: *mut MDataInf, argc: i32, args: *const MDataInf);
        pub fn easy_com_cmd_create_pic_disp_obj(
            ret: *mut MDataInf,
            argc: i32,
            args: *const MDataInf,
        );
        pub fn easy_com_cmd_create_font_disp_obj(
            ret: *mut MDataInf,
            argc: i32,
            args: *const MDataInf,
        );
        pub fn easy_com_cmd_get_pic(ret: *mut MDataInf, argc: i32, args: *const MDataInf);
        pub fn easy_com_cmd_get_font(ret: *mut MDataInf, argc: i32, args: *const MDataInf);
        pub fn easy_com_cmd_get_error_text(ret: *mut MDataInf, argc: i32, args: *const MDataInf);
        pub fn easy_com_cmd_view_obj_inf(ret: *mut MDataInf, argc: i32, args: *const MDataInf);
        pub fn easy_com_cmd_query_interface(ret: *mut MDataInf, argc: i32, args: *const MDataInf);
        pub fn easy_com_cmd_invoke(
            ret: *mut MDataInf,
            argc: i32,
            args: *const MDataInf,
            ret_dt: u32,
            mode: i32,
        );
    }
}

// 2. Host Callback Bridge (`EasyComHostApi`)

#[cfg(windows)]
unsafe extern "C" fn host_krnl_malloc(bytes: usize) -> *mut c_void {
    std::panic::catch_unwind(|| edk::host::alloc(bytes.max(1))).unwrap_or(ptr::null_mut())
}

#[cfg(windows)]
unsafe extern "C" fn host_krnl_free(p: *mut c_void) {
    if !p.is_null() {
        let _ = std::panic::catch_unwind(|| edk::host::free(p));
    }
}

#[cfg(windows)]
unsafe extern "C" fn host_resolve_win32_type(ordinal: u16) -> u32 {
    std::panic::catch_unwind(|| resolved_win32_type(0x0001_0000 | (ordinal as u32)))
        .unwrap_or(0x0001_0000 | (ordinal as u32))
}

#[cfg(windows)]
unsafe extern "C" fn host_is_win32_type(dt: u32, ordinal: u16) -> i32 {
    let base = 0x0001_0000 | (ordinal as u32);
    let matched = std::panic::catch_unwind(|| is_win32_builtin_type(dt, base))
        .unwrap_or(dt == base);
    i32::from(matched)
}

#[cfg(windows)]
unsafe extern "C" fn host_notify_sys(msg: i32, p1: usize, p2: usize) -> usize {
    std::panic::catch_unwind(|| edk::host::notify(NotifySys(msg), p1, p2)).unwrap_or(0)
}

#[cfg(windows)]
unsafe extern "C" fn host_decode_picture_handle(
    data: *const u8,
    len: usize,
    out_is_icon: *mut i32,
) -> *mut c_void {
    if data.is_null() || len == 0 {
        return ptr::null_mut();
    }
    std::panic::catch_unwind(|| {
        let bytes = core::slice::from_raw_parts(data, len);
        let fmt = crate::runtime::image::sniff_format(bytes);
        if matches!(
            fmt,
            crate::runtime::image::ImageFormat::Ico | crate::runtime::image::ImageFormat::Cur
        ) {
            let h_icon = crate::runtime::ui_common::create_hicon_from_bytes(bytes, 32);
            if !h_icon.is_null() {
                if !out_is_icon.is_null() {
                    *out_is_icon = 1;
                }
                return h_icon as *mut c_void;
            }
        } else if let Some(img) = crate::runtime::image::decode(bytes, 0) {
            let h_bmp = crate::runtime::ui_common::create_hbitmap_flattened(&img, 0x00FF_FFFF);
            if !h_bmp.is_null() {
                if !out_is_icon.is_null() {
                    *out_is_icon = 0;
                }
                return h_bmp as *mut c_void;
            }
        }
        ptr::null_mut()
    })
    .unwrap_or(ptr::null_mut())
}

#[cfg(windows)]
pub(crate) fn ensure_host_api() {
    static INIT: std::sync::Once = std::sync::Once::new();
    INIT.call_once(|| {
        let api = ffi::EasyComHostApi {
            abi_version: ffi::EASY_COM_HOST_API_VERSION,
            struct_size: size_of::<ffi::EasyComHostApi>() as u32,
            krnl_malloc: Some(host_krnl_malloc),
            krnl_free: Some(host_krnl_free),
            // Defer charset detection to `notify_sys(NAS_GET_LANG_ID)`:
            // Lang::GBK (1) => CP936, all others (Lang::UTF8 / mock tests) => UTF-8.
            is_utf8_charset: None,
            resolve_win32_type: Some(host_resolve_win32_type),
            is_win32_type: Some(host_is_win32_type),
            notify_sys: Some(host_notify_sys),
            decode_picture_handle: Some(host_decode_picture_handle),
        };
        let ok = unsafe { ffi::easy_com_variant_set_host_api(&api) };
        debug_assert_eq!(ok, 1, "easy_com_variant_set_host_api ABI mismatch");
    });
}

#[cfg(windows)]
#[inline]
pub(crate) fn args_ptr(args: &[MDataInf]) -> *const MDataInf {
    if args.is_empty() {
        ptr::null()
    } else {
        args.as_ptr()
    }
}

#[macro_export]
#[doc(hidden)]
macro_rules! __krnln_com_var_shims {
    ($( $name:ident => $ffi_fn:ident, fallback: |$r:ident| $fb:expr; )*) => {
        $(
            pub(crate) fn $name(ret: *mut MDataInf, args: &[MDataInf]) {
                #[cfg(windows)]
                {
                    ensure_host_api();
                    unsafe { ffi::$ffi_fn(ret, args.len() as i32, args_ptr(args)) };
                }
                #[cfg(not(windows))]
                {
                    let _ = args;
                    let $r = ret;
                    $fb;
                }
            }
        )*
    };
}

crate::__krnln_com_var_shims! {
    variant_copy         => easy_variant_cmd_copy,         fallback: |r| value::write_null(r);
    variant_clear        => easy_variant_cmd_clear,        fallback: |r| value::write_null(r);
    variant_get_type     => easy_variant_cmd_get_type,     fallback: |r| value::write_int(r, 0);
    variant_get_count    => easy_variant_cmd_get_count,    fallback: |r| value::write_int(r, -1);
    variant_get_text     => easy_variant_cmd_get_text,     fallback: |r| value::write_text(r, "");
    variant_get_num      => easy_variant_cmd_get_num,      fallback: |r| value::write_double(r, 0.0);
    variant_get_bool     => easy_variant_cmd_get_bool,     fallback: |r| value::write_bool(r, false);
    variant_get_date     => easy_variant_cmd_get_date,     fallback: |r| value::write_date(r, MIN_OLE_DATE);
    variant_get_object   => easy_variant_cmd_get_object,   fallback: |r| value::write_null(r);
    variant_get_variant  => easy_variant_cmd_get_variant,  fallback: |r| value::write_null(r);
    variant_get_bin      => easy_variant_cmd_get_bin,      fallback: |r| value::write_bytes(r, &[]);
    variant_set          => easy_variant_cmd_set,          fallback: |r| value::write_bool(r, false);
    variant_create_array => easy_variant_cmd_create_array, fallback: |r| value::write_bool(r, false);
    variant_set_type     => easy_variant_cmd_set_type,     fallback: |r| value::write_bool(r, false);
}
