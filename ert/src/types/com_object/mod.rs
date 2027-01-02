//! 数据类型 47「对象」 (ComObject) — Thin Rust FFI shim over `krnln_com_variant.lib`.
//! All Windows COM Automation (`IDispatch` / `ITypeInfo` / `ITypeComp` / `ByRef` /
//! `EXCEPINFO` / `IPicture` / `IFont` / `QueryInterface`) logic lives in the C++20
//! static library `ert/native/com_variant/` (compiled only on Windows when
//! `feature = "ert"` is disabled).

use edk::abi::*;

mod commands;
#[cfg(all(test, windows))]
mod tests;

pub(crate) use commands::*;

#[cfg(target_pointer_width = "64")]
const COM_OBJ_ELEM_DT: DataType = SDT_INT64;
#[cfg(target_pointer_width = "32")]
const COM_OBJ_ELEM_DT: DataType = SDT_INT;

static ELEMENTS: [LibDataTypeElement; 2] = [
    edk::edk_struct_field!(
        "指针",
        "UnknownPtr",
        COM_OBJ_ELEM_DT,
        "本成员为指向对象的 Unknown 指针",
        ElementState::HIDDEN,
        0
    ),
    edk::edk_struct_field!("辅助数据", "data", COM_OBJ_ELEM_DT, "", ElementState::HIDDEN, 0),
];

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(47);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("对象"),
    eg_name: edk::cstr!("ComObject"),
    explain: edk::cstr!(
        "提供对微软公司 COM 对象的支持，注意对象在超出其作用域后会自动被释放，例如：假设对象存在于子程序局部变量中，当子程序调用退出时，该对象会被自动释放"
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
    element_count: 2,
    element_begin: ELEMENTS.as_ptr(),
};
