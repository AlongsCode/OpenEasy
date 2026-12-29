//! 易语言支持库 Rust SDK（`edk-rs`），支持 x86/x64 下同源构建 `.fne` 与 `_static.lib`。

pub use edk_abi as abi;
pub use edk_macros::edk_cmd;

pub mod host;
pub mod gui;
pub mod library;
pub mod marshal;
pub mod props;
pub mod reflect;
#[cfg(any(feature = "tokio-rt", feature = "rustls-ring"))]
pub mod tokio_rt;
pub mod ui;

/// Convenient re-export of ergonomic marshaling types.
pub mod types {
    pub use crate::marshal::{
        ArgMeta, ArrayElem, ArrayRef, ByRef, ByRefValue, Bytes, EdkError, FromArg, IntPtr, IntoRet,
        RetMeta, UIntPtr, Variadic,
    };
    pub use edk_abi::{DateTime, UnitRef};
}

pub use edk_abi::{DateTime, UnitRef};
pub use library::{cmd_noop, CmdEntry, SyncTable};
pub use marshal::{
    ArgMeta, ArrayRef, ByRef, Bytes, EdkError, FromArg, IntPtr, IntoRet, RetMeta, UIntPtr, Variadic,
};
pub use ui::HOST_PUBLIC_PROPS;

#[cfg(test)]
mod tests {
    use super::*;
    use core::ffi::{c_char, c_void, CStr};
    use std::alloc::{alloc_zeroed, dealloc, Layout};
    use std::collections::HashMap;
    use std::sync::Mutex;

    static TEST_LOCK: Mutex<()> = Mutex::new(());
    static ALLOCS: Mutex<Option<HashMap<usize, Layout>>> = Mutex::new(None);
    static LAST_ERR: Mutex<Option<String>> = Mutex::new(None);

    unsafe extern "system" fn mock_notify_sys(
        msg: abi::NotifySys,
        p1: abi::NotifyParam,
        _p2: abi::NotifyParam,
    ) -> abi::NotifyRet {
        match msg {
            abi::NotifySys::NRS_MALLOC => {
                let sz = p1.max(1);
                let layout = Layout::from_size_align(sz, 8).unwrap();
                let ptr = alloc_zeroed(layout);
                let mut map = ALLOCS.lock().unwrap();
                map.get_or_insert_with(HashMap::new)
                    .insert(ptr as usize, layout);
                ptr as usize
            }
            abi::NotifySys::NRS_MFREE => {
                let mut map = ALLOCS.lock().unwrap();
                if let Some(layout) = map.get_or_insert_with(HashMap::new).remove(&p1) {
                    dealloc(p1 as *mut u8, layout);
                }
                0
            }
            abi::NotifySys::NRS_RUNTIME_ERR => {
                if p1 != 0 {
                    let s = CStr::from_ptr(p1 as *const c_char)
                        .to_string_lossy()
                        .into_owned();
                    *LAST_ERR.lock().unwrap() = Some(s);
                }
                0
            }
            _ => 0,
        }
    }

    #[test]
    fn props_roundtrip() {
        let mut w = props::PropWriter::new();
        w.write_u32(1);
        w.write_utf8_string("你好 Rust 🦀");
        w.write_u8(0xAB);
        w.write_i16(-1234);
        w.write_u16(54321);
        w.write_i32(-987_654);
        w.write_f64(3.25);
        w.write_blob(&[1, 2, 3, 4, 5]);

        let mut r = props::PropReader::new(w.as_slice());
        assert_eq!(r.read_u32(), Some(1));
        assert_eq!(r.read_utf8_string().as_deref(), Some("你好 Rust 🦀"));
        assert_eq!(r.read_u8(), Some(0xAB));
        assert_eq!(r.read_i16(), Some(-1234));
        assert_eq!(r.read_u16(), Some(54321));
        assert_eq!(r.read_i32(), Some(-987_654));
        assert_eq!(r.read_f64(), Some(3.25));
        assert_eq!(r.read_blob(), Some(&[1u8, 2, 3, 4, 5][..]));
        assert!(r.ok());
        assert_eq!(r.remaining(), 0);
    }

