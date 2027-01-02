//! 数据类型 51「JSON」(Json, `0x0001_0034`) 类型元数据与参数转换辅助（成员命令槽位 `694..=737`, `739..=742`）。
//! 包含 1 个隐藏指针宽度成员（`edk::abi::JsonHandle*`），不依赖 MFC/Win32。

use core::ptr;

use edk::abi::*;

#[cfg_attr(feature = "ert", path = "json/convert.rs")]
mod convert;
#[cfg_attr(feature = "ert", path = "json/subscript.rs")]
mod subscript;
#[cfg(test)]
#[cfg_attr(feature = "ert", path = "json/tests.rs")]
mod tests;

pub(crate) use convert::*;
pub(crate) use subscript::*;

static ELEMENTS: [LibDataTypeElement; 1] = [edk::edk_struct_field!(
    "句柄",
    "handle",
    SDT_PTR,
    "内部 COW JSON 句柄",
    ElementState::HIDDEN,
    0
)];

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(51);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("JSON"),
    eg_name: edk::cstr!("Json"),
    explain: edk::cstr!("标准跨平台 JSON / 有序键值对与动态数组容器（核心库固定类型 0x00010034，支持 COW 写时复制、路径存取与跨支持库 C-ABI 强类型互通）"),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::OS_WIN.raw() | DataTypeState::OS_LINUX.raw()),
    unit_bmp_id: 0,
    event_count: 0,
    event_begin: ptr::null(),
    property_count: 0,
    property_begin: ptr::null(),
    get_interface: None,
    element_count: 1,
    element_begin: ELEMENTS.as_ptr(),
};

const JSON_LOCAL_DT: DataType = local_type(crate::types::OWNER_JSON as u16);
pub(crate) const JSON_CMD_OS: CommandState =
    CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw());
pub(crate) const ANY_OPT_STATE: ArgState =
    ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::DEFAULT_VALUE_EMPTY.raw());
