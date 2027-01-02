//! Core C ABI structs, unions, function pointers, and cross-library JSON vtable.

use core::ffi::{c_char, c_void};

use crate::flags::{
    ArgState, CommandLevel, CommandState, ConstType, DataTypeState, ElementState, EventArgState,
    EventArgValueFlag, EventState, InterfaceId, JsonKind, Lang, LibState, PropertyKind,
    PropertyState,
};
use crate::notify::{NotifyLib, NotifySys, NotifyUnit};
use crate::primitives::{
    Bool, Byte, DataType, Dword, HUnit, Handle, NotifyParam, NotifyRet, Word, MAX_EVENT2_ARG_COUNT,
    SDT_NULL,
};

// ============================================================================
// 1. C ABI 结构体与联合体（x86 / x64 布局对齐 abi.hpp）
// ============================================================================

/// OLE Automation `DATE` wrapper (`SDT_DATE_TIME`, 8-byte IEEE 754 `f64`).
#[repr(transparent)]
#[derive(Copy, Clone, Debug, Default, PartialEq, PartialOrd)]
pub struct DateTime(pub f64);

/// Component identifier pair (`MUNIT`, 8 bytes).
#[repr(C)]
#[derive(Copy, Clone, Debug, Default, PartialEq, Eq)]
pub struct UnitRef {
    pub form_id: Dword,
    pub unit_id: Dword,
}

/// Alias matching `edk::abi::munit`.
pub type MUnit = UnitRef;

/// Evaluates a statement in its captured frame and writes the returned value's type.
pub type PfnStatementEval = unsafe extern "C" fn(*mut c_void, *mut DataType) -> i64;

/// Statement callback descriptor (`STATMENT_CALL_DATA`, x86 = 8B / x64 = 16B).
#[repr(C)]
#[derive(Copy, Clone, Debug, Default, PartialEq, Eq)]
pub struct StatementCallData {
    /// Address of a `PfnStatementEval`.
    pub sub_code_adr: usize,
    /// Opaque capture frame, or zero for an expression without captures.
    pub sub_ebp: usize,
}

/// Value union inside `MDataInf` (x86 = 8B / x64 = 16B).
#[repr(C)]
#[derive(Copy, Clone)]
pub union MDataValue {
    pub byte_val: Byte,
    pub short_val: i16,
    pub int_val: i32,
    pub uint_val: u32,
    pub int64_val: i64,
    pub uint16_val: u16,
    pub uint64_val: u64,
    pub intptr_val: isize,
    pub uintptr_val: usize,
    pub float_val: f32,
    pub double_val: f64,
    pub date_val: f64,
    pub bool_val: Bool,
    pub text_ptr: *mut c_char,
    pub bin_ptr: *mut Byte,
    pub sub_code_adr: usize,
    pub statement: StatementCallData,
    pub unit: UnitRef,
    pub compound_data: *mut c_void,
    pub json_ptr: HJson,
    pub ary_data: *mut c_void,

    pub p_byte: *mut Byte,
    pub p_short: *mut i16,
    pub p_int: *mut i32,
    pub p_uint: *mut u32,
    pub p_int64: *mut i64,
    pub p_uint16: *mut u16,
    pub p_uint64: *mut u64,
    pub p_intptr: *mut isize,
    pub p_uintptr: *mut usize,
    pub p_float: *mut f32,
    pub p_double: *mut f64,
    pub p_date: *mut f64,
    pub p_bool: *mut Bool,
    pub pp_text: *mut *mut c_char,
    pub pp_bin: *mut *mut Byte,
    pub p_sub_code_adr: *mut usize,
    pub p_statement: *mut StatementCallData,
    pub p_unit: *mut UnitRef,
    pub pp_compound_data: *mut *mut c_void,
    pub pp_json: *mut HJson,
    pub pp_ary_data: *mut *mut c_void,
}

impl Default for MDataValue {
    #[inline]
    fn default() -> Self {
        Self::zeroed()
    }
}