    #[test]
    fn wide_utf8_roundtrip() {
        let s = "Easy语言 Rust SDK 🦀🚀";
        let w = ui::to_wide_nul(s);
        assert_eq!(*w.last().unwrap(), 0);
        assert_eq!(ui::from_wide(&w), s);
        assert_eq!(unsafe { ui::from_wide_nul(w.as_ptr()) }, s);
    }

    #[test]
    fn marshal_host_alloc_and_error() {
        let _guard = TEST_LOCK.lock().unwrap();
        host::set_notify_sys(Some(mock_notify_sys));
        *LAST_ERR.lock().unwrap() = None;

        // Text clone
        let p = host::clone_text("Rust支持库🦀");
        assert!(!p.is_null());
        let s = unsafe { CStr::from_ptr(p).to_str().unwrap() };
        assert_eq!(s, "Rust支持库🦀");
        host::free(p as *mut c_void);

        // Bin clone
        let b = host::clone_bin(&[0xDE, 0xAD, 0xBE, 0xEF]);
        assert!(!b.is_null());
        assert_eq!(unsafe { marshal::bin_to_slice(b) }, &[0xDE, 0xAD, 0xBE, 0xEF]);
        host::free(b as *mut c_void);

        // Error reporting
        host::report_error("division by zero");
        assert_eq!(LAST_ERR.lock().unwrap().as_deref(), Some("division by zero"));
    }

    #[test]
    fn intptr_and_uintptr_marshal_tolerance() {
        use abi::{
            MDataInf, MDataValue, SDT_INT, SDT_INT64, SDT_INT_PTR, SDT_PTR, SDT_UINT32, SDT_UINT64,
        };
        use marshal::{FromArg, IntoRet};

        unsafe {
            // Legacy SDT_INT with dirty upper bytes on x64 must still read cleanly!
            let mut dirty_val = MDataValue::zeroed();
            dirty_val.uint64_val = 0xDEAD_BEEF_0000_0000u64;
            dirty_val.int_val = -42;
            let mut slot_i32 = MDataInf {
                value: dirty_val,
                dt_data_type: SDT_INT,
            };
            assert_eq!(IntPtr::from_arg(&mut slot_i32, 1, 0), IntPtr(-42));
            assert_eq!(
                UIntPtr::from_arg(&mut slot_i32, 1, 0),
                UIntPtr((-42i32 as u32) as usize)
            );

            // SDT_UINT32
            let mut v_u32 = MDataValue::zeroed();
            v_u32.uint64_val = 0xCAFE_BABE_0000_0000u64;
            v_u32.uint_val = 0x1234_5678u32;
            let mut slot_u32 = MDataInf {
                value: v_u32,
                dt_data_type: SDT_UINT32,
            };
            assert_eq!(
                IntPtr::from_arg(&mut slot_u32, 1, 0),
                IntPtr(0x1234_5678isize)
            );
            assert_eq!(
                UIntPtr::from_arg(&mut slot_u32, 1, 0),
                UIntPtr(0x1234_5678usize)
            );

            // SDT_INT64 & SDT_UINT64
            let mut v_i64 = MDataValue::zeroed();
            v_i64.int64_val = -123456;
            let mut slot_i64 = MDataInf {
                value: v_i64,
                dt_data_type: SDT_INT64,
            };
            assert_eq!(IntPtr::from_arg(&mut slot_i64, 1, 0), IntPtr(-123456isize));
            assert_eq!(
                UIntPtr::from_arg(&mut slot_i64, 1, 0),
                UIntPtr(-123456i64 as usize)
            );

            let mut v_u64 = MDataValue::zeroed();
            v_u64.uint64_val = 0x0012_3456u64;
            let mut slot_u64 = MDataInf {
                value: v_u64,
                dt_data_type: SDT_UINT64,
            };
            assert_eq!(
                IntPtr::from_arg(&mut slot_u64, 1, 0),
                IntPtr(0x0012_3456isize)
            );
            assert_eq!(
                UIntPtr::from_arg(&mut slot_u64, 1, 0),
                UIntPtr(0x0012_3456usize)
            );

            // SDT_INT_PTR & SDT_PTR + IntoRet
            let mut out = MDataInf::zeroed();
            IntPtr(0x00AB_CDEFisize).into_ret(&mut out);
            let out_dt = out.dt_data_type;
            let out_ip = out.value.intptr_val;
            assert_eq!(out_dt, SDT_INT_PTR);
            assert_eq!(out_ip, 0x00AB_CDEFisize);
            assert_eq!(IntPtr::from_arg(&mut out, 1, 0), IntPtr(0x00AB_CDEFisize));
            assert_eq!(UIntPtr::from_arg(&mut out, 1, 0), UIntPtr(0x00AB_CDEFusize));

            let mut out2 = MDataInf::zeroed();
            UIntPtr(0x00FE_DCBAusize).into_ret(&mut out2);
            let out2_dt = out2.dt_data_type;
            let out2_up = out2.value.uintptr_val;
            assert_eq!(out2_dt, SDT_PTR);
            assert_eq!(out2_up, 0x00FE_DCBAusize);
            assert_eq!(
                IntPtr::from_arg(&mut out2, 1, 0),
                IntPtr(0x00FE_DCBAisize)
            );
            assert_eq!(
                UIntPtr::from_arg(&mut out2, 1, 0),
                UIntPtr(0x00FE_DCBAusize)
            );
        }
    }

