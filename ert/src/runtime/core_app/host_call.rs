//! A synchronous host boundary for compiler-checked ERT calls. Only explicit
//! error notifications can return here. Fatal allocator and process errors
//! still use the normal non-returning path.

use super::{heap::clone_text_bytes, krnl_free};
use crate::runtime::ffi_guard::guard_or;
use edk::abi::ErrorInfoData;
use std::cell::Cell;

thread_local! {
    // None outside a host call, zero code until the first failed operation.
    static CALL: Cell<Option<ErrorInfoData>> = const { Cell::new(None) };
}

/// Re-entry must not overwrite the caller's error or transfer its ownership.
#[no_mangle]
pub extern "C" fn krnl_BeginHostCall() -> i32 {
    guard_or(0, || {
        CALL.with(|slot| {
            if slot.get().is_some() {
                return 0;
            }
            slot.set(Some(ErrorInfoData::zeroed()));
            1
        })
    })
}

#[no_mangle]
pub extern "C" fn krnl_HostErrorPending() -> i32 {
    guard_or(0, || {
        CALL.with(|slot| i32::from(slot.get().is_some_and(|e| e.code != 0)))
    })
}

/// The generated code checks this state before using a failed operation's
/// result and returns through its own cleanup path, including nested calls.
pub(super) fn record(text: &str, code: i32, method: u32, offset: u32) -> bool {
    CALL.with(|slot| {
        let Some(current) = slot.get() else {
            return false;
        };
        if current.code == 0 {
            let message = match code as u32 {
                0xc000_0094 => "整数除数不能为零",
                0xc000_0095 => "整数运算溢出",
                0xc000_000d => "无效参数",
                _ if text.is_empty() => "运行时出错",
                _ => text,
            };
            let source = if method == 0 && offset == 0 {
                "ERT".to_owned()
            } else {
                format!("ERT 0x{method:08X} +0x{offset:X}")
            };
            slot.set(Some(ErrorInfoData {
                code: if code == 0 { -1 } else { code },
                msg: clone_text_bytes(message.as_bytes()),
                source: clone_text_bytes(source.as_bytes()),
                trace: core::ptr::null_mut(),
            }));
        }
        true
    })
}

/// Transfer the first failure into a fresh packed EDK record. The caller owns
/// its strings (krnl_MFree). A null destination discards the failure.
#[no_mangle]
pub unsafe extern "C" fn krnl_EndHostCall(out: *mut ErrorInfoData) -> i32 {
    guard_or(0, || {
        let Some(error) = CALL.with(Cell::take).filter(|e| e.code != 0) else {
            return 0;
        };
        if out.is_null() {
            krnl_free(error.msg.cast());
            krnl_free(error.source.cast());
            krnl_free(error.trace.cast());
        } else {
            unsafe { out.write_unaligned(error) };
        }
        1
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::runtime::core_app::{process_notify_sys, report_error_index};
    use edk::abi::NotifySys;
    use std::ffi::CStr;

    #[test]
    fn scoped_errors_do_not_cross_calls_or_threads() {
        assert!(!record("outside", -1, 0, 0));
        assert_eq!(krnl_BeginHostCall(), 1);
        report_error_index(1, 42, 30);
        assert_eq!(krnl_BeginHostCall(), 0);
        report_error_index(5, 0, 0);
        std::thread::spawn(|| unsafe {
            assert_eq!(krnl_HostErrorPending(), 0);
            assert_eq!(krnl_BeginHostCall(), 1);
            let detail = "支持库错误\0";
            process_notify_sys(NotifySys::NRS_RUNTIME_ERR, detail.as_ptr() as usize, 0);
            assert_eq!(krnl_HostErrorPending(), 1);
            assert_eq!(krnl_EndHostCall(core::ptr::null_mut()), 1);
        })
        .join()
        .unwrap();
        let mut out = ErrorInfoData::zeroed();
        unsafe {
            assert_eq!(krnl_EndHostCall(&mut out), 1);
            assert_eq!({ out.code }, 1);
            assert_eq!(
                CStr::from_ptr(out.msg).to_bytes(),
                super::super::RUNTIME_ERR_TEXTS[0].as_bytes()
            );
            assert_eq!(
                CStr::from_ptr(out.source).to_bytes(),
                b"ERT 0x0000002A +0x1E"
            );
            krnl_free(out.msg.cast());
            krnl_free(out.source.cast());
            assert_eq!(krnl_BeginHostCall(), 1);
            assert_eq!(krnl_HostErrorPending(), 0);
            assert_eq!(krnl_EndHostCall(&mut out), 0);
        }
    }
}