impl MDataValue {
    #[inline]
    pub const fn zeroed() -> Self {
        Self {
            statement: StatementCallData {
                sub_code_adr: 0,
                sub_ebp: 0,
            },
        }
    }
}

/// Easy Language runtime parameter / return value slot (`MDATA_INF`).
///
/// Packed to 1-byte alignment to match `#pragma pack(push, 1)` in `abi.hpp`:
/// x86 = 12 bytes (`dt_data_type` at `+8`), x64 = 20 bytes (`dt_data_type` at `+16`).
#[repr(C, packed(1))]
#[derive(Copy, Clone)]
pub struct MDataInf {
    pub value: MDataValue,
    pub dt_data_type: DataType,
}

impl Default for MDataInf {
    #[inline]
    fn default() -> Self {
        Self::zeroed()
    }
}

impl MDataInf {
    #[inline]
    pub const fn zeroed() -> Self {
        Self {
            value: MDataValue::zeroed(),
            dt_data_type: SDT_NULL,
        }
    }
}

/// Command parameter descriptor (`ARG_INFO`, x86 = 24B / x64 = 40B).
#[repr(C)]
#[derive(Copy, Clone)]
pub struct ArgInfo {
    pub name: *const c_char,
    pub explain: *const c_char,
    pub bitmap_index: i16,
    pub bitmap_count: i16,
    pub data_type: DataType,
    pub default_value: isize,
    pub state: ArgState,
}
unsafe impl Sync for ArgInfo {}

/// Command metadata descriptor (`CMD_INFO`, x86 = 36B / x64 = 56B).
#[repr(C)]
#[derive(Copy, Clone)]
pub struct CmdInfo {
    pub name: *const c_char,
    pub eg_name: *const c_char,
    pub explain: *const c_char,
    pub category: i16,
    pub state: CommandState,
    pub ret_val_type: DataType,
    pub reserved: Word,
    pub user_level: CommandLevel,
    pub bitmap_index: i16,
    pub bitmap_count: i16,
    pub arg_count: i32,
    pub begin_arg_info: *const ArgInfo,
}
unsafe impl Sync for CmdInfo {}

impl CmdInfo {
    #[inline]
    pub const fn is_hidden(&self) -> bool {
        self.state.intersects(CommandState::HIDDEN)
    }
    #[inline]
    pub const fn is_error(&self) -> bool {
        self.state.intersects(CommandState::ERROR)
    }
    #[inline]
    pub const fn is_disabled_in_release(&self) -> bool {
        self.state.intersects(CommandState::DISABLED_IN_RELEASE)
    }
    #[inline]
    pub const fn returns_array(&self) -> bool {
        self.state.intersects(CommandState::RETURN_ARRAY)
    }
    #[inline]
    pub const fn accepts_extra_arguments(&self) -> bool {
        self.state.intersects(CommandState::ALLOW_APPEND_NEW_ARG)
    }
}

/// Struct / enum element descriptor (`LIB_DATA_TYPE_ELEMENT`, x86 = 28B / x64 = 56B).
#[repr(C)]
#[derive(Copy, Clone)]
pub struct LibDataTypeElement {
    pub data_type: DataType,
    pub ary_spec: *const Byte,
    pub name: *const c_char,
    pub eg_name: *const c_char,
    pub explain: *const c_char,
    pub state: ElementState,
    pub default_value: isize,
}
unsafe impl Sync for LibDataTypeElement {}

/// Component property descriptor (`UNIT_PROPERTY`, x86 = 20B / x64 = 40B).
#[repr(C)]
#[derive(Copy, Clone)]
pub struct UnitProperty {
    pub name: *const c_char,
    pub eg_name: *const c_char,
    pub explain: *const c_char,
    pub kind: PropertyKind,
    pub state: PropertyState,
    pub pick_str: *const c_char,
}
unsafe impl Sync for UnitProperty {}

