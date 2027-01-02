use core::ptr;

use edk::abi::Handle;

use crate::runtime::ui_common::{ensure_window_class_registered, w32};

// Predefined Normalized Window Shape Polygons (`shape = 4..=29`)

static SHAPE_COORDS: [u16; 460] = [
    // 0  shape=4   4pts
    0x3FFF, 0x0000, 0x7FFF, 0x7FFF, 0x0000, 0x7FFF, 0x3FFF, 0x0000,
    // 1  shape=5   3pts
    0x0000, 0x0000, 0x7FFF, 0x0000, 0x3FFF, 0x7FFF,
    // 2  shape=6   3pts
    0x0000, 0x0000, 0x7FFF, 0x7FFF, 0x0000, 0x7FFF,
    // 3  shape=7   3pts
    0x7FFF, 0x0000, 0x7FFF, 0x7FFF, 0x0000, 0x7FFF,
    // 4  shape=8   4pts
    0x2AAA, 0x0000, 0x7FFF, 0x0000, 0x5555, 0x7FFF, 0x0000, 0x7FFF,
    // 5  shape=9   5pts
    0x3FFF, 0x0000, 0x7FFF, 0x2FFF, 0x6AAA, 0x7FFF, 0x1555, 0x7FFF, 0x0000, 0x2FFF,
    // 6  shape=10  6pts
    0x1FFF, 0x0000, 0x6000, 0x0000, 0x7FFF, 0x3FFF, 0x6000, 0x7FFF, 0x1FFF, 0x7FFF, 0x0000, 0x3FFF,
    // 7  shape=11  4pts
    0x2AAA, 0x0000, 0x5555, 0x0000, 0x7FFF, 0x7FFF, 0x0000, 0x7FFF,
    // 8  shape=12  4pts
    0x3FFF, 0x0000, 0x7FFF, 0x3FFF, 0x3FFF, 0x7FFF, 0x0000, 0x3FFF,
    // 9  shape=13 10pts
    0x3FFF, 0x0000, 0x31EB, 0x31EB, 0x0000, 0x31EB, 0x27AD, 0x4F5B, 0x1999, 0x7FFF,
    0x3FFF, 0x63D6, 0x6665, 0x7FFF, 0x5851, 0x4F5B, 0x7FFF, 0x31EB, 0x4E13, 0x31EB,
    // 10 shape=14  8pts
    0x3FFF, 0x0000, 0x3332, 0x3332, 0x0000, 0x3FFF, 0x3332, 0x4CCC,
    0x3FFF, 0x7FFF, 0x4CCC, 0x4CCC, 0x7FFF, 0x3FFF, 0x4CCC, 0x3332,
    // 11 shape=15 11pts
    0x3000, 0x0000, 0x0000, 0x1555, 0x2AAA, 0x3555, 0x1FFF, 0x3AAA, 0x4554, 0x5554, 0x3AAA, 0x5AA9,
    0x7FFF, 0x7FFF, 0x5554, 0x4AA9, 0x5FFE, 0x4554, 0x3FFF, 0x2AA9, 0x4AA9, 0x2554,
    // 12 shape=16 24pts
    0x028F, 0x0F5C, 0x1999, 0x2CCC, 0x0000, 0x3332, 0x1333, 0x4665, 0x0000, 0x5709, 0x2147, 0x5332,
    0x1C28, 0x67AD, 0x2E14, 0x5C28, 0x3332, 0x7FFF, 0x3EB7, 0x5851, 0x4E13, 0x7479, 0x5332, 0x5709,
    0x7709, 0x7709, 0x63D6, 0x4CCC, 0x7FFF, 0x4E13, 0x68F4, 0x3D70, 0x7D6F, 0x30A3, 0x63D6, 0x2B84,
    0x6B84, 0x1AE1, 0x5332, 0x1FFF, 0x5709, 0x0000, 0x3FFF, 0x2147, 0x31EB, 0x0E14, 0x2A3D, 0x251E,
    // 13 shape=17 28pts
    0x5851, 0x0000, 0x428E, 0x1999, 0x3999, 0x0B85, 0x3332, 0x2666, 0x1999, 0x170A, 0x1FFF, 0x2E14,
    0x0666, 0x30A3, 0x170A, 0x451E, 0x0000, 0x4CCC, 0x1333, 0x5AE0, 0x07AE, 0x6A3C, 0x1C28, 0x6B84,
    0x1C28, 0x7FFF, 0x2CCC, 0x6B84, 0x3332, 0x7332, 0x3AE0, 0x6665, 0x47AD, 0x7332, 0x48F5, 0x5EB7,
    0x5998, 0x67AD, 0x5851, 0x55C1, 0x6F5B, 0x68F4, 0x6146, 0x48F5, 0x6B84, 0x428E, 0x651D, 0x3709,
    0x7FFF, 0x27AD, 0x6146, 0x2666, 0x68F4, 0x1333, 0x5709, 0x228F,
    // 14 shape=18  6pts
    0x7FFF, 0x3FFF, 0x4924, 0x0000, 0x0000, 0x0000, 0x36DB, 0x3FFF, 0x0000, 0x7FFF, 0x4924, 0x7FFF,
    // 15 shape=19  5pts
    0x1999, 0x0000, 0x0000, 0x1999, 0x0000, 0x7FFF, 0x7FFF, 0x7FFF, 0x7FFF, 0x0000,
    // 16 shape=20  7pts
    0x7FFF, 0x1FFF, 0x7FFF, 0x6000, 0x1FFF, 0x6000, 0x1FFF, 0x7FFF, 0x0000, 0x3FFF, 0x1FFF, 0x0000, 0x1FFF, 0x1FFF,
    // 17 shape=21  7pts
    0x0000, 0x1FFF, 0x0000, 0x6000, 0x6000, 0x6000, 0x6000, 0x7FFF, 0x7FFF, 0x3FFF, 0x6000, 0x0000, 0x6000, 0x1FFF,
    // 18 shape=22  7pts
    0x6000, 0x7FFF, 0x1FFF, 0x7FFF, 0x1FFF, 0x1FFF, 0x0000, 0x1FFF, 0x3FFF, 0x0000, 0x7FFF, 0x1FFF, 0x6000, 0x1FFF,
    // 19 shape=23  7pts
    0x6000, 0x0000, 0x1FFF, 0x0000, 0x1FFF, 0x6000, 0x0000, 0x6000, 0x3FFF, 0x7FFF, 0x7FFF, 0x6000, 0x6000, 0x6000,
    // 20 shape=24 10pts
    0x6000, 0x1FFF, 0x6000, 0x0000, 0x7FFF, 0x3FFF, 0x6000, 0x7FFF, 0x6000, 0x6000, 0x1FFF, 0x6000,
    0x1FFF, 0x7FFF, 0x0000, 0x3FFF, 0x1FFF, 0x0000, 0x1FFF, 0x1FFF,
    // 21 shape=25 10pts
    0x6000, 0x6000, 0x7FFF, 0x6000, 0x3FFF, 0x7FFF, 0x0000, 0x6000, 0x1FFF, 0x6000, 0x1FFF, 0x1FFF,
    0x0000, 0x1FFF, 0x3FFF, 0x0000, 0x7FFF, 0x1FFF, 0x6000, 0x1FFF,
    // 22 shape=26 24pts
    0x3FFF, 0x0000, 0x2666, 0x1999, 0x3332, 0x1999, 0x3332, 0x3332, 0x1999, 0x3332, 0x1999, 0x2666,
    0x0000, 0x3FFF, 0x1999, 0x5999, 0x1999, 0x4CCD, 0x3332, 0x4CCD, 0x3332, 0x6666, 0x2666, 0x6666,
    0x3FFF, 0x7FFF, 0x5999, 0x6666, 0x4CCD, 0x6666, 0x4CCD, 0x4CCD, 0x6666, 0x4CCD, 0x6666, 0x5999,
    0x7FFF, 0x3FFF, 0x6666, 0x2666, 0x6666, 0x3332, 0x4CCD, 0x3332, 0x4CCD, 0x1999, 0x5999, 0x1999,
    // 23 shape=27 17pts
    0x3FFF, 0x0000, 0x2666, 0x2492, 0x3332, 0x2492, 0x3332, 0x4924, 0x1999, 0x4924, 0x1999, 0x36DB,
    0x0000, 0x5B6D, 0x1999, 0x7FFF, 0x1999, 0x6DB6, 0x6665, 0x6DB6, 0x6665, 0x7FFF, 0x7FFF, 0x5B6D,
    0x6665, 0x36DB, 0x6665, 0x4924, 0x4CCC, 0x4924, 0x4CCC, 0x2492, 0x5998, 0x2492,
    // 24 shape=28  8pts
    0x0000, 0x1FFF, 0x0FFF, 0x3FFF, 0x0000, 0x6000, 0x6000, 0x6000,
    0x6000, 0x7FFF, 0x7FFF, 0x3FFF, 0x6000, 0x0000, 0x6000, 0x1FFF,
    // 25 shape=29  5pts
    0x7FFF, 0x3FFF, 0x4924, 0x0000, 0x0000, 0x0000, 0x0000, 0x7FFF, 0x4924, 0x7FFF,
];

