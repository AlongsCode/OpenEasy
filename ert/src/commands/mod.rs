//! 命令槽位和成员归属均从 commands.tsv 生成。

pub(crate) const OS_WL: edk::abi::CommandState = edk::abi::CommandState(
    edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw(),
);

include!(concat!(env!("OUT_DIR"), "/commands.rs"));

#[cfg(not(feature = "win32-provider"))]
#[path = "ert_sys_io/mod.rs"]
pub(crate) mod ert_sys_io_impl;
#[cfg(not(feature = "win32-provider"))]
#[path = "ert_text/mod.rs"]
pub(crate) mod ert_text_impl;
#[cfg(not(feature = "win32-provider"))]
#[path = "ert_types/mod.rs"]
pub(crate) mod ert_types_impl;
#[cfg(not(feature = "win32-provider"))]
#[path = "ert_edb/mod.rs"]
pub(crate) mod ert_edb_impl;
#[cfg(not(feature = "ert"))]
#[path = "win32_sys/mod.rs"]
pub(crate) mod win32_sys_impl;

#[cfg(not(feature = "win32-provider"))]
pub use ert_epk as fn_load_epk_file;

// 供 thirdrt/win32/src/provider.rs 静态绑定打印与图片服务。
#[cfg(not(feature = "ert"))]
pub mod fn_load_pic {
    pub use super::win32_sys::FN_LOAD_PIC as CMD;
}
#[cfg(not(feature = "ert"))]
pub mod fn_unload_pic {
    pub use super::win32_sys::FN_UNLOAD_PIC as CMD;
}
#[cfg(not(feature = "ert"))]
pub mod class_printer_fn_prt_draw_pic {
    pub use super::win32_printer::CLASS_PRINTER_FN_PRT_DRAW_PIC as CMD;
}
#[cfg(not(feature = "ert"))]
pub mod class_printer_fn_print_start {
    pub use super::win32_printer::CLASS_PRINTER_FN_PRINT_START as CMD;
}
#[cfg(not(feature = "ert"))]
pub mod class_printer_fn_print_end {
    pub use super::win32_printer::CLASS_PRINTER_FN_PRINT_END as CMD;
}
#[cfg(not(feature = "ert"))]
pub mod class_printer_fn_new_page {
    pub use super::win32_printer::CLASS_PRINTER_FN_NEW_PAGE as CMD;
}

/// 旧版 ABI 约定：无成员命令的类型其索引指针必须为空。
pub(crate) const fn member_ptr(slots: &'static [i32]) -> *const i32 {
    if slots.is_empty() { std::ptr::null() } else { slots.as_ptr() }
}

#[cfg(all(test, not(any(feature = "ert", feature = "win32-provider"))))]
mod tests {
    use super::*;
    use std::ffi::CStr;

    #[test]
    fn manifest_matches_all_command_slots_and_type_members() {
        let _guard = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
        let info = unsafe { &*crate::edk_lib_info() };
        let mut expected = vec![Vec::new(); info.data_type_count as usize];
        let rows = include_str!("../../commands.tsv").lines().skip(1);
        assert_eq!(info.cmd_count as usize, COMMANDS.len());
        assert_eq!(rows.clone().count(), COMMANDS.len());
        for (slot, (row, command)) in rows.zip(COMMANDS.iter()).enumerate() {
            let fields: Vec<_> = row.split('\t').collect();
            assert_eq!(fields[0].parse::<usize>().unwrap(), slot);
            assert_eq!(unsafe { CStr::from_ptr(command.info.name) }.to_bytes(), fields[1].as_bytes());
            assert_eq!(unsafe { CStr::from_ptr(command.symbol) }.to_bytes(), fields[3].as_bytes());
            let owners: Vec<usize> = fields[5].split(',').filter(|s| *s != "-")
                .map(|s| s.parse().unwrap()).collect();
            let receiver = match owners.as_slice() { [id] => Some(*id as i32), _ => None };
            assert_eq!(command.owner_type, receiver, "receiver at slot {slot}");
            for id in owners {
                expected[id].push(slot as i32);
            }
        }
        let types = unsafe { std::slice::from_raw_parts(info.data_type, expected.len()) };
        for (id, (ty, members)) in types.iter().zip(expected).enumerate() {
            assert_eq!(ty.cmd_count as usize, members.len(), "type {id}");
            if members.is_empty() {
                assert!(ty.cmds_index.is_null(), "type {id}");
            } else {
                let slots = unsafe { std::slice::from_raw_parts(ty.cmds_index, members.len()) };
                assert_eq!(slots, members, "type {id}");
            }
        }
    }
}