/// Binary payload variant inside `UnitPropertyValue`.
#[repr(C)]
#[derive(Copy, Clone)]
pub struct UnitPropertyBinary {
    pub data: *mut Byte,
    pub data_size: i32,
}

/// Component property value union (`UNIT_PROPERTY_VALUE`, x86 = 8B / x64 = 16B).
#[repr(C)]
#[derive(Copy, Clone)]
pub union UnitPropertyValue {
    pub int_val: i32,
    pub double_val: f64,
    pub bool_val: Bool,
    pub date_time: f64,
    pub color: u32,
    pub text: *mut c_char,
    pub file_name: *mut c_char,
    pub data: UnitPropertyBinary,
}

impl Default for UnitPropertyValue {
    #[inline]
    fn default() -> Self {
        Self::zeroed()
    }
}

impl UnitPropertyValue {
    #[inline]
    pub const fn zeroed() -> Self {
        Self {
            data: UnitPropertyBinary {
                data: core::ptr::null_mut(),
                data_size: 0,
            },
        }
    }
}

/// Legacy v1 event argument descriptor (`EVENT_ARG_INFO`, x86 = 12B / x64 = 24B).
#[repr(C)]
#[derive(Copy, Clone)]
pub struct EventArgInfo {
    pub name: *const c_char,
    pub explain: *const c_char,
    pub state: EventArgState,
}
unsafe impl Sync for EventArgInfo {}

/// Legacy v1 event descriptor (`EVENT_INFO`, x86 = 20B / x64 = 32B).
#[repr(C)]
#[derive(Copy, Clone)]
pub struct EventInfo {
    pub name: *const c_char,
    pub explain: *const c_char,
    pub state: EventState,
    pub arg_count: i32,
    pub event_arg_info: *const EventArgInfo,
}
unsafe impl Sync for EventInfo {}

/// Event v2 argument descriptor (`EVENT_ARG_INFO2`, x86 = 16B / x64 = 24B).
#[repr(C)]
#[derive(Copy, Clone)]
pub struct EventArgInfo2 {
    pub name: *const c_char,
    pub explain: *const c_char,
    pub state: EventArgState,
    pub data_type: DataType,
}
unsafe impl Sync for EventArgInfo2 {}

/// Event v2 descriptor (`EVENT_INFO2`, x86 = 24B / x64 = 40B).
#[repr(C)]
#[derive(Copy, Clone)]
pub struct EventInfo2 {
    pub name: *const c_char,
    pub explain: *const c_char,
    pub state: EventState,
    pub arg_count: i32,
    pub event_arg_info: *const EventArgInfo2,
    pub ret_data_type: DataType,
}
unsafe impl Sync for EventInfo2 {}

// ============================================================================
// 2. Function Pointer Types (`extern "system"` = stdcall, `extern "C"` = cdecl)
// ============================================================================

pub type PfnGetLibInfo = unsafe extern "system" fn() -> *const LibInfo;
pub type PfnInterface = unsafe extern "system" fn();
pub type PfnGetInterface =
    unsafe extern "system" fn(interface_no: InterfaceId) -> Option<PfnInterface>;
pub type PfnExecuteCmd =
    unsafe extern "C" fn(ret_data: *mut MDataInf, arg_count: i32, arg_inf: *mut MDataInf);
pub type PfnNotifyLib =
    unsafe extern "system" fn(msg: NotifyLib, param1: NotifyParam, param2: NotifyParam) -> NotifyRet;
pub type PfnNotifySys =
    unsafe extern "system" fn(msg: NotifySys, param1: NotifyParam, param2: NotifyParam) -> NotifyRet;
pub type PfnOnNotifyUnit = unsafe extern "system" fn(
    msg: NotifyUnit,
    param1: NotifyParam,
    param2: NotifyParam,
) -> NotifyRet;
pub type PfnRunAddIn = unsafe extern "system" fn(addin_fn_index: i32) -> i32;
pub type PfnSuperTpl = unsafe extern "system" fn(template_index: i32) -> i32;
pub type PfnCnv = unsafe extern "system" fn(ps: *mut c_char, state: Dword, param: isize);
pub type PfnLangCnv = unsafe extern "system" fn(
    all_data: *mut Byte,
    all_data_size: *mut i32,
    fn_cnv: Option<PfnCnv>,
    param: isize,
) -> Handle;

