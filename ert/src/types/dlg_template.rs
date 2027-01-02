//! 数据类型 54「对话框模板」 (`DialogTemplate`, `0x0001_0037`) — Win32 原生内存对话框模板类。
//! 直接封装 Win32 `DLGTEMPLATE` 内存构造 + `DialogBoxIndirectParamW` / `CreateDialogIndirectParamW`：

use core::ptr;

use edk::abi::*;

mod builder;
#[cfg(windows)]
mod checklist;
#[cfg(windows)]
mod dialog;
mod model;
#[cfg(not(windows))]
mod stub;
#[cfg(test)]
mod tests;

pub use builder::*;
#[cfg(windows)]
pub use checklist::{
    chk_add, chk_clear, chk_count, chk_get_cur_sel, chk_get_data, chk_is_checked, chk_set_checked,
    chk_set_cur_sel, chk_set_enabled,
};
#[cfg(windows)]
pub use dialog::{
    create_modeless, do_modal, end_dialog_hwnd, get_item, get_item_text, set_item_text,
};
pub use model::{
    arg_ptr_usize, extract_handle, extract_slot, obj_release, obj_retain, DEFAULT_DLG_STYLE,
};
#[cfg(not(windows))]
pub use stub::*;

pub const DLG_TPL_DATA_TYPE: u32 = crate::types::DTP_DLG_TEMPLATE;
pub const DLG_TPL_CMD_OS: CommandState = CommandState(CommandState::OS_WIN.raw());

/// 勾选列表框状态被用户改变时，通过 `WM_COMMAND` 发往对话框回调的高 16 位通知码 (`HIWORD(wParam)`)。
pub const LBN_CHKCHANGE: u32 = 0x8001;

static ELEMENTS: [LibDataTypeElement; 1] = [edk::edk_struct_field!(
    "句柄",
    "handle",
    SDT_PTR,
    "内部对话框模板对象句柄",
    ElementState::HIDDEN,
    0
)];

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(54);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("对话框模板"),
    eg_name: edk::cstr!("DialogTemplate"),
    explain: edk::cstr!(
        "Win32 原生内存对话框模板（包装 DLGTEMPLATE 与 DialogBoxIndirectParamW / CreateDialogIndirectParamW），支持按 DLU 坐标动态构建或直接载入二进制模板字节集，内置自绘勾选列表框与 UTF-8 控件文本读写，兼容 Tab/Enter/Esc 与助记键。"
    ),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 0,
    event_count: 0,
    event_begin: ptr::null(),
    property_count: 0,
    property_begin: ptr::null(),
    get_interface: None,
    element_count: 1,
    element_begin: ELEMENTS.as_ptr(),
};