static SHAPE_OFFSETS: [usize; 26] = [
    0, 8, 14, 20, 26, 34, 44, 56, 64, 72, 92, 108, 130, 178, 234, 246, 256, 270, 284, 298, 312,
    332, 352, 400, 434, 450,
];

static SHAPE_POINTS: [usize; 26] = [
    4, 3, 3, 3, 4, 5, 6, 4, 4, 10, 8, 11, 24, 28, 6, 5, 7, 7, 7, 7, 10, 10, 24, 17, 8, 5,
];

pub(super) unsafe fn apply_window_shape_for_hwnd(hwnd: Handle, shape: i32) {
    if hwnd.is_null() || w32::IsWindow(hwnd) == 0 {
        return;
    }
    if shape == 0 {
        w32::SetWindowRgn(hwnd, ptr::null_mut(), 1);
        return;
    }
    let mut rc = w32::RECT::default();
    w32::GetWindowRect(hwnd, &mut rc);
    let w = rc.right - rc.left;
    let h = rc.bottom - rc.top;
    if w <= 0 || h <= 0 {
        return;
    }
    let rgn: Handle = match shape {
        1 => w32::CreateEllipticRgn(0, 0, w, h),
        2 => {
            let r = (w / 5).min(h / 5);
            w32::CreateRoundRectRgn(0, 0, w, h, r, r)
        }
        3 => {
            let outer = w32::CreateEllipticRgn(0, 0, w, h);
            let inner = w32::CreateEllipticRgn(w / 4, h / 4, w - w / 4, h - h / 4);
            if !outer.is_null() && !inner.is_null() {
                w32::CombineRgn(outer, outer, inner, w32::RGN_DIFF);
            }
            if !inner.is_null() {
                w32::DeleteObject(inner);
            }
            outer
        }
        4..=29 => {
            let idx = (shape - 4) as usize;
            let off = SHAPE_OFFSETS[idx];
            let n = SHAPE_POINTS[idx];
            if n < 2 {
                return;
            }
            let hdc = w32::GetDC(hwnd);
            if hdc.is_null() {
                return;
            }
            w32::BeginPath(hdc);
            w32::MoveToEx(
                hdc,
                w32::MulDiv(SHAPE_COORDS[off] as i32, w, 0x7FFF),
                w32::MulDiv(SHAPE_COORDS[off + 1] as i32, h, 0x7FFF),
                ptr::null_mut(),
            );
            for i in 1..n {
                let px = SHAPE_COORDS[off + i * 2] as i32;
                let py = SHAPE_COORDS[off + i * 2 + 1] as i32;
                w32::LineTo(hdc, w32::MulDiv(px, w, 0x7FFF), w32::MulDiv(py, h, 0x7FFF));
            }
            w32::CloseFigure(hdc);
            w32::EndPath(hdc);
            let pr = w32::PathToRegion(hdc);
            w32::ReleaseDC(hwnd, hdc);
            pr
        }
        _ => return,
    };
    if !rgn.is_null() && w32::SetWindowRgn(hwnd, rgn, 1) == 0 {
        w32::DeleteObject(rgn);
    }
}

