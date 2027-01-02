use crate::{commands, runtime, types};

#[no_mangle]
pub extern "C" fn win32_static_lib_info() -> *const edk::abi::LibInfo {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(edk_lib_info))
        .unwrap_or(core::ptr::null())
}

edk::edk_scaffold_library! {
    notify_name: "win32_ProcessNotifyLib",
    guid: "207b557719734aceb6554da832b44d7e",
    name: "Win32 基础支持库",
    version: (1, 0, 0),
    rq_sys_ver: (6, 0),
    rq_krnl_ver: (1, 0),
    explain: "Win32 窗体、控件、菜单、绘图、打印、注册表及 Windows 专属系统服务",
    state: edk::abi::LibState(edk::abi::LibState::OS_WIN.raw()),
    author: "OpenEasy contributors",
    zip_code: "",
    address: "",
    photo: "",
    fax: "",
    email: "",
    home_page: "",
    other: "",
    depend_libs: ["user32.lib", "gdi32.lib", "comctl32.lib", "shell32.lib", "ws2_32.lib", "userenv.lib", "bcrypt.lib", "ntdll.lib", "synchronization.lib", "advapi32.lib", "ole32.lib", "oleaut32.lib", "uuid.lib"],
    categories: (23, "0001流程控制\00014算术运算\00005逻辑比较\00015位运算\00002变量操作\00000数组操作\00000环境存取\00000拼音处理\00000文本操作\00000字节集操作\00000数值转换\00000时间操作\00000磁盘操作\00000文件读写\00000系统处理\00000媒体播放\00000程序调试\00000其他\00021数据库\00000网络通信\00000易向导\00000控制台操作\00000易包\0"),
    commands: commands::COMMANDS,
    init_commands: localize_commands,
    constants: [],
    data_types: types::TYPES,
    init_types: types::init_text_defaults,
    on_notify: runtime::core_app::provider::on_notify,
}

// The old core used absolute IDs in signatures. FNE-local type references
// carry only the low word so the host can bind any Win32 library index.
fn local_type(id: u32) -> u32 {
    match id {
        0x0001_0001..=0x0001_0021 | 0x0001_0023..=0x0001_0033 | 0x0001_0037 => id & 0xffff,
        _ => id,
    }
}

fn localize_commands(commands: &mut [edk::abi::CmdInfo]) {
    use core::mem::MaybeUninit;
    use edk::abi::ArgInfo;

    const ARG_COUNT: usize = {
        let mut count = 0;
        let mut i = 0;
        while i < crate::commands::COMMANDS.len() {
            count += crate::commands::COMMANDS[i].info.arg_count as usize;
            i += 1;
        }
        count
    };
    static ARGS: edk::SyncTable<[MaybeUninit<ArgInfo>; ARG_COUNT]> =
        edk::SyncTable::new([MaybeUninit::uninit(); ARG_COUNT]);

    // GetNewInf invokes this hook once, before publishing the static tables.
    let args = unsafe { &mut *ARGS.get() };
    let mut pos = 0;
    for cmd in commands {
        cmd.ret_val_type = local_type(cmd.ret_val_type);
        if cmd.arg_count == 0 { continue; }
        let original = unsafe { core::slice::from_raw_parts(cmd.begin_arg_info, cmd.arg_count as usize) };
        if original.iter().all(|a| local_type(a.data_type) == a.data_type) { continue; }
        let row = &mut args[pos..pos + original.len()];
        for (dst, src) in row.iter_mut().zip(original) {
            dst.write(ArgInfo { data_type: local_type(src.data_type), ..*src });
        }
        cmd.begin_arg_info = row.as_ptr().cast();
        pos += original.len();
    }
}

#[cfg(test)]
mod registry_ffi_tests {
    use super::*;

    #[test]
    fn static_lib_info_exports_valid_descriptor() {
        let ptr = win32_static_lib_info();
        assert!(!ptr.is_null());
        let info = unsafe { &*ptr };
        assert_eq!(info.data_type_count, 55);
        assert!(info.notify.is_some());
        assert!(!info.guid.is_null());
    }
}
