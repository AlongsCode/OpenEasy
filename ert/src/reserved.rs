use edk::abi::{self, DataTypeState, LibDataTypeInfo};
use core::ptr;

pub(crate) const RESERVED_COMMAND: edk::CmdEntry = edk::CmdEntry {
    info: abi::CmdInfo {
        name: edk::cstr!(""),
        eg_name: edk::cstr!(""),
        explain: edk::cstr!(""),
        category: -1,
        state: abi::CommandState(abi::CommandState::HIDDEN.raw() | abi::CommandState::ERROR.raw()),
        ret_val_type: abi::SDT_NULL,
        reserved: 0,
        user_level: abi::CommandLevel::SIMPLE,
        bitmap_index: 0,
        bitmap_count: 0,
        arg_count: 0,
        begin_arg_info: core::ptr::null(),
    },
    func: edk::cmd_noop,
    symbol: edk::cstr!(""),
    owner_type: None,
};

pub(crate) const RESERVED_TYPE: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!(""),
    eg_name: edk::cstr!(""),
    explain: edk::cstr!(""),
    cmd_count: 0,
    cmds_index: ptr::null(),
    state: DataTypeState(DataTypeState::HIDDEN.raw() | DataTypeState::ERROR.raw()),
    unit_bmp_id: 0,
    event_count: 0,
    event_begin: ptr::null(),
    property_count: 0,
    property_begin: ptr::null(),
    get_interface: None,
    element_count: 0,
    element_begin: ptr::null(),
};