// Win32 Helpers for Window Class, Dialog Focus, and Button Lookup

pub(super) fn ensure_winform_class_registered(requested: &str) -> String {
    let cls_style = w32::CS_VREDRAW | w32::CS_HREDRAW | w32::CS_DBLCLKS;
    let null_brush = unsafe { w32::GetStockObject(w32::NULL_BRUSH) };
    let target = if requested.is_empty() {
        "WTWindow"
    } else {
        requested
    };
    if ensure_window_class_registered(target, cls_style, null_brush) {
        return target.to_owned();
    }
    if target != "WTWindow" && ensure_window_class_registered("WTWindow", cls_style, null_brush) {
        return "WTWindow".to_owned();
    }
    target.to_owned()
}

fn wide_eq_ascii_ignore_case(wide: &[u16], ascii: &[u8]) -> bool {
    if wide.len() != ascii.len() {
        return false;
    }
    for (&w, &a) in wide.iter().zip(ascii.iter()) {
        if w > 0x7F {
            return false;
        }
        if (w as u8).to_ascii_lowercase() != a.to_ascii_lowercase() {
            return false;
        }
    }
    true
}

pub(super) unsafe fn is_push_button_hwnd(hwnd: Handle) -> bool {
    if hwnd.is_null() || w32::IsWindow(hwnd) == 0 {
        return false;
    }
    let mut cls = [0u16; 32];
    let n = w32::GetClassNameW(hwnd, cls.as_mut_ptr(), cls.len() as i32);
    if n != 6 || !wide_eq_ascii_ignore_case(&cls[..6], b"Button") {
        return false;
    }
    let bs = (w32::get_window_long_ptr(hwnd, w32::GWL_STYLE) as u32) & w32::BS_TYPEMASK;
    bs == w32::BS_PUSHBUTTON || bs == w32::BS_DEFPUSHBUTTON
}

