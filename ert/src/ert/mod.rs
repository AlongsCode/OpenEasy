use crate::runtime;
use edk::abi::{self, NotifyLib, NotifyParam, NotifyRet};

pub(crate) fn on_notify(msg: NotifyLib, p1: NotifyParam, p2: NotifyParam) -> NotifyRet {
    match msg {
        NotifyLib::NAS_GET_JSON_VTABLE => abi::notify_ptr(runtime::json::vtable()),
        NotifyLib::NAS_GET_ASYNC_VTABLE => abi::notify_ptr(runtime::async_rt::vtable()),
        NotifyLib::FREE_LIB_DATA => {
            runtime::timer_rt::shutdown_all();
            runtime::core_app::window_service::stop();
            runtime::file_io::close_all();
            runtime::edb::close_all();
            crate::commands::fn_load_epk_file::unload_all();
            abi::notify_result::OK
        }
        _ => runtime::core_app::window_service::notify_lib(msg, p1, p2),
    }
}

#[cfg(test)]
mod tests {
    use core::ffi::CStr;
    use edk::abi::CommandState;

    #[test]
    fn ert_exports_only_cross_platform_commands_and_no_win32_system_libs() {
        let info = unsafe { &*crate::edk_lib_info() };
        let cmds = unsafe {
            core::slice::from_raw_parts(info.begin_cmd_info, info.cmd_count as usize)
        };

        // 16 Windows-only slots moved to thirdrt/win32 must stay reserved in ERT.
        let moved_to_win32 = [
            138usize, // 改变驱动器
            186, 187, 188, 189, 190, // 旧版注册表项
            207, // 旧版废弃取子程序地址
            422, 423, 424, 425, 426, 427, // 注册项
            556, 557, 558, // 易向导旧废弃命令
        ];
        for &slot in &moved_to_win32 {
            let cmd = &cmds[slot];
            let name = unsafe { CStr::from_ptr(cmd.name) }.to_str().unwrap_or("");
            assert!(name.is_empty(), "ERT slot {slot} ({name}) must be reserved for Win32");
            assert!(
                (cmd.state.raw() & CommandState::HIDDEN.raw()) != 0
                    && (cmd.state.raw() & CommandState::ERROR.raw()) != 0,
                "ERT slot {slot} must have HIDDEN | ERROR"
            );
        }

        // Every named command in ERT (including compiler intrinsics 688..=692) must support Linux.
        let mut named = 0usize;
        for (slot, cmd) in cmds.iter().enumerate() {
            let name = unsafe { CStr::from_ptr(cmd.name) }.to_str().unwrap_or("");
            if name.is_empty() {
                continue;
            }
            named += 1;
            assert!(
                (cmd.state.raw() & CommandState::OS_LINUX.raw()) != 0,
                "ERT command slot {slot} ({name}) is missing OS_LINUX"
            );
        }
        assert_eq!(named, 427, "ERT named command count");

        // ERT must not declare Windows UI/shell import libraries.
        // (advapi32.lib is retained strictly for Rust std RtlGenRandom & mimalloc-sys.)
        if !info.depend_files.is_null() {
            let mut p = info.depend_files as *const u8;
            loop {
                if unsafe { *p } == 0 {
                    break;
                }
                let s = unsafe { CStr::from_ptr(p.cast()) }.to_str().unwrap_or("");
                let low = s.to_ascii_lowercase();
                for forbidden in ["user32.lib", "gdi32.lib", "shell32.lib", "comctl32.lib"] {
                    assert_ne!(low, forbidden, "ERT must not depend on {forbidden}");
                }
                p = unsafe { p.add(s.len() + 1) };
            }
        }
    }

