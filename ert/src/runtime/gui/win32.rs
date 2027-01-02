//! Native Win32 only. This optional entry point owns its own top-level windows,
//! never subclasses or modifies windows created by older support libraries.
use super::service;
use crate::runtime::core_app::win_sys;
use crate::runtime::ui_common::w32::*;
use edk::abi::gui::{GuiId, Rect, BUTTON, EDIT, FRAME, LABEL};
use std::ptr::{null, null_mut};

pub const BACKEND: u32 = edk::abi::gui::WIN32;
const CLASS: &[u16] = &wide(b"EasyGuiV1\0");
const TOKEN: &[u16] = &wide(b"EasyGuiV1Id\0");
const fn wide<const N: usize>(s: &[u8; N]) -> [u16; N] {
    let mut a = [0u16; N];
    let mut i = 0;
    while i < N {
        a[i] = s[i] as u16;
        i += 1;
    }
    a
}

#[derive(Clone, Copy)]
pub struct Widget {
    hwnd: HWND,
    id: GuiId,
    kind: u32,
}
impl Widget {
    pub fn valid(self) -> bool {
        unsafe {
            IsWindow(self.hwnd) != 0 && GetPropW(self.hwnd, TOKEN.as_ptr()) as usize == self.id
        }
    }
    pub fn is_frame(self) -> bool {
        self.kind == FRAME
    }
    pub fn is_button(self) -> bool {
        self.kind == BUTTON
    }
    pub fn native(self) -> usize {
        self.hwnd as usize
    }
    pub fn enable(self, on: bool) {
        unsafe {
            EnableWindow(self.hwnd, on.into());
        }
    }
    pub fn show(self, on: bool) {
        unsafe {
            ShowWindow(self.hwnd, if on { 5 } else { 0 });
        }
    }
    pub fn destroy(self) {
        unsafe {
            DestroyWindow(self.hwnd);
        }
    }
    pub fn set_bounds(self, r: Rect) -> bool {
        unsafe { MoveWindow(self.hwnd, r.x, r.y, r.width, r.height, 1) != 0 }
    }
    pub fn set_text(self, text: &str) -> bool {
        let value: Vec<_> = text.encode_utf16().chain([0]).collect();
        unsafe { SetWindowTextW(self.hwnd, value.as_ptr()) != 0 }
    }
    pub fn text(self) -> String {
        unsafe {
            let n = GetWindowTextLengthW(self.hwnd).saturating_add(1);
            let mut value = vec![0; n as usize];
            let len = GetWindowTextW(self.hwnd, value.as_mut_ptr(), n);
            String::from_utf16_lossy(&value[..len as usize])
        }
    }
}
unsafe extern "system" fn proc(hwnd: HWND, msg: UINT, wp: WPARAM, lp: LPARAM) -> LRESULT {
    crate::runtime::ffi_guard::guard_or_else(
        || DefWindowProcW(hwnd, msg, wp, lp),
        || {
            let id = GetPropW(hwnd, TOKEN.as_ptr()) as usize;
            if id != 0 {
                match msg {
                    WM_COMMAND if lp != 0 && (wp >> 16) == 0 => {
                        let child = lp as HWND;
                        if GetParent(child) == hwnd {
                            let child_id = GetPropW(child, TOKEN.as_ptr()) as usize;
                            if child_id != 0 {
                                service::click(child_id);
                            }
                        }
                        return 0;
                    }
                    WM_CLOSE if !service::allow_close(id) => return 0,
                    WM_NCDESTROY => {
                        RemovePropW(hwnd, TOKEN.as_ptr());
                        service::forget(id);
                        service::on_last_close();
                    }
                    _ => {}
                }
            }
            DefWindowProcW(hwnd, msg, wp, lp)
        },
    )
}

pub fn create(id: GuiId, kind: u32, owner: Option<Widget>, r: Rect, text: &str) -> Option<Widget> {
    let (class, style): (&[u16], u32) = match kind {
        FRAME => (CLASS, 0x00cf0000), // WS_OVERLAPPEDWINDOW
        BUTTON => (&wide(b"BUTTON\0"), WS_CHILD | WS_VISIBLE | WS_TABSTOP),
        EDIT => (
            &wide(b"EDIT\0"),
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | 0x00800080,
        ),
        LABEL => (&wide(b"STATIC\0"), WS_CHILD | WS_VISIBLE | 0x80),
        _ => return None,
    };
    let value: Vec<_> = text.encode_utf16().chain([0]).collect();
    unsafe {
        let hwnd = CreateWindowExW(
            0,
            class.as_ptr(),
            value.as_ptr(),
            style,
            r.x,
            r.y,
            r.width,
            r.height,
            owner.map_or(null_mut(), |p| p.hwnd),
            null_mut(),
            GetModuleHandleW(null()),
            null_mut(),
        );
        if hwnd.is_null() {
            return None;
        }
        if SetPropW(hwnd, TOKEN.as_ptr(), id as _) == 0 {
            DestroyWindow(hwnd);
            return None;
        }
        Some(Widget { hwnd, id, kind })
    }
}
pub fn event_loop() -> bool {
    unsafe {
        let instance = GetModuleHandleW(null());
        let cls = WNDCLASSEXW {
            cb_size: std::mem::size_of::<WNDCLASSEXW>() as u32,
            h_instance: instance,
            h_cursor: LoadCursorW(null_mut(), 32512usize as _),
            hbr_background: 16usize as _,
            lpsz_class_name: CLASS.as_ptr(),
            lpfn_wnd_proc: Some(proc),
            ..std::mem::zeroed()
        };
        if RegisterClassExW(&cls) == 0 {
            return false;
        }
        service::ready();
        let mut msg = win_sys::Msg::default();
        let ok = loop {
            let result = win_sys::GetMessageW(&mut msg, null_mut(), 0, 0);
            if result <= 0 {
                break result == 0;
            }
            if !msg.hwnd.is_null() && (0x100..=0x109).contains(&msg.message) {
                let top = GetAncestor(msg.hwnd, 2);
                if !GetPropW(top, TOKEN.as_ptr()).is_null()
                    && win_sys::IsDialogMessageW(top, &mut msg) != 0
                {
                    continue;
                }
            }
            win_sys::TranslateMessage(&msg);
            win_sys::DispatchMessageW(&msg);
        };
        for frame in service::frames() {
            if frame.valid() {
                frame.destroy();
            }
        }
        UnregisterClassW(CLASS.as_ptr(), instance);
        ok
    }
}
pub fn exit() {
    unsafe {
        win_sys::PostQuitMessage(0);
    }
}