pub type PfnCreateUnit = unsafe extern "system" fn(
    all_data: *mut Byte,
    all_data_size: i32,
    style: Dword,
    parent_wnd: Handle,
    id: u32,
    menu: Handle,
    x: i32,
    y: i32,
    cx: i32,
    cy: i32,
    win_form_id: Dword,
    unit_id: Dword,
    design_wnd: Handle,
    in_design_mode: Bool,
) -> HUnit;

pub type PfnPropertyUpdateUi =
    unsafe extern "system" fn(h_unit: HUnit, property_index: i32) -> Bool;
pub type PfnDlgInitCustomizeData = unsafe extern "system" fn(
    h_unit: HUnit,
    property_index: i32,
    modified: *mut Bool,
    result_extra_data: *mut c_void,
) -> Bool;
pub type PfnNotifyPropertyChanged = unsafe extern "system" fn(
    h_unit: HUnit,
    property_index: i32,
    property_value: *mut UnitPropertyValue,
    tip_text: *mut *mut c_char,
) -> Bool;
pub type PfnGetAllPropertyData = unsafe extern "system" fn(h_unit: HUnit) -> Handle;
pub type PfnGetPropertyData = unsafe extern "system" fn(
    h_unit: HUnit,
    property_index: i32,
    property_value: *mut UnitPropertyValue,
) -> Bool;
pub type PfnGetIconPropertyData =
    unsafe extern "system" fn(all_data: *mut Byte, all_data_size: i32) -> Handle;
pub type PfnIsNeedThisKey = unsafe extern "system" fn(h_unit: HUnit, key: Word) -> Bool;
pub type PfnMessageFilter = unsafe extern "system" fn(msg: *mut c_void) -> Bool;

// ============================================================================
// 3. Top-Level Metadata, Event, Image & JSON C-ABI Structs
// ============================================================================

/// Data type descriptor (`LIB_DATA_TYPE_INFO`, x86 = 56B / x64 = 104B).
#[repr(C)]
#[derive(Copy, Clone)]
pub struct LibDataTypeInfo {
    pub name: *const c_char,
    pub eg_name: *const c_char,
    pub explain: *const c_char,
    pub cmd_count: i32,
    pub cmds_index: *const i32,
    pub state: DataTypeState,
    pub unit_bmp_id: Dword,
    pub event_count: i32,
    pub event_begin: *const EventInfo2,
    pub property_count: i32,
    pub property_begin: *const UnitProperty,
    pub get_interface: Option<PfnGetInterface>,
    pub element_count: i32,
    pub element_begin: *const LibDataTypeElement,
}
unsafe impl Sync for LibDataTypeInfo {}

/// Library constant descriptor (`LIB_CONST_INFO`, x86 = 32B / x64 = 48B).
#[repr(C)]
#[derive(Copy, Clone)]
pub struct LibConstInfo {
    pub name: *const c_char,
    pub eg_name: *const c_char,
    pub explain: *const c_char,
    pub layout: i16,
    pub const_type: ConstType,
    pub text: *const c_char,
    pub value: f64,
}
unsafe impl Sync for LibConstInfo {}

