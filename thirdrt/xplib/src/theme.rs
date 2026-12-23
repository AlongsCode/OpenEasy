//! Win32 thread-local XP palettes. Keep native input, focus, accessibility and notifications.
use edk::abi::{NotifyLib, NotifyParam, NotifyRet};
use std::{cell::Cell, ptr::null_mut};
use windows_sys::Win32::{
    Foundation::*,
    Graphics::Gdi::*,
    System::Threading::GetCurrentThreadId,
    UI::{
        Controls::WM_MOUSELEAVE,
        Input::KeyboardAndMouse::*,
        Shell::{DefSubclassProc, RemoveWindowSubclass, SetWindowSubclass},
        WindowsAndMessaging::*,
    },
};
const ID: usize = 0x58504c42;
thread_local! {
    static STYLE: Cell<i32> = const { Cell::new(0) };
    static HOOK: Cell<HHOOK> = const { Cell::new(null_mut()) };
}
#[derive(Clone, Copy)]
struct Palette {
    edge: u32,
    light: u32,
    dark: u32,
    glow: u32,
}
fn palette(n: i32) -> Palette {
    match n {
        2 => Palette {
            edge: 0x365a55,
            light: 0xf1ffff,
            dark: 0x9ac3c3,
            glow: 0x5aa3b2,
        },
        3 => Palette {
            edge: 0x805b5a,
            light: 0xffffff,
            dark: 0xc6afaf,
            glow: 0xb89390,
        },
        _ => Palette {
            edge: 0x733c00,
            light: 0xffffff,
            dark: 0xe9c4a6,
            glow: 0xffa461,
        },
    }
}
unsafe fn border(dc: HDC, r: &RECT, color: u32) {
    SetDCBrushColor(dc, color);
    FrameRect(dc, r, GetStockObject(DC_BRUSH));
}
unsafe fn gradient(dc: HDC, r: &RECT, top: u32, bottom: u32) {
    let h = (r.bottom - r.top).max(1) as u32;
    let brush = GetStockObject(DC_BRUSH);
    for i in 0..h {
        let channel =
            |shift: u32| (((top >> shift) & 255) * (h - i) + ((bottom >> shift) & 255) * i) / h;
        SetDCBrushColor(dc, channel(0) | (channel(8) << 8) | (channel(16) << 16));
        let y = r.top + i as i32;
        FillRect(
            dc,
            &RECT {
                left: r.left,
                right: r.right,
                top: y,
                bottom: y + 1,
            },
            brush,
        );
    }
}
unsafe fn paint_button(h: HWND, dc: HDC, p: Palette, style: i32) {
    let mut r = RECT::default();
    GetClientRect(h, &mut r);
    let down = SendMessageW(h, BM_GETSTATE, 0, 0) & (BST_PUSHED as isize) != 0;
    let mut pt = POINT::default();
    GetCursorPos(&mut pt);
    let hot = WindowFromPoint(pt) == h;
    let enabled = IsWindowEnabled(h) != 0;
    let focus = GetFocus() == h;
    let saved = SaveDC(dc);
    if !enabled {
        gradient(dc, &r, 0xffffff, 0xeeeeee);
    } else if down {
        gradient(dc, &r, p.dark, p.light);
    } else {
        gradient(dc, &r, p.light, p.dark);
    }
    border(dc, &r, if enabled { p.edge } else { 0xbcbcbc });
    InflateRect(&mut r, -1, -1);
    if enabled && (hot || focus || style & BS_TYPEMASK == BS_DEFPUSHBUTTON) {
        border(dc, &r, if hot { 0x37baff } else { p.glow });
    }
    let font = SendMessageW(h, WM_GETFONT, 0, 0);
    if font != 0 {
        SelectObject(dc, font as HGDIOBJ);
    }
    let mut label = vec![0u16; GetWindowTextLengthW(h).clamp(0, 65535) as usize + 1];
    let n = GetWindowTextW(h, label.as_mut_ptr(), label.len() as i32);
    SetBkMode(dc, TRANSPARENT as i32);
    SetTextColor(
        dc,
        GetSysColor(if enabled {
            COLOR_BTNTEXT
        } else {
            COLOR_GRAYTEXT
        }),
    );
    if down {
        OffsetRect(&mut r, 1, 1);
    }
    let format = match style & BS_CENTER {
        BS_LEFT => DT_LEFT,
        BS_RIGHT => DT_RIGHT,
        _ => DT_CENTER,
    };
    let flags = if style & BS_MULTILINE != 0 {
        DT_WORDBREAK
    } else {
        DT_SINGLELINE | DT_VCENTER
    };
    if n > 0 {
        DrawTextW(dc, label.as_ptr(), n, &mut r, format | flags);
    }
    if focus && SendMessageW(h, WM_QUERYUISTATE, 0, 0) & 1 == 0 {
        InflateRect(&mut r, -2, -2);
        DrawFocusRect(dc, &r);
    }
    if saved > 0 {
        RestoreDC(dc, saved);
    }
}
unsafe extern "system" fn control(
    h: HWND,
    msg: u32,
    w: usize,
    l: isize,
    _id: usize,
    kind: usize,
) -> isize {
    if msg == WM_NCDESTROY {
        RemoveWindowSubclass(h, Some(control), ID);
        return DefSubclassProc(h, msg, w, l);
    }
    let mode = STYLE.get();
    if mode == 0 {
        return DefSubclassProc(h, msg, w, l);
    }
    let paint = msg == WM_PAINT || (msg == WM_PRINTCLIENT && w != 0);
    let p = palette(mode);
    if kind == 1 {
        if msg == WM_MOUSEMOVE {
            let mut tracking = TRACKMOUSEEVENT {
                cbSize: size_of::<TRACKMOUSEEVENT>() as u32,
                dwFlags: TME_LEAVE,
                hwndTrack: h,
                dwHoverTime: 0,
            };
            TrackMouseEvent(&mut tracking);
        }
        if matches!(
            msg,
            WM_MOUSEMOVE
                | WM_MOUSELEAVE
                | WM_LBUTTONDOWN
                | WM_LBUTTONUP
                | WM_SETFOCUS
                | WM_KILLFOCUS
                | BM_SETSTATE
                | WM_ENABLE
                | WM_SETTEXT
        ) {
            InvalidateRect(h, null_mut(), 0);
        }
        if paint {
            let style = GetWindowLongW(h, GWL_STYLE);
            if matches!(style & BS_TYPEMASK, BS_PUSHBUTTON | BS_DEFPUSHBUTTON)
                && style & (BS_BITMAP | BS_ICON) == 0
            {
                let mut ps = PAINTSTRUCT::default();
                let dc = if msg == WM_PAINT {
                    BeginPaint(h, &mut ps)
                } else {
                    w as HDC
                };
                if !dc.is_null() {
                    paint_button(h, dc, p, style);
                }
                if msg == WM_PAINT {
                    EndPaint(h, &ps);
                }
                return 0;
            }
        }
    }
    let answer = DefSubclassProc(h, msg, w, l);
    // Leave the native glyphs, scroll state and keyboard behavior intact.
    if IsWindow(h) != 0 && ((kind == 2 && msg == WM_NCPAINT) || (kind != 2 && paint)) {
        let external = msg == WM_PRINTCLIENT;
        let dc = if external {
            w as HDC
        } else if kind == 2 {
            GetWindowDC(h)
        } else {
            GetDC(h)
        };
        if !dc.is_null() {
            let saved = SaveDC(dc);
            let mut r = RECT::default();
            if kind == 2 {
                GetWindowRect(h, &mut r);
                OffsetRect(&mut r, -r.left, -r.top);
            } else {
                GetClientRect(h, &mut r);
            }
            let style = GetWindowLongW(h, GWL_STYLE);
            let ty = style & BS_TYPEMASK;
            if kind == 1
                && matches!(
                    ty,
                    BS_CHECKBOX
                        | BS_AUTOCHECKBOX
                        | BS_3STATE
                        | BS_AUTO3STATE
                        | BS_RADIOBUTTON
                        | BS_AUTORADIOBUTTON
                )
            {
                let size = (13 * GetDeviceCaps(dc, LOGPIXELSX as i32) + 48) / 96;
                let x = if style & BS_LEFTTEXT != 0 {
                    r.right - size
                } else {
                    0
                };
                let y = (r.bottom - size) / 2;
                if matches!(ty, BS_RADIOBUTTON | BS_AUTORADIOBUTTON) {
                    SelectObject(dc, GetStockObject(NULL_BRUSH));
                    SelectObject(dc, GetStockObject(DC_PEN));
                    SetDCPenColor(dc, p.edge);
                    Ellipse(dc, x, y, x + size, y + size);
                } else {
                    border(
                        dc,
                        &RECT {
                            left: x,
                            top: y,
                            right: x + size,
                            bottom: y + size,
                        },
                        p.edge,
                    );
                }
            } else if kind == 1 && ty == BS_GROUPBOX {
                r.top += GetDeviceCaps(dc, LOGPIXELSY as i32) / 12;
                ExcludeClipRect(dc, 6, 0, r.right - 6, r.top + 2);
                border(dc, &r, p.edge);
            } else if kind != 1 {
                border(
                    dc,
                    &r,
                    if IsWindowEnabled(h) == 0 {
                        0xbcbcbc
                    } else if GetFocus() == h {
                        p.glow
                    } else {
                        p.edge
                    },
                );
            }
            if saved > 0 {
                RestoreDC(dc, saved);
            }
            if !external {
                ReleaseDC(h, dc);
            }
        }
    }
    answer
}
unsafe extern "system" fn visit(h: HWND, _: isize) -> i32 {
    if STYLE.get() == 0 {
        if RemoveWindowSubclass(h, Some(control), ID) != 0 {
            RedrawWindow(
                h,
                null_mut(),
                null_mut(),
                RDW_INVALIDATE | RDW_FRAME | RDW_ERASE,
            );
        }
        return 1;
    }
    let mut name = [0u8; 64];
    let n = GetClassNameA(h, name.as_mut_ptr(), 64);
    let class = &mut name[..n as usize];
    class.make_ascii_lowercase();
    let kind = match &*class {
        b"button" => 1,
        b"edit" | b"listbox" | b"combolbox"
            if GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_CLIENTEDGE as i32 != 0
                || GetWindowLongW(h, GWL_STYLE) & WS_BORDER as i32 != 0 =>
        {
            2
        }
        b"combobox" | b"msctls_updown32" | b"scrollbar" => 3,
        _ => return 1,
    };
    if SetWindowSubclass(h, Some(control), ID, kind) != 0 {
        RedrawWindow(h, null_mut(), null_mut(), RDW_INVALIDATE | RDW_FRAME);
    }
    1
}
unsafe extern "system" fn top(h: HWND, _: isize) -> i32 {
    visit(h, 0);
    EnumChildWindows(h, Some(visit), 0);
    1
}
unsafe extern "system" fn created(code: i32, w: usize, l: isize) -> isize {
    if code >= 0 && l != 0 {
        let e = &*(l as *const CWPRETSTRUCT);
        if e.message == WM_CREATE && e.lResult != -1 {
            visit(e.hwnd, 0);
        }
    }
    CallNextHookEx(null_mut(), code, w, l)
}
pub fn set(mode: i32) -> bool {
    if !(0..=3).contains(&mode) {
        return false;
    }
    unsafe {
        let tid = GetCurrentThreadId();
        if mode == 0 {
            if HOOK.get().is_null() {
                return false;
            }
            if UnhookWindowsHookEx(HOOK.get()) == 0 {
                return false;
            }
            HOOK.set(null_mut());
        } else if HOOK.get().is_null() {
            let hook = SetWindowsHookExW(WH_CALLWNDPROCRET, Some(created), null_mut(), tid);
            if hook.is_null() {
                return false;
            }
            HOOK.set(hook);
        }
        STYLE.set(mode);
        EnumThreadWindows(tid, Some(top), 0);
    }
    true
}
pub fn notify(msg: NotifyLib, _: NotifyParam, _: NotifyParam) -> NotifyRet {
    if msg == NotifyLib::FREE_LIB_DATA && STYLE.get() != 0 {
        set(0);
    }
    edk::abi::notify_result::ERR
}