    #[test]
    fn unit_registry_fallback_lifecycle() {
        let reg = ui::UnitRegistry::new();
        let fake_hwnd = 0x0001_0020usize as abi::Handle;
        let fake_state = 0x0002_0040usize as *mut c_void;
        // Clear host notify so fallback WindowHandleBase is exercised
        let _guard = TEST_LOCK.lock().unwrap();
        host::set_notify_sys(None);

        let hunit = reg.register_with_hwnd(fake_hwnd, fake_state, 0x42);
        assert_ne!(hunit, 0);
        assert_eq!(reg.find_unit(hunit), fake_state);
        assert_eq!(reg.find_hwnd(hunit), fake_hwnd);
        assert_eq!(reg.len(), 1);

        assert_eq!(reg.unregister_by_hwnd(fake_hwnd), Some(fake_state));
        assert!(reg.is_empty());
    }

    #[cfg(windows)]
    #[test]
    fn adaptive_reflection_fast_and_fallback_paths() {
        use ui::win32::*;
        use core::ptr;

        unsafe extern "system" fn fast_parent_proc(
            hwnd: HWND,
            msg: UINT,
            wparam: WPARAM,
            lparam: LPARAM,
        ) -> LRESULT {
            if msg == WM_EDK_QUERY_REFLECT {
                return EDK_REFLECT_MAGIC;
            }
            DefWindowProcW(hwnd, msg, wparam, lparam)
        }

        unsafe {
            let hinst = current_module_from_addr(fast_parent_proc as *const c_void);
            let cls_w = ui::to_wide_nul("_EDK_RS_FastParentTest");
            let wc = WNDCLASSEXW {
                cb_size: core::mem::size_of::<WNDCLASSEXW>() as UINT,
                style: 0,
                lpfn_wnd_proc: Some(fast_parent_proc),
                cb_cls_extra: 0,
                cb_wnd_extra: 0,
                h_instance: hinst,
                h_icon: ptr::null_mut(),
                h_cursor: ptr::null_mut(),
                hbr_background: ptr::null_mut(),
                lpsz_menu_name: ptr::null(),
                lpsz_class_name: cls_w.as_ptr(),
                h_icon_sm: ptr::null_mut(),
            };
            let _ = RegisterClassExW(&wc);

            let empty_w = ui::to_wide_nul("");
            let edit_w = ui::to_wide_nul("Edit");
            let static_w = ui::to_wide_nul("STATIC");

            // 1. Fast Path: parent answers WM_EDK_QUERY_REFLECT -> 0 parent reflectors!
            let fast_parent = CreateWindowExW(
                0, cls_w.as_ptr(), empty_w.as_ptr(), 0x8000_0000,
                0, 0, 100, 100, ptr::null_mut(), ptr::null_mut(), hinst, ptr::null_mut(),
            );
            assert!(!fast_parent.is_null());
            assert!(parent_supports_edk_reflect(fast_parent));

            let child_fast = CreateWindowExW(
                0, edit_w.as_ptr(), empty_w.as_ptr(), WS_CHILD,
                0, 0, 80, 24, fast_parent, ptr::null_mut(), hinst, ptr::null_mut(),
            );
            assert!(!child_fast.is_null());
            {
                let guard = attach_child_reflection(child_fast, fast_parent);
                assert!(!guard.uses_fallback_reflector());
                assert_eq!(parent_reflector_refcount(fast_parent), 0);
            }
            DestroyWindow(fast_parent);

            // 2. Fallback Path: plain Win32 STATIC parent -> refcount 1 -> 0 on drop!
            let legacy_parent = CreateWindowExW(
                0, static_w.as_ptr(), empty_w.as_ptr(), 0x8000_0000,
                0, 0, 100, 100, ptr::null_mut(), ptr::null_mut(), hinst, ptr::null_mut(),
            );
            assert!(!legacy_parent.is_null());
            assert!(!parent_supports_edk_reflect(legacy_parent));

            let child_legacy = CreateWindowExW(
                0, edit_w.as_ptr(), empty_w.as_ptr(), WS_CHILD,
                0, 0, 80, 24, legacy_parent, ptr::null_mut(), hinst, ptr::null_mut(),
            );
            assert!(!child_legacy.is_null());
            {
                let guard = attach_child_reflection(child_legacy, legacy_parent);
                assert!(guard.uses_fallback_reflector());
                assert_eq!(parent_reflector_refcount(legacy_parent), 1);
            }
            assert_eq!(parent_reflector_refcount(legacy_parent), 0);
            DestroyWindow(legacy_parent);
        }
    }