/// Root support library descriptor returned by `GetNewInf` (`LIB_INFO`, x86 = 144B / x64 = 264B).
#[repr(C)]
#[derive(Copy, Clone)]
pub struct LibInfo {
    pub lib_format_ver: Dword,
    pub guid: *const c_char,
    pub major_version: i32,
    pub minor_version: i32,
    pub build_number: i32,
    pub rq_sys_major_ver: i32,
    pub rq_sys_minor_ver: i32,
    pub rq_sys_krnl_lib_major_ver: i32,
    pub rq_sys_krnl_lib_minor_ver: i32,
    pub name: *const c_char,
    pub language: Lang,
    pub explain: *const c_char,
    pub state: LibState,
    pub author: *const c_char,
    pub zip_code: *const c_char,
    pub address: *const c_char,
    pub photo: *const c_char,
    pub fax: *const c_char,
    pub email: *const c_char,
    pub home_page: *const c_char,
    pub other: *const c_char,
    pub data_type_count: i32,
    pub data_type: *const LibDataTypeInfo,
    pub category_count: i32,
    pub category: *const c_char,
    pub cmd_count: i32,
    pub begin_cmd_info: *const CmdInfo,
    pub cmds_func: *const PfnExecuteCmd,
    pub run_addin_fn: Option<PfnRunAddIn>,
    pub addin_fn_info: *const c_char,
    pub notify: Option<PfnNotifyLib>,
    pub super_template: Option<PfnSuperTpl>,
    pub super_template_info: *const c_char,
    pub lib_const_count: i32,
    pub lib_const: *const LibConstInfo,
    pub depend_files: *const c_char,
}
unsafe impl Sync for LibInfo {}

/// Extended library descriptor (`LIB_INFO2`, x86 = 160B / x64 = 296B).
#[repr(C)]
#[derive(Copy, Clone)]
pub struct LibInfo2 {
    pub inf_lib: LibInfo,
    pub hardware_code: *const c_char,
    pub buying_tips: *const c_char,
    pub buying_url: *const c_char,
    pub license_to_user_name: *const c_char,
}
unsafe impl Sync for LibInfo2 {}

/// Raw byte buffer pair (`MDATA`, x86 = 8B / x64 = 16B).
#[repr(C)]
#[derive(Copy, Clone)]
pub struct MData {
    pub data: *mut Byte,
    pub data_size: i32,
}

/// Legacy v1 event notification payload (`EVENT_NOTIFY`, 44 bytes).
#[repr(C)]
#[derive(Copy, Clone, Debug, Default)]
pub struct EventNotify {
    pub form_id: Dword,
    pub unit_id: Dword,
    pub event_index: i32,
    pub arg_count: i32,
    pub arg_value: [i32; 5],
    pub has_ret_val: Bool,
    pub ret_val: i32,
}

impl EventNotify {
    #[inline]
    pub const fn new(form_id: Dword, unit_id: Dword, event_index: i32) -> Self {
        Self {
            form_id,
            unit_id,
            event_index,
            arg_count: 0,
            arg_value: [0; 5],
            has_ret_val: 0,
            ret_val: 0,
        }
    }
}

/// Event v2 argument slot (`EVENT_ARG_VALUE`, x86 = 16B / x64 = 24B).
#[repr(C)]
#[derive(Copy, Clone)]
pub struct EventArgValue {
    pub inf: MDataInf,
    pub state: EventArgValueFlag,
}

impl Default for EventArgValue {
    #[inline]
    fn default() -> Self {
        Self::zeroed()
    }
}

impl EventArgValue {
    #[inline]
    pub const fn zeroed() -> Self {
        Self {
            inf: MDataInf::zeroed(),
            state: EventArgValueFlag::NONE,
        }
    }
}

/// Event v2 notification payload (`EVENT_NOTIFY2`, x86 = 224B / x64 = 328B).
#[repr(C)]
#[derive(Copy, Clone)]
pub struct EventNotify2 {
    pub form_id: Dword,
    pub unit_id: Dword,
    pub event_index: i32,
    pub arg_count: i32,
    pub args: [EventArgValue; MAX_EVENT2_ARG_COUNT],
    pub has_ret_val: Bool,
    pub ret_data: MDataInf,
}

impl Default for EventNotify2 {
    #[inline]
    fn default() -> Self {
        Self::new(0, 0, 0)
    }
}

