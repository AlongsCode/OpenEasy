use core::ffi::{c_int, c_void};
use core::mem::size_of;
use core::ptr;
use std::sync::atomic::{AtomicPtr, Ordering};

use edk::ui::{from_wide_nul, to_wide_nul};

use super::*;

pub fn clipboard_get_text() -> String {
    const CF_UNICODETEXT: u32 = 13;
    unsafe {
        if OpenClipboard(ptr::null_mut()) == 0 {
            return String::new();
        }
        let mut out = String::new();
        let h = GetClipboardData(CF_UNICODETEXT);
        if !h.is_null() {
            let p = GlobalLock(h) as *const u16;
            if !p.is_null() {
                out = from_wide_nul(p);
                let _ = GlobalUnlock(h);
            }
        }
        let _ = CloseClipboard();
        out
    }
}

pub fn clipboard_set_text(text: &str) -> bool {
    const CF_UNICODETEXT: u32 = 13;
    const GMEM_MOVEABLE: u32 = 0x0002;
    const GMEM_ZEROINIT: u32 = 0x0040;
    let wide = to_wide_nul(text);
    let bytes = wide.len() * size_of::<u16>();
    unsafe {
        if OpenClipboard(ptr::null_mut()) == 0 {
            return false;
        }
        let _ = EmptyClipboard();
        let hmem = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, bytes);
        let mut ok = false;
        if !hmem.is_null() {
            let dst = GlobalLock(hmem) as *mut u16;
            if !dst.is_null() {
                ptr::copy_nonoverlapping(wide.as_ptr(), dst, wide.len());
                let _ = GlobalUnlock(hmem);
                if !SetClipboardData(CF_UNICODETEXT, hmem).is_null() {
                    ok = true;
                } else {
                    let _ = GlobalFree(hmem);
                }
            } else {
                let _ = GlobalFree(hmem);
            }
        }
        let _ = CloseClipboard();
        ok
    }
}

pub fn clipboard_has_text() -> bool {
    const CF_TEXT: u32 = 1;
    const CF_UNICODETEXT: u32 = 13;
    unsafe {
        IsClipboardFormatAvailable(CF_UNICODETEXT) != 0
            || IsClipboardFormatAvailable(CF_TEXT) != 0
    }
}

pub fn clipboard_clear() {
    unsafe {
        if OpenClipboard(ptr::null_mut()) != 0 {
            let _ = EmptyClipboard();
            let _ = CloseClipboard();
        }
    }
}

pub fn get_system_metrics(idx: c_int) -> i32 {
    unsafe { GetSystemMetrics(idx) }
}

pub fn get_cursor_pos() -> Option<(i32, i32)> {
    let mut pt = Point::default();
    if unsafe { GetCursorPos(&mut pt) != 0 } {
        Some((pt.x, pt.y))
    } else {
        None
    }
}

pub fn get_color_count() -> i32 {
    const BITSPIXEL: c_int = 12;
    const PLANES: c_int = 14;
    unsafe {
        let hdc = GetDC(ptr::null_mut());
        if hdc.is_null() {
            return 0;
        }
        let bits = GetDeviceCaps(hdc, BITSPIXEL);
        let planes = GetDeviceCaps(hdc, PLANES);
        let _ = ReleaseDC(ptr::null_mut(), hdc);
        let total_bits = (bits * planes).clamp(0, 62);
        (2.0_f64.powi(total_bits) as i64) as i32
    }
}

pub fn get_sys_color(idx: c_int) -> i32 {
    unsafe { GetSysColor(idx) as i32 }
}

pub fn message_beep(utype: u32) {
    unsafe {
        let _ = MessageBeep(utype);
    }
}

static PREV_WAIT_CURSOR: AtomicPtr<c_void> = AtomicPtr::new(ptr::null_mut());

pub fn set_wait_cursor() {
    const IDC_WAIT: usize = 32514;
    unsafe {
        let hcur = LoadCursorW(ptr::null_mut(), IDC_WAIT as *const u16);
        let prev = SetCursor(hcur);
        let _ = PREV_WAIT_CURSOR.compare_exchange(
            ptr::null_mut(),
            prev,
            Ordering::AcqRel,
            Ordering::Relaxed,
        );
    }
}

pub fn restore_cursor() {
    unsafe {
        let prev = PREV_WAIT_CURSOR.swap(ptr::null_mut(), Ordering::AcqRel);
        if !prev.is_null() {
            let _ = SetCursor(prev);
        }
        let mut pt = Point::default();
        if GetCursorPos(&mut pt) != 0 {
            let _ = SetCursorPos(pt.x, pt.y);
        }
    }
}


// ---- Pure-GDI Window / Screen Snapshot -> BMP24 ----