    #[test]
    fn ert_android_platform_flags_exclude_desktop_stubs_and_keep_cross_platform_commands() {
        let info = unsafe { &*crate::edk_lib_info() };
        let cmds = unsafe {
            core::slice::from_raw_parts(info.begin_cmd_info, info.cmd_count as usize)
        };
        let win_linux = CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw();
        let android = CommandState::OS_ANDROID.raw();

        let desktop_only = [
            (133usize, "置现行时间"),
            (134, "取磁盘总空间"),
            (135, "取磁盘剩余空间"),
            (136, "取磁盘卷标"),
            (137, "置磁盘卷标"),
            (148, "寻找文件"),
            (152, "置文件属性"),
            (176, "运行"),
            (198, "暂停"),
            (433, "取硬盘特征字"),
            (434, "取主机名"),
            (435, "通信测试"),
            (445, "转换为主机名"),
            (446, "转换为IP地址"),
            (625, "DLL命令调用转向"),
            (656, "置入代码"),
            (672, "宏"),
            (675, "取最后错误"),
            (678, "运行控制台程序"),
        ];
        assert_eq!(
            desktop_only.len(),
            crate::ANDROID_EXCLUDED_SLOTS.len(),
            "test must cover every slot in ANDROID_EXCLUDED_SLOTS"
        );
        for &(slot, expected_name) in &desktop_only {
            let cmd = &cmds[slot];
            let name = unsafe { CStr::from_ptr(cmd.name) }.to_str().unwrap_or("");
            assert_eq!(name, expected_name, "slot {slot} name mismatch");
            assert_eq!(
                cmd.state.raw() & win_linux,
                win_linux,
                "desktop-only slot {slot} ({name}) must keep OS_WIN | OS_LINUX"
            );
            assert_eq!(
                cmd.state.raw() & android,
                0,
                "desktop-only stub slot {slot} ({name}) must NOT carry OS_ANDROID"
            );
        }

        // Cross-platform math, text, file, system, JSON, async, and timer commands keep OS_ANDROID.
        let android_supported = [
            (15usize, "相乘"),
            (19, "相加"),
            (23, "取绝对值"),
            (67, "读环境变量"),
            (76, "取文本长度"),
            (82, "寻找文本"),
            (100, "分割文本"),
            (132, "取现行时间"),
            (151, "取文件属性"),
            (153, "取临时文件名"),
            (154, "读入文件"),
            (155, "写到文件"),
            (156, "打开文件"),
            (194, "取启动时间"),
            (415, "延时"),
            (565, "取操作系统类别"),
            (577, "标准输出"),
            (658, "载入易包文件"),
            (688, "取数据类型标准尺寸"),
            (689, "取地址"),
            (690, "取数据地址"),
            (691, "取子程序地址"),
            (692, "调用子程序"),
            (697, "解析"),
            (747, "异步延时"),
            (763, "启动"),
            (802, "申请内存"),
            (803, "释放内存"),
            (804, "调试输出"),
            (805, "验证"),
            (806, "延迟"),
            (807, "读自内存"),
            (808, "文本拷贝到指针"),
            (809, "取变量地址"),
            (810, "取变量数据地址"),
        ];
        for &(slot, expected_name) in &android_supported {
            let cmd = &cmds[slot];
            let name = unsafe { CStr::from_ptr(cmd.name) }.to_str().unwrap_or("");
            assert_eq!(name, expected_name, "slot {slot} name mismatch");
            assert_ne!(
                cmd.state.raw() & android,
                0,
                "cross-platform slot {slot} ({name}) must carry OS_ANDROID"
            );
        }
    }

