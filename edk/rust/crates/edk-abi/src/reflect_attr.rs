//! Static struct reflection (`Reflect*`) and extension attribute schema / hook (`Attr*`) C-ABI.
//! Mirrors `edk/include/edk/reflect.hpp` and `edk/include/edk/attributes.hpp`.

use core::ffi::{c_char, c_void};
use core::mem::size_of;

use crate::types::MDataInf;

// ============================================================================
// 1. 静态反射结构体描述符 C-ABI（对齐 edk/include/edk/reflect.hpp）
// ============================================================================

pub const REFLECT_ABI_VERSION_V1: u32 = 1;
pub const REFLECT_ABI_VERSION: u32 = 2;

pub mod reflect_type {
    pub const VOID: u8      = 0;
    pub const BYTE: u8      = 1;
    pub const SHORT: u8     = 2;
    pub const UINT16: u8    = 3;
    pub const INT: u8       = 4;
    pub const UINT32: u8    = 5;
    pub const INT64: u8     = 6;
    pub const UINT64: u8    = 7;
    pub const INT_PTR: u8   = 8;
    pub const UINT_PTR: u8  = 9;
    pub const FLOAT: u8     = 10;
    pub const DOUBLE: u8    = 11;
    pub const BOOL: u8      = 12;
    pub const DATE_TIME: u8 = 13;
    pub const TEXT: u8      = 14;
    pub const BIN: u8       = 15;
    pub const JSON: u8      = 16;
    pub const STRUCT: u8    = 17;
}

pub mod reflect_field_flag {
    pub const NONE: u32        = 0;
    pub const IGNORE_JSON: u32 = 1 << 0;
    pub const OMIT_EMPTY: u32  = 1 << 1;
    pub const REQUIRED: u32    = 1 << 2;
    pub const READ_ONLY: u32   = 1 << 3;
    pub const IS_ARRAY: u32    = 1 << 4;
    pub const BY_REF: u32      = 1 << 5;
}

pub mod reflect_struct_arg_flag {
    pub const NONE: u32     = 0;
    pub const BY_REF: u32   = 1 << 0;
    pub const IS_ARRAY: u32 = 1 << 1;
}

pub type PfnStructSlot = unsafe extern "C" fn(slot: *mut *mut c_void);

#[repr(C)]
#[derive(Copy, Clone)]
pub struct ReflectAttrKv {
    pub name_utf8: *const c_char,
    pub value_utf8: *const c_char,
}

unsafe impl Sync for ReflectAttrKv {}

pub const REFLECT_FIELD_DESC_V1_SIZE: usize = 3 * size_of::<*const c_void>() + 16;
pub const REFLECT_STRUCT_DESC_V1_SIZE: usize = 4 * size_of::<*const c_void>() + 24;

