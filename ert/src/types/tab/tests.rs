use core::ffi::{c_char, c_void};
use core::mem::{size_of, zeroed};
use core::ptr;

use edk::abi::{Handle, UnitPropertyValue};

use crate::runtime::ui_common::{
    create_window_utf8, handle_container_reflect, w32, PropWriter,
};
use crate::runtime::ui_host;

use super::props::{write_string_array, TabProps};
use super::tab_w32;
use super::unit::{
    create_tab, get_all_property_data_tab, get_property_data_tab, notify_property_changed_tab,
};

#[test]
fn tab_tcitemw_abi_size_and_cpitab_wire_v1_v2_v3_roundtrip() {
    #[cfg(target_pointer_width = "32")]
    assert_eq!(size_of::<tab_w32::TCITEMW>(), 28);
    #[cfg(target_pointer_width = "64")]
    assert_eq!(size_of::<tab_w32::TCITEMW>(), 40);

    // v3 full round-trip
    let mut p = TabProps::default();
    p.direction = 2;
    p.multiline = 1;
    p.current = 1;
    p.hidden = 1;
    p.fill_background = 1;
    p.background = 0x00AA_BBCC;
    p.font = vec![0x11; 60];
    p.captions = vec![
        "子夹一".to_owned(),
        "子夹二".to_owned(),
        "设置页面".to_owned(),
    ];

    let mut wr = PropWriter::new();
    p.save(&mut wr);
    let bytes = wr.bytes();

    let mut p2 = TabProps::default();
    assert!(p2.load(bytes.as_ptr(), bytes.len() as i32));
    assert_eq!(p, p2);

    // v1 legacy compatibility (fill_background defaults to 0 on v1/v2)
    let mut wr1 = PropWriter::new();
    wr1.write_u32(1);
    wr1.write_i32(1); // direction = 下
    wr1.write_i32(0); // multiline
    wr1.write_i32(0); // current
    wr1.write_blob(&[]); // font
    write_string_array(&mut wr1, &["页A".to_owned(), "页B".to_owned()]);
    let b1 = wr1.bytes();
    let mut p1 = TabProps::default();
    assert!(p1.load(b1.as_ptr(), b1.len() as i32));
    assert_eq!(p1.direction, 1);
    assert_eq!(p1.hidden, 0);
    assert_eq!(p1.fill_background, 0);
    assert_eq!(p1.captions, vec!["页A".to_owned(), "页B".to_owned()]);
}

const PRF_CLIENT: isize = 0x0000_0004;
const OBJ_FONT: u32 = 6;
const TCM_GETITEMRECT: u32 = tab_w32::TCM_FIRST + 10;

#[link(name = "gdi32")]
extern "system" {
    fn CreateCompatibleBitmap(hdc: w32::HDC, cx: i32, cy: i32) -> w32::HBITMAP;
    fn GetCurrentObject(hdc: w32::HDC, obj_type: u32) -> w32::HGDIOBJ;
}

#[link(name = "kernel32")]
extern "system" {
    fn GlobalLock(hmem: Handle) -> *mut c_void;
    fn GlobalUnlock(hmem: Handle) -> w32::BOOL;
    fn GlobalSize(hmem: Handle) -> usize;
}

#[link(name = "user32")]
extern "system" {
    fn DefWindowProcW(hwnd: w32::HWND, msg: u32, wp: usize, lp: isize) -> isize;
}

static LAST_0X83F2_TAB_HWND: core::sync::atomic::AtomicUsize =
    core::sync::atomic::AtomicUsize::new(0);
static COUNT_0X83F2: core::sync::atomic::AtomicUsize =
    core::sync::atomic::AtomicUsize::new(0);

unsafe extern "system" fn test_tab_design_host_proc(
    hwnd: w32::HWND,
    msg: u32,
    wparam: usize,
    lparam: isize,
) -> isize {
    if let Some(lr) = handle_container_reflect(hwnd, msg, wparam, lparam) {
        return lr;
    }
    if msg == tab_w32::WM_DESIGNER_CHK_TAB_VISIBLE {
        LAST_0X83F2_TAB_HWND.store(wparam, core::sync::atomic::Ordering::SeqCst);
        COUNT_0X83F2.fetch_add(1, core::sync::atomic::Ordering::SeqCst);
        return 0;
    }
    DefWindowProcW(hwnd, msg, wparam, lparam)
}

