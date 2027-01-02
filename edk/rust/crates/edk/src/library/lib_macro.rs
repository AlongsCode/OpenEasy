//! Inline support library registration macro (`edk_library!`).

/// Declares a complete Easy Language support library with inline tables, generating:
/// - `#[no_mangle] pub extern "system" fn GetNewInf() -> *mut LibInfo` (in dynamic `.fne` mode,
///   i.e. when `not(feature = "static-lib")`)
/// - `<stem>_ProcessNotifyLib` handling `SysNotifyFunction`, `FreeLibData`,
///   `GetCmdFuncNames` (dynamic `.fne` builds only; returns `notify_result::ERR` under
///   `feature = "static-lib"` so unused command symbol strings can be dead-stripped),
///   `GetNotifyLibFuncName`, `GetDependentLibs`, plus optional `on_notify` hook
///   (exported as `#[export_name = "<stem>_ProcessNotifyLib"]` under `feature = "static-lib"`)
/// - Static descriptor tables for commands, categories, constants, and custom data types.
#[macro_export]
macro_rules! edk_library {
    (
        stem: $stem:ident,
        name: $name:expr,
        guid: $guid:expr,
        version: ($major:expr, $minor:expr, $build:expr),
        language: $lang:expr,
        explain: $explain:expr,
        author: $author:expr,
        $(email: $email:expr,)?
        $(homepage: $homepage:expr,)?
        $(other: $other:expr,)?
        $(os: $os:expr,)?
        $(flags: $flags:expr,)?
        $(depend_libs: $depend_libs:expr,)?
        categories: [$($cat:expr),* $(,)?],
        commands: [$($cmd:expr),* $(,)?],
        constants: [$($cst:expr),* $(,)?],
        data_types: [$($dt:expr),* $(,)?]
        $(, platform_table: $platform_table:path)?
        $(, on_notify: $on_notify:path)?
        $(,)?
    ) => {
        const __EDK_CMD_COUNT: usize = $crate::__edk_count!($($cmd),*);
        const __EDK_CONST_COUNT: usize = $crate::__edk_count!($($cst),*);
        const __EDK_TYPE_COUNT: usize = $crate::__edk_count!($($dt),*);
        const __EDK_CAT_COUNT: usize = $crate::__edk_count!($($cat),*);

        static __EDK_CMD_INFOS: [$crate::abi::CmdInfo; __EDK_CMD_COUNT] = [
            $($cmd.info),*
        ];
        static __EDK_CMD_FUNCS: [$crate::abi::PfnExecuteCmd; __EDK_CMD_COUNT] = [
            $($cmd.func),*
        ];
        #[allow(unexpected_cfgs)]
        #[cfg(not(feature = "static-lib"))]
        static __EDK_CMD_SYMS: $crate::library::SyncPtrs<__EDK_CMD_COUNT> =
            $crate::library::SyncPtrs([$($cmd.symbol),*]);
        static __EDK_CONSTS: [$crate::abi::LibConstInfo; __EDK_CONST_COUNT] = [
            $($cst),*
        ];
        static __EDK_TYPES: [$crate::abi::LibDataTypeInfo; __EDK_TYPE_COUNT] = [
            $($dt),*
        ];

        const __EDK_NOTIFY_NAME: &[u8] =
            ::core::concat!(::core::stringify!($stem), "_ProcessNotifyLib\0").as_bytes();

        #[allow(unused_variables, unused_mut)]
        fn __edk_call_user_notify(
            msg: $crate::abi::NotifyLib,
            p1: $crate::abi::NotifyParam,
            p2: $crate::abi::NotifyParam,
        ) -> $crate::abi::NotifyRet {
            $(
                return $on_notify(msg, p1, p2);
            )?
            #[allow(unreachable_code)]
            $crate::abi::notify_result::OK
        }

        #[allow(non_snake_case, unexpected_cfgs)]
        #[cfg_attr(
            feature = "static-lib",
            export_name = ::core::concat!(::core::stringify!($stem), "_ProcessNotifyLib")
        )]
        pub unsafe extern "system" fn __edk_process_notify_lib(
            msg: $crate::abi::NotifyLib,
            p1: $crate::abi::NotifyParam,
            p2: $crate::abi::NotifyParam,
        ) -> $crate::abi::NotifyRet {
            let res = ::std::panic::catch_unwind(::std::panic::AssertUnwindSafe(|| {
                match msg {
                    $crate::abi::NotifyLib::SYS_NOTIFY_FUNCTION => {
                        $crate::host::set_notify_sys_raw(p1);
                        let _ = __edk_call_user_notify(msg, p1, p2);
                        $crate::abi::notify_result::OK
                    }
                    $crate::abi::NotifyLib::FREE_LIB_DATA => {
                        let r = __edk_call_user_notify(msg, p1, p2);
                        $crate::ui::clear_all();
                        r
                    }
                    #[cfg(not(feature = "static-lib"))]
                    $crate::abi::NotifyLib::GET_CMD_FUNC_NAMES => {
                        if __EDK_CMD_COUNT == 0 {
                            0
                        } else {
                            __EDK_CMD_SYMS.0.as_ptr() as $crate::abi::NotifyRet
                        }
                    }
                    #[cfg(feature = "static-lib")]
                    $crate::abi::NotifyLib::GET_CMD_FUNC_NAMES => {
                        $crate::abi::notify_result::ERR
                    }
                    $crate::abi::NotifyLib::GET_NOTIFY_LIB_FUNC_NAME => {
                        __EDK_NOTIFY_NAME.as_ptr() as $crate::abi::NotifyRet
                    }
                    $crate::abi::NotifyLib::GET_DEPENDENT_LIBS => {
                        let _dep: *const ::core::ffi::c_char = ::core::ptr::null();
                        $(
                            let _dep: *const ::core::ffi::c_char = $depend_libs;
                        )?
                        _dep as $crate::abi::NotifyRet
                    }
                    $crate::abi::NotifyLib::NAS_GET_PLATFORM_TABLE => {
                        $(
                            return $crate::library::platform_table_ret(&$platform_table);
                        )?
                        #[allow(unreachable_code)]
                        __edk_call_user_notify(msg, p1, p2)
                    }
                    _ => __edk_call_user_notify(msg, p1, p2),
                }
            }));
            match res {
                ::core::result::Result::Ok(v) => v,
                ::core::result::Result::Err(payload) => {
                    $crate::host::report_panic(payload);
                    $crate::abi::notify_result::ERR
                }
            }
        }

        const __EDK_LIB_OS: $crate::abi::OsFlag = {
            #[allow(unused_mut)]
            let mut v = $crate::abi::OsFlag::WINDOWS;
            $(v = $os;)?
            v
        };
        const __EDK_LIB_FLAGS: $crate::abi::LibState = {
            #[allow(unused_mut)]
            let mut v = $crate::abi::LibState::NONE;
            $(v = $flags;)?
            v
        };
        const __EDK_EMAIL: *const ::core::ffi::c_char = {
            #[allow(unused_mut)]
            let mut v = $crate::cstr!("");
            $(v = $crate::cstr!($email);)?
            v
        };
        const __EDK_HOMEPAGE: *const ::core::ffi::c_char = {
            #[allow(unused_mut)]
            let mut v = $crate::cstr!("");
            $(v = $crate::cstr!($homepage);)?
            v
        };
        const __EDK_OTHER: *const ::core::ffi::c_char = {
            #[allow(unused_mut)]
            let mut v = $crate::cstr!("");
            $(v = $crate::cstr!($other);)?
            v
        };

        static __EDK_LIB_INFO: $crate::abi::LibInfo = $crate::abi::LibInfo {
            lib_format_ver: $crate::abi::LIB_FORMAT_VER,
            guid: $crate::cstr!($guid),
            major_version: $major,
            minor_version: $minor,
            build_number: $build,
            rq_sys_major_ver: $crate::abi::OPENEASY_SYSTEM_MAJOR_VER,
            rq_sys_minor_ver: $crate::abi::OPENEASY_SYSTEM_MINOR_VER,
            rq_sys_krnl_lib_major_ver: $crate::abi::ERT_MAJOR_VER,
            rq_sys_krnl_lib_minor_ver: $crate::abi::ERT_MINOR_VER,
            name: $crate::cstr!($name),
            language: $lang,
            explain: $crate::cstr!($explain),
            state: $crate::abi::LibState(
                $crate::abi::lib_os(__EDK_LIB_OS).raw() | __EDK_LIB_FLAGS.raw(),
            ),
            author: $crate::cstr!($author),
            zip_code: $crate::cstr!(""),
            address: $crate::cstr!(""),
            photo: $crate::cstr!(""),
            fax: $crate::cstr!(""),
            email: __EDK_EMAIL,
            home_page: __EDK_HOMEPAGE,
            other: __EDK_OTHER,
            data_type_count: __EDK_TYPE_COUNT as i32,
            data_type: if __EDK_TYPE_COUNT == 0 {
                ::core::ptr::null()
            } else {
                __EDK_TYPES.as_ptr()
            },
            category_count: __EDK_CAT_COUNT as i32,
            category: if __EDK_CAT_COUNT == 0 {
                ::core::ptr::null()
            } else {
                $crate::__edk_categories_szz!($($cat),*)
            },
            cmd_count: __EDK_CMD_COUNT as i32,
            begin_cmd_info: if __EDK_CMD_COUNT == 0 {
                ::core::ptr::null()
            } else {
                __EDK_CMD_INFOS.as_ptr()
            },
            cmds_func: if __EDK_CMD_COUNT == 0 {
                ::core::ptr::null()
            } else {
                __EDK_CMD_FUNCS.as_ptr()
            },
            run_addin_fn: ::core::option::Option::None,
            addin_fn_info: ::core::ptr::null(),
            notify: ::core::option::Option::Some(__edk_process_notify_lib),
            super_template: ::core::option::Option::None,
            super_template_info: ::core::ptr::null(),
            lib_const_count: __EDK_CONST_COUNT as i32,
            lib_const: if __EDK_CONST_COUNT == 0 {
                ::core::ptr::null()
            } else {
                __EDK_CONSTS.as_ptr()
            },
            depend_files: ::core::ptr::null(),
        };

        /// Returns a pointer to the static `LibInfo` descriptor (for Rust unit tests & hosts).
        #[inline]
        pub fn edk_lib_info() -> *const $crate::abi::LibInfo {
            &__EDK_LIB_INFO as *const $crate::abi::LibInfo
        }

        #[allow(non_snake_case, unexpected_cfgs)]
        #[cfg(not(feature = "static-lib"))]
        #[no_mangle]
        pub extern "system" fn GetNewInf() -> *mut $crate::abi::LibInfo {
            &__EDK_LIB_INFO as *const $crate::abi::LibInfo as *mut $crate::abi::LibInfo
        }
    };
}