#[repr(C)]
#[derive(Copy, Clone)]
pub struct ReflectFieldDesc {
    // ---- v1 fields ----
    pub name_utf8: *const c_char,
    pub json_name_utf8: *const c_char,
    pub sub_desc: *const ReflectStructDesc,
    pub offset: u32,
    pub elem_size: u32,
    pub flags: u32,
    pub type_kind: u8,
    pub array_dims: u8,
    pub reserved: u16,
    // ---- v2 fields ----
    pub attrs: *const ReflectAttrKv,
    pub attr_count: u32,
    pub reserved2: u32,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct ReflectStructDesc {
    // ---- v1 fields ----
    pub name_utf8: *const c_char,
    pub fields: *const ReflectFieldDesc,
    pub new_fn: Option<PfnStructSlot>,
    pub release_fn: Option<PfnStructSlot>,
    pub abi_version: u32,
    pub struct_size: u32,
    pub type_id: u32,
    pub byte_size: u32,
    pub field_count: u32,
    pub flags: u32,
    // ---- v2 fields ----
    pub attrs: *const ReflectAttrKv,
    pub attr_count: u32,
    pub field_size: u32,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct ReflectStructArg {
    pub desc: *const ReflectStructDesc,
    pub data: *mut c_void,
    pub abi_version: u32,
    pub struct_size: u32,
    pub type_id: u32,
    pub flags: u32,
}

// ============================================================================
// 2. 扩展属性 Schema 与声明式启动期挂钩 C-ABI（对齐 edk/include/edk/attributes.hpp）
// ============================================================================

pub const ATTR_SCHEMA_ABI_VERSION_V1: u32 = 1;
pub const ATTR_SCHEMA_ABI_VERSION: u32 = 2;
pub const NO_HOOK_CMD_SLOT: i32 = -1;

pub mod attr_hook_flags {
    pub const NONE: u32             = 0;
    pub const STARTUP_REGISTER: u32 = 1 << 0;
    pub const ALLOW_ASYNC: u32      = 1 << 1;
    pub const ALLOW_FALLIBLE: u32   = 1 << 2;
    pub const COLLECT_STRUCT: u32   = 1 << 3;
    pub const PASS_OWNER_ATTRS: u32 = 1 << 4;
}

pub mod attr_target_mask {
    pub const NONE: u32         = 0;
    pub const ASSEMBLY: u32     = 1 << 0;
    pub const CLASS: u32        = 1 << 1;
    pub const HANDLER: u32      = 1 << 2;
    pub const PARAM: u32        = 1 << 3;
    pub const LOCAL: u32        = 1 << 4;
    pub const ASSEMBLY_VAR: u32 = 1 << 5;
    pub const GLOBAL: u32       = 1 << 6;
    pub const DATA_TYPE: u32    = 1 << 7;
    pub const MEMBER: u32       = 1 << 8;
    pub const DLL_COMMAND: u32  = 1 << 9;
    pub const DLL_PARAM: u32    = 1 << 10;
    pub const ALL: u32          = 0x7FF;
}

pub mod attr_value_kind {
    pub const NONE: u8       = 0;
    pub const BOOL: u8       = 1;
    pub const STRING: u8     = 2;
    pub const INT: u8        = 3;
    pub const ENUM: u8       = 4;
    pub const ROUTE_PATH: u8 = 5;
    pub const RANGE: u8      = 6;
}

pub mod attr_origin {
    pub const SYSTEM_BUILTIN: u8    = 0;
    pub const LIBRARY_EXTENSION: u8 = 1;
}

pub mod attr_schema_flags {
    pub const NONE: u16       = 0;
    pub const REPEATABLE: u16 = 1 << 0;
    pub const REQUIRED: u16   = 1 << 1;
    pub const POSITIVE: u16   = 1 << 2;
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct AttrSchemaItem {
    // ---- v1 fields ----
    pub name_utf8: *const c_char,
    pub alias_utf8: *const c_char,
    pub group_utf8: *const c_char,
    pub doc_utf8: *const c_char,
    pub default_value_utf8: *const c_char,
    pub enum_options_utf8: *const c_char,
    pub target_mask: u32,
    pub value_kind: u8,
    pub origin: u8,
    pub flags: u16,
    // ---- v2 fields ----
    pub hook_cmd_slot: i32,
    pub hook_flags: u32,
}

unsafe impl Sync for AttrSchemaItem {}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct AttrSchemaTable {
    pub abi_version: u32,
    pub struct_size: u32,
    pub namespace_utf8: *const c_char,
    pub count: u32,
    pub items: *const AttrSchemaItem,
    // ---- v2 fields ----
    pub item_size: u32,
    pub reserved: u32,
}

unsafe impl Sync for AttrSchemaTable {}

pub const ATTR_HOOK_ABI_VERSION: u32 = 1;

pub mod attr_hook_target_kind {
    pub const HANDLER: u32   = 1;
    pub const DATA_TYPE: u32 = 2;
    pub const ASSEMBLY: u32  = 3;
    pub const CLASS: u32     = 4;
}

pub mod attr_hook_reg_flags {
    pub const NONE: u32          = 0;
    pub const IS_ASYNC: u32      = 1 << 0;
    pub const IS_FALLIBLE: u32   = 1 << 1;
    pub const IS_CLASS_ITEM: u32 = 1 << 2;
    pub const HAS_RETURN: u32    = 1 << 3;
}

pub type PfnAttrHookInvoke = unsafe extern "C" fn(
    argc: i32,
    args: *const MDataInf,
    out_ret: *mut MDataInf,
    out_err: *mut c_void,
) -> i32;

#[repr(C)]
#[derive(Copy, Clone)]
pub struct AttrHookParamDesc {
    pub name_utf8: *const c_char,
    pub struct_desc: *const ReflectStructDesc,
    pub attrs: *const ReflectAttrKv,
    pub type_id: u32,
    pub attr_count: u32,
}

unsafe impl Sync for AttrHookParamDesc {}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct AttrHookRegistration {
    pub attr_name_utf8: *const c_char,
    pub attr_value_utf8: *const c_char,
    pub owner_name_utf8: *const c_char,
    pub target_name_utf8: *const c_char,
    pub owner_attrs: *const ReflectAttrKv,
    pub target_attrs: *const ReflectAttrKv,
    pub params: *const AttrHookParamDesc,
    pub target_struct: *const ReflectStructDesc,
    pub invoke_thunk: Option<PfnAttrHookInvoke>,
    pub reserved_ptr: *const c_void,
    pub abi_version: u32,
    pub struct_size: u32,
    pub target_kind: u32,
    pub reg_flags: u32,
    pub target_id: u32,
    pub owner_attr_count: u32,
    pub target_attr_count: u32,
    pub param_count: u32,
    pub return_type: u32,
    pub reserved_u32: u32,
}

unsafe impl Sync for AttrHookRegistration {}