unsafe fn create_test_tab_host() -> Handle {
    use std::sync::Once;
    static REG: Once = Once::new();
    REG.call_once(|| {
        let class_w = edk::ui::to_wide_nul("_EL_TestTabDesignHost");
        let wc = w32::WNDCLASSEXW {
            cb_size: size_of::<w32::WNDCLASSEXW>() as u32,
            style: 0,
            lpfn_wnd_proc: Some(test_tab_design_host_proc),
            cb_cls_extra: 0,
            cb_wnd_extra: 0,
            h_instance: crate::runtime::ui_common::current_hmodule(),
            h_icon: ptr::null_mut(),
            h_cursor: ptr::null_mut(),
            hbr_background: ptr::null_mut(),
            lpsz_menu_name: ptr::null(),
            lpsz_class_name: class_w.as_ptr(),
            h_icon_sm: ptr::null_mut(),
        };
        w32::RegisterClassExW(&wc);
    });
    create_window_utf8(
        0,
        "_EL_TestTabDesignHost",
        "",
        w32::WS_POPUP,
        0,
        0,
        400,
        300,
        ptr::null_mut(),
        ptr::null_mut(),
    )
}

#[test]
fn tab_wm_printclient_preserves_caller_font() {
    unsafe {
        let host = create_test_tab_host();
        assert!(!host.is_null());

        let mut lfa: w32::LOGFONTA = zeroed();
        lfa.lfHeight = -19;
        lfa.lfWeight = 700;
        for (dst, &src) in lfa.lfFaceName.iter_mut().zip(b"SimSun".iter()) {
            *dst = src;
        }
        let font_bytes = core::slice::from_raw_parts(
            (&lfa as *const w32::LOGFONTA) as *const u8,
            size_of::<w32::LOGFONTA>(),
        )
        .to_vec();

        let mut props = TabProps::default();
        props.font = font_bytes;
        props.captions = vec!["页0".to_owned(), "页1".to_owned(), "页2".to_owned()];
        let mut wr = PropWriter::new();
        props.save(&mut wr);
        let mut blob = wr.into_bytes();

        let hunit = create_tab(
            blob.as_mut_ptr(),
            blob.len() as i32,
            w32::WS_VISIBLE,
            host,
            201,
            ptr::null_mut(),
            10,
            10,
            320,
            220,
            2,
            201,
            host,
            1,
        );
        assert_ne!(hunit, 0);
        let tab_hwnd = ui_host::get_hwnd_of_cwnd_object(hunit);
        assert!(!tab_hwnd.is_null());

        let hdc = w32::CreateCompatibleDC(ptr::null_mut());
        assert!(!hdc.is_null());
        let bmp = CreateCompatibleBitmap(hdc, 320, 220);
        assert!(!bmp.is_null());
        let old_bmp = w32::SelectObject(hdc, bmp);

        let def_font = w32::GetStockObject(w32::DEFAULT_GUI_FONT);
        let prev_font = w32::SelectObject(hdc, def_font);
        w32::SendMessageW(tab_hwnd, w32::WM_PRINTCLIENT, hdc as usize, PRF_CLIENT);
        assert_eq!(
            GetCurrentObject(hdc, OBJ_FONT),
            def_font,
            "Tab WM_PRINTCLIENT must not overwrite caller HFONT with Tab's font"
        );

        w32::SelectObject(hdc, prev_font);
        w32::SelectObject(hdc, old_bmp);
        w32::DeleteObject(bmp);
        w32::DeleteDC(hdc);
        w32::DestroyWindow(host);
    }
}