impl EventNotify2 {
    #[inline]
    pub const fn new(form_id: Dword, unit_id: Dword, event_index: i32) -> Self {
        Self {
            form_id,
            unit_id,
            event_index,
            arg_count: 0,
            args: [EventArgValue::zeroed(); MAX_EVENT2_ARG_COUNT],
            has_ret_val: 0,
            ret_data: MDataInf::zeroed(),
        }
    }
}

/// Cross-platform image decode request (`image_decode_request`, x86 = 12B / x64 = 16B).
#[repr(C)]
#[derive(Copy, Clone)]
pub struct ImageDecodeRequest {
    pub data: *const u8,
    pub size: u32,
    pub desired_icon_size: i32,
}

/// Cross-platform decoded RGBA image buffer (`decoded_image_rgba`, x86 = 24B / x64 = 32B).
#[repr(C)]
#[derive(Copy, Clone)]
pub struct DecodedImageRgba {
    pub rgba: *mut u8,
    pub width: u32,
    pub height: u32,
    pub format: i32,
    pub has_alpha: u8,
    pub reserved: [u8; 3],
    pub hotspot_x: u16,
    pub hotspot_y: u16,
}

impl Default for DecodedImageRgba {
    #[inline]
    fn default() -> Self {
        Self::zeroed()
    }
}

impl DecodedImageRgba {
    #[inline]
    pub const fn zeroed() -> Self {
        Self {
            rgba: core::ptr::null_mut(),
            width: 0,
            height: 0,
            format: 0,
            has_alpha: 0,
            reserved: [0; 3],
            hotspot_x: 0,
            hotspot_y: 0,
        }
    }
}

/// Cross-library standard JSON handle header.
#[repr(C)]
#[derive(Copy, Clone)]
pub struct JsonHandle {
    pub vtable: *const JsonVTable,
}

/// Single-element compound storage box for core library `JSON` (`json_box`).
#[repr(C)]
#[derive(Copy, Clone)]
pub struct JsonBox {
    pub handle: *mut JsonHandle,
}

/// Strongly-typed handle to a host-allocated core library `JSON` box (`hjson_t`).
pub type HJson = *mut JsonBox;

pub type PfnJsonSink = unsafe extern "C" fn(data: *const c_char, size: usize, ctx: *mut c_void);