    #[test]
    fn ert_com_object_and_variant_type_id_recognition_and_iid_lookup() {
        use core::ptr;
        use edk::abi::{
            DataTypeState, Lang, LibDataTypeInfo, LibInfo, LibState, NotifyLib, NotifyParam,
            NotifyRet, NotifySys, SDT_INT,
        };

        let _lock = crate::TEST_HOST_LOCK
            .lock()
            .unwrap_or_else(|e| e.into_inner());

        unsafe extern "system" fn third_party_notify(
            msg: NotifyLib,
            p1: NotifyParam,
            p2: NotifyParam,
        ) -> NotifyRet {
            if msg == NotifyLib::GET_COM_INTERFACE_IID && p1 == 47 && p2 != 0 {
                let sentinel = [0xAAu8; 16];
                ptr::copy_nonoverlapping(sentinel.as_ptr(), p2 as *mut u8, 16);
                return 1;
            }
            0
        }

        let dummy_type = LibDataTypeInfo {
            name: edk::cstr!("ThirdPartyObj"),
            eg_name: edk::cstr!("ThirdPartyObj"),
            explain: ptr::null(),
            cmd_count: 0,
            cmds_index: ptr::null(),
            state: DataTypeState::OS_WIN,
            unit_bmp_id: 0,
            event_count: 0,
            event_begin: ptr::null(),
            property_count: 0,
            property_begin: ptr::null(),
            get_interface: None,
            element_count: 0,
            element_begin: ptr::null(),
        };
        let third_types = [dummy_type; 50];

        let make_lib = |guid: *const core::ffi::c_char,
                        types_ptr: *const LibDataTypeInfo,
                        types_len: i32,
                        notify: Option<edk::abi::PfnNotifyLib>| LibInfo {
            lib_format_ver: edk::abi::LIB_FORMAT_VER,
            guid,
            major_version: 1,
            minor_version: 0,
            build_number: 0,
            rq_sys_major_ver: 6,
            rq_sys_minor_ver: 0,
            rq_sys_krnl_lib_major_ver: 1,
            rq_sys_krnl_lib_minor_ver: 0,
            name: edk::cstr!("MockLib"),
            language: Lang::UTF8,
            explain: ptr::null(),
            state: LibState::OS_WIN,
            author: ptr::null(),
            zip_code: ptr::null(),
            address: ptr::null(),
            photo: ptr::null(),
            fax: ptr::null(),
            email: ptr::null(),
            home_page: ptr::null(),
            other: ptr::null(),
            data_type_count: types_len,
            data_type: types_ptr,
            category_count: 0,
            category: ptr::null(),
            cmd_count: 0,
            begin_cmd_info: ptr::null(),
            cmds_func: ptr::null(),
            run_addin_fn: None,
            addin_fn_info: ptr::null(),
            notify,
            super_template: None,
            super_template_info: ptr::null(),
            lib_const_count: 0,
            lib_const: ptr::null(),
            depend_files: ptr::null(),
        };

        let third_lib = make_lib(
            edk::cstr!("11111111111111111111111111111111"),
            third_types.as_ptr(),
            third_types.len() as i32,
            Some(third_party_notify),
        );
        let win32_lib = make_lib(
            edk::cstr!("207b557719734aceb6554da832b44d7e"),
            ptr::null(),
            0,
            None,
        );

        let libs = [
            crate::edk_lib_info() as usize,
            (&third_lib as *const LibInfo) as usize,
            (&win32_lib as *const LibInfo) as usize,
        ];

        crate::runtime::core_app::with_test_libraries(&libs, || {
            assert_eq!(crate::runtime::core_app::win32_provider_slot(), Some(2));
            // Core slot-0 and Win32 provider slot-2 match for ComObject (0x30) and Variant (0x31).
            assert!(crate::runtime::core_app::is_core_or_win32_type(0x0001_0030, 0x0030));
            assert!(crate::runtime::core_app::is_core_or_win32_type(0x0003_0030, 0x0030));
            assert!(crate::runtime::core_app::is_core_or_win32_type(0x0001_0031, 0x0031));
            assert!(crate::runtime::core_app::is_core_or_win32_type(0x0003_0031, 0x0031));
            // Wrong ordinal, third-party slot-1, zero slot, and non-library types are rejected.
            assert!(!crate::runtime::core_app::is_core_or_win32_type(0x0003_0031, 0x0030));
            assert!(!crate::runtime::core_app::is_core_or_win32_type(0x0002_0030, 0x0030));
            assert!(!crate::runtime::core_app::is_core_or_win32_type(0x0002_0031, 0x0031));
            assert!(!crate::runtime::core_app::is_core_or_win32_type(0x0000_0030, 0x0030));
            assert!(!crate::runtime::core_app::is_core_or_win32_type(SDT_INT, 0x0030));

            const IID_IUNKNOWN: [u8; 16] = [
                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46,
            ];

            // NRS_GET_COM_INTERFACE_IID returns IID_IUnknown for both 0x10030 and Win32 0x30030.
            let mut iid = [0u8; 16];
            let r_core = unsafe {
                crate::runtime::core_app::process_notify_sys(
                    NotifySys::NRS_GET_COM_INTERFACE_IID,
                    0x0001_0030,
                    iid.as_mut_ptr() as usize,
                )
            };
            assert_eq!(r_core, 1);
            assert_eq!(iid, IID_IUNKNOWN);

            iid = [0u8; 16];
            let r_win32 = unsafe {
                crate::runtime::core_app::process_notify_sys(
                    NotifySys::NRS_GET_COM_INTERFACE_IID,
                    0x0003_0030,
                    iid.as_mut_ptr() as usize,
                )
            };
            assert_eq!(r_win32, 1);
            assert_eq!(iid, IID_IUNKNOWN);

            // Third-party slot-1 type 0x20030 delegates to the third-party library, not IID_IUnknown.
            iid = [0u8; 16];
            let r_third = unsafe {
                crate::runtime::core_app::process_notify_sys(
                    NotifySys::NRS_GET_COM_INTERFACE_IID,
                    0x0002_0030,
                    iid.as_mut_ptr() as usize,
                )
            };
            assert_eq!(r_third, 1);
            assert_eq!(iid, [0xAAu8; 16]);
        });
    }
}