unsafe fn is_focusable_child_hwnd(hwnd: Handle) -> bool {
    if hwnd.is_null()
        || w32::IsWindow(hwnd) == 0
        || w32::IsWindowVisible(hwnd) == 0
        || w32::IsWindowEnabled(hwnd) == 0
    {
        return false;
    }
    let style = w32::get_window_long_ptr(hwnd, w32::GWL_STYLE) as u32;
    if (style & w32::WS_TABSTOP) != 0 {
        return true;
    }
    let mut cls = [0u16; 64];
    let n = w32::GetClassNameW(hwnd, cls.as_mut_ptr(), cls.len() as i32);
    if n <= 0 {
        return false;
    }
    let name = &cls[..n as usize];
    wide_eq_ascii_ignore_case(name, b"Edit")
        || wide_eq_ascii_ignore_case(name, b"Button")
        || wide_eq_ascii_ignore_case(name, b"ComboBox")
        || wide_eq_ascii_ignore_case(name, b"ListBox")
        || wide_eq_ascii_ignore_case(name, b"SysListView32")
        || wide_eq_ascii_ignore_case(name, b"SysTreeView32")
}

unsafe extern "system" fn enum_default_button_proc(
    h_child: w32::HWND,
    lp: w32::LPARAM,
) -> w32::BOOL {
    let found = &mut *(lp as *mut Handle);
    if w32::IsWindowVisible(h_child) == 0 || w32::IsWindowEnabled(h_child) == 0 {
        return 1;
    }
    let mut cls = [0u16; 32];
    let n = w32::GetClassNameW(h_child, cls.as_mut_ptr(), cls.len() as i32);
    if n == 6 && wide_eq_ascii_ignore_case(&cls[..6], b"Button") {
        let bs = (w32::get_window_long_ptr(h_child, w32::GWL_STYLE) as u32) & w32::BS_TYPEMASK;
        if bs == w32::BS_DEFPUSHBUTTON {
            *found = h_child;
            return 0;
        }
    }
    1
}

pub(super) unsafe fn find_default_button_child(h_form: Handle) -> Handle {
    let mut found: Handle = ptr::null_mut();
    w32::EnumChildWindows(
        h_form,
        enum_default_button_proc,
        (&mut found as *mut Handle) as w32::LPARAM,
    );
    found
}

unsafe extern "system" fn enum_focusable_children_proc(
    h_child: w32::HWND,
    lp: w32::LPARAM,
) -> w32::BOOL {
    let list = &mut *(lp as *mut Vec<Handle>);
    if is_focusable_child_hwnd(h_child) {
        list.push(h_child);
    }
    1
}

pub(super) unsafe fn skip_focus_child(h_form: Handle, current: Handle, forward: bool) -> bool {
    if h_form.is_null() || w32::IsWindow(h_form) == 0 {
        return false;
    }
    let start = if !current.is_null() && current != h_form && w32::IsChild(h_form, current) != 0 {
        current
    } else {
        ptr::null_mut()
    };
    let next = w32::GetNextDlgTabItem(h_form, start, if forward { 0 } else { 1 });
    if !next.is_null()
        && next != current
        && w32::IsWindowVisible(next) != 0
        && w32::IsWindowEnabled(next) != 0
    {
        w32::SetFocus(next);
        return true;
    }

    let mut candidates: Vec<Handle> = Vec::new();
    w32::EnumChildWindows(
        h_form,
        enum_focusable_children_proc,
        (&mut candidates as *mut Vec<Handle>) as w32::LPARAM,
    );
    if candidates.is_empty() {
        return false;
    }
    let len = candidates.len();
    let mut target_idx = if forward { 0 } else { len - 1 };
    for (i, &c) in candidates.iter().enumerate() {
        if c == current {
            target_idx = if forward {
                (i + 1) % len
            } else {
                (i + len - 1) % len
            };
            break;
        }
    }
    let target = candidates[target_idx];
    if target.is_null() || target == current {
        return false;
    }
    w32::SetFocus(target);
    true
}