#[test]
fn tab_design_mode_property_switch_click_and_0x83f2_notify() {
    unsafe {
        let host = create_test_tab_host();
        assert!(!host.is_null());

        let mut props = TabProps::default();
        props.captions = vec![
            "子夹0".to_owned(),
            "子夹1".to_owned(),
            "子夹2".to_owned(),
            "子夹3".to_owned(),
        ];
        let mut wr = PropWriter::new();
        props.save(&mut wr);
        let mut blob = wr.into_bytes();

        let hunit = create_tab(
            blob.as_mut_ptr(),
            blob.len() as i32,
            w32::WS_VISIBLE,
            host,
            202,
            ptr::null_mut(),
            10,
            10,
            360,
            220,
            3,
            202,
            host,
            1,
        );
        assert_ne!(hunit, 0);
        let tab_hwnd = ui_host::get_hwnd_of_cwnd_object(hunit);
        assert!(!tab_hwnd.is_null());

        // 1. Property write (`现行子夹` = 2) switches selection and notifies design_host via 0x83F2.
        let before_cnt = COUNT_0X83F2.load(core::sync::atomic::Ordering::SeqCst);
        let mut val: UnitPropertyValue = zeroed();
        val.int_val = 2;
        let mut tip: *mut c_char = ptr::null_mut();
        let recreate = notify_property_changed_tab(hunit, 4, &mut val, &mut tip);
        assert_eq!(recreate, 0);
        assert_eq!(
            w32::SendMessageW(tab_hwnd, tab_w32::TCM_GETCURSEL, 0, 0),
            2
        );
        let mut out_val: UnitPropertyValue = zeroed();
        assert_eq!(get_property_data_tab(hunit, 4, &mut out_val), 1);
        assert_eq!(out_val.int_val, 2);
        assert!(COUNT_0X83F2.load(core::sync::atomic::Ordering::SeqCst) > before_cnt);
        assert_eq!(
            LAST_0X83F2_TAB_HWND.load(core::sync::atomic::Ordering::SeqCst),
            tab_hwnd as usize
        );

        // Exported blob preserves current = 2.
        let hg = get_all_property_data_tab(hunit);
        assert!(!hg.is_null());
        let sz = GlobalSize(hg);
        let p = GlobalLock(hg) as *const u8;
        let mut saved_props = TabProps::default();
        assert!(saved_props.load(p, sz as i32));
        GlobalUnlock(hg);
        w32::GlobalFree(hg);
        assert_eq!(saved_props.current, 2);

        // 2. Clicking tab header 3 via WM_LBUTTONDOWN switches to 3 and notifies 0x83F2.
        let mut rc = w32::RECT::default();
        let got_rc = w32::SendMessageW(
            tab_hwnd,
            TCM_GETITEMRECT,
            3,
            (&mut rc as *mut w32::RECT) as isize,
        );
        assert_ne!(got_rc, 0);
        let cx = (rc.left + rc.right) / 2;
        let cy = (rc.top + rc.bottom) / 2;
        let lp = (((cy as u16) as usize) << 16 | ((cx as u16) as usize)) as isize;
        let before_click = COUNT_0X83F2.load(core::sync::atomic::Ordering::SeqCst);
        w32::SendMessageW(tab_hwnd, w32::WM_LBUTTONDOWN, 1, lp);
        w32::SendMessageW(tab_hwnd, w32::WM_LBUTTONUP, 0, lp);
        assert_eq!(
            w32::SendMessageW(tab_hwnd, tab_w32::TCM_GETCURSEL, 0, 0),
            3
        );
        assert_eq!(get_property_data_tab(hunit, 4, &mut out_val), 1);
        assert_eq!(out_val.int_val, 3);
        assert!(COUNT_0X83F2.load(core::sync::atomic::Ordering::SeqCst) > before_click);

        w32::DestroyWindow(host);
    }
}

#[test]
fn tab_hidden_runtime_tcm_messages_track_current() {
    unsafe {
        let host = create_test_tab_host();
        assert!(!host.is_null());

        let mut props = TabProps::default();
        props.hidden = 1;
        props.captions = vec![
            "A".to_owned(),
            "B".to_owned(),
            "C".to_owned(),
            "D".to_owned(),
        ];
        let mut wr = PropWriter::new();
        props.save(&mut wr);
        let mut blob = wr.into_bytes();

        let hunit = create_tab(
            blob.as_mut_ptr(),
            blob.len() as i32,
            w32::WS_VISIBLE,
            host,
            203,
            ptr::null_mut(),
            10,
            10,
            200,
            150,
            0,
            0,
            ptr::null_mut(),
            0,
        );
        assert_ne!(hunit, 0);
        let tab_hwnd = ui_host::get_hwnd_of_cwnd_object(hunit);
        assert!(!tab_hwnd.is_null());

        assert_eq!(
            w32::SendMessageW(tab_hwnd, tab_w32::TCM_GETITEMCOUNT, 0, 0),
            4
        );
        let mut val: UnitPropertyValue = zeroed();
        val.int_val = 2;
        notify_property_changed_tab(hunit, 4, &mut val, ptr::null_mut());
        assert_eq!(
            w32::SendMessageW(tab_hwnd, tab_w32::TCM_GETCURSEL, 0, 0),
            2
        );
        assert_eq!(
            w32::SendMessageW(tab_hwnd, tab_w32::TCM_SETCURSEL, 1, 0),
            2
        );
        assert_eq!(
            w32::SendMessageW(tab_hwnd, tab_w32::TCM_GETCURSEL, 0, 0),
            1
        );

        w32::DestroyWindow(host);
    }
}