    #[test]
    fn with_android_commands_except_respects_exclusions() {
        use abi::{CmdInfo, CommandLevel, CommandState, SDT_NULL};

        let make_cmd = |state: CommandState| CmdEntry {
            info: CmdInfo {
                name: cstr!("cmd"),
                eg_name: cstr!("cmd"),
                explain: cstr!(""),
                category: 1,
                state,
                ret_val_type: SDT_NULL,
                reserved: 0,
                user_level: CommandLevel::SIMPLE,
                bitmap_index: 0,
                bitmap_count: 0,
                arg_count: 0,
                begin_arg_info: core::ptr::null(),
            },
            func: cmd_noop,
            symbol: cstr!("sym"),
            owner_type: None,
        };

        let win_linux = CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw());
        let win_linux_hidden = CommandState(win_linux.raw() | CommandState::HIDDEN.raw());
        let win_only = CommandState::OS_WIN;
        let all_os = CommandState::OS_ALL;

        let table = [
            make_cmd(win_linux),
            make_cmd(win_linux_hidden),
            make_cmd(win_only),
            make_cmd(all_os),
        ];

        let promoted = library::with_android_commands_except(table, &[1, 3]);
        // Slot 0: Win + Linux, not excluded -> promoted to Android.
        assert_ne!(promoted[0].info.state.raw() & CommandState::OS_ANDROID.raw(), 0);
        assert_eq!(
            promoted[0].info.state.raw() & (CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
            win_linux.raw()
        );
        // Slot 1: Win + Linux + HIDDEN, excluded -> keeps Win + Linux + HIDDEN, no Android.
        assert_eq!(promoted[1].info.state.raw() & CommandState::OS_ANDROID.raw(), 0);
        assert_eq!(promoted[1].info.state.raw(), win_linux_hidden.raw());
        // Slot 2: Win-only -> not promoted.
        assert_eq!(promoted[2].info.state.raw(), win_only.raw());
        // Slot 3: OS_ALL, excluded -> Android bit cleared, other OS bits preserved.
        assert_eq!(promoted[3].info.state.raw() & CommandState::OS_ANDROID.raw(), 0);
        assert_eq!(
            promoted[3].info.state.raw(),
            CommandState::OS_ALL.raw() & !CommandState::OS_ANDROID.raw()
        );
    }
}