pub fn capture_window_bmp(hwnd: *mut c_void, req_w: i32, req_h: i32) -> Vec<u8> {
    const SRCCOPY: u32 = 0x00CC_0020;
    const HALFTONE: c_int = 4;
    const DIB_RGB_COLORS: u32 = 0;

    unsafe {
        let (src_dc, release_hwnd, src_w, src_h) = if !hwnd.is_null() {
            if IsWindow(hwnd) == 0 {
                return Vec::new();
            }
            let mut rc = Rect::default();
            if GetWindowRect(hwnd, &mut rc) == 0 {
                return Vec::new();
            }
            let w = rc.right - rc.left;
            let h = rc.bottom - rc.top;
            if w <= 0 || h <= 0 {
                return Vec::new();
            }
            let dc = GetWindowDC(hwnd);
            (dc, hwnd, w, h)
        } else {
            let w = GetSystemMetrics(0);
            let h = GetSystemMetrics(1);
            if w <= 0 || h <= 0 {
                return Vec::new();
            }
            let dc = GetDC(ptr::null_mut());
            (dc, ptr::null_mut(), w, h)
        };

        if src_dc.is_null() {
            return Vec::new();
        }

        let dst_w = if req_w == 0 {
            src_w
        } else if req_w < 0 {
            let pct = (-req_w).max(10);
            ((src_w as i64 * pct as i64) / 100).max(1) as i32
        } else {
            req_w
        };
        let dst_h = if req_h == 0 {
            src_h
        } else if req_h < 0 {
            let pct = (-req_h).max(10);
            ((src_h as i64 * pct as i64) / 100).max(1) as i32
        } else {
            req_h
        };

        let mem_dc = CreateCompatibleDC(src_dc);
        if mem_dc.is_null() {
            let _ = ReleaseDC(release_hwnd, src_dc);
            return Vec::new();
        }
        let hbmp = CreateCompatibleBitmap(src_dc, dst_w, dst_h);
        if hbmp.is_null() {
            let _ = DeleteDC(mem_dc);
            let _ = ReleaseDC(release_hwnd, src_dc);
            return Vec::new();
        }
        let old = SelectObject(mem_dc, hbmp);
        if dst_w == src_w && dst_h == src_h {
            let _ = BitBlt(mem_dc, 0, 0, dst_w, dst_h, src_dc, 0, 0, SRCCOPY);
        } else {
            let _ = SetStretchBltMode(mem_dc, HALFTONE);
            let _ = StretchBlt(
                mem_dc, 0, 0, dst_w, dst_h, src_dc, 0, 0, src_w, src_h, SRCCOPY,
            );
        }
        let _ = SelectObject(mem_dc, old);

        let stride = ((dst_w as usize) * 3 + 3) & !3;
        let img_bytes = stride.saturating_mul(dst_h as usize);
        let mut pixels = vec![0u8; img_bytes];
        let mut bih = BitmapInfoHeader {
            bi_size: size_of::<BitmapInfoHeader>() as u32,
            bi_width: dst_w,
            bi_height: dst_h,
            bi_planes: 1,
            bi_bit_count: 24,
            bi_compression: 0,
            bi_size_image: img_bytes as u32,
            bi_x_pels_per_meter: 0,
            bi_y_pels_per_meter: 0,
            bi_clr_used: 0,
            bi_clr_important: 0,
        };
        let got = GetDIBits(
            mem_dc,
            hbmp,
            0,
            dst_h as u32,
            pixels.as_mut_ptr() as *mut c_void,
            &mut bih,
            DIB_RGB_COLORS,
        );
        let _ = DeleteObject(hbmp);
        let _ = DeleteDC(mem_dc);
        let _ = ReleaseDC(release_hwnd, src_dc);

        if got == 0 {
            return Vec::new();
        }

        let file_size = (14 + 40 + img_bytes) as u32;
        let mut out = Vec::with_capacity(file_size as usize);
        // BITMAPFILEHEADER (14 bytes)
        out.extend_from_slice(b"BM");
        out.extend_from_slice(&file_size.to_le_bytes());
        out.extend_from_slice(&0u32.to_le_bytes());
        out.extend_from_slice(&54u32.to_le_bytes());
        // BITMAPINFOHEADER (40 bytes)
        out.extend_from_slice(&40u32.to_le_bytes());
        out.extend_from_slice(&dst_w.to_le_bytes());
        out.extend_from_slice(&dst_h.to_le_bytes());
        out.extend_from_slice(&1u16.to_le_bytes());
        out.extend_from_slice(&24u16.to_le_bytes());
        out.extend_from_slice(&0u32.to_le_bytes());
        out.extend_from_slice(&(img_bytes as u32).to_le_bytes());
        out.extend_from_slice(&0i32.to_le_bytes());
        out.extend_from_slice(&0i32.to_le_bytes());
        out.extend_from_slice(&0u32.to_le_bytes());
        out.extend_from_slice(&0u32.to_le_bytes());
        out.extend_from_slice(&pixels);
        out
    }
}
