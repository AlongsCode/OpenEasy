use crate::runtime::ui_common::{self, w32};
use super::*;

const PRF_CLIENT: isize = 0x0000_0004;
const OBJ_FONT: u32 = 6;
const SYSTEM_FONT: i32 = 13;

#[link(name = "gdi32")]
extern "system" {
    fn CreateCompatibleBitmap(hdc: w32::HDC, cx: i32, cy: i32) -> w32::HBITMAP;
    fn GetCurrentObject(hdc: w32::HDC, obj_type: u32) -> w32::HGDIOBJ;
}

#[link(name = "user32")]
extern "system" {
    fn DefWindowProcW(hwnd: w32::HWND, msg: u32, wp: usize, lp: isize) -> isize;
}

unsafe extern "system" fn font_clobber_wnd_proc(
    hwnd: w32::HWND,
    msg: u32,
    wparam: usize,
    lparam: isize,
) -> isize {
    if msg == w32::WM_PRINTCLIENT && wparam != 0 {
        // Simulate ComCtl32 v6 Button_Paint resetting DC font to SYSTEM_FONT.
        let sys_font = w32::GetStockObject(SYSTEM_FONT);
        w32::SelectObject(wparam as Handle, sys_font);
        return 0;
    }
    DefWindowProcW(hwnd, msg, wparam, lparam)
}

#[test]
fn core_common_subclass_wm_printclient_restores_clobbered_font() {
    unsafe {
        use std::sync::Once;
        static REG: Once = Once::new();
        REG.call_once(|| {
            let cls = edk::ui::to_wide_nul("_EL_TestFontClobberCtrl");
            let wc = w32::WNDCLASSEXW {
                cb_size: core::mem::size_of::<w32::WNDCLASSEXW>() as u32,
                style: 0,
                lpfn_wnd_proc: Some(font_clobber_wnd_proc),
                cb_cls_extra: 0,
                cb_wnd_extra: 0,
                h_instance: ui_common::current_hmodule(),
                h_icon: ptr::null_mut(),
                h_cursor: ptr::null_mut(),
                hbr_background: ptr::null_mut(),
                lpsz_menu_name: ptr::null(),
                lpsz_class_name: cls.as_ptr(),
                h_icon_sm: ptr::null_mut(),
            };
            w32::RegisterClassExW(&wc);
        });

        let hwnd = ui_common::create_window_utf8(
            0,
            "_EL_TestFontClobberCtrl",
            "",
            w32::WS_POPUP,
            0,
            0,
            120,
            80,
            ptr::null_mut(),
            ptr::null_mut(),
        );
        assert!(!hwnd.is_null());

        let hunit = register_native_unit(
            hwnd,
            ptr::null_mut(),
            0,
            0,
            true,
            0x5453_5431,
            Box::new(0u32),
            None,
            None,
            None,
        );
        assert_ne!(hunit, 0);

        let hdc = w32::CreateCompatibleDC(ptr::null_mut());
        assert!(!hdc.is_null());
        let bmp = CreateCompatibleBitmap(hdc, 120, 80);
        assert!(!bmp.is_null());
        let old_bmp = w32::SelectObject(hdc, bmp);

        let def_font = w32::GetStockObject(w32::DEFAULT_GUI_FONT);
        let sys_font = w32::GetStockObject(SYSTEM_FONT);
        assert_ne!(def_font, sys_font);

        let prev_font = w32::SelectObject(hdc, def_font);
        w32::SendMessageW(hwnd, w32::WM_PRINTCLIENT, hdc as usize, PRF_CLIENT);
        assert_eq!(
            GetCurrentObject(hdc, OBJ_FONT),
            def_font,
            "core_common_subclass_proc must restore caller HFONT after WM_PRINTCLIENT"
        );

        w32::SelectObject(hdc, prev_font);
        w32::SelectObject(hdc, old_bmp);
        w32::DeleteObject(bmp);
        w32::DeleteDC(hdc);
        w32::DestroyWindow(hwnd);
    }
}
