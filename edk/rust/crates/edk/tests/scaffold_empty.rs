//! Tests `edk_scaffold_library!` with plain (non-SyncTable) `TYPES`, empty `commands: []`,
//! empty `constants: []`, and `edk_unit_stubs!` 2-argument default form.

#![allow(unexpected_cfgs)]

use core::ptr;

use edk::abi::{
    notify_result, DataTypeState, InterfaceId, Lang, LibDataTypeInfo, LibState, NotifyLib,
};
use edk::{edk_scaffold_library, edk_unit_stubs};

pub mod types {
    use super::*;

    edk_unit_stubs!(minimal_lib, MinimalUnit);

    pub static TYPES: [LibDataTypeInfo; 1] = [LibDataTypeInfo {
        name: edk::cstr!("最小组件"),
        eg_name: edk::cstr!("MinimalUnit"),
        explain: ptr::null(),
        cmd_count: 0,
        cmds_index: ptr::null(),
        state: DataTypeState(DataTypeState::OS_WIN.raw() | DataTypeState::WINDOW_UNIT.raw()),
        unit_bmp_id: 0,
        event_count: 0,
        event_begin: ptr::null(),
        property_count: 0,
        property_begin: ptr::null(),
        get_interface: Some(get_interface),
        element_count: 0,
        element_begin: ptr::null(),
    }];
}

edk_scaffold_library! {
    notify_name: "minimal_lib_ProcessNotifyLib",
    guid: "{00000000-0000-0000-0000-000000000001}",
    name: "最小支持库",
    version: (1, 0, 0),
    language: Lang::UTF8,
    state: LibState::OS_WIN,
    categories: ["默认分类"],
    commands: [],
    constants: [],
    data_types: types::TYPES,
}

#[test]
fn plain_types_and_empty_tables() {
    #[cfg(not(feature = "static-lib"))]
    let info = unsafe { &*GetNewInf() };
    #[cfg(feature = "static-lib")]
    let info = unsafe { &*edk_lib_info() };
    assert_eq!((info.rq_sys_major_ver, info.rq_sys_minor_ver), (6, 0));
    assert_eq!((info.rq_sys_krnl_lib_major_ver, info.rq_sys_krnl_lib_minor_ver), (1, 0));
    assert_eq!(info.cmd_count, 0);
    assert!(info.begin_cmd_info.is_null());
    assert!(info.cmds_func.is_null());
    assert_eq!(info.lib_const_count, 0);
    assert!(info.lib_const.is_null());
    assert_eq!(info.data_type_count, 1);
    assert!(!info.data_type.is_null());
    assert_eq!(info.category_count, 1);
    assert!(info.depend_files.is_null());

    let notify = info.notify.unwrap();
    assert_eq!(
        unsafe { notify(NotifyLib::GET_CMD_FUNC_NAMES, 0, 0) },
        notify_result::ERR
    );
    assert_eq!(unsafe { notify(NotifyLib::GET_DEPENDENT_LIBS, 0, 0) }, 0);

    let dt = unsafe { &*info.data_type };
    let get_itf = dt.get_interface.unwrap();
    assert!(unsafe { get_itf(InterfaceId::CREATE_UNIT) }.is_some());
}