/// Cross-library standard JSON vtable (`json_vtable`).
#[repr(C)]
#[derive(Copy, Clone)]
pub struct JsonVTable {
    pub abi_version: u32,
    pub struct_size: u32,
    pub create_null: unsafe extern "C" fn() -> *mut JsonHandle,
    pub retain: unsafe extern "C" fn(h: *mut JsonHandle) -> *mut JsonHandle,
    pub release: unsafe extern "C" fn(h: *mut JsonHandle),
    pub deep_clone: unsafe extern "C" fn(h: *const JsonHandle) -> *mut JsonHandle,
    pub detach: unsafe extern "C" fn(h: *mut JsonHandle) -> *mut JsonHandle,
    pub kind: unsafe extern "C" fn(h: *const JsonHandle) -> JsonKind,
    pub size: unsafe extern "C" fn(h: *const JsonHandle) -> usize,
    pub equals: unsafe extern "C" fn(a: *const JsonHandle, b: *const JsonHandle) -> Bool,
    pub parse: unsafe extern "C" fn(
        slot: *mut *mut JsonHandle,
        utf8: *const c_char,
        len: usize,
        err_cb: Option<PfnJsonSink>,
        err_ctx: *mut c_void,
    ) -> Bool,
    pub stringify: unsafe extern "C" fn(
        h: *const JsonHandle,
        indent: i32,
        out_cb: Option<PfnJsonSink>,
        out_ctx: *mut c_void,
    ) -> Bool,
    pub set_null: unsafe extern "C" fn(slot: *mut *mut JsonHandle),
    pub set_bool: unsafe extern "C" fn(slot: *mut *mut JsonHandle, v: Bool),
    pub set_i64: unsafe extern "C" fn(slot: *mut *mut JsonHandle, v: i64),
    pub set_u64: unsafe extern "C" fn(slot: *mut *mut JsonHandle, v: u64),
    pub set_double: unsafe extern "C" fn(slot: *mut *mut JsonHandle, v: f64),
    pub set_string:
        unsafe extern "C" fn(slot: *mut *mut JsonHandle, utf8: *const c_char, len: usize),
    pub set_bytes:
        unsafe extern "C" fn(slot: *mut *mut JsonHandle, data: *const Byte, len: usize),
    pub set_empty_array: unsafe extern "C" fn(slot: *mut *mut JsonHandle),
    pub set_empty_object: unsafe extern "C" fn(slot: *mut *mut JsonHandle),
    pub get_bool: unsafe extern "C" fn(h: *const JsonHandle, out: *mut Bool) -> Bool,
    pub get_i64: unsafe extern "C" fn(h: *const JsonHandle, out: *mut i64) -> Bool,
    pub get_u64: unsafe extern "C" fn(h: *const JsonHandle, out: *mut u64) -> Bool,
    pub get_double: unsafe extern "C" fn(h: *const JsonHandle, out: *mut f64) -> Bool,
    pub get_string: unsafe extern "C" fn(
        h: *const JsonHandle,
        out_cb: Option<PfnJsonSink>,
        out_ctx: *mut c_void,
    ) -> Bool,
    pub get_bytes: unsafe extern "C" fn(
        h: *const JsonHandle,
        out_cb: Option<PfnJsonSink>,
        out_ctx: *mut c_void,
    ) -> Bool,
    pub obj_has:
        unsafe extern "C" fn(h: *const JsonHandle, key: *const c_char, klen: usize) -> Bool,
    pub obj_get: unsafe extern "C" fn(
        h: *const JsonHandle,
        key: *const c_char,
        klen: usize,
    ) -> *const JsonHandle,
    pub obj_set: unsafe extern "C" fn(
        slot: *mut *mut JsonHandle,
        key: *const c_char,
        klen: usize,
        val: *const JsonHandle,
    ) -> Bool,
    pub obj_remove: unsafe extern "C" fn(
        slot: *mut *mut JsonHandle,
        key: *const c_char,
        klen: usize,
    ) -> Bool,
    pub obj_key_at: unsafe extern "C" fn(
        h: *const JsonHandle,
        index: usize,
        out_cb: Option<PfnJsonSink>,
        out_ctx: *mut c_void,
    ) -> Bool,
    pub obj_val_at: unsafe extern "C" fn(h: *const JsonHandle, index: usize) -> *const JsonHandle,
    pub obj_merge: unsafe extern "C" fn(
        slot: *mut *mut JsonHandle,
        src: *const JsonHandle,
        overwrite: Bool,
    ) -> Bool,
    pub arr_get: unsafe extern "C" fn(h: *const JsonHandle, index: usize) -> *const JsonHandle,
    pub arr_set: unsafe extern "C" fn(
        slot: *mut *mut JsonHandle,
        index: usize,
        val: *const JsonHandle,
    ) -> Bool,
    pub arr_push:
        unsafe extern "C" fn(slot: *mut *mut JsonHandle, val: *const JsonHandle) -> Bool,
    pub arr_insert: unsafe extern "C" fn(
        slot: *mut *mut JsonHandle,
        index: usize,
        val: *const JsonHandle,
    ) -> Bool,
    pub arr_remove: unsafe extern "C" fn(slot: *mut *mut JsonHandle, index: usize) -> Bool,
    pub path_get: unsafe extern "C" fn(
        h: *const JsonHandle,
        path: *const c_char,
        plen: usize,
    ) -> *const JsonHandle,
    pub path_set: unsafe extern "C" fn(
        slot: *mut *mut JsonHandle,
        path: *const c_char,
        plen: usize,
        val: *const JsonHandle,
    ) -> Bool,
    pub path_remove: unsafe extern "C" fn(
        slot: *mut *mut JsonHandle,
        path: *const c_char,
        plen: usize,
    ) -> Bool,
}
